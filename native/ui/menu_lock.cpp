#include "menu_lock.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <set>
#include <vector>

#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/FFrame.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/Property/FNameProperty.hpp>

#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../sync/builds.hpp"
#include "../sync/coop.hpp"
#include "ui.hpp"
#include "widgets.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::menu_lock {

using namespace widgets;

namespace {

constexpr double kLook = 0.25;        // seconds between two looks at the open menus
constexpr double kSwitchEvery = 0.5;
constexpr int kSwitchTries = 4;
constexpr float kPale = 0.35f;
constexpr const wchar_t* kTeamPage = L"WBP_GM_TeamOverview3D_Page_C";
constexpr const wchar_t* kCardChosen = L"OnCharacterCardSelected";

// What a class of widget has, found once. Forgotten each time the menus open, since the game may have dropped the class in between.
struct Kind {
    std::string name;
    bool user = false, button = false, entries = false, list = false;
    std::vector<FProperty*> heroes;   // its own fields that may say which hero it stands for: object, name or struct
};
struct Seen {
    UObject* w = nullptr;
    const Kind* kind = nullptr;
    UObject* parent = nullptr;
    std::string hero;                 // inner name, empty: stands for no hero
    bool team_page = false;
};

std::map<std::string, int> g_counts;
double g_now = 0, g_next = 0, g_next_switch = 0;
bool g_open = false;
int g_tries = 0;
bool g_stuck = false;
std::map<UClass*, Kind> g_kinds;
std::map<UObject*, UObject*> g_up;    // widget -> the one it is in, as of the current look
std::set<UObject*> g_off;             // switched off or made pale by the mod; only used again for widgets met in the current look
std::string g_logged;                 // the last state written to the log
std::set<std::string> g_mapped;
std::map<std::string, UObject*> g_data;   // hero -> its data in the game, as of the current look
UnrealScriptFunction g_chosen = nullptr;
double g_told = -10;

bool map_wanted()
{
    static const bool on = cmdline::arg(L"e33menumap") == L"1";
    return on;
}

bool blueprint_class(UStruct* s) { return s && ue::short_name(s).ends_with("_C"); }

const Kind& kind_of(UObject* w)
{
    UClass* cls = w->GetClassPrivate();
    if (auto it = g_kinds.find(cls); it != g_kinds.end()) return it->second;
    Kind k;
    k.name = ue::short_name(cls);
    k.user = ue::is_a(w, L"UserWidget");
    k.button = ue::is_a(w, L"CommonButtonBase");
    k.entries = ue::is_a(w, L"DynamicEntryBoxBase");
    k.list = ue::is_a(w, L"ListViewBase");
    if (k.user) {
        for (UStruct* s = cls; blueprint_class(s); s = s->GetSuperStruct()) {
            for (FProperty* p : TFieldRange<FProperty>(s, EFieldIterationFlags::None)) {
                if (!p) continue;
                const std::string n = ue::to_utf8(p->GetName());
                // The hero shown before, or the one under the mouse, isn't the one that the widget stands for.
                if (n.find("Last") != std::string::npos || n.find("Previous") != std::string::npos || n.find("Hovered") != std::string::npos) continue;
                if (CastField<FObjectProperty>(p) || CastField<FNameProperty>(p) || CastField<FStructProperty>(p)) k.heroes.push_back(p);
            }
        }
    }
    return g_kinds.emplace(cls, std::move(k)).first->second;
}

std::string hero_named(const FName* n)
{
    const std::string s = ue::to_utf8(n->ToString());
    return g_data.count(s) ? s : std::string();
}

std::string hero_in(FProperty* p, void* container)
{
    void* v = p->ContainerPtrToValuePtr<void>(container);
    if (CastField<FObjectProperty>(p)) {
        UObject* o = *static_cast<UObject**>(v);
        if (o) for (auto& [name, data] : g_data) if (data == o) return name;
        return {};
    }
    if (CastField<FNameProperty>(p)) return hero_named(static_cast<FName*>(v));
    if (auto* sp = CastField<FStructProperty>(p)) {
        FProperty* m = ue::struct_member(sp->GetStruct(), L"CharacterHardcodedName");
        if (m && CastField<FNameProperty>(m)) return hero_named(static_cast<FName*>(m->ContainerPtrToValuePtr<void>(v)));
    }
    return {};
}

std::string hero_of(UObject* w, const Kind& k)
{
    for (FProperty* p : k.heroes) if (std::string h = hero_in(p, w); !h.empty()) return h;
    return {};
}

void walk(UObject* w, UObject* parent, bool team_page, std::set<UObject*>& done, std::vector<Seen>& out, int depth)
{
    if (!w || depth > 60 || out.size() > 6000 || !done.insert(w).second) return;
    g_up[w] = parent;
    const Kind& k = kind_of(w);
    if (k.user) out.push_back({w, &k, parent, hero_of(w, k), team_page});
    if (k.user) walk(ue::get_object(ue::get_object(w, L"WidgetTree"), L"RootWidget"), w, team_page, done, out, depth + 1);
    for (UObject* slot : ue::get_object_array(w, L"Slots")) walk(ue::get_object(slot, L"Content"), w, team_page, done, out, depth + 1);
    if (k.entries || k.list) {
        ue::Call c(w, k.entries ? L"GetAllEntries" : L"GetDisplayedEntryWidgets");
        if (c && c.invoke()) for (UObject* e : c.out_object_array(L"ReturnValue")) walk(e, w, team_page, done, out, depth + 1);
    }
}

std::vector<UObject*> open_pages()
{
    std::vector<UObject*> all, out;
    UObjectGlobals::FindAllOf(STR("CommonActivatableWidget"), all);
    for (UObject* w : all) if (w && call_bool(w, L"IsActivated")) out.push_back(w);
    return out;
}

bool mine(const std::string& hero) { return coop::hero_owner(hero) == coop::my_player(); }

void tell(const std::string& hero)
{
    if (g_now - g_told < 4.0) return;
    g_told = g_now;
    ui::toast("hero_not_yours", {coop::hero_label(hero), coop::name_of(coop::hero_owner(hero))}, 3.0);
}

void set_enabled(UObject* w, bool on)
{
    ue::Call c(w, L"SetIsEnabled");
    if (c) c.set_bool(L"bInIsEnabled", on).invoke();
}

// The button to press for "s": itself, or the first one inside it.
UObject* button_of(const Seen& s, const std::vector<Seen>& seen)
{
    if (s.kind->button) return s.w;
    for (auto& b : seen) {
        if (!b.kind->button) continue;
        for (UObject* up = b.w; up; up = g_up.count(up) ? g_up[up] : nullptr) if (up == s.w) return b.w;
    }
    return nullptr;
}

// A choice among heroes: at least two widgets of one kind side by side, each for another hero. A list of pictos, where a row may name the hero who
// wears it, isn't one.
std::vector<std::vector<const Seen*>> hero_rows(const std::vector<Seen>& seen)
{
    std::map<std::pair<UObject*, const Kind*>, std::vector<const Seen*>> groups;
    for (auto& s : seen) if (!s.team_page) groups[{s.parent, s.kind}].push_back(&s);
    std::vector<std::vector<const Seen*>> out;
    for (auto& [key, g] : groups) {
        std::vector<const Seen*> used;
        std::set<std::string> names;
        for (auto* s : g) if (!s->hero.empty()) { used.push_back(s); names.insert(s->hero); }
        bool item = false;
        for (const char* word : {"Picto", "Weapon", "Item", "Lumina", "Passive", "Skill"}) if (key.second->name.find(word) != std::string::npos) item = true;
        if (!item && used.size() >= 2 && names.size() == used.size()) out.push_back(std::move(used));
    }
    return out;
}

// The function behind the choice of a hero card on the team page (keyboard, mouse, pad).
void chosen_gate(UObject* context, FFrame& stack, void* result)
{
    std::string hero;
    try {
        UFunction* f = context ? context->GetFunctionByNameInChain(kCardChosen) : nullptr;
        if (g_open && f && stack.Locals()) {
            for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::None)) {
                if (!p || !p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm)) continue;
                hero = hero_in(p, stack.Locals());
                if (hero.empty() && CastField<FObjectProperty>(p)) {   // the card itself
                    UObject* card = *p->ContainerPtrToValuePtr<UObject*>(stack.Locals());
                    if (card && ue::is_a(card, L"UserWidget")) hero = hero_of(card, kind_of(card));
                }
                if (!hero.empty()) break;
            }
        }
        if (!hero.empty() && mine(hero)) hero.clear();
    } catch (...) { hero.clear(); }
    if (hero.empty()) { g_chosen(context, stack, result); return; }
    ++g_counts["blocked"];
    log().write("menu_lock_blocked", JsonObj().add("hero", hero));
    tell(hero);
}

void install_gate(UObject* page)
{
    UFunction* f = page->GetFunctionByNameInChain(kCardChosen);
    if (!f || !f->GetFuncPtr() || f->GetFuncPtr() == &chosen_gate) return;
    g_chosen = f->GetFuncPtr();
    f->SetFuncPtr(&chosen_gate);
    log().write("menu_lock_gate", JsonObj().add("page", ue::short_name(page->GetClassPrivate())));
}

// Test only (-e33menumap=1): what the game's menus are made of, each class once, for a lock that knows the names.
void write_map(const std::vector<Seen>& seen)
{
    for (auto& s : seen) {
        const std::string key = s.kind->name + (s.hero.empty() ? "" : "+");   // once more when it stands for a hero
        if (!blueprint_class(s.w->GetClassPrivate()) || !g_mapped.insert(key).second) continue;
        std::string fields, functions;
        int nf = 0, nn = 0;
        for (UStruct* c = s.w->GetClassPrivate(); blueprint_class(c); c = c->GetSuperStruct()) {
            for (FProperty* p : TFieldRange<FProperty>(c, EFieldIterationFlags::None)) {
                if (!p || ++nf > 120) continue;
                fields += (fields.empty() ? "" : "; ") + ue::to_utf8(p->GetName());
                if (CastField<FObjectProperty>(p)) {
                    UObject* o = *p->ContainerPtrToValuePtr<UObject*>(s.w);
                    fields += "=" + (o ? ue::short_name(o->GetClassPrivate()) : std::string("none"));
                } else if (CastField<FNameProperty>(p)) fields += "=" + ue::to_utf8(p->ContainerPtrToValuePtr<FName>(s.w)->ToString());
            }
            for (UFunction* f : TFieldRange<UFunction>(c, EFieldIterationFlags::None))
                if (f && ++nn <= 150) functions += (functions.empty() ? "" : "; ") + ue::to_utf8(f->GetName());
        }
        log().write("menu_map", JsonObj().add("class", s.kind->name).add("in", s.parent ? ue::short_name(s.parent->GetClassPrivate()) : std::string())
                                         .add("name", ue::short_name(s.w)).add("hero", s.hero).add("button", s.kind->button).add("fields", fields).add("functions", functions));
    }
}

void look()
{
    const auto t0 = std::chrono::steady_clock::now();
    g_data.clear();
    for (auto& h : game::character_names()) if (UObject* d = game::character_data(h)) g_data[h] = d;
    const auto pages = open_pages();
    std::set<UObject*> done;
    g_up.clear();
    std::vector<Seen> seen;
    std::string page_names;
    for (UObject* p : pages) {
        const bool team = ue::short_name(p->GetClassPrivate()) == "WBP_GM_TeamOverview3D_Page_C";
        if (team) install_gate(p);
        walk(p, nullptr, team, done, seen, 0);
        page_names += (page_names.empty() ? "" : ",") + ue::short_name(p->GetClassPrivate());
    }
    if (map_wanted()) write_map(seen);

    // 1. Buttons and cards of heroes
    const auto rows = hero_rows(seen);
    std::set<UObject*> off;
    std::string greyed;
    auto pale = [&](const Seen& s, bool disable) {
        off.insert(s.w);
        if (g_off.insert(s.w).second) ++g_counts["greyed"];
        if (disable && call_bool(s.w, L"GetIsEnabled")) set_enabled(s.w, false);
        call_floats(s.w, L"SetRenderOpacity", L"InOpacity", {kPale});
        greyed += (greyed.empty() ? "" : ",") + s.kind->name + ":" + s.hero;
    };
    for (auto& row : rows) for (auto* s : row) if (!mine(s->hero)) pale(*s, true);
    for (auto& s : seen) if (s.team_page && s.parent && !s.hero.empty() && s.kind->name.find("Card") != std::string::npos && !mine(s.hero)) pale(s, false);
    for (auto& s : seen) {   // one's own again: given back by the host, or the widget now stands for another hero
        if (off.count(s.w) || !g_off.erase(s.w)) continue;
        set_enabled(s.w, true);
        call_floats(s.w, L"SetRenderOpacity", L"InOpacity", {1.f});
    }

    // 2. The hero that the page shows
    std::set<std::string> shown;
    std::set<UObject*> in_rows;
    for (auto& row : rows) for (auto* s : row) in_rows.insert(s->w);
    for (auto& s : seen) if (!s.team_page && !s.hero.empty() && !in_rows.count(s.w) && std::find(pages.begin(), pages.end(), s.w) != pages.end()) shown.insert(s.hero);
    if (shown.empty())
        for (auto& s : seen) if (!s.team_page && !s.hero.empty() && !in_rows.count(s.w) && s.kind->name.find("Panel") != std::string::npos) shown.insert(s.hero);
    const bool foreign = !shown.empty() && std::none_of(shown.begin(), shown.end(), mine);
    if (!foreign) { g_tries = 0; g_stuck = false; }
    else if (g_now >= g_next_switch && g_tries < kSwitchTries) {
        const Seen* to = nullptr;
        for (auto& row : rows) for (auto* s : row) if (!to && mine(s->hero)) to = s;
        ++g_tries;
        g_next_switch = g_now + kSwitchEvery;
        bool ok = false;
        if (to) { ue::Call c(button_of(*to, seen), L"HandleButtonClicked"); ok = c && c.invoke(); }
        if (ok) ++g_counts["switched"];
        log().write("menu_lock_switch", JsonObj().add("from", *shown.begin()).add("to", to ? to->hero : std::string()).add("ok", ok).add("try", g_tries).add("pages", page_names));
    } else if (g_tries >= kSwitchTries && !g_stuck) {
        g_stuck = true;
        ++g_counts["stuck"];
        tell(*shown.begin());
    }

    std::string who;
    for (auto& h : shown) who += (who.empty() ? "" : ",") + h;
    std::string state = page_names + "|" + greyed + "|" + who;
    if (state == g_logged) return;
    g_logged = std::move(state);
    std::string found;   // every kind of widget here that stands for a hero, in case the rows above aren't recognized
    std::set<std::string> kinds;
    for (auto& s : seen) if (!s.hero.empty()) kinds.insert(s.kind->name + (s.kind->button ? "(button)" : "") + ":" + s.hero);
    for (auto& k : kinds) if (found.size() < 1500) found += (found.empty() ? "" : ",") + k;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    log().write("menu_lock", JsonObj().add("pages", page_names).add("shows", who).add("greyed", greyed).add("heroes_in", found)
                                      .add("widgets", static_cast<int64_t>(seen.size())).add("ms", ms));
}

} // namespace

void tick(double dt)
{
    g_now += dt;
    if (g_now < g_next) return;
    g_next = g_now + kLook;
    const bool want = coop::active() && !coop::alone() && coop::players().size() >= 2 && game::controller() && !game::in_battle() && !game::map_change_in_progress()
                      && game::explore_pawn() && builds::menu_open();
    if (!want) {
        if (g_open) { g_open = false; g_off.clear(); g_up.clear(); g_kinds.clear(); g_data.clear(); g_logged.clear(); }
        return;
    }
    if (!g_open) { g_open = true; g_tries = 0; g_stuck = false; g_kinds.clear(); g_off.clear(); }
    look();
}

int count(const std::string& name)
{
    auto it = g_counts.find(name);
    return it == g_counts.end() ? 0 : it->second;
}

} // namespace e33::menu_lock
