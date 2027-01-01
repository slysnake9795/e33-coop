// Bronze plates, no shields: the game draws an enemy's shields itself, silver and on the bar (Dan, 2026-12-31). The pictures are files of the mod
// (assets/plates, in the mod's folder as "plates"), read by the game's own ImportFileAsTexture2D. If that fails: plain bronze boxes.
// Each enemy's plates are in one canvas of ours, made anew when something changes and found again by its name each time. Where it goes:
//  - a boss (its bar is at the top of the screen): in the battle screen's canvas, at a fixed place;
//  - any other enemy: in the canvas of its own small health bar, so that it moves, shows and hides with it. If that bar has no canvas, in the battle
//    screen's, moved along with the bar; if no bar is found at all, next to the enemy itself. The log says which (plates_place).
// Sizes are in the units of that canvas: 1920 across, whatever the resolution.
#include "plates_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>

#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../common/plates_card.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"
#include "../sync/armor.hpp"
#include "../sync/coop.hpp"
#include "../sync/explore.hpp"
#include "../sync/bleed.hpp"
#include "../sync/frost.hpp"
#include "../sync/shock.hpp"
#include "../sync/ward.hpp"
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
constexpr double kBarEnd = 349, kBarY = 75, kGap = 20;         // the bar's right end from the middle of the screen, and its height (measured on pictures of the game: its widget is in the battle screen's
                                                               // BossOverheadBox, whose own size says nothing about it)
constexpr double kSmall = 0.67;                                // at an enemy's own bar, in units of the screen: the game draws that bar at about this size
constexpr double kSmallGap = 20, kSmallUp = 12;                // and in the bar's own units: behind its end (its number hangs over there), above its line (statuses are below)
constexpr double kOwnBar = 225;                                // width of such a bar (measured on pictures too), for when it can't be found
constexpr double kFall = 0.75;                                 // seconds
constexpr double kWardW = 48 * kUnit, kWardH = 60 * kUnit;     // a Ward's picture; the Ward itself is as big as a plate, at (12, 12) in it
constexpr double kWardGap = 9 * kUnit;                         // between the plates and the first Ward
constexpr double kCardMax = 90;                                // the card closes by itself, so that nobody is ever stuck

std::map<std::string, int> g_counts;
double g_now = 0, g_next = 0;

// The health bar of an enemy that is no boss. The pointers hold as long as "holder" (the enemy or a part of it) still points at the same widget: the rest are parts of that widget.
struct Bar {
    UObject* holder = nullptr; std::wstring field; UObject* root = nullptr;
    UObject* bar = nullptr, *host = nullptr;   // host: the canvas that it is in, nullptr if there is none
    double next = 0, since = -1;               // next look for it; first look
    bool any = false;                          // the enemy has a widget of its own at all
    Vec at;                                    // where the plates are now
    Vec left;                                  // the bar's left end, at the height of its middle
};

struct Shown {
    UObject* enemy = nullptr;
    int start = 0, left = -1;
    bool boss = false, broken = false;
    int falling = 0;          // plates coming off now, the ones from "left" on
    double fell_at = -10;
    std::string built;        // what the canvas shows now
    bool seen = false;        // its place can be seen now
    Bar bar;
};
struct Tag { UObject* enemy = nullptr; UObject* host = nullptr; std::string built; Vec at; Bar bar; };   // a mark (frost, bleed, shock) in front of a health bar
// An enemy's Wards, right of its plates. bursting: the ones that have just broken, from "left" on.
struct WardRow { UObject* enemy = nullptr; UObject* host = nullptr; int start = 0, left = -1, look = 0, bursting = 0; double burst_at = -10; std::string built; Vec at; Bar bar; bool moves = false; };
struct Scene { uint64_t fight = 0; bool hud = false; std::map<int, Shown> by_spot; std::map<int, Tag> frost, bleed, shock, heroes, heroes_shock; std::map<int, WardRow> wards; };   // hud: the game shows its displays
Scene g;

struct Card { bool open = false, closing = false, keys_up = false; double since = 0, ready_at = -1; uint64_t done_for = 0; };
Card g_card;

bool enabled() { return cmdline::arg(L"e33platesui") != L"0"; }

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

// --- The plates -----------------------------------------------------------------------------------

void remove_ours(UObject* canvas, const std::string& prefix)
{
    for (UObject* w : ours(canvas, prefix)) remove_widget(w);
}

std::wstring tag_of(int spot) { return L"Plates" + std::to_wstring(spot); }
std::string prefix_of(int spot) { return "E33Coop_" + ue::to_utf8(tag_of(spot)) + "_"; }

// "canvas" in units of "unit", with the first plate's own left edge at "at" and its middle at that height.
void build(UObject* screen, UObject* canvas, int spot, const Shown& e, Vec at, double unit)
{
    remove_ours(canvas, prefix_of(spot));
    if (e.start <= 0) return;
    UObject* outer = tree_of(screen);
    UObject* all = make(L"/Script/UMG.CanvasPanel", outer, tag_of(spot).c_str());
    if (!all) return;
    std::map<std::wstring, UObject*> textures;
    auto add = [&](int i, const wchar_t* name, const wchar_t* tag) {
        if (!textures.count(name)) textures[name] = picture(screen, name);
        if (UObject* w = plate(screen, outer, name, textures[name], tag)) put(all, w, i * kStep * unit, 0, kTileW * unit, kTileH * unit);
    };
    for (int i = 0; i < e.start; ++i) add(i, i >= e.left ? L"off" : e.broken ? L"loose" : L"up", L"Plate");
    for (int i = e.left; i < e.left + e.falling; ++i) {
        add(i, L"half_left", L"FallLeft");
        add(i, L"half_right", L"FallRight");
        add(i, L"sparks", L"Spark");
    }
    call_int(all, L"SetVisibility", L"InVisibility", kHitTestInvisible);
    if (!put(canvas, all, at.x - 6 * kUnit * unit, at.y - 23 * kUnit * unit, (kStep * e.start + kTileW) * unit, (kTileH + 200) * unit)) return;
    ++g_counts["plates_built"];
    log().write("plates_ui", JsonObj().add("spot", spot).add("boss", e.boss).add("start", e.start).add("left", e.left).add("broken", e.broken).add("falling", e.falling).add("pictures", static_cast<int64_t>(std::count_if(textures.begin(), textures.end(), [](const auto& t) { return t.second != nullptr; }))).add("wanted", static_cast<int64_t>(textures.size())).add("x", at.x).add("y", at.y).add("unit", unit));
}

void fall(UObject* canvas, int spot, const Shown& e, double unit)
{
    const double t = std::clamp((g_now - e.fell_at) / kFall, 0.0, 1.0);
    const auto all = ours(canvas, prefix_of(spot));
    if (all.empty()) return;
    auto move = [&](const char* prefix, double side) {
        for (UObject* w : ours(all.front(), prefix)) {
            call_vec2(w, L"SetRenderTranslation", L"Translation", side * 26 * t * unit, (150 * t * t - 14 * t) * unit);
            call_floats(w, L"SetRenderTransformAngle", L"Angle", {static_cast<float>(side * 70 * t)});
            call_floats(w, L"SetRenderOpacity", L"InOpacity", {static_cast<float>(std::min(1.0, 2.2 * (1 - t)))});
        }
    };
    move("E33Coop_FallLeft", -1);
    move("E33Coop_FallRight", 1);
    for (UObject* w : ours(all.front(), "E33Coop_Spark")) call_floats(w, L"SetRenderOpacity", L"InOpacity", {static_cast<float>(std::max(0.0, 1 - 4 * t))});
}

// --- An enemy's own health bar ----------------------------------------------------------------------

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

struct Part { UObject* w = nullptr; UObject* canvas = nullptr; };   // canvas: the closest one around it

// All parts of a widget, those of the widgets inside it too.
void parts(UObject* w, UObject* canvas, std::vector<Part>& out, int depth = 0)
{
    if (!ue::is_object(w) || depth > 24 || out.size() >= 400) return;
    out.push_back({w, canvas});
    if (ue::is_a(w, L"UserWidget")) {
        UObject* tree = ue::get_object(w, L"WidgetTree");
        if (ue::is_object(tree)) parts(ue::get_object(tree, L"RootWidget"), canvas, out, depth + 1);
        return;
    }
    if (!ue::is_a(w, L"PanelWidget")) return;   // only these hold others, in "Slots"
    if (game::char_class(w) == "CanvasPanel") canvas = w;
    for (UObject* slot : ue::get_object_array(w, L"Slots")) if (ue::is_object(slot)) parts(ue::get_object(slot, L"Content"), canvas, out, depth + 1);
}

// Whether a field is made for a widget of its own kind: its type is UserWidget or comes from it. Other fields aren't even read: by the crash file one of them held something that is
// no object, and following it crashed the game at the start of a fight with a Portier (build 167, 2026-12-31).
bool widget_field(FProperty* p)
{
    auto* op = CastField<FObjectProperty>(p);
    if (!op) return false;
    UStruct* s = op->GetPropertyClass();
    for (; s; s = s->GetSuperStruct()) if (s->GetName() == STR("UserWidget")) return true;
    return false;
}

// The widgets that an enemy, its stats or one of its components points at. Small and only until the bar is found, never a search through all objects.
struct Source { UObject* holder; std::wstring field; UObject* widget; };
std::vector<Source> widgets_of(UObject* enemy, UObject* screen)
{
    std::vector<Source> out;
    std::vector<UObject*> holders = ue::get_object_array(enemy, L"BlueprintCreatedComponents");
    holders.push_back(game::stats(enemy));
    holders.push_back(enemy);
    for (UObject* h : holders) {
        if (!ue::is_object(h)) continue;
        for (FProperty* p : TFieldRange<FProperty>(h->GetClassPrivate(), EFieldIterationFlags::IncludeSuper | EFieldIterationFlags::IncludeDeprecated)) {
            if (!widget_field(p)) continue;
            const std::wstring name = p->GetName();
            UObject* w = ue::get_object(h, name.c_str());
            if (!w || w == screen) continue;
            if (!ue::is_object(w)) {
                static int told = 0;
                if (told++ < 5) log().write("plates_no_object", JsonObj().add("holder", game::char_class(h)).add("field", ue::to_utf8(name)));
                continue;
            }
            const std::string cls = game::char_class(w);
            if (has(cls, "TurnOrder") || has(cls, "BattleScreen") || std::any_of(out.begin(), out.end(), [&](const Source& s) { return s.widget == w; })) continue;
            out.push_back({h, name, w});
        }
    }
    return out;
}

// How much a part looks like the health bar: long and thin, by preference a progress bar, or named after health. 0: not at all.
double bar_score(UObject* w, const Vec& size)
{
    if (size.x < 100 || size.x > 420 || size.y > 40) return 0;
    const std::string cls = game::char_class(w), name = ue::short_name(w) + " " + cls;
    if (has(name, "Break") || has(name, "Stun") || has(name, "Text")) return 0;
    return (has(name, "Life") || has(name, "Health") || has(name, "HP") ? 1000 : 0) + (cls == "ProgressBar" ? 500 : 0) + size.x - 10 * size.y;
}

void find_bar(int spot, UObject* enemy, UObject* screen, UObject* canvas, Bar& b)
{
    if (b.since < 0) b.since = g_now;
    b.next = g_now + 0.5;
    b.bar = b.host = b.root = nullptr;
    double best = 0;
    Vec at, size, best_size;
    const auto sources = widgets_of(enemy, screen);
    b.any = !sources.empty();
    std::string seen;
    static uint64_t told = 0;   // the parts, once per fight, as soon as some can be measured: for when none of them is the bar
    for (const Source& s : sources) {
        std::vector<Part> all;
        parts(s.widget, nullptr, all);
        for (const Part& p : all) {
            if (!visible(p.w) || !place_in(canvas, p.w, at, size)) continue;
            const double score = bar_score(p.w, size);
            if (told != g.fight && seen.size() < 3000) seen += ue::short_name(p.w) + ":" + game::char_class(p.w) + " " + std::to_string(std::lround(at.x)) + "," + std::to_string(std::lround(at.y)) + " " + std::to_string(std::lround(size.x)) + "x" + std::to_string(std::lround(size.y)) + "; ";
            if (score <= best) continue;
            best = score;
            best_size = size;
            b.holder = s.holder; b.field = s.field; b.root = s.widget; b.bar = p.w; b.host = p.canvas;
        }
    }
    if (!seen.empty()) { told = g.fight; log().write("plates_bar_parts", JsonObj().add("spot", spot).add("parts", seen)); }
    if (b.bar) log().write("plates_place", JsonObj().add("spot", spot).add("how", b.host ? "in the bar" : "along with the bar").add("widget", game::char_class(b.root)).add("holder", game::char_class(b.holder)).add("field", ue::to_utf8(b.field)).add("bar", ue::short_name(b.bar)).add("w", best_size.x).add("h", best_size.y));
}

// The enemy on the screen, in units of the canvas.
bool on_screen(UObject* enemy, const Vec& size, Vec& at)
{
    double l[3];
    UObject* pc = game::controller();
    ue::Call c(pc, L"ProjectWorldLocationToScreen"), v(pc, L"GetViewportSize");
    if (!c || !v || !game::location(enemy, l) || c.param_size(L"WorldLocation") != sizeof l || c.param_size(L"ScreenLocation") != sizeof(Vec)) return false;
    c.set_raw(L"WorldLocation", l).set_bool(L"bPlayerViewportRelative", true);
    if (!c.invoke() || !c.out_bool(L"ReturnValue") || !v.invoke()) return false;
    const double wide = static_cast<double>(v.out_int(L"SizeX"));
    if (wide < 1) return false;
    std::memcpy(&at, c.param_ptr(L"ScreenLocation"), sizeof at);
    at = {at.x * size.x / wide, at.y * size.x / wide};
    return at.x > 0 && at.x < size.x && at.y > 0 && at.y < size.y;
}

// Where this enemy's plates go now: the canvas, the place in it, the size of our unit there. false: they can't be seen now.
bool place_of(const armor::Plated& v, UObject* screen, UObject* canvas, const Vec& size, Bar& b, UObject*& host, Vec& at, double& unit)
{
    host = canvas;
    if (v.boss) { at = {size.x / 2 + kBarEnd + kGap, kBarY}; b.left = {size.x / 2 - kBarEnd, kBarY}; unit = 1; return true; }
    unit = kSmall;
    if (b.bar && (!ue::is_object(b.holder) || ue::get_object(b.holder, b.field.c_str()) != b.root)) b = {};
    if (!b.bar && g_now >= b.next) find_bar(v.spot, v.enemy, screen, canvas, b);
    Vec bar, wide;
    if (b.bar) {
        if (!visible(b.root) || !visible(b.bar) || !place_in(canvas, b.bar, bar, wide)) return false;
        if (b.host) {
            Vec in, in_wide;
            if (!place_in(b.host, b.bar, in, in_wide)) return false;
            host = b.host;
            unit = 1;   // the game draws the bar larger or smaller as it likes, and the plates with it
            bar = in;
            wide = in_wide;
        }
        b.left = {bar.x, bar.y + wide.y / 2};
        at = {bar.x + wide.x + kSmallGap * unit, bar.y + wide.y / 2 - kSmallUp * unit};
        return true;
    }
    // Nothing of the enemy's is a widget: no use in looking on. With one that was never seen, it isn't drawn yet.
    if (b.any || g_now - b.since < 3) return false;
    static uint64_t told = 0;
    if (told != g.fight) { told = g.fight; log().write("plates_place", JsonObj().add("spot", v.spot).add("how", "next to the enemy")); }
    b.next = g_now + 5;
    if (!on_screen(v.enemy, size, bar)) return false;
    b.left = {bar.x - kOwnBar * unit / 2, bar.y};
    at = {bar.x + kOwnBar * unit / 2 + kSmallGap * unit, bar.y - kSmallUp * unit};
    return true;
}

void tick_enemy(const armor::Plated& v, UObject* screen, UObject* canvas, const Vec& size)
{
    Shown& e = g.by_spot[v.spot];
    if (e.enemy != v.enemy) {   // also another one that came in on the same spot
        if (e.enemy) remove_ours(canvas, prefix_of(v.spot));
        e = {};
        e.enemy = v.enemy;
    }
    if (v.start != e.start || v.left != e.left || v.broken != e.broken) {
        const int lost = e.left > v.left ? e.left - v.left : 0;
        if (lost) { e.falling = lost; e.fell_at = g_now; }
        else if (v.left != e.left) e.falling = 0;
        e.start = v.start;
        e.left = v.left;
        e.broken = v.broken;
    }
    e.boss = v.boss;
    UObject* host = nullptr;
    Vec at;
    double unit = 1;
    // Hidden while the game hides its own displays (scenes, attacks), like the tags over the portraits. An enemy's own bar shows itself when it should.
    e.seen = place_of(v, screen, canvas, size, e.bar, host, at, unit) && (g.hud || host != canvas);
    if (e.falling && !e.seen) e.fell_at = g_now;   // it falls when it can be seen
    if (e.falling && g_now - e.fell_at > kFall) e.falling = 0;
    if (!e.seen) {
        if (!e.built.empty() && host == canvas) { remove_ours(canvas, prefix_of(v.spot)); e.built.clear(); }
        return;
    }
    const auto there = ours(host, prefix_of(v.spot));
    const std::string want = std::to_string(e.start) + "/" + std::to_string(e.left) + (e.broken ? "b" : "") + "-" + std::to_string(e.falling);
    if (want != e.built || there.empty()) {
        build(screen, host, v.spot, e, at, unit);
        e.built = want;
        e.bar.at = at;
    } else if (std::abs(at.x - e.bar.at.x) > 0.5 || std::abs(at.y - e.bar.at.y) > 0.5) {
        call_vec2(ue::get_object(there.front(), L"Slot"), L"SetPosition", L"InPosition", at.x - 6 * kUnit * unit, at.y - 23 * kUnit * unit);
        e.bar.at = at;
    }
    if (e.falling) fall(host, v.spot, e, unit);
}

// --- Frost, bleed and shock --------------------------------------------------------------------------------------------
// In front of the health bar: how much frost of how much, frozen, or how long it stays brittle; the stacks of bleed; shock of how much, or how long Overloaded lasts. Side by side. Needs plates to be on (the fight is known through them).

constexpr double kMarkW = 176, kMarkH = 38, kMarkGap = 12;   // as words, when the picture is missing
constexpr double kIcon = 44, kIconStep = 50;                 // as an icon with its number (Dan, 2026-12-31: D58)

// What one enemy's mark says now. row: 1 goes beside another one. number, part: what stands on the icon, as in 3/8.
struct Sign { UObject* enemy = nullptr; int spot = 0; bool boss = false; std::string words; Rgba line, back, ink; const wchar_t* icon = nullptr; std::string number, part; int row = 0; };

// An icon with its number at the lower right, like the game's own at a health bar. nullptr: no picture.
UObject* icon(UObject* screen, const Sign& k, double side, const wchar_t* tag)
{
    UObject* texture = k.icon ? picture(screen, k.icon) : nullptr;
    UObject* outer = tree_of(screen);
    UObject* all = texture ? make(L"/Script/UMG.CanvasPanel", outer, tag) : nullptr;
    UObject* img = all ? make(L"/Script/UMG.Image", outer, L"Icon") : nullptr;
    ue::Call c(img, L"SetBrushFromTexture");
    if (!img || !c) return nullptr;
    c.set_object(L"Texture", texture).set_bool(L"bMatchSize", false).invoke();
    put(all, img, 0, 0, side, side);
    UObject* font = ue::get_object(ue::get_object(screen, L"WBP_HUD_BattleActionTooltip"), L"TitleText");
    auto write = [&](const std::string& s, const Rgba& color, double size, double x, double y, double left) {   // its lower edge at y; x: the left end, or the right one
        UObject* t = text(outer, s, color, static_cast<float>(size), font);
        UObject* slot = t ? add_child(all, L"AddChildToCanvas", t) : nullptr;
        if (!slot) return;
        if (ue::Call fit(slot, L"SetAutoSize"); fit) fit.set_bool(L"InbAutoSize", true).invoke();
        call_vec2(slot, L"SetAlignment", L"InAlignment", left, 1);
        call_vec2(slot, L"SetPosition", L"InPosition", x, y);
    };
    if (!k.number.empty()) {
        const double x = k.part.empty() ? side * 1.02 : side * 0.72, d = side * 0.035;
        for (int i = 0; i < 5; ++i) {   // four dark ones behind it for an edge
            const double dx = i == 4 ? 0 : (i % 2 ? d : -d), dy = i == 4 ? 0 : (i / 2 ? d : -d);
            const Rgba color = i == 4 ? Rgba{1, 1, 1, 1} : Rgba{0.005f, 0.007f, 0.01f, 1};
            write(k.number, color, side * 0.5, x + dx, side * 1.14 + dy, 1);
            if (!k.part.empty()) write(k.part, color, side * 0.34, x + dx, side * 1.09 + dy, 0);
        }
    }
    call_int(all, L"SetVisibility", L"InVisibility", kHitTestInvisible);
    return all;
}

std::string mark_prefix(const std::string& kind, int spot) { return "E33Coop_" + kind + std::to_string(spot) + "_"; }

void drop_mark(const std::string& kind, int spot, Tag& m)
{
    if (ue::is_object(m.host)) remove_ours(m.host, mark_prefix(kind, spot));
    m.host = nullptr;
    m.built.clear();
}

void tick_marks(const std::string& kind, std::map<int, Tag>& tags, const std::vector<Sign>& signs, UObject* screen, UObject* canvas, const Vec& size)
{
    for (auto it = tags.begin(); it != tags.end();) {
        if (std::any_of(signs.begin(), signs.end(), [&](const Sign& k) { return k.spot == it->first && k.enemy == it->second.enemy; })) { ++it; continue; }
        drop_mark(kind, it->first, it->second);
        it = tags.erase(it);
    }
    for (const Sign& k : signs) {
        Tag& m = tags[k.spot];
        m.enemy = k.enemy;
        const auto plates = g.by_spot.find(k.spot);   // the same bar as the plates', when it has any
        Bar& b = plates != g.by_spot.end() && plates->second.enemy == k.enemy ? plates->second.bar : m.bar;
        armor::Plated v;
        v.enemy = k.enemy;
        v.spot = k.spot;
        v.boss = k.boss;
        UObject* host = nullptr;
        Vec at;
        double unit = 1;
        if (!place_of(v, screen, canvas, size, b, host, at, unit) || (host == canvas && !g.hud)) {
            if (m.host == canvas) drop_mark(kind, k.spot, m);   // in its own bar it hides along with that
            continue;
        }
        const std::string& want = k.words;
        static const bool pictures = std::filesystem::exists(file(L"icon_frost")) && std::filesystem::exists(file(L"icon_bleed"));
        const double x = b.left.x - (kMarkGap + (pictures ? kIcon + k.row * kIconStep : kMarkW)) * unit, y = b.left.y + (pictures ? -kIcon / 2 : k.row * (kMarkH + 4) - kMarkH / 2) * unit;
        if (m.host && m.host != host) drop_mark(kind, k.spot, m);
        const auto there = ours(host, mark_prefix(kind, k.spot));
        if (want == m.built && !there.empty()) {
            if (std::abs(x - m.at.x) > 0.5 || std::abs(y - m.at.y) > 0.5) call_vec2(ue::get_object(there.front(), L"Slot"), L"SetPosition", L"InPosition", x, y);
            m.at = {x, y};
            continue;
        }
        remove_ours(host, mark_prefix(kind, k.spot));
        const std::wstring tag = ue::from_utf8(kind + std::to_string(k.spot));
        UObject* mark = pictures ? icon(screen, k, kIcon * unit, tag.c_str()) : nullptr;
        const bool drawn = mark != nullptr;
        if (!mark) {
            UObject* outer = tree_of(screen);
            mark = border(outer, k.line, 2, HFill, VFill, tag.c_str());
            UObject* fill = border(outer, k.back, 0, HCenter, VCenter);
            UObject* words = text(outer, want, k.ink, static_cast<float>(21 * unit), ue::get_object(ue::get_object(screen, L"WBP_HUD_BattleActionTooltip"), L"TitleText"));
            if (!mark || !fill || !words) continue;
            add_child(fill, L"SetContent", words);
            add_child(mark, L"SetContent", fill);
            call_int(mark, L"SetVisibility", L"InVisibility", kHitTestInvisible);
        }
        if (!put(host, mark, x, y, (drawn ? kIcon : kMarkW) * unit, (drawn ? kIcon : kMarkH) * unit)) continue;
        m.host = host;
        m.built = want;
        m.at = {x, y};
        log().write(kind == "Frost" ? "frost_ui" : kind == "Shock" ? "shock_ui" : "bleed_ui", JsonObj().add("spot", k.spot).add("text", want).add("icon", drawn).add("own_bar", host != canvas).add("x", x).add("y", y).add("unit", unit));
    }
}

Sign frost_sign(const frost::Mark& k)
{
    const Rgba ice = k.after ? col(0xe8b27a) : col(0x9fdcff);
    const std::string have = std::to_string(k.frost), after = std::to_string(k.after), needs = std::to_string(k.needs);
    Sign s{k.enemy, k.spot, k.boss, k.frozen ? ui::text("frozen_mark") : k.after ? ui::text("brittle_mark", {after}) : ui::text("frost_mark", {have, needs}), ice, k.frozen ? col(0x1d5f86, 0.95f) : col(0x0c141a, 0.9f), k.frozen ? kInk : ice};
    s.icon = k.frozen ? L"icon_frozen" : k.after ? L"icon_brittle" : L"icon_frost";
    if (!k.frozen) s.number = k.after ? after : have;
    if (!k.frozen && !k.after) s.part = "/" + needs;
    return s;
}

Sign shock_sign(const shock::Mark& k)
{
    const Rgba spark = k.over ? col(0xffe27a) : col(0xc9b2ff);
    const std::string have = std::to_string(k.stacks), needs = std::to_string(k.needs), over = std::to_string(k.over);
    Sign s{k.who, k.spot, k.boss, k.over ? ui::text("overload_mark", {over}) : ui::text(k.conductive ? "conductive_mark" : "shock_mark", {have, needs}), spark, col(0x120e1c, 0.9f), spark};
    s.icon = k.over ? L"icon_overload" : k.conductive ? L"icon_conductive" : L"icon_shock";
    s.number = k.over ? over : have;
    if (!k.over) s.part = "/" + needs;
    return s;
}

// The heroes' own: at the portrait, right of the head, above the icon of the hero's own mechanic. row 1: beside the first one.
void tick_portraits(const std::string& kind, std::map<int, Tag>& tags, const std::vector<Sign>& marks, UObject* screen, UObject* canvas)
{
    UObject* row = ue::get_object(screen, L"WBP_HUD_DisplayCharacterPortraits");
    for (auto it = tags.begin(); it != tags.end();) {
        if (std::any_of(marks.begin(), marks.end(), [&](const Sign& k) { return k.spot == it->first; })) { ++it; continue; }
        drop_mark(kind, it->first, it->second);
        it = tags.erase(it);
    }
    if (marks.empty()) return;
    struct Place { UObject* stats; Vec at, size; };
    std::vector<Place> bars;
    double usual = 1e9;
    for (UObject* p : ue::get_object_array(row, L"CharacterPortraitWidgets")) {
        Place q{ue::get_object(p, L"CharacterBattleStats")};
        if (!visible(p) || !place_in(canvas, ue::get_object(p, L"WBP_HUD_LifeBar"), q.at, q.size)) continue;
        usual = std::min(usual, q.size.x);
        bars.push_back(q);
    }
    for (const Sign& k : marks) {
        Tag& m = tags[k.spot];
        const auto q = std::find_if(bars.begin(), bars.end(), [&](const Place& b) { return b.stats == game::stats(k.enemy); });
        if (q == bars.end()) { drop_mark(kind, k.spot, m); continue; }
        const double grown = std::clamp(q->size.x / usual, 1.0, 1.5);   // the one whose turn it is
        const double side = 40, x = q->at.x + q->size.x * 0.72 - side / 2 + k.row * (side + 8), y = q->at.y - 85 * grown - side / 2;
        const std::string& want = k.words;
        const auto there = ours(canvas, mark_prefix(kind, k.spot));
        if (want == m.built && !there.empty()) {
            if (std::abs(x - m.at.x) > 0.5 || std::abs(y - m.at.y) > 0.5) call_vec2(ue::get_object(there.front(), L"Slot"), L"SetPosition", L"InPosition", x, y);
            m.at = {x, y};
            continue;
        }
        remove_ours(canvas, mark_prefix(kind, k.spot));
        UObject* w = icon(screen, k, side, ue::from_utf8(kind + std::to_string(k.spot)).c_str());
        UObject* slot = w ? put(canvas, w, x, y, side, side) : nullptr;
        if (!slot) continue;
        call_int(slot, L"SetZOrder", L"InZOrder", 500);   // or the portrait's dark background covers it; the card is above
        m.enemy = k.enemy;
        m.host = canvas;
        m.built = want;
        m.at = {x, y};
        log().write(kind == "HeroFrost" ? "frost_portrait" : "shock_portrait", JsonObj().add("spot", k.spot).add("text", k.words).add("x", x).add("y", y).add("side", side).add("bar_x", q->at.x).add("bar_y", q->at.y).add("bar_w", q->size.x));
    }
}

void tick_signs(UObject* screen, UObject* canvas, const Vec& size)
{
    std::vector<Sign> signs;
    for (const frost::Mark& k : frost::marks()) signs.push_back(frost_sign(k));
    tick_marks("Frost", g.frost, signs, screen, canvas, size);
    signs.clear();
    for (const bleed::Mark& k : bleed::marks())
        signs.push_back({k.enemy, k.spot, k.boss, ui::text("bleed_mark", {std::to_string(k.stacks)}), col(0xe0483e), col(0x1c0808, 0.9f), col(0xff8d80), L"icon_bleed", std::to_string(k.stacks), "", g.frost.count(k.spot) ? 1 : 0});
    tick_marks("Bleed", g.bleed, signs, screen, canvas, size);
    signs.clear();
    for (const shock::Mark& k : shock::marks()) {
        signs.push_back(shock_sign(k));
        signs.back().row = static_cast<int>(g.frost.count(k.spot) + g.bleed.count(k.spot));
    }
    tick_marks("Shock", g.shock, signs, screen, canvas, size);
    signs.clear();
    if (g.hud) for (const frost::Mark& k : frost::marks(true)) signs.push_back(frost_sign(k));
    tick_portraits("HeroFrost", g.heroes, signs, screen, canvas);
    signs.clear();
    if (g.hud)
        for (const shock::Mark& k : shock::marks(true)) {
            signs.push_back(shock_sign(k));
            signs.back().row = static_cast<int>(g.heroes.count(k.spot));
        }
    tick_portraits("HeroShock", g.heroes_shock, signs, screen, canvas);
}

// --- Wards --------------------------------------------------------------------------------------------

std::string ward_prefix(int spot) { return "E33Coop_Wards" + std::to_string(spot) + "_"; }

void drop_wards(int spot, WardRow& r)
{
    if (ue::is_object(r.host)) remove_ours(r.host, ward_prefix(spot));
    r.host = nullptr;
    r.built.clear();
}

void build_wards(UObject* screen, UObject* host, int spot, const WardRow& r, double unit)
{
    remove_ours(host, ward_prefix(spot));
    UObject* outer = tree_of(screen);
    UObject* all = make(L"/Script/UMG.CanvasPanel", outer, (L"Wards" + std::to_wstring(spot)).c_str());
    if (!all) return;
    std::map<std::wstring, UObject*> textures;
    int drawn = 0;
    auto add = [&](int i, const std::wstring& name, const wchar_t* tag) {
        if (!textures.count(name)) textures[name] = picture(screen, name.c_str());
        UObject* w = nullptr;
        if (UObject* texture = textures[name]) {
            w = make(L"/Script/UMG.Image", outer, tag);
            ue::Call c(w, L"SetBrushFromTexture");
            if (!c) return;
            c.set_object(L"Texture", texture).set_bool(L"bMatchSize", false).invoke();
            ++drawn;
        } else if (name != L"ward_burst") {   // a plain blue box as big as the Ward
            w = border(outer, {0, 0, 0, 0}, 0, HFill, VFill, tag);
            UObject* fill = border(outer, name == L"ward_off" ? col(0x8fb2ff, 0.25f) : col(0x2f5cf0), 0, HFill, VFill);
            if (!w || !fill) return;
            const float side = static_cast<float>(12 * kUnit * unit);
            pad(w, side, side, side, side);
            add_child(w, L"SetContent", fill);
        }
        if (w) put(all, w, i * kStep * unit, 0, kWardW * unit, kWardH * unit);
    };
    for (int i = 0; i < r.start; ++i) add(i, i >= r.left ? L"ward_off" : i == r.left - 1 && r.look ? L"ward_worn" + std::to_wstring(r.look) : L"ward_up", L"Ward");   // the last one goes first
    for (int i = r.left; i < std::min(r.start, r.left + r.bursting); ++i) add(i, L"ward_burst", L"Burst");
    call_int(all, L"SetVisibility", L"InVisibility", kHitTestInvisible);
    if (!put(host, all, r.at.x, r.at.y, (kStep * r.start + kWardW) * unit, kWardH * unit)) return;
    log().write("ward_ui", JsonObj().add("spot", spot).add("start", r.start).add("left", r.left).add("look", r.look).add("bursting", r.bursting).add("drawn", drawn).add("wanted", r.start + r.bursting).add("x", r.at.x).add("y", r.at.y).add("unit", unit));
}

void tick_wards(const std::vector<armor::Plated>& plated, UObject* screen, UObject* canvas, const Vec& size)
{
    const auto all = ward::view();
    for (auto it = g.wards.begin(); it != g.wards.end();) {
        if (std::any_of(all.begin(), all.end(), [&](const ward::Warded& w) { return w.spot == it->first && w.enemy == it->second.enemy; })) { ++it; continue; }
        drop_wards(it->first, it->second);
        it = g.wards.erase(it);
    }
    for (const ward::Warded& w : all) {
        WardRow& r = g.wards[w.spot];
        r.enemy = w.enemy;
        if (r.left > w.left) { r.bursting = r.left - w.left; r.burst_at = g_now; }
        else if (r.left != w.left) r.bursting = 0;
        r.start = w.start;
        r.left = w.left;
        r.look = w.look;
        const auto plates = g.by_spot.find(w.spot);   // the same bar as the plates', when it has any
        Bar& b = plates != g.by_spot.end() && plates->second.enemy == w.enemy ? plates->second.bar : r.bar;
        const auto p = std::find_if(plated.begin(), plated.end(), [&](const armor::Plated& q) { return q.spot == w.spot; });
        armor::Plated v;
        v.enemy = w.enemy;
        v.spot = w.spot;
        v.boss = w.boss;
        UObject* host = nullptr;
        Vec at;
        double unit = 1;
        const bool seen = place_of(v, screen, canvas, size, b, host, at, unit) && (g.hud || host != canvas);
        r.moves = seen && !w.boss && host == canvas;
        if (r.bursting && !seen) r.burst_at = g_now;   // it bursts when it can be seen
        const double t = std::clamp((g_now - r.burst_at) / kFall, 0.0, 1.0);
        if (r.bursting && t >= 1) r.bursting = 0;
        if (!seen) {
            if (r.host == canvas) drop_wards(w.spot, r);   // in its own bar it hides along with that
            continue;
        }
        if (r.host && r.host != host) drop_wards(w.spot, r);
        const double x = at.x + (p == plated.end() ? 0 : p->start * kStep + kWardGap) * unit - 12 * kUnit * unit, y = at.y - 30 * kUnit * unit;
        const auto there = ours(host, ward_prefix(w.spot));
        const std::string want = std::to_string(r.start) + "/" + std::to_string(r.left) + "." + std::to_string(r.look) + "-" + std::to_string(r.bursting);
        if (want != r.built || there.empty()) {
            r.at = {x, y};
            build_wards(screen, host, w.spot, r, unit);
            r.host = host;
            r.built = want;
        } else if (std::abs(x - r.at.x) > 0.5 || std::abs(y - r.at.y) > 0.5) {
            r.at = {x, y};
            call_vec2(ue::get_object(there.front(), L"Slot"), L"SetPosition", L"InPosition", x, y);
        }
        if (!r.bursting) continue;
        if (const auto now = ours(host, ward_prefix(w.spot)); !now.empty())
            for (UObject* burst : ours(now.front(), "E33Coop_Burst")) {
                call_vec2(burst, L"SetRenderScale", L"Scale", 0.8 + 0.7 * t, 0.8 + 0.7 * t);
                call_floats(burst, L"SetRenderOpacity", L"InOpacity", {static_cast<float>(std::min(1.0, 1.6 * (1 - t)))});
            }
    }
}

// Something moves: a plate that falls, or plates that go along with an enemy in the battle screen's canvas.
bool busy()
{
    for (const auto& [spot, e] : g.by_spot) if (e.seen && (e.falling > 0 || (!e.boss && !e.bar.host))) return true;
    for (const auto& [spot, r] : g.wards) if (r.bursting || r.moves) return true;
    return false;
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
    if (g_now < g_next && !g_card.open && !busy()) return;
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
    g.hud = visible(ue::get_object(screen, L"WBP_HUD_DisplayCharacterPortraits"));
    tick_signs(screen, canvas, size);
    tick_wards(v.enemies, screen, canvas, size);
    if (v.enemies.empty() && g.by_spot.empty()) return;

    for (auto it = g.by_spot.begin(); it != g.by_spot.end();) {   // dead: its own bar goes with it
        if (std::any_of(v.enemies.begin(), v.enemies.end(), [&](const armor::Plated& p) { return p.spot == it->first; })) { ++it; continue; }
        remove_ours(canvas, prefix_of(it->first));
        it = g.by_spot.erase(it);
    }
    for (const armor::Plated& p : v.enemies) tick_enemy(p, screen, canvas, size);

    // The card: once the first turn runs and its displays are there. Never on top of one of the game's own cards or a menu.
    if (v.enemies.empty() || g_card.open || g_card.done_for == g.fight || v.turn < 1) return;
    if (!g.hud || explore::local_paused() || explore::remote_paused() || game::pause_menu_visible()) { g_card.ready_at = -1; return; }
    if (g_card.ready_at < 0) g_card.ready_at = g_now;
    if (g_now - g_card.ready_at < 1.0) return;
    g_card.done_for = g.fight;
    if (seen_at() == 0) show_card(screen, canvas, size);
}

} // namespace e33::plates_ui
