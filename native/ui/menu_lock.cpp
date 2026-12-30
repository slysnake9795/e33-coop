#include "menu_lock.hpp"

#include <algorithm>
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
#include "../hooks/hookbus.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../sync/builds.hpp"
#include "../sync/coop.hpp"
#include "../sync/explore.hpp"
#include "ui.hpp"
#include "widgets.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::menu_lock {

using namespace widgets;

namespace {

constexpr double kLook = 0.25;        // seconds between two looks at the open menus
constexpr double kPutBackEvery = 0.5;
constexpr int kPutBackTries = 4;
constexpr float kPale = 0.35f;

// The game's hero menus, as listed by -e33menumap=1 in build 119. The hero pages are in the container, which has the row of portraits (the selector).
constexpr const char* kGameMenu = "WBP_GameMenu_v3_C";
constexpr const char* kContainer = "WBP_GM_CharacterMenuContainer_C";
constexpr const char* kSelector = "WBP_CharacterSelector_C";
constexpr const char* kPortrait = "WBP_CharacterSelectorEntry_C";
constexpr const char* kTeamPage = "WBP_GM_TeamOverview3D_Page_C";
constexpr const char* kTeamCard = "WBP_TeamCard_CharacterStatus_C";
constexpr const char* kWeaponPage = "WBP_Panel_Weapon_C";
constexpr const char* kPictoPage = "WBP_Panel_Pictos_C";
constexpr const char* kPictoRow = "WBP_Panel_PictosElement_C";
constexpr const char* kCost = "WBP_ResourceQuantity_C";   // "1/1" of something, on what can be bought or upgraded
constexpr const wchar_t* kSelect = L"SetSelectedCharacter";
constexpr const wchar_t* kLoadPage = L"BPI_LoadCharacter";

// Functions that get a hero to show. Told the other player's, they get one's own instead, before they do anything: no page ever begins to show the other.
struct Shows { const char* cls; std::vector<const wchar_t*> functions; };
const std::vector<Shows> kShows = {
    {kSelector, {kSelect, L"PreSetSelectedCharacter"}},
    {kContainer, {L"LoadCurrentCharacterWidget", L"OnCharacterChanged"}},
    {kGameMenu, {L"GoToWeaponsFromInventory", L"GoToPictosFromInventory", L"OnCharacterSelected", L"QueuePreSelectedPage"}},
    {"WBP_GM_CharacterOverview_C", {kLoadPage}},
    {"WBP_GM_Luminas_Panel_C", {kLoadPage, L"LoadCharacter"}},
    {"WBP_GM_SkillsPanel_C", {kLoadPage, L"LoadCharacter"}},
    {"WBP_Panel_CharacterCustomization_C", {kLoadPage}},
    {kPictoPage, {kLoadPage, L"LoadCharacter"}},
    {"WBP_Panel_SkillTree_C", {kLoadPage, L"LoadCharacter"}},
    {"WBP_Panel_Stats_C", {kLoadPage}},
    {kWeaponPage, {kLoadPage, L"LoadCharacter"}},
};

// Answers to a key or a click that are left out when they are about the other player's hero (the function is called by a delegate, so replacing its
// native part is enough, as in owners_ui.cpp).
enum GateKind { Left, Right, Card, Picto };
struct Gate {
    const char* cls;
    const wchar_t* function;
    UnrealScriptFunction orig = nullptr;
};
Gate g_gates[] = {
    {kSelector, L"BndEvt__WBP_CharacterSelector_WBP_ButtonBinding_K2Node_ComponentBoundEvent_1_OnPressed__DelegateSignature"},
    {kSelector, L"BndEvt__WBP_CharacterSelector_WBP_ButtonBinding_RightSelection_K2Node_ComponentBoundEvent_0_OnPressed__DelegateSignature"},
    {kTeamPage, L"OnCharacterCardSelected"},
    {kPictoPage, L"BndEvt__WBP_Panel_Pictos_PictosList_K2Node_ComponentBoundEvent_0_OnPictoItemClicked__DelegateSignature"},
};

struct Kind {
    std::string name;
    bool user = false, entries = false, list = false, text = false, button = false;
    std::vector<FProperty*> objects;   // its own fields that may hold a hero
    std::vector<FProperty*> names;     // and those that may hold a hero's name
};
struct Text { UObject* w = nullptr; UObject* parent = nullptr; };   // a text, and the user widget that it is in
struct Seen { UObject* w = nullptr; const Kind* kind = nullptr; UObject* parent = nullptr; std::string hero; };

std::map<std::string, int> g_counts;
double g_now = 0, g_next = 0, g_next_back = 0, g_next_scan = 0;
int g_scans = 0, g_tries = 0;
bool g_open = false;
bool g_watch = false;                 // a hero page was open at the last look
std::map<UClass*, Kind> g_kinds;      // forgotten each time the menus open: the game may have dropped a class in between
std::set<UObject*> g_pale;            // made pale by the mod, also in menus closed since: the game shows the same ones again. Only used for widgets met in the current look
std::string g_logged;                 // the last state written to the log
std::set<std::string> g_mapped, g_told_signatures;
std::map<std::string, UClass*> g_prepared;   // class name -> the class whose functions are taken care of
std::set<std::wstring> g_hooked;
std::map<std::string, UObject*> g_data;      // hero -> its data in the game, asked again before each use
std::map<UObject*, std::string> g_worn;       // picto in the list -> the hero who wears it, from the last look; only compared, never used
// Pages with a big card per hero that something is spent on (the Curator's Lumina page). The mod doesn't know their names, it goes by what is on them.
std::map<UObject*, std::string> g_card;       // each part of such a card -> its hero, from the last look; only compared, never used
std::map<UFunction*, UnrealScriptFunction> g_clicks;   // the cards' answers to a click -> the game's own function
std::map<UObject*, int> g_other_pages;        // pages without a row of portraits: how often they were looked at (negative: they have such cards)
std::string g_own;                    // one's own hero shown last
double g_told = -10;
double g_called = -10;                // a hero was shown somewhere: worth a look, even if the game says that no menu is open

bool map_wanted()
{
    static const bool on = cmdline::arg(L"e33menumap") == L"1";
    return on;
}

bool lock_on()
{
    return coop::active() && !coop::alone() && coop::players().size() >= 2 && game::controller() && !game::in_battle() && !game::map_change_in_progress() && game::explore_pawn();
}

bool blueprint_class(UStruct* s) { return s && ue::short_name(s).ends_with("_C"); }
std::string class_name(UObject* o) { return o ? ue::short_name(o->GetClassPrivate()) : std::string(); }

const Kind& kind_of(UObject* w)
{
    UClass* cls = w->GetClassPrivate();
    if (auto it = g_kinds.find(cls); it != g_kinds.end()) return it->second;
    Kind k;
    k.name = ue::short_name(cls);
    k.user = ue::is_a(w, L"UserWidget");
    k.entries = ue::is_a(w, L"DynamicEntryBoxBase");
    k.list = ue::is_a(w, L"ListViewBase");
    k.text = ue::is_a(w, L"TextBlock");
    k.button = ue::is_a(w, L"CommonButtonBase") || ue::is_a(w, L"Button");
    for (UStruct* s = cls; blueprint_class(s); s = s->GetSuperStruct()) {
        for (FProperty* p : TFieldRange<FProperty>(s, EFieldIterationFlags::None)) {
            const bool name = p && CastField<FNameProperty>(p);
            if (!p || (!name && !CastField<FObjectProperty>(p))) continue;
            const std::string n = ue::to_utf8(p->GetName());
            // The hero shown before, or the one under the mouse, isn't the one that the widget stands for.
            if (n.find("Last") != std::string::npos || n.find("Preview") != std::string::npos || n.find("Hovered") != std::string::npos) continue;
            (name ? k.names : k.objects).push_back(p);
        }
    }
    return g_kinds.emplace(cls, std::move(k)).first->second;
}

void ask_heroes()
{
    g_data.clear();
    for (auto& h : game::character_names()) if (UObject* d = game::character_data(h)) g_data[h] = d;
}

std::string hero_named(UObject* data)
{
    if (data) for (auto& [name, d] : g_data) if (d == data) return name;
    return {};
}

std::string hero_of(UObject* o)
{
    if (!o) return {};
    for (FProperty* p : kind_of(o).objects) if (std::string h = hero_named(*p->ContainerPtrToValuePtr<UObject*>(o)); !h.empty()) return h;
    return {};
}

// The hero that a text names, empty if it is any other text.
std::string hero_in_text(UObject* tb)
{
    static UObject* const library = ue::find_object(L"/Script/Engine.Default__KismetTextLibrary");   // part of the engine, never dropped
    ue::Call get(tb, L"GetText");
    ue::Call conv(library, L"Conv_TextToString");
    FProperty* ft = get.param_property(L"ReturnValue");
    if (!get || !conv || !ft || get.param_size(L"ReturnValue") != conv.param_size(L"InText") || !get.invoke()) return {};
    conv.set_raw(L"InText", get.param_ptr(L"ReturnValue"));
    std::string out;
    if (conv.invoke()) {
        auto* str = static_cast<FScriptArray*>(conv.param_ptr(L"ReturnValue"));   // an FString: its characters in an array
        if (str && str->GetData() && str->Num() > 1 && str->Num() < 40) out = ue::to_utf8(std::wstring(static_cast<const wchar_t*>(str->GetData())));
        if (FProperty* p = conv.param_property(L"ReturnValue")) p->DestroyValue(conv.param_ptr(L"ReturnValue"));
    }
    ft->DestroyValue(get.param_ptr(L"ReturnValue"));
    const auto low = [](std::string t) { for (char& c : t) if (c >= 'A' && c <= 'Z') c += 32; return t; };
    if (!out.empty()) for (auto& [name, d] : g_data) if (low(out) == low(coop::hero_label(name))) return name;
    return {};
}

bool mine(const std::string& hero) { return coop::hero_owner(hero) == coop::my_player(); }
bool other(const std::string& hero) { return !hero.empty() && !mine(hero); }

// One's own hero to show instead of the other player's: the last one looked at, else the first of the team. Empty: this player has none.
std::string own_hero()
{
    if (g_data.count(g_own) && mine(g_own)) return g_own;
    for (auto& h : game::party_names()) if (g_data.count(h) && mine(h)) return h;
    for (auto& [h, d] : g_data) if (mine(h)) return h;
    return {};
}

// Part of a menu where a hero is chosen to be changed: the hero menus, and the Curator's weapon upgrades in the camp (another menu around the same
// weapon page and row of portraits). Other uses of the row aren't touched, such as the choice of who fights a merchant.
bool in_hero_menu(UObject* w)
{
    for (UObject* o = w; o; o = o->GetOuterPrivate()) {
        const std::string cls = class_name(o);
        if (cls == kContainer || cls == kWeaponPage) return true;
        if (!blueprint_class(o->GetClassPrivate()) || !kind_of(o).user) continue;
        for (FProperty* p : kind_of(o).objects) if (class_name(*p->ContainerPtrToValuePtr<UObject*>(o)) == kWeaponPage) return true;
    }
    return false;
}

void tell(const std::string& hero)
{
    if (g_now - g_told < 4.0) return;
    g_told = g_now;
    ui::toast("hero_not_yours", {coop::hero_label(hero), coop::name_of(coop::hero_owner(hero))}, 3.0);
}

// Calls a function that takes a hero.
bool call_with_hero(UObject* w, const wchar_t* fn, UObject* data)
{
    UFunction* f = w ? w->GetFunctionByNameInChain(fn) : nullptr;
    ue::Call c(w, fn);
    if (!f || !c || !data) return false;
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::None)) {
        if (!p || !p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm) || !CastField<FObjectProperty>(p)) continue;
        return c.set_object(p->GetName().c_str(), data).invoke();
    }
    return false;
}

void redirect(HookCtx& ctx, const wchar_t* fn)
{
    UObject* w = ctx.Context;
    if (!w || !lock_on()) return;
    const std::string cls = class_name(w);
    if (cls != kGameMenu && !in_hero_menu(w)) return;
    g_called = g_now;
    UFunction* f = w->GetFunctionByNameInChain(fn);
    void* locals = ctx.TheStack.Locals();
    if (!f || !locals) return;
    const std::string name = cls + "." + ue::to_utf8(fn);
    if (map_wanted() && g_told_signatures.insert(name).second) log().write("menu_lock_function", JsonObj().add("class", cls).add("function", game::function_signature(w, ue::to_utf8(fn))));
    ask_heroes();
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::None)) {
        if (!p || !p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm) || p->HasAnyPropertyFlags(EPropertyFlags::CPF_OutParm) || !CastField<FObjectProperty>(p)) continue;
        UObject** v = p->ContainerPtrToValuePtr<UObject*>(locals);
        const std::string hero = hero_named(*v);
        if (hero.empty()) continue;
        if (mine(hero)) { g_own = hero; continue; }
        const std::string to = own_hero();
        if (!to.empty()) *v = g_data[to];
        ++g_counts["redirected"];
        log().write("menu_lock_redirect", JsonObj().add("where", name).add("from", hero).add("to", to));
        if (std::wstring(fn).ends_with(L"FromInventory")) tell(hero);
    }
}

// Q / E on the row of portraits: on to one's next own hero. With only one, nothing happens. False: the game's own answer is right.
bool step_over(UObject* selector, int dir)
{
    if (!in_hero_menu(selector)) return false;
    const auto list = ue::get_object_array(selector, L"CharacterList");
    const int n = static_cast<int>(list.size());
    const auto at = static_cast<int>(std::find(list.begin(), list.end(), ue::get_object(selector, L"SelectedCharacter")) - list.begin());
    log().write("menu_lock_step", JsonObj().add("dir", dir).add("heroes", n).add("at", at));
    if (n == 0 || at == n) {   // not the list we think it is: only the simple case
        const auto party = game::party_names();
        return std::count_if(party.begin(), party.end(), mine) < 2;
    }
    for (int i = 1; i < n; ++i) {
        UObject* to = list[static_cast<size_t>(((at + dir * i) % n + n) % n)];
        const std::string hero = hero_named(to);
        if (hero.empty() || other(hero)) continue;
        return i == 1 ? false : call_with_hero(selector, kSelect, to);
    }
    return true;
}

// True: about the other player's hero, so it isn't answered.
bool refused(GateKind kind, UObject* context, FFrame& stack)
{
    if (!context || !lock_on()) return false;
    ask_heroes();
    if (kind == Left || kind == Right) return step_over(context, kind == Left ? -1 : 1);
    if (kind == Picto && !in_hero_menu(context)) return false;
    UFunction* f = context->GetFunctionByNameInChain(g_gates[kind].function);
    if (!f || !stack.Locals()) return false;
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::None)) {
        if (!p || !p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm) || !CastField<FObjectProperty>(p)) continue;
        UObject* o = *p->ContainerPtrToValuePtr<UObject*>(stack.Locals());   // the hero, the card, or the picto (with who wears it)
        std::string hero = hero_named(o);
        if (auto it = g_worn.find(o); hero.empty() && it != g_worn.end()) hero = it->second;
        if (hero.empty()) hero = hero_of(o);
        if (map_wanted()) log().write("menu_lock_click", JsonObj().add("class", class_name(context)).add("object", class_name(o)).add("hero", hero));
        if (!other(hero)) continue;
        tell(hero);
        log().write("menu_lock_blocked", JsonObj().add("hero", hero).add("class", class_name(context)));
        return true;
    }
    return false;
}

template <int I>
void gate(UObject* context, FFrame& stack, void* result)
{
    bool stop = false;
    try { stop = refused(static_cast<GateKind>(I), context, stack); } catch (...) { stop = false; }
    if (stop) ++g_counts["blocked"];
    else g_gates[I].orig(context, stack, result);
}

// A click on a card of g_card, or what its page does with one.
void card_gate(UObject* context, FFrame& stack, void* result)
{
    UFunction* f = stack.Node();
    const auto it = g_clicks.find(f);
    if (it == g_clicks.end()) return;   // can't be: only these functions lead here
    if (!g_card.count(context)) { it->second(context, stack, result); return; }   // the same kind of button somewhere else in the game
    const std::string name = ue::to_utf8(f->GetName());
    std::string hero;
    try {
        if (lock_on()) {
            ask_heroes();
            const auto known = [&](UObject* o) { const auto c = g_card.find(o); return c == g_card.end() ? hero_named(o) : c->second; };
            hero = known(context);
            for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::None))
                if (hero.empty() && p && p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm) && CastField<FObjectProperty>(p) && stack.Locals()) hero = known(*p->ContainerPtrToValuePtr<UObject*>(stack.Locals()));
        }
    } catch (...) { hero.clear(); }
    if (other(hero)) {
        ++g_counts["blocked"];
        tell(hero);
        log().write("menu_lock_blocked", JsonObj().add("hero", hero).add("class", class_name(context)).add("card", true));
        return;
    }
    if (name.find("Progress") != std::string::npos) { it->second(context, stack, result); return; }   // each frame while a key is held
    log().write("menu_lock_card_click", JsonObj().add("class", class_name(context)).add("function", name).add("hero", hero));
    builds::on_upgrade_pre();    // what was spent goes to the other player at once, as for a weapon
    it->second(context, stack, result);
    builds::on_upgrade_post();
}

// The class's own answers to its buttons.
void gate_clicks(UClass* cls)
{
    std::string got;
    for (UStruct* c = cls; blueprint_class(c); c = c->GetSuperStruct()) {
        for (UFunction* f : TFieldRange<UFunction>(c, EFieldIterationFlags::None)) {
            const std::string n = f ? ue::to_utf8(f->GetName()) : std::string();
            if (n.rfind("BndEvt__", 0) != 0 || (n.find("Clicked") == std::string::npos && n.find("Progress") == std::string::npos && n.find("Selected") == std::string::npos && n.find("Pressed") == std::string::npos)) continue;
            if (!f->GetFuncPtr() || f->GetFuncPtr() == &card_gate) continue;
            if (std::any_of(std::begin(g_gates), std::end(g_gates), [&](const Gate& g) { return n == ue::to_utf8(g.function); })) continue;
            g_clicks[f] = f->GetFuncPtr();
            f->SetFuncPtr(&card_gate);
            got += (got.empty() ? "" : "; ") + n;
        }
    }
    if (!got.empty()) log().write("menu_lock_clicks", JsonObj().add("class", ue::short_name(cls)).add("functions", got));
}

UFunction* own_function(UClass* cls, const wchar_t* name)
{
    for (UFunction* f : TFieldRange<UFunction>(cls, EFieldIterationFlags::None)) if (f && f->GetName() == name) return f;
    return nullptr;
}

// Takes care of one class of the menus, as soon as it is known.
void prepare(UClass* cls)
{
    const std::string name = ue::short_name(cls);
    UClass*& done = g_prepared[name];
    if (done == cls) return;
    done = cls;
    static const UnrealScriptFunction thunks[] = {&gate<0>, &gate<1>, &gate<2>, &gate<3>};
    for (size_t i = 0; i < std::size(g_gates); ++i) {
        Gate& g = g_gates[i];
        if (name != g.cls) continue;
        UFunction* f = own_function(cls, g.function);
        const bool ok = f && f->GetFuncPtr();
        if (ok && f->GetFuncPtr() != thunks[i]) { g.orig = f->GetFuncPtr(); f->SetFuncPtr(thunks[i]); }
        log().write("menu_lock_gate", JsonObj().add("class", name).add("function", ue::to_utf8(g.function)).add("ok", ok));
    }
    auto& bus = HookBus::get();
    bool added = false;
    for (auto& s : kShows) {
        if (name != s.cls) continue;
        for (const wchar_t* fn : s.functions) {
            UFunction* f = own_function(cls, fn);
            if (!f) { log().write("menu_lock_gate", JsonObj().add("class", name).add("function", ue::to_utf8(fn)).add("ok", false)); continue; }
            const std::string full = ue::full_name(f);   // "Function /Game/…:Name"
            const std::wstring path = ue::from_utf8(full.substr(full.find(' ') + 1));
            if (g_hooked.insert(path).second) bus.pre(path, [fn](HookCtx& ctx, UFunction*) { redirect(ctx, fn); });
            bus.recheck(path, f);
            added = true;
        }
    }
    if (added) bus.try_register();
}

bool wanted_class(const std::string& name)
{
    return std::any_of(kShows.begin(), kShows.end(), [&](const Shows& s) { return name == s.cls; }) || std::any_of(std::begin(g_gates), std::end(g_gates), [&](const Gate& g) { return name == g.cls; });
}

// Before the menus are opened for the first time: one walk through the game's objects, repeated a few times at most, only until all classes are there.
void scan()
{
    if (g_scans >= 4 || g_now < g_next_scan) return;
    std::set<std::string> missing;
    for (auto& s : kShows) if (!g_prepared.count(s.cls)) missing.insert(s.cls);
    for (auto& g : g_gates) if (!g_prepared.count(g.cls)) missing.insert(g.cls);
    if (missing.empty()) { g_scans = 4; return; }
    auto* kind = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/UMG.WidgetBlueprintGeneratedClass"));
    if (!kind) { g_scans = 4; return; }
    ++g_scans;
    g_next_scan = g_now + 30.0;
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<UClass*> found;
    UObjectGlobals::ForEachUObject([&](UObject* o, int32, int32) {
        if (o && o->GetClassPrivate() == kind && missing.count(ue::short_name(o))) found.push_back(static_cast<UClass*>(o));
        return LoopAction::Continue;
    });
    for (UClass* c : found) prepare(c);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    log().write("menu_lock_scan", JsonObj().add("missing", static_cast<int64_t>(missing.size())).add("found", static_cast<int64_t>(found.size())).add("ms", ms));
}

void walk(UObject* w, UObject* parent, std::set<UObject*>& done, std::vector<Seen>& out, int depth, std::vector<Text>* texts = nullptr)
{
    if (!w || depth > 60 || out.size() > 6000 || !done.insert(w).second) return;
    const Kind& k = kind_of(w);
    if (k.user) {
        if (wanted_class(k.name)) prepare(w->GetClassPrivate());
        out.push_back({w, &k, parent, hero_of(w)});
        walk(ue::get_object(ue::get_object(w, L"WidgetTree"), L"RootWidget"), w, done, out, depth + 1, texts);
    } else if (texts && k.text) texts->push_back({w, parent});
    UObject* in = k.user ? w : parent;
    for (UObject* slot : ue::get_object_array(w, L"Slots")) walk(ue::get_object(slot, L"Content"), in, done, out, depth + 1, texts);
    if (k.entries || k.list) {
        ue::Call c(w, k.entries ? L"GetAllEntries" : L"GetDisplayedEntryWidgets");
        if (c && c.invoke()) for (UObject* e : c.out_object_array(L"ReturnValue")) walk(e, in, done, out, depth + 1, texts);
    }
}

std::vector<UObject*> open_pages()
{
    std::vector<UObject*> all, out;
    UObjectGlobals::FindAllOf(STR("CommonActivatableWidget"), all);
    for (UObject* w : all) if (w && call_bool(w, L"IsActivated")) out.push_back(w);
    return out;
}

void set_enabled(UObject* w, bool on)
{
    ue::Call c(w, L"SetIsEnabled");
    if (c) c.set_bool(L"bInIsEnabled", on).invoke();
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
                                         .add("name", ue::short_name(s.w)).add("hero", s.hero).add("fields", fields).add("functions", functions));
    }
}

bool at_curator() { return game::in_dialogue() && explore::last_touched().find("Curator") != std::string::npos; }

// The hero cards of a page that isn't one of the known hero menus: hero -> card. Only on a page where something is spent on them (it shows what it
// costs, or is the Curator's): the choice of who fights a merchant, or whom to talk to in the camp, stays open.
std::multimap<std::string, UObject*> find_cards(UObject* page, std::vector<Seen>& seen)
{
    std::multimap<std::string, UObject*> cards;
    const std::string cls = class_name(page);
    const bool curator = at_curator();
    for (UObject* o = page; o; o = o->GetOuterPrivate()) if (const std::string c = class_name(o); c == kGameMenu || c == kTeamPage) return cards;   // the host changes the team there
    std::set<UObject*> done;
    std::vector<Text> texts;
    seen.clear();
    walk(page, nullptr, done, seen, 0, &texts);
    std::map<UObject*, const Seen*> by;
    bool cost = false;
    for (auto& s : seen) {
        by[s.w] = &s;
        cost = cost || s.kind->name == kCost;
        if (s.kind->name == kSelector) return cards;
    }
    std::map<UObject*, std::set<std::string>> heroes;
    std::set<UObject*> buttons;
    std::string how;
    const auto mark = [&](UObject* w, const std::string& hero) { for (int i = 0; w && i < 60; ++i) { heroes[w].insert(hero); auto it = by.find(w); w = it == by.end() ? nullptr : it->second->parent; } };
    const auto collect = [&] {
        for (auto& [w, h] : heroes) {
            const auto it = by.find(w);
            if (h.size() != 1 || w == page || it == by.end() || !buttons.count(w)) continue;
            UObject* up = it->second->parent;
            if (up && up != page && heroes[up].size() == 1) continue;   // the largest part that is about this hero alone
            cards.emplace(*h.begin(), w);
        }
        return !cards.empty() && cards.begin()->first != cards.rbegin()->first;   // two heroes at least
    };
    for (auto& s : seen) {
        if (!s.kind->button) continue;
        UObject* w = s.w;
        for (int i = 0; w && i < 60; ++i) { buttons.insert(w); auto it = by.find(w); w = it == by.end() ? nullptr : it->second->parent; }
    }
    for (auto& s : seen) if (!s.hero.empty()) { mark(s.w, s.hero); how = "data"; }
    if (!collect()) {
        cards.clear(); heroes.clear();
        for (auto& s : seen) for (FProperty* p : s.kind->names)
            if (const std::string n = ue::to_utf8(p->ContainerPtrToValuePtr<FName>(s.w)->ToString()); g_data.count(n)) { mark(s.w, n); how = "name"; }
        if (!collect()) {
            cards.clear(); heroes.clear();
            if (cost || curator) for (auto& t : texts) if (const std::string h = hero_in_text(t.w); !h.empty()) { mark(t.parent, h); how = "text"; }
            if (!collect()) cards.clear();
        }
    }
    const bool ok = !cards.empty() && (cost || curator) && cls.find("Merchant") == std::string::npos;
    std::string list;
    for (auto& [h, w] : cards) list += (list.empty() ? "" : ",") + h + "=" + class_name(w);
    if (g_told_signatures.insert(cls + "|" + list + (ok ? "+" : "-")).second) {
        log().write("menu_lock_page", JsonObj().add("class", cls).add("cards", list).add("found_by", how).add("cost", cost).add("curator", curator).add("locked", ok).add("widgets", static_cast<int64_t>(seen.size())).add("texts", static_cast<int64_t>(texts.size())));
        if (map_wanted()) write_map(seen);
    }
    if (!ok) cards.clear();
    return cards;
}

bool focused(UObject* w) { return call_bool(w, L"HasKeyboardFocus") || call_bool(w, L"HasFocusedDescendants"); }

void show_card(UObject* card, bool own)
{
    set_enabled(card, own);
    call_floats(card, L"SetRenderOpacity", L"InOpacity", {own ? 1.f : kPale});
}

// Closes the cards of the other player's heroes. True: one of the open pages has such cards.
bool look_at_cards(std::vector<UObject*> pages)
{
    const auto t0 = std::chrono::steady_clock::now();
    if (at_curator()) {   // the page may not be of the kind that open_pages() knows
        static UObject* const tree = ue::find_object(L"/Script/UMG.WidgetTree");
        std::vector<UObject*> all;
        UObjectGlobals::FindAllOf(STR("UserWidget"), all);
        for (UObject* w : all) {
            if (!w || !w->GetOuterPrivate() || w->GetOuterPrivate()->GetClassPrivate() == tree || std::find(pages.begin(), pages.end(), w) != pages.end()) continue;
            if (call_bool(w, L"IsInViewport")) pages.push_back(w);
        }
    }
    for (auto it = g_other_pages.begin(); it != g_other_pages.end();) it = std::find(pages.begin(), pages.end(), it->first) == pages.end() ? g_other_pages.erase(it) : std::next(it);
    bool any = false;
    std::string greyed, names;
    std::map<UObject*, std::string> parts;
    for (UObject* page : pages) {
        if (!page || !blueprint_class(page->GetClassPrivate())) continue;
        int& looks = g_other_pages[page];
        if (looks >= 12 && !at_curator()) continue;   // it has none; a page may fill itself only a moment after it opened
        std::vector<Seen> seen;
        const auto cards = find_cards(page, seen);
        if (cards.empty()) { looks = looks < 0 ? 0 : looks + 1; continue; }
        looks = -1;
        any = true;
        names += (names.empty() ? "" : ",") + class_name(page);
        std::map<UObject*, UObject*> up;
        for (auto& s : seen) up[s.w] = s.parent;
        for (auto& s : seen) {
            UObject* w = s.w;
            for (int i = 0; w && i < 60; ++i) {
                for (auto& [h, c] : cards) if (c == w) parts[s.w] = h;
                w = up.count(w) ? up[w] : nullptr;
            }
            if (parts.count(s.w)) gate_clicks(s.w->GetClassPrivate());
        }
        gate_clicks(page->GetClassPrivate());
        parts.emplace(page, std::string());   // its own answers name the hero, or the card
        UObject* own = nullptr;
        std::string own_name;
        bool on_theirs = false;
        for (auto& [h, c] : cards) {
            if (!other(h)) { if (!own) { own = c; own_name = h; } if (g_pale.erase(c)) show_card(c, true); continue; }
            on_theirs = on_theirs || focused(c);
            if (g_pale.insert(c).second) ++g_counts["greyed"];
            show_card(c, false);
            greyed += (greyed.empty() ? "" : ",") + class_name(c) + ":" + h;
        }
        static int tries = 0;
        if (!on_theirs) tries = 0;
        if (on_theirs && own && ++tries <= 3) {   // the page begins on its first card: on to one's own
            for (auto& s : seen) if (s.kind->button && parts.count(s.w) && parts[s.w] == own_name && call_bool(s.w, L"IsVisible")) { own = s.w; break; }
            ue::Call c(own, L"SetFocus");
            if (c) c.invoke();
            log().write("menu_lock_focus", JsonObj().add("to", class_name(own)));
        }
    }
    if (!any) parts.clear();
    g_card = std::move(parts);
    if (!any) return false;
    const std::string state = names + "|" + greyed;
    if (state == g_logged) return true;
    g_logged = state;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    log().write("menu_lock", JsonObj().add("pages", names).add("shows", "").add("greyed", greyed).add("cards", true).add("ms", ms));
    return true;
}

bool look()
{
    const auto t0 = std::chrono::steady_clock::now();
    ask_heroes();
    const auto pages = open_pages();
    const bool curator = at_curator();
    if (curator && look_at_cards(pages)) return true;   // his weapon page may still count as open behind it
    if (std::none_of(pages.begin(), pages.end(), [](UObject* p) { return class_name(p) == kGameMenu || class_name(p) == kWeaponPage || in_hero_menu(p); })) return !curator && look_at_cards(pages);
    g_card.clear();
    std::set<UObject*> done;
    std::vector<Seen> seen;
    std::string page_names;
    for (UObject* p : pages) {
        walk(p, nullptr, done, seen, 0);
        page_names += (page_names.empty() ? "" : ",") + class_name(p);
    }
    if (map_wanted()) write_map(seen);

    // 1. Pale: the other player's portrait and card, the pictos that hero wears, and Q / E when there is no second hero of one's own.
    std::set<UObject*> pale;
    std::string greyed;
    auto make_pale = [&](UObject* w, const std::string& what) {
        if (!w) return;
        pale.insert(w);
        if (g_pale.insert(w).second) ++g_counts["greyed"];
        call_floats(w, L"SetRenderOpacity", L"InOpacity", {kPale});
        if (greyed.find(what) == std::string::npos) greyed += (greyed.empty() ? "" : ",") + what;
    };
    UObject* selector = nullptr;
    g_worn.clear();
    for (auto& s : seen) {
        if (s.kind->name == kSelector) selector = s.w;
        if ((s.kind->name == kPortrait || s.kind->name == kTeamCard) && other(s.hero)) {
            make_pale(s.w, s.kind->name + ":" + s.hero);
            if (s.kind->name == kPortrait) set_enabled(s.w, false);   // the mouse; the card stays on, the host changes the team there
        }
        if (s.kind->name == kPictoRow) {
            UObject* marker = ue::get_object(s.w, L"CharacterMarker");
            if (const std::string h = marker && visible(marker) ? hero_of(marker) : std::string(); !h.empty()) {
                if (UObject* item = ue::get_object(s.w, L"PictoViewItem")) g_worn[item] = h;
                if (other(h)) make_pale(s.w, s.kind->name + ":" + h);
            }
        }
    }
    const auto party = game::party_names();
    if (selector && std::count_if(party.begin(), party.end(), mine) < 2)
        for (const wchar_t* b : {L"WBP_ButtonBinding_LeftSelection", L"WBP_ButtonBinding_RightSelection"}) make_pale(ue::get_object(selector, b), "Q/E");
    for (auto& s : seen) {   // given back by the host, or the row now stands for something else
        if (pale.count(s.w) || !g_pale.erase(s.w)) continue;
        if (s.kind->name == kPortrait) set_enabled(s.w, true);
        call_floats(s.w, L"SetRenderOpacity", L"InOpacity", {1.f});
    }

    // 2. Safety net: a page, or the row of portraits, that has the other player's hero all the same gets one's own.
    std::string shown;
    UObject* wrong = nullptr;
    for (auto& s : seen) {
        if (s.hero.empty() || std::find(pages.begin(), pages.end(), s.w) == pages.end() || !in_hero_menu(s.w)) continue;
        shown += (shown.empty() ? "" : ",") + s.kind->name + ":" + s.hero;
        if (other(s.hero) && (!wrong || s.w == selector)) wrong = s.w;
    }
    if (!wrong) g_tries = 0;
    else if (g_now >= g_next_back && g_tries < kPutBackTries) {
        ++g_tries;
        g_next_back = g_now + kPutBackEvery;
        const std::string to = own_hero();
        const bool ok = !to.empty() && call_with_hero(wrong, wrong == selector ? kSelect : kLoadPage, g_data[to]);
        ++g_counts[ok ? "put_back" : "stuck"];
        log().write("menu_lock_put_back", JsonObj().add("widget", class_name(wrong)).add("to", to).add("ok", ok).add("try", g_tries));
    }

    std::string state = page_names + "|" + greyed + "|" + shown;
    if (state == g_logged) return true;
    g_logged = std::move(state);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    log().write("menu_lock", JsonObj().add("pages", page_names).add("shows", shown).add("greyed", greyed).add("widgets", static_cast<int64_t>(seen.size())).add("ms", ms));
    return true;
}

} // namespace

void tick(double dt)
{
    g_now += dt;
    if (g_now < g_next) return;
    g_next = g_now + kLook;
    const bool on = lock_on();
    if (on) scan();
    if (!on || (!builds::menu_open() && !game::in_dialogue() && !g_watch && g_now - g_called > 2.0)) {
        if (g_open) { g_open = g_watch = false; g_kinds.clear(); g_data.clear(); g_worn.clear(); g_card.clear(); g_other_pages.clear(); g_logged.clear(); }
        return;
    }
    if (!g_open) { g_open = true; g_tries = 0; g_kinds.clear(); }
    g_watch = look();
}

int count(const std::string& name)
{
    auto it = g_counts.find(name);
    return it == g_counts.end() ? 0 : it->second;
}

} // namespace e33::menu_lock
