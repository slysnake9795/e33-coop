// Bronze plates, no shields: the game draws an enemy's shields itself, silver and on the bar (Dan, 2026-12-31). The pictures are files of the mod
// (assets/plates, in the mod's folder as "plates"), read by the game's own ImportFileAsTexture2D. If that fails: plain bronze boxes.
// All plates are in one canvas of ours in the battle screen's canvas. It is made anew when something changes, and found again by its name each time:
// the game takes its battle screen down after a fight, so no pointer to a widget is kept.
// Sizes are in the units of that canvas: 1920 across, whatever the resolution.
#include "plates_ui.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <vector>

#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../common/plates_card.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../sync/armor.hpp"
#include "../sync/coop.hpp"
#include "../sync/explore.hpp"
#include "ui.hpp"
#include "widgets.hpp"

namespace e33::plates_ui {

using namespace RC;
using namespace RC::Unreal;
using namespace widgets;

namespace {

constexpr double kUnit = 1.17;                                 // one unit of the drawing (assets/plates/draw.js)
constexpr double kTileW = 36 * kUnit, kTileH = 48 * kUnit;     // a picture; the plate itself is 24 x 36 at (6, 5) in it
constexpr double kStep = 28 * kUnit;                           // from one plate to the next
constexpr double kBarEnd = 349, kBarY = 75, kGap = 20;         // the bar's right end from the middle of the screen, and its height (measured on pictures of the game)
constexpr double kFall = 0.75;                                 // seconds
constexpr double kCardMax = 90;                                // the card closes by itself, so that nobody is ever stuck

std::map<std::string, int> g_counts;
double g_now = 0, g_next = 0;

struct Shown {
    uint64_t fight = 0;
    int start = 0, left = -1;
    bool broken = false;
    int falling = 0;          // plates coming off now, the ones from "left" on
    double fell_at = -10;
    std::string built;        // what the canvas shows now
    bool hud = false;         // the game shows its displays
    bool looked = false;      // for the bar
    double end = kBarEnd, y = kBarY;
};
Shown g;

struct Card { bool open = false, closing = false, keys_up = false; double since = 0, ready_at = -1; uint64_t done_for = 0; };
Card g_card;

bool enabled() { return cmdline::arg(L"e33platesui") == L"1"; }

std::filesystem::path file(const wchar_t* name) { return cmdline::mod_dir_path() / L"plates" / (std::wstring(name) + L".png"); }

UObject* picture(UObject* screen, const wchar_t* name)
{
    std::error_code ec;
    const auto path = file(name);
    ue::Call c(ue::find_object(L"/Script/Engine.Default__KismetRenderingLibrary"), L"ImportFileAsTexture2D");
    UObject* t = nullptr;
    if (c && std::filesystem::exists(path, ec)) {
        c.set_object(L"WorldContextObject", screen).set_string(L"Filename", path.wstring().c_str());
        if (c.invoke()) t = c.out_object(L"ReturnValue");
    }
    if (!t) {
        ++g_counts["picture_errors"];
        static int told = 0;
        if (told++ < 3) log().write("plates_picture_error", JsonObj().add("file", ue::to_utf8(path.wstring())).add("there", std::filesystem::exists(path, ec)).add("function", static_cast<bool>(c)));
    }
    return t;
}

// A plate as a picture, or as a plain box.
UObject* plate(UObject* screen, UObject* outer, const wchar_t* name, UObject* texture, const wchar_t* tag)
{
    if (texture) {
        UObject* img = make(L"/Script/UMG.Image", outer, tag);
        ue::Call c(img, L"SetBrushFromTexture");
        if (c) { c.set_object(L"Texture", texture).set_bool(L"bMatchSize", false).invoke(); return img; }
    }
    const std::wstring n = name;
    if (n == L"sparks") return nullptr;
    // The box is the whole tile: a see-through edge as wide as the tile's own, then a dark rim, then the bronze.
    UObject* edge = border(outer, {0, 0, 0, 0}, 0, HFill, VFill, tag);
    UObject* rim = border(outer, n == L"off" ? col(0xc9a56a, 0.45f) : col(0x1c1008), 2, HFill, VFill);
    UObject* fill = border(outer, n == L"off" ? col(0x0b0a09, 0.8f) : n == L"loose" ? col(0x6d6a65) : col(0xa9672f), 0, HFill, VFill);
    if (!edge || !rim || !fill) return nullptr;
    const float half = static_cast<float>(12 * kUnit), side = static_cast<float>(6 * kUnit), top = static_cast<float>(5 * kUnit), low = static_cast<float>(7 * kUnit);
    pad(edge, side + (n == L"half_right" ? half : 0), top, side + (n == L"half_left" ? half : 0), low);
    add_child(rim, L"SetContent", fill);
    add_child(edge, L"SetContent", rim);
    return edge;
}

UObject* put(UObject* canvas, UObject* w, double x, double y, double width, double height)
{
    UObject* slot = add_child(canvas, L"AddChildToCanvas", w);
    if (!slot) return nullptr;
    call_vec2(slot, L"SetPosition", L"InPosition", x, y);
    call_vec2(slot, L"SetSize", L"InSize", width, height);
    return slot;
}

bool size_of(UObject* w, Vec& size) { return geometry_call(L"GetLocalSize", geometry(w), nullptr, {}, size) && size.x > 100 && size.y > 100; }

// --- The bar --------------------------------------------------------------------------------------

// Its widget's name isn't known yet. It is looked for once per fight by its place: near the top, in the middle, long and flat. Not found: the measured place.
void walk(UObject* w, int depth, int& seen, const std::function<bool(UObject*, int)>& look)
{
    if (!w || depth > 24 || ++seen > 4000 || !look(w, depth)) return;
    if (UObject* tree = ue::get_object(w, L"WidgetTree")) walk(ue::get_object(tree, L"RootWidget"), depth + 1, seen, look);
    for (UObject* slot : ue::get_object_array(w, L"Slots")) walk(ue::get_object(slot, L"Content"), depth + 1, seen, look);
}

void find_bar(UObject* screen, UObject* canvas, double middle)
{
    g.looked = true;
    g.end = kBarEnd;
    g.y = kBarY;
    int seen = 0, told = 0;
    double best = 1e9;
    std::string name;
    const bool tell = cmdline::test_mode();
    walk(canvas, 0, seen, [&](UObject* w, int depth) {
        const std::string n = ue::short_name(w);
        if (n.rfind("E33Coop_", 0) == 0) return false;
        Vec at, size;
        if (depth == 0 || !place_in(canvas, w, at, size)) return true;
        const double right = at.x + size.x - middle, left = middle - at.x;
        const bool top = at.y >= 0 && at.y + size.y < 260;
        if (tell && top && size.x < 1500 && told < 120) {
            ++told;
            log().write("plates_hud_map", JsonObj().add("name", n).add("class", ue::short_name(w->GetClassPrivate())).add("depth", depth).add("x", at.x - middle).add("y", at.y).add("w", size.x).add("h", size.y).add("visible", visible(w)));
        }
        const double y = at.y + size.y / 2;
        const double off = std::abs(right - kBarEnd) + std::abs(left - kBarEnd) + 2 * std::abs(y - kBarY);
        if (size.y < 60 && std::abs(right - left) < 16 && std::abs(right - kBarEnd) < 40 && std::abs(y - kBarY) < 25 && off < best && visible(w)) {
            best = off;
            name = n;
            g.end = right;
            g.y = y;
        }
        return true;
    });
    log().write("plates_bar", JsonObj().add("screen", ue::short_name(screen->GetClassPrivate())).add("found", !name.empty()).add("name", name).add("end", g.end).add("y", g.y).add("middle", middle).add("widgets", seen));
    ++g_counts[name.empty() ? "bar_guessed" : "bar_found"];
}

// --- The plates -----------------------------------------------------------------------------------

void remove_ours(UObject* canvas, const char* prefix)
{
    for (UObject* w : ours(canvas, prefix)) remove_widget(w);
}

void build(UObject* screen, UObject* canvas, double middle)
{
    remove_ours(canvas, "E33Coop_Plates_");
    if (g.start <= 0) return;
    UObject* outer = tree_of(screen);
    UObject* all = make(L"/Script/UMG.CanvasPanel", outer, L"Plates");
    if (!all) return;
    std::map<std::wstring, UObject*> textures;
    auto add = [&](int i, const wchar_t* name, const wchar_t* tag) {
        if (!textures.count(name)) textures[name] = picture(screen, name);
        if (UObject* w = plate(screen, outer, name, textures[name], tag)) put(all, w, i * kStep, 0, kTileW, kTileH);
    };
    for (int i = 0; i < g.start; ++i) add(i, i >= g.left ? L"off" : g.broken ? L"loose" : L"up", L"Plate");
    for (int i = g.left; i < g.left + g.falling; ++i) {
        add(i, L"half_left", L"FallLeft");
        add(i, L"half_right", L"FallRight");
        add(i, L"sparks", L"Spark");
    }
    call_int(all, L"SetVisibility", L"InVisibility", kHitTestInvisible);
    // The first plate's own left edge comes kGap behind the bar, its middle at the bar's height.
    if (!put(canvas, all, middle + g.end + kGap - 6 * kUnit, g.y - 23 * kUnit, kStep * g.start + kTileW, kTileH + 200)) return;
    ++g_counts["plates_built"];
    log().write("plates_ui", JsonObj().add("start", g.start).add("left", g.left).add("broken", g.broken).add("falling", g.falling).add("pictures", static_cast<int64_t>(std::count_if(textures.begin(), textures.end(), [](const auto& t) { return t.second != nullptr; }))).add("wanted", static_cast<int64_t>(textures.size())));
}

void fall(UObject* canvas)
{
    const double t = std::clamp((g_now - g.fell_at) / kFall, 0.0, 1.0);
    const auto all = ours(canvas, "E33Coop_Plates_");
    if (all.empty()) return;
    auto move = [&](const char* prefix, double side) {
        for (UObject* w : ours(all.front(), prefix)) {
            call_vec2(w, L"SetRenderTranslation", L"Translation", side * 26 * t, 150 * t * t - 14 * t);
            call_floats(w, L"SetRenderTransformAngle", L"Angle", {static_cast<float>(side * 70 * t)});
            call_floats(w, L"SetRenderOpacity", L"InOpacity", {static_cast<float>(std::min(1.0, 2.2 * (1 - t)))});
        }
    };
    move("E33Coop_FallLeft", -1);
    move("E33Coop_FallRight", 1);
    for (UObject* w : ours(all.front(), "E33Coop_Spark")) call_floats(w, L"SetRenderOpacity", L"InOpacity", {static_cast<float>(std::max(0.0, 1 - 4 * t))});
}

// --- The card ---------------------------------------------------------------------------------------

std::filesystem::path card_file() { return cmdline::mod_dir_path() / L"plates_card.txt"; }

int team_level()
{
    int64_t level = 0;
    for (const auto& name : game::party_names()) level = std::max(level, game::hero_level(name));
    return static_cast<int>(level);
}

int seen_at()
{
    if (cmdline::test_mode()) return 0;   // a test neither reads nor writes it
    int level = 0;
    std::ifstream(card_file()) >> level;
    return level;
}

// Once per playthrough. The file keeps the team's level at that time: a fight with a lower one belongs to a new playthrough.
void new_fight()
{
    const int seen = seen_at(), level = team_level();
    if (plates_card::new_playthrough(seen, level)) {
        std::error_code ec;
        std::filesystem::remove(card_file(), ec);
        log().write("plates_card_again", JsonObj().add("seen_at", seen).add("level", level));
    }
}

void show_card(UObject* screen, UObject* canvas, const Vec& size)
{
    UObject* outer = tree_of(screen);
    UObject* font = ue::get_object(ue::get_object(screen, L"WBP_HUD_BattleActionTooltip"), L"TitleText");
    UObject* dim = border(outer, {0, 0, 0, 0.55f}, 0, HCenter, VCenter, L"PlatesCard");
    UObject* rim = border(outer, col(0xe2cba0, 0.7f), 2, HFill, VFill);
    UObject* panel = border(outer, col(0x141312, 0.97f), 0, HFill, VFill);
    UObject* rows = make(L"/Script/UMG.VerticalBox", outer, L"List");
    UObject* row = make(L"/Script/UMG.HorizontalBox", outer, L"Row");
    if (!dim || !rim || !panel || !rows || !row) return;
    pad(panel, 56, 36, 56, 32);
    auto line = [&](UObject* w, float top) {
        if (UObject* s = add_child(rows, L"AddChildToVerticalBox", w)) { pad(s, 0, top, 0, 0); align(s, HCenter, VCenter); }
    };
    UObject* texture = picture(screen, L"up");
    for (int i = 0; i < 3; ++i) {
        UObject* box = sizebox(outer, static_cast<float>(kTileW * 1.5), static_cast<float>(kTileH * 1.5));
        UObject* w = plate(screen, outer, L"up", texture, L"Plate");
        if (!box || !w) continue;
        add_child(box, L"SetContent", w);
        add_child(row, L"AddChildToHorizontalBox", box);
    }
    line(text(outer, ui::text("plates_card_title"), kGold, 34, font), 0);
    line(row, 14);
    line(text(outer, ui::text("plates_card_1"), kInk, 22, font), 14);
    line(text(outer, ui::text("plates_card_2"), kInk, 22, font), 8);
    line(text(outer, ui::text("plates_card_3"), kInk, 22, font), 8);
    line(text(outer, ui::text("plates_card_close"), kDim, 18, font), 26);
    add_child(panel, L"SetContent", rows);
    add_child(rim, L"SetContent", panel);
    add_child(dim, L"SetContent", rim);
    call_int(dim, L"SetVisibility", L"InVisibility", kHitTestInvisible);
    UObject* slot = put(canvas, dim, 0, 0, size.x, size.y);
    if (!slot) return;
    call_int(slot, L"SetZOrder", L"InZOrder", 1000);
    g_card.open = true;
    g_card.closing = g_card.keys_up = false;
    g_card.since = g_now;
    ++g_counts["cards"];
    if (!cmdline::test_mode()) std::ofstream(card_file()) << std::max(1, team_level());
    log().write("plates_card", JsonObj().add("open", true).add("font", font != nullptr).add("picture", texture != nullptr).add("level", team_level()));
}

void tick_card(UObject* canvas)
{
    const double open_for = g_now - g_card.since;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    const bool down = pid == GetCurrentProcessId() && ((GetAsyncKeyState(VK_SPACE) | GetAsyncKeyState(VK_RETURN)) & 0x8000) != 0;
    if (!down && open_for > 0.6) g_card.keys_up = true;   // a key held since before the card doesn't count
    if (down && g_card.keys_up) close_card("key");
    if (open_for > kCardMax) close_card("time");
    const std::wstring by_itself = cmdline::arg(L"e33platescard");   // tests: seconds, for a fight that nobody plays
    if (!by_itself.empty() && open_for > _wtof(by_itself.c_str())) close_card("test");
    if (!g_card.closing) return;
    remove_ours(canvas, "E33Coop_PlatesCard");
    g_card.open = g_card.closing = false;
}

void forget()
{
    g = {};
    g_card.open = g_card.closing = false;
    g_card.ready_at = -1;
}

} // namespace

bool card_open() { return g_card.open; }
double card_open_for() { return g_card.open ? g_now - g_card.since : 0; }
void close_card(const char* why)
{
    if (!g_card.open || g_card.closing) return;
    g_card.closing = true;
    log().write("plates_card", JsonObj().add("open", false).add("why", why).add("after_s", g_now - g_card.since));
}

int count(const std::string& name)
{
    const auto it = g_counts.find(name);
    return it == g_counts.end() ? 0 : it->second;
}

void tick(double dt)
{
    g_now += dt;
    const bool falls = g.falling > 0 && g.hud;
    if (g_now < g_next && !falls && !g_card.open) return;
    g_next = g_now + 0.2;
    static const bool on = enabled();
    if (!on) return;
    const armor::View v = game::in_battle() ? armor::view() : armor::View{};
    if (v.fight == 0) {   // the battle screen is gone, and all of this with it
        if (g.fight || g_card.open) forget();
        return;
    }
    if (g.fight != v.fight) { forget(); g.fight = v.fight; new_fight(); }
    UObject* screen = ue::get_object(game::battle_manager(), L"BattleScreenWidget");
    UObject* canvas = ue::get_object(screen, L"CanvasPanel_0");
    Vec size;
    if (g_card.open) tick_card(canvas);   // before anything that may be missing: the fight waits for it
    if (!canvas || !size_of(canvas, size)) return;
    if (v.start <= 0 && g.start <= 0) return;

    // Hidden while the game hides its own displays (scenes, attacks), like the tags over the portraits.
    const bool hud = visible(ue::get_object(screen, L"WBP_HUD_DisplayCharacterPortraits"));
    g.hud = hud;
    if (hud && !g.looked) find_bar(screen, canvas, size.x / 2);
    if (v.start != g.start || v.left != g.left || v.broken != g.broken) {
        const int lost = g.left > v.left && v.start > 0 ? g.left - v.left : 0;
        if (lost) { g.falling = lost; g.fell_at = g_now; }
        else if (v.left != g.left) g.falling = 0;
        g.start = v.start;
        g.left = v.left;
        g.broken = v.broken;
    }
    if (g.falling && !hud) g.fell_at = g_now;   // it falls when it can be seen
    if (g.falling && g_now - g.fell_at > kFall) g.falling = 0;
    const std::string want = !hud || !g.looked ? "" : std::to_string(g.start) + "/" + std::to_string(g.left) + (g.broken ? "b" : "") + "-" + std::to_string(g.falling);
    if (want != g.built) {
        if (want.empty()) remove_ours(canvas, "E33Coop_Plates_");
        else build(screen, canvas, size.x / 2);
        g.built = want;
    }
    if (g.falling && !want.empty()) fall(canvas);

    // The card: once the first turn runs and its displays are there. Never on top of one of the game's own cards or a menu.
    if (g.start <= 0 || g_card.open || g_card.done_for == g.fight || v.turn < 1) return;
    if (!hud || explore::local_paused() || explore::remote_paused() || game::pause_menu_visible()) { g_card.ready_at = -1; return; }
    if (g_card.ready_at < 0) g_card.ready_at = g_now;
    if (g_now - g_card.ready_at < 1.0) return;
    g_card.done_for = g.fight;
    if (seen_at() == 0) show_card(screen, canvas, size);
}

} // namespace e33::plates_ui
