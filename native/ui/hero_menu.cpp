#include "hero_menu.hpp"

#include <algorithm>
#include <map>
#include <vector>

#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../sync/builds.hpp"
#include "../sync/coop.hpp"
#include "ui.hpp"
#include "widgets.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOGDI
#include <Windows.h>

using namespace RC::Unreal;

namespace e33::hero_menu {

using namespace widgets;

namespace {

constexpr const wchar_t* kHolder = L"/Game/UI/Widgets/CommonElements/ToastNotification/WBP_ToastCard.WBP_ToastCard_C";
constexpr float kWidth = 760.f;

std::map<std::string, int> g_counts;
double g_now = 0, g_next = 0;
bool g_open = false;
int g_row = 0;
bool g_failed = false;            // no panel possible: one line of text instead
UObject* g_pc = nullptr;          // the player's controller when the menu was opened: the widgets die with its world
UObject* g_card = nullptr;        // a card of the game, used only to hold our panel on the screen
UObject* g_panel = nullptr;       // our border, its content is replaced when something changes
std::string g_sig;

struct Row { std::string hero, who; uint8_t player = 0; bool reserve = false, later = false; };
bool g_fight = false, g_held = false;   // opened in a fight; the hero was made to stand still

bool host() { return coop::role() == coop::Role::Host; }

std::vector<Row> rows()
{
    std::vector<Row> out;
    auto who = [](uint8_t p) { return p == coop::my_player() ? ui::text("coop_you", {coop::name_of(p)}) : coop::name_of(p); };
    if (coop::in_fight()) {   // those in the fight, and nobody else
        for (auto& h : coop::fight_heroes()) out.push_back({h.name, who(h.player), h.player, false, h.from_next_turn});
        return out;
    }
    const auto party = game::party_names();
    auto add = [&](const std::string& h, bool reserve) {
        const uint8_t p = coop::hero_owner(h);
        out.push_back({h, who(p), p, reserve});
    };
    for (auto& h : party) add(h, false);
    for (auto& h : game::character_names()) if (std::find(party.begin(), party.end(), h) == party.end()) add(h, true);
    return out;
}

bool possible()
{
    if (!coop::active() || !game::controller() || game::map_change_in_progress() || builds::menu_open() || game::pause_menu_visible()) return false;
    if (game::in_battle()) return coop::in_fight();
    return game::explore_pawn() && !game::in_dialogue() && !game::playing_cinematic();
}

// The hero stands still while the arrow keys choose here. The game counts these calls, so each "on" gets exactly one "off".
void hold_hero(bool on)
{
    ue::Call c(g_pc, L"SetIgnoreMoveInput");
    if (c) c.set_bool(L"bNewMoveInput", on).invoke();
}

bool build_holder()
{
    UObject* card = create_widget(game::load_asset(kHolder), g_pc);
    UObject* tree = ue::get_object(card, L"WidgetTree");
    UObject** root_field = ue::value_ptr<UObject*>(tree, L"RootWidget");
    UObject* root = tree ? make(L"/Script/UMG.Overlay", tree, L"Heroes") : nullptr;
    UObject* size = tree ? sizebox(tree, kWidth, 0, L"HeroesSize") : nullptr;
    UObject* panel = tree ? border(tree, kPanel, 0, HFill, VFill, L"HeroesPanel") : nullptr;
    if (!root_field || !root || !size || !panel) {
        log().write("hero_menu_error", JsonObj().add("card", card != nullptr).add("tree", tree != nullptr).add("root", root_field != nullptr).add("panel", panel != nullptr));
        return false;
    }
    pad(panel, 40, 28, 40, 28);
    add_child(size, L"SetContent", panel);
    UObject* slot = add_child(root, L"AddChildToOverlay", size);
    align(slot, HCenter, VCenter);
    call_int(root, L"SetVisibility", L"InVisibility", kHitTestInvisible);
    ue::set_double(card, L"Duration", 1.0e7);   // the card would leave the screen by itself
    *root_field = root;                          // before it is on the screen: this is what gets drawn
    ue::Call add(card, L"AddToViewport");
    if (!add) return false;
    add.set_int(L"ZOrder", 29000).invoke();
    g_card = card;
    g_panel = panel;
    return true;
}

void show()
{
    const auto all = rows();
    if (all.empty()) return;
    g_row = std::clamp(g_row, 0, static_cast<int>(all.size()) - 1);
    const bool choose = host() && coop::players().size() >= 2;
    const std::string sub = !host() ? ui::text("heroes_sub_client", {coop::name_of(0)}) : ui::text(choose ? "heroes_sub_host" : "heroes_alone");
    std::string none;
    if (coop::players().size() >= 2)
        for (auto& [id, name] : coop::players())
            if (std::none_of(all.begin(), all.end(), [&](const Row& r) { return !r.reserve && r.player == id; }))
                none += (none.empty() ? "" : " ") + ui::text("heroes_none", {name});
    std::string sig = sub + "|" + none + "|" + std::to_string(choose ? g_row : -1);
    for (auto& r : all) sig += "|" + r.hero + "=" + r.who + (r.reserve ? "*" : "") + (r.later ? ">" : "");
    if (g_card) call_floats(g_card, L"SetRenderOpacity", L"InOpacity", {1.f});   // the card's own fade
    if (sig == g_sig) return;
    g_sig = sig;
    const Row& at = all[static_cast<size_t>(g_row)];
    if (g_failed) {
        ui::set_status_text("heroes", "heroes_line", ui::text("heroes_line", {coop::hero_label(at.hero), at.who}));
        return;
    }
    UObject* outer = ue::get_object(g_card, L"WidgetTree");
    UObject* font = ue::get_object(ue::get_object(ue::get_object(g_pc, L"PauseMenuWidget"), L"ReturnWrappingText"), L"Text");   // the game's, once its menu was open
    UObject* vb = make(L"/Script/UMG.VerticalBox", outer, L"HeroesList");
    if (!vb) return;
    add_vb(vb, text(outer, ui::text("heroes_title"), kGold, 28, font), 0, 0);
    add_vb(vb, text(outer, sub, kDim, 16, font), 2, 16);
    for (size_t i = 0; i < all.size(); ++i) {
        const Row& r = all[i];
        const std::string name = coop::hero_label(r.hero);
        add_row(outer, vb, font, r.reserve ? ui::text("heroes_reserve", {name}) : name, r.later ? ui::text("heroes_next_turn", {r.who}) : r.who, r.reserve ? kDim : kInk, player_col(r.player), true,
                choose && static_cast<int>(i) == g_row, 24);
    }
    if (!none.empty()) add_vb(vb, text(outer, none, player_col(2), 16, font), 14, 0);
    add_vb(vb, text(outer, ui::text(choose ? "heroes_keys_host" : "heroes_keys_client"), kInk, 15, font), 20, 0);
    add_child(g_panel, L"SetContent", vb);
    ++g_counts["built"];
    log().write("hero_menu_shown", JsonObj().add("state", sig).add("font", font != nullptr).add("on_screen", visible(g_card)));
}

void close(const char* why)
{
    if (!g_open) return;
    g_open = false;
    if (g_pc && g_pc == game::controller()) {   // otherwise the world is gone, and the widgets with it
        if (g_held) hold_hero(false);
        if (g_card) remove_widget(g_card);
    }
    g_held = false;
    g_card = g_panel = g_pc = nullptr;
    g_sig.clear();
    ui::clear_status("heroes");
    log().write("hero_menu", JsonObj().add("open", false).add("why", why));
}

bool open_it()
{
    if (!possible()) { ++g_counts["refused"]; ui::toast("heroes_not_now", {}, 4.0); return false; }
    g_pc = game::controller();
    g_open = true;
    g_row = 0;
    g_failed = !build_holder();
    if (g_failed) ++g_counts["build_errors"];
    g_fight = game::in_battle();
    g_held = !g_fight;
    if (g_held) hold_hero(true);
    ++g_counts["opened"];
    log().write("hero_menu", JsonObj().add("open", true).add("host", host()).add("panel", !g_failed));
    show();
    return true;
}

bool key(const std::string& k)
{
    if (k == "open") { if (g_open) close("key"); else return open_it(); return true; }
    if (!g_open || !host() || coop::players().size() < 2) return false;
    const auto all = rows();
    const int n = static_cast<int>(all.size());
    if (n == 0) return false;
    if (k == "up") g_row = (g_row + n - 1) % n;
    else if (k == "down") g_row = (g_row + 1) % n;
    else {
        if (!coop::give_hero(all[static_cast<size_t>(std::clamp(g_row, 0, n - 1))].hero, k == "left" ? -1 : 1)) return false;
        ++g_counts["changes"];
    }
    show();
    return true;
}

} // namespace

bool open() { return g_open; }
bool press(const std::string& k) { return key(k); }

void tick(double dt)
{
    g_now += dt;
    static const std::pair<int, const char*> keys[] = {{VK_F5, "open"}, {VK_UP, "up"}, {VK_DOWN, "down"}, {VK_LEFT, "left"}, {VK_RIGHT, "right"}};
    static bool down[std::size(keys)] = {};
    for (size_t i = 0; i < std::size(keys); ++i) {
        const bool d = (GetAsyncKeyState(keys[i].first) & 0x8000) != 0;
        const bool pressed = d && !down[i];
        down[i] = d;
        if (!pressed || !coop::active() || (i > 0 && !g_open)) continue;
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (pid == GetCurrentProcessId()) key(keys[i].second);
    }
    if (!g_open) return;
    if (g_pc != game::controller()) { close("world"); return; }
    if (g_now < g_next) return;
    g_next = g_now + 0.25;
    if (!possible() || g_fight != game::in_battle()) { close("fight, menu or scene"); return; }
    show();
}

int count(const std::string& name)
{
    auto it = g_counts.find(name);
    return it == g_counts.end() ? 0 : it->second;
}

} // namespace e33::hero_menu
