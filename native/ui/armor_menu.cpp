// The game fills a part of its menu with one call (a picto's card, a hero's numbers). Each such call is noted, and one frame later the card gets its armor: nothing is
// searched and nothing runs while no menu part is filled.
//  WBP_PictoCartridge    a picto's card, in the slots, at the mouse and when one is found: StatsList holds an entry per stat, ours is made by the list itself
//  WBP_CombatStatsPanel  the hero's numbers: five cells in a grid of two columns, ours goes into the empty sixth one
//  WBP_AttributesStatsPanel  the page where attribute points are spent: only the name of Defense changes
#include "armor_menu.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <vector>

#include "../common/armor.hpp"
#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/hookbus.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"
#include "../sync/armor.hpp"
#include "ui.hpp"
#include "widgets.hpp"

namespace e33::armor_menu {

namespace {

using namespace widgets;

constexpr int kDefenseStat = 6;   // E_jRPG_StatType
enum class Part { Picto, Hero, Attributes };
struct Watched { Part part; const wchar_t* cls; std::vector<const wchar_t*> functions; bool hooked = false; };
std::vector<Watched> g_watched = {
    {Part::Picto, L"/Game/UI/Widgets/InGame_Menu/Pictos_Panel/WBP_PictoCartridge.WBP_PictoCartridge_C", {L"SetPictoDataFromInstance", L"Set Picto Data"}},
    {Part::Hero, L"/Game/UI/Widgets/Progression/Stats/CharacterStats/WBP_CombatStatsPanel.WBP_CombatStatsPanel_C", {L"LoadCharacterData", L"LoadPreviewCharacterData"}},
    {Part::Attributes, L"/Game/UI/Widgets/InGame_Menu/Stats_Panel/WBP_AttributesStatsPanel.WBP_AttributesStatsPanel_C", {L"LoadCharacterState", L"LoadPreviewCharacterState"}},
};
constexpr const wchar_t* kStatCell = L"/Game/UI/Widgets/Progression/Stats/CharacterStats/WBP_CombatStat.WBP_CombatStat_C";

// A part that the game has just filled.
struct Filled { Part part; ue::Kept widget, from; bool preview = false; int looks = 0; ue::Kept ours; std::string told; };
std::vector<Filled> g_filled;
double g_now = 0, g_next_try = 0, g_wait = 3;

// A fault in here must not take the game with it: the menus then stay as the game draws them, and the log says where it was (armor_menu_fault).
bool g_off = false;
const char* g_at = "";
uintptr_t g_fault = 0;

#ifdef _MSC_VER
int fault(const EXCEPTION_POINTERS* e)
{
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    g_fault = reinterpret_cast<uintptr_t>(e->ExceptionRecord->ExceptionAddress);
    return EXCEPTION_EXECUTE_HANDLER;
}
bool survives(void (*f)()) { __try { f(); return true; } __except (fault(GetExceptionInformation())) { return false; } }
#else
bool survives(void (*f)()) { f(); return true; }
#endif

void guarded(void (*f)())
{
    if (g_off || survives(f)) return;
    g_off = true;
    g_filled.clear();
    log().write("armor_menu_fault", JsonObj().add("at", g_at).add("address", static_cast<int64_t>(g_fault)).add("exe", static_cast<int64_t>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)))).add("ue4ss", static_cast<int64_t>(reinterpret_cast<uintptr_t>(GetModuleHandleW(L"UE4SS.dll")))));
}

// Launch option -e33armormenu=0: armor in fights, but the menus as in the game.
bool wanted() { static const bool on = cmdline::arg(L"e33armormenu") != L"0"; return on && !g_off && armor::menus_planned(); }

std::string read(const void* text, size_t n)
{
    ue::Call c(ue::find_object(L"/Script/Engine.Default__KismetTextLibrary"), L"Conv_TextToString");
    if (!c || !text || c.param_size(L"InText") != n) return {};
    c.set_raw(L"InText", text);
    if (!c.invoke()) return {};
    const auto* s = static_cast<const FString*>(c.param_ptr(L"ReturnValue"));
    const wchar_t* w = s ? **s : nullptr;
    return w ? ue::to_utf8(w) : std::string();
}

// The text block of a label, which the game wraps in a part of its own (WBP_WrappingText).
UObject* block_of(UObject* label)
{
    UObject* inside = ue::get_object(label, L"Text");
    return inside ? inside : label;
}

std::string shown(UObject* label)
{
    ue::Call c(label ? block_of(label) : nullptr, L"GetText");
    return c && c.invoke() ? read(c.param_ptr(L"ReturnValue"), c.param_size(L"ReturnValue")) : std::string();
}

void show(UObject* label, const std::string& s)
{
    if (!label || shown(label) == s) return;
    ue::Call conv(ue::find_object(L"/Script/Engine.Default__KismetTextLibrary"), L"Conv_StringToText");
    ue::Call c(label, L"Set Text");   // WBP_WrappingText_C; keeps it for when the part is built again
    const std::wstring w = ue::from_utf8(s);
    if (c && conv) {
        conv.set_string(L"InString", w.c_str());
        if (conv.invoke() && c.param_size(L"InText") == conv.param_size(L"ReturnValue")) c.set_raw(L"InText", conv.param_ptr(L"ReturnValue")).invoke();
    }
    if (shown(label) != s) set_text(block_of(label), s);
}

// Picto items have a level and an id.
bool is_item(UObject* o) { return o && ue::prop(o, L"CurrentLevel") && ue::prop(o, L"ItemDefinitionID"); }

// What the call was about: the item or the hero among its parameters, or what hangs on one of them (the menu's view of an item).
UObject* subject(HookCtx& ctx, UFunction* f, Part part, bool preview)
{
    UObject* best = nullptr;
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::None)) {
        if (!p || !(p->GetPropertyFlags() & CPF_Parm) || (p->GetPropertyFlags() & CPF_OutParm) || !CastField<FObjectProperty>(p)) continue;
        UObject* o = ue::read_param_object(ctx, f, p->GetName().c_str());
        if (!o) continue;
        if (part == Part::Picto) {
            if (is_item(o)) return o;
            for (const wchar_t* in : {L"ItemInstance", L"PictoInstance", L"PictosInstance", L"Item Instance"}) if (UObject* i = ue::get_object(o, in); is_item(i)) return i;
        } else if (ue::prop(o, L"ComputedStats") && (!best || preview)) best = o;   // a preview comes after the hero as they are
    }
    return best;
}

std::string signature(UFunction* f)
{
    std::string out;
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::None))
        if (p && (p->GetPropertyFlags() & CPF_Parm)) out += (out.empty() ? "" : ", ") + ue::to_utf8(p->GetName()) + ":" + std::to_string(p->GetSize()) + (CastField<FObjectProperty>(p) ? " object" : "");
    return out;
}

void note(Part part, HookCtx& ctx, UFunction* f, bool preview)
{
    if (!wanted() || !ctx.Context) return;
    UObject* from = subject(ctx, f, part, preview);
    auto it = std::find_if(g_filled.begin(), g_filled.end(), [&](const Filled& x) { return x.widget.is(ctx.Context); });
    if (it == g_filled.end()) {
        g_filled.erase(std::remove_if(g_filled.begin(), g_filled.end(), [](const Filled& x) { return !x.widget.get(); }), g_filled.end());
        if (g_filled.size() >= 60) g_filled.erase(g_filled.begin());
        g_filled.push_back({part, ue::Kept(ctx.Context)});
        it = std::prev(g_filled.end());
    }
    // One of the card's two calls makes the other: the one without the item must not take it away again.
    if (from || it->looks == 0) it->from = ue::Kept(from);
    it->preview = preview;
    it->looks = 3;
}

// Hooks the calls once the game has loaded the class. Each try asks for three names; the tries get rarer, and the pause menu brings one on.
void try_hooks()
{
    static bool was_menu = false;
    const bool menu = game::pause_menu_visible();
    if (menu != was_menu) { was_menu = menu; if (menu) g_next_try = 0; }
    if (g_now < g_next_try || std::all_of(g_watched.begin(), g_watched.end(), [](const Watched& w) { return w.hooked; })) return;
    g_next_try = g_now + g_wait;
    g_wait = std::min(g_wait * 1.5, 60.0);
    auto& bus = HookBus::get();
    bool added = false;
    for (auto& w : g_watched) {
        if (w.hooked) continue;
        auto* cls = static_cast<UClass*>(ue::find_object(w.cls));
        if (!cls) continue;
        w.hooked = true;
        for (const wchar_t* name : w.functions) {
            UFunction* f = nullptr;
            for (UFunction* x : TFieldRange<UFunction>(cls, EFieldIterationFlags::None)) if (x && x->GetName() == name) f = x;
            log().write("armor_menu_hook", JsonObj().add("class", ue::short_name(cls)).add("function", ue::to_utf8(name)).add("ok", f != nullptr).add("parameters", f ? signature(f) : std::string()));
            if (!f) continue;
            const std::wstring path = std::wstring(w.cls) + L":" + name;
            const bool preview = std::wstring_view(name).find(L"Preview") != std::wstring_view::npos;
            bus.post(path, [part = w.part, preview](HookCtx& ctx, UFunction* fn) { note(part, ctx, fn, preview); });
            bus.recheck(path, f);
            added = true;
        }
    }
    if (added) bus.try_register();
}

double map_stat(UObject* o, const wchar_t* field, int which)
{
    std::vector<std::pair<void*, void*>> pairs;
    FProperty* value = nullptr;
    if (!reflect::map_pairs(o, field, pairs, nullptr, &value) || !value || value->GetSize() != sizeof(double)) return 0;
    for (auto& [k, v] : pairs) if (*static_cast<uint8_t*>(k) == which) return *static_cast<double*>(v);
    return 0;
}

// The item whose card this is, when the call didn't say: by the name on it, in the game's language, then by the list's English names with the level on the card.
int armor_by_name(UObject* card, double defense, std::string& how)
{
    const std::string name = shown(ue::get_object(card, L"PictoName"));
    const int level = std::atoi(shown(ue::get_object(ue::get_object(card, L"WBP_PictoLevel"), L"Level")).c_str());
    std::string id;
    for (const auto& [key, item] : game::item_instances_by_name()) {
        auto* data = item ? CastField<FStructProperty>(ue::prop(item, L"ItemStaticData")) : nullptr;
        FProperty* p = data ? ue::struct_member(data->GetStruct(), L"Item_DisplayName") : nullptr;
        if (!p || read(p->ContainerPtrToValuePtr<void>(data->ContainerPtrToValuePtr<void>(item)), static_cast<size_t>(p->GetSize())) != name) continue;
        id = ue::get_name_string(item, L"ItemDefinitionID");
        how = "name";
        break;
    }
    if (id.empty()) { id = armor::picto_named(name); how = "list"; }
    if (id.empty() || level <= 0) { how = "not found"; return -1; }
    return armor::armor_of(id, level, defense);
}

std::vector<UObject*> entries_of(UObject* list)
{
    ue::Call c(list, L"GetAllEntries");
    return c && c.invoke() ? c.out_object_array(L"ReturnValue") : std::vector<UObject*>{};
}

void tell(Filled& x, const char* ev, JsonObj o)
{
    const std::string s = o.str();
    if (s == x.told) return;
    x.told = s;
    log().write(ev, o);
}

void fill_picto(Filled& x, UObject* card)
{
    UObject* list = ue::get_object(card, L"StatsList");
    if (!list) return;
    const std::string magic = ui::text("menu_magic_defense"), name = ui::text("menu_armor");
    auto entries = entries_of(list);
    UObject* mine = x.ours.get();
    if (std::find(entries.begin(), entries.end(), mine) == entries.end()) mine = nullptr;   // the game emptied the list and filled it again
    double defense = 0;
    for (UObject* e : entries) {
        if (!e || e == mine || ue::get_int(e, L"StatType") != kDefenseStat) continue;
        show(ue::get_object(e, L"StatLabel"), magic);
        defense = std::atof(shown(ue::get_object(e, L"StatValue")).c_str());
    }
    UObject* item = x.from.get();
    std::string how = "item";
    const int armor = item ? armor::armor_of_item(item, true) : armor_by_name(card, defense, how);
    if (armor > 0 && !mine) {
        mine = nullptr;
        ue::Call c(list, L"BP_CreateEntry");
        if (c && c.invoke()) mine = c.out_object(L"ReturnValue");
        if (mine) { ue::set_int(mine, L"StatType", 0); entries.push_back(mine); }
        x.ours = ue::Kept(mine);
    }
    if (mine && armor > 0) {
        show(ue::get_object(mine, L"StatLabel"), name);
        show(ue::get_object(mine, L"StatValue"), std::to_string(armor));
    }
    std::string now;
    for (UObject* e : entries) now += (now.empty() ? "" : ", ") + shown(ue::get_object(e, L"StatLabel")) + " " + shown(ue::get_object(e, L"StatValue"));
    tell(x, "armor_menu_picto", JsonObj().add("picto", shown(ue::get_object(card, L"PictoName"))).add("armor", armor).add("how", how).add("made", mine != nullptr).add("shows", now));
}

void fill_hero(Filled& x, UObject* panel)
{
    UObject* data = x.from.get();
    UObject* grid = ue::get_object(panel, L"ContentGrid");
    UObject* defense = ue::get_object(panel, L"DefenseStat");
    if (!data || !grid || !defense) return;
    show(ue::get_object(defense, L"StatLabel"), ui::text("menu_magic_defense"));
    const auto wear = armor::wear_of(data, true);
    const double stat = map_stat(data, L"ComputedStats", kDefenseStat);
    const int armor = wear.armor;
    UObject* cell = x.ours.get();
    if (!cell) {
        cell = create_widget(ue::find_object(kStatCell), game::controller());
        ue::Call add(grid, L"AddChildToUniformGrid");
        if (cell && add) {
            add.set_object(L"Content", cell).set_int(L"InRow", 2).set_int(L"InColumn", 1);   // beside Defense, the only empty place
            if (add.invoke()) if (UObject* slot = add.out_object(L"ReturnValue"))
                if (UObject* like = ue::get_object(defense, L"Slot")) align(slot, static_cast<int>(ue::get_int(like, L"HorizontalAlignment")), static_cast<int>(ue::get_int(like, L"VerticalAlignment")));
        } else cell = nullptr;
        x.ours = ue::Kept(cell);
    }
    if (cell) {
        show(ue::get_object(cell, L"StatLabel"), ui::text("menu_armor"));
        show(ue::get_object(cell, L"StatValue"), std::to_string(armor));
    }
    auto line = [](UObject* c) { return shown(ue::get_object(c, L"StatLabel")) + " " + shown(ue::get_object(c, L"StatValue")); };
    tell(x, "armor_menu_hero", JsonObj().add("hero", ue::get_name_string(data, L"HardcodedNameID")).add("preview", x.preview).add("armor", armor).add("defense", stat).add("pictos", wear.list).add("made", cell != nullptr).add("shows", line(defense) + ", " + line(cell)));
}

void fill_attributes(Filled& x, UObject* page)
{
    UObject* label = ue::get_object(ue::get_object(page, L"DefenseStatDisplay"), L"TextBlock_Name");
    if (!label) return;
    const std::string magic = ui::text("menu_magic_defense");
    if (shown(label) != magic) set_text(label, magic);
    tell(x, "armor_menu_attributes", JsonObj().add("shows", shown(label)));
}

// The test's own copies of both parts.
std::vector<ue::Kept> g_samples;
double g_samples_end = 0;

UObject* put_up(const wchar_t* cls, double x, double y, double w, double h)
{
    UObject* made = create_widget(game::load_asset(cls), game::controller());
    ue::Call c(made, L"AddToViewport");
    if (!made || !c) return nullptr;
    c.set_int(L"ZOrder", 900).invoke();
    call_vec2(made, L"SetPositionInViewport", L"Position", x, y);
    call_vec2(made, L"SetDesiredSizeInViewport", L"Size", w, h);
    g_samples.emplace_back(made);
    return made;
}

bool call_about(UObject* w, const wchar_t* fn, UObject* about)
{
    UFunction* f = w ? w->GetFunctionByNameInChain(fn) : nullptr;
    ue::Call c(w, fn);
    if (!f || !c || !about) return false;
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::None))
        if (p && (p->GetPropertyFlags() & CPF_Parm) && !(p->GetPropertyFlags() & CPF_OutParm) && CastField<FObjectProperty>(p)) c.set_object(p->GetName().c_str(), about);
    return c.invoke();
}

void parts()
{
    if (!g_samples.empty() && g_now > g_samples_end) {
        for (auto& s : g_samples) if (UObject* w = s.get()) remove_widget(w);
        g_samples.clear();
    }
    if (!wanted() || !game::controller() || game::map_change_in_progress()) { g_filled.clear(); return; }
    g_at = "hooks";
    try_hooks();
    // By place: making a part of a menu can fill another one and so add to the list.
    for (size_t i = 0; i < g_filled.size(); ++i) {
        if (g_filled[i].looks <= 0) continue;
        Filled x = g_filled[i];
        --x.looks;   // three frames: a part that is only being built sets its texts once more
        if (UObject* w = x.widget.get()) {
            g_at = x.part == Part::Picto ? "picto card" : x.part == Part::Hero ? "hero numbers" : "attribute page";
            if (x.part == Part::Picto) fill_picto(x, w);
            else if (x.part == Part::Hero) fill_hero(x, w);
            else fill_attributes(x, w);
        } else x.looks = 0;
        if (i < g_filled.size()) g_filled[i] = x;
    }
}

std::string g_sample_hero, g_sample_picto;

void put_up_samples()
{
    const std::string &hero = g_sample_hero, &picto = g_sample_picto;
    g_at = "the test's own parts";
    UObject* panel = put_up(g_watched[1].cls, 60, 250, 480, 130);
    UObject* card = put_up(g_watched[0].cls, 60, 420, 480, 240);
    g_next_try = 0;
    try_hooks();   // the classes are loaded now
    UObject* item = nullptr;
    for (const auto& [key, i] : game::item_instances_by_name()) if (i && (armor::low(ue::get_name_string(i, L"ItemDefinitionID")) == armor::low(picto))) item = i;
    const bool a = call_about(panel, L"LoadCharacterData", game::character_data(hero)), b = call_about(card, L"SetPictoDataFromInstance", item);
    log().write("armor_menu_sample", JsonObj().add("hero", hero).add("picto", picto).add("hero_ok", a).add("picto_ok", b));
}

} // namespace

void tick(double dt)
{
    g_now += dt;
    guarded(parts);
}

void sample(const std::string& hero, const std::string& picto, double seconds)
{
    g_samples_end = g_now + seconds;
    g_sample_hero = hero;
    g_sample_picto = picto;
    if (wanted()) guarded(put_up_samples);
}

} // namespace e33::armor_menu
