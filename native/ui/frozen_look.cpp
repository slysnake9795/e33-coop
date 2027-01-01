// Standing still: the character's animations run at speed 0 (GlobalAnimRateScale), except while a single animation (a montage: being hit, parrying, dying) plays, so that the
// fight never waits for one that doesn't end.
// The ice: only what the game itself has, changed where that works (Dan, 2026-12-31): a second, see-through surface over the body (SetOverlayMaterial), another surface in place of its
// own, its own ones in blue, effects at it, pieces of ice around its feet. Dan picked them (kFrozen, kFrost) with -e33icelooks=<file> (frost-test.ps1 "look"), a list of looks that are shown one
// after the other.
#include "frozen_look.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UObject.hpp>

#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"
#include "../sync/frost.hpp"
#include "widgets.hpp"

namespace e33::frozen_look {

using namespace RC;
using namespace RC::Unreal;

namespace {

// The looks, in the same words as a line of the trial's list (see parse). Empty: none chosen yet.
constexpr const char* kFrozen = "skin|/Game/FX/FX_Leo/Materials/MI_Ice_Eveque_Alpha.MI_Ice_Eveque_Alpha";   // Dan's pick from the trial (2026-12-31)
constexpr const char* kFrost = "effect|/Game/FX/FX_Leo/FX/ElementalFX/Ice/FX_PermeateIce.FX_PermeateIce||||0.6";   // while there is frost but no ice yet: cold wisps, slower than the game has them ("it went a little fast")
constexpr double kEach = 4, kWait = 3;     // the trial: seconds per look, and before the first

// One thing of a look.
struct Part {
    std::string kind, path;      // surface: a second surface over the body, skin: in place of the body's own, own: the body's own surfaces in another color, effect, piece: 5 of them around the feet
    bool colored = false;        // otherwise it stays as the game has it (own: icy blue)
    float color[4] = {0.16f, 0.5f, 1.0f, 1.0f};
    double size = 1, speed = 1;
    bool feet = false;           // effect: at the feet, not at the middle
};
struct Look { std::string words; std::vector<Part> parts; };

struct Mesh { UObject* mesh = nullptr; UObject* before = nullptr; double rate = 1; bool skeletal = false, hair = false; std::vector<UObject*> skins; };   // skins: its own, while others are on
struct Body { std::vector<Mesh> meshes; std::vector<UObject*> made, effects; UObject* keeper = nullptr; bool still = false, frozen = false; };
std::map<UObject*, Body> g_bodies;
double g_now = 0, g_next = 0, g_again = 0;

struct Trial { bool read = false, done = false, again = false; double since = -1, shown = 0; int at = -1; std::vector<Look> looks; std::vector<UObject*> kept; };
Trial g_trial;

std::string lower(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// "kind|path|words|r,g,b|size|speed|where", everything after the path may be left out. A line that begins with + belongs to the look before it, one with # is a remark. A piece may have a surface after its path: "mesh;surface".
std::vector<Look> parse(std::istream& in)
{
    std::vector<Look> out;
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const bool more = line[0] == '+';
        std::vector<std::string> f;
        std::istringstream s(more ? line.substr(1) : line);
        for (std::string x; std::getline(s, x, '|');) f.push_back(x);
        f.resize(7);
        Part p;
        p.kind = f[0];
        p.path = f[1];
        p.colored = std::sscanf(f[3].c_str(), "%f,%f,%f", &p.color[0], &p.color[1], &p.color[2]) == 3;
        if (!f[4].empty()) p.size = std::atof(f[4].c_str());
        if (!f[5].empty()) p.speed = std::atof(f[5].c_str());
        p.feet = f[6] == "feet";
        if (!more || out.empty()) out.push_back({f[2], {}});
        out.back().parts.push_back(p);
    }
    return out;
}

UObject* base_of(UObject* m)
{
    for (int i = 0; i < 12 && m && !ue::is_a(m, L"Material"); ++i) m = ue::get_object(m, L"Parent");
    return m && ue::is_a(m, L"Material") ? m : nullptr;
}

// What a surface lets the mod change: the names of its values of one sort, as far as it or a surface that it comes from has set them.
std::vector<std::string> names_of(UObject* surface, const wchar_t* sort)
{
    std::vector<std::string> out;
    for (UObject* m = surface; m && ue::is_a(m, L"MaterialInstance") && out.size() < 60; m = ue::get_object(m, L"Parent"))
        for (const auto& [path, name] : reflect::field(m, sort))
            if (path.ends_with(".Name") && std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
    return out;
}

bool is_color(const std::string& name)
{
    const std::string low = lower(name);
    for (const char* w : {"color", "colour", "tint", "emissive", "albedo"}) if (low.find(w) != std::string::npos) return true;
    return false;
}

// A copy of a surface for one character, with its colors set to this one. The surface itself, which others share, stays as it is.
UObject* recolored(UObject* surface, UObject* world, const float color[4], int& colors)
{
    UObject* parent = ue::is_a(surface, L"MaterialInstanceDynamic") ? ue::get_object(surface, L"Parent") : surface;   // the engine refuses a copy of a copy
    ue::Call c(ue::find_object(L"/Script/Engine.Default__KismetMaterialLibrary"), L"CreateDynamicMaterialInstance");
    if (!c || !parent) return nullptr;
    c.set_object(L"WorldContextObject", world).set_object(L"Parent", parent);
    UObject* mine = c.invoke() ? c.out_object(L"ReturnValue") : nullptr;
    if (!mine) return nullptr;
    if (parent != surface) {
        ue::Call same(mine, L"K2_CopyMaterialInstanceParameters");
        if (same) same.set_object(L"Source", surface).set_bool(L"bQuickParametersOnly", false).invoke();
    }
    for (const auto& name : names_of(surface, L"VectorParameterValues")) {
        if (!is_color(name)) continue;
        ue::Call v(mine, L"SetVectorParameterValue");
        if (!v || v.param_size(L"Value") != 4 * sizeof(float)) break;
        v.set_fname(L"ParameterName", ue::from_utf8(name).c_str()).set_raw(L"Value", color).invoke();
        ++colors;
    }
    return mine;
}

void cover(UObject* mesh, UObject* surface)
{
    ue::Call c(mesh, L"SetOverlayMaterial");
    if (c) c.set_object(L"NewOverlayMaterial", surface).invoke();
}

void put_skin(UObject* mesh, size_t i, UObject* surface)
{
    ue::Call c(mesh, L"SetMaterial");
    if (c) c.set_int(L"ElementIndex", static_cast<int64_t>(i)).set_object(L"Material", surface).invoke();
}

UObject* add_component(UObject* who, const wchar_t* cls)
{
    ue::Call c(who, L"AddComponentByClass");
    const size_t n = c.param_size(L"RelativeTransform");
    if (!c || n < 80) return nullptr;
    std::vector<double> t(n / sizeof(double), 0);   // FTransform: turn (4, the last is 1), place (3 and one unused), size (3)
    t[3] = t[8] = t[9] = t[10] = 1;
    c.set_object(L"Class", ue::find_object(cls)).set_bool(L"bManualAttachment", false).set_raw(L"RelativeTransform", t.data()).set_bool(L"bDeferredFinish", false);
    return c.invoke() ? c.out_object(L"ReturnValue") : nullptr;
}

// The body's own surfaces, remembered. An empty component holds them meanwhile: the game throws away what nothing uses any more.
void keep_skins(UObject* who, Body& b)
{
    if (b.keeper) return;
    b.keeper = add_component(who, L"/Script/Engine.StaticMeshComponent");
    if (!b.keeper) return;
    size_t held = 0;
    for (Mesh& m : b.meshes) {
        if (!ue::is_object(m.mesh)) continue;
        ue::Call count(m.mesh, L"GetNumMaterials");
        const int64_t n = count && count.invoke() ? std::min<int64_t>(count.out_int(L"ReturnValue"), 64) : 0;
        for (int64_t i = 0; i < n; ++i) {
            ue::Call get(m.mesh, L"GetMaterial");
            UObject* s = get && get.set_int(L"ElementIndex", i).invoke() ? get.out_object(L"ReturnValue") : nullptr;
            m.skins.push_back(s);
            if (s) put_skin(b.keeper, held++, s);
        }
    }
}

// Middle and half size of a character, from its own bounds.
bool bounds(UObject* who, double mid[3], double half[3])
{
    ue::Call c(who, L"GetActorBounds");
    if (!c || c.param_size(L"Origin") != 24 || c.param_size(L"BoxExtent") != 24) return false;
    c.set_bool(L"bOnlyCollidingComponents", false).set_bool(L"bIncludeFromChildActors", false);
    if (!c.invoke()) return false;
    std::memcpy(mid, c.param_ptr(L"Origin"), 24);
    std::memcpy(half, c.param_ptr(L"BoxExtent"), 24);
    return half[2] > 1;
}

void set_vec(UObject* o, const wchar_t* fn, const wchar_t* param, double x, double y, double z)
{
    ue::Call c(o, fn);
    const double v[3] = {x, y, z};
    if (c && c.param_size(param) == sizeof v) c.set_raw(param, v).invoke();
}

int show_effect(UObject* who, Body& b, UObject* system, const Part& p)
{
    ue::Call root(who, L"K2_GetRootComponent");
    UObject* at = root && root.invoke() ? root.out_object(L"ReturnValue") : nullptr;
    const bool old = ue::is_a(system, L"ParticleSystem");   // Unreal's older sort of effect
    ue::Call c(ue::find_object(old ? L"/Script/Engine.Default__GameplayStatics" : L"/Script/Niagara.Default__NiagaraFunctionLibrary"), old ? L"SpawnEmitterAttached" : L"SpawnSystemAttached");
    if (!at || !c) return 0;
    const double one[3] = {1, 1, 1};
    if (old && c.param_size(L"Scale") == sizeof one) c.set_raw(L"Scale", one);
    c.set_object(old ? L"EmitterTemplate" : L"SystemTemplate", system).set_object(L"AttachToComponent", at).set_int(L"LocationType", 2).set_bool(L"bAutoDestroy", false).set_bool(L"bAutoActivate", true);   // 2: at the same place
    UObject* made = c.invoke() ? c.out_object(L"ReturnValue") : nullptr;
    if (!made) return 0;
    b.made.push_back(made);
    b.effects.push_back(made);
    double mid[3], half[3];
    if (bounds(who, mid, half)) set_vec(made, L"K2_SetWorldLocation", L"NewLocation", mid[0], mid[1], p.feet ? mid[2] - half[2] : mid[2]);
    if (p.size != 1) set_vec(made, L"SetWorldScale3D", L"NewScale", p.size, p.size, p.size);
    if (ue::Call fast(made, L"SetCustomTimeDilation"); p.speed != 1 && fast) fast.set_real(L"Dilation", p.speed).invoke();
    int colors = 0;
    if (p.colored) for (const auto& [path, name] : reflect::field(system, L"ExposedParameters")) {
        if (!path.ends_with(".Name") || !is_color(name)) continue;
        ue::Call v(made, L"SetVariableLinearColor");
        if (v && v.param_size(L"InValue") == sizeof p.color) { v.set_fname(L"InVariableName", ue::from_utf8(name).c_str()).set_raw(L"InValue", p.color).invoke(); ++colors; }
    }
    return colors;
}

// Five of them around the feet, as high as the knee or so at size 1, each turned another way and leaning out a little.
void show_piece(UObject* who, Body& b, UObject* mesh, UObject* surface, const Part& p)
{
    double mid[3], half[3];
    ue::Call box(mesh, L"GetBounds");   // FBoxSphereBounds: middle, half size, radius
    if (!bounds(who, mid, half) || !box || !box.invoke() || box.param_size(L"ReturnValue") < 48) return;
    double size[6];
    std::memcpy(size, box.param_ptr(L"ReturnValue"), sizeof size);
    const double largest = std::max({size[3], size[4], size[5], 1.0}), fits = std::clamp(half[2] * 0.25 / largest, 0.01, 20.0) * p.size, around = std::min(std::max(half[0], half[1]), half[2]) * 0.5;
    for (int i = 0; i < 5; ++i) {
        UObject* made = add_component(who, L"/Script/Engine.StaticMeshComponent");
        if (!made) return;
        b.made.push_back(made);
        ue::Call hit(made, L"SetCollisionEnabled");
        if (hit) hit.set_int(L"NewType", 0).invoke();
        ue::Call put(made, L"SetStaticMesh");
        if (put) put.set_object(L"NewMesh", mesh).invoke();
        if (surface) put_skin(made, 0, surface);
        const double turn = 1.2566 * i + 0.5, scale = fits * (i % 2 ? 0.7 : 1.0);
        set_vec(made, L"SetWorldScale3D", L"NewScale", scale, scale, scale);
        set_vec(made, L"K2_SetWorldRotation", L"NewRotation", -12, turn * 57.2958, 0);   // pitch, yaw, roll
        set_vec(made, L"K2_SetWorldLocation", L"NewLocation", mid[0] + std::cos(turn) * around, mid[1] + std::sin(turn) * around, mid[2] - half[2] + (size[5] - size[2]) * scale * 0.9);
    }
}

// Whether a body can wear this surface. Without the mark for meshes that move, a finished game shows its gray grid instead.
bool wearable(UObject* m, bool over)
{
    UObject* base = base_of(m);
    return base && ue::get_int(base, L"MaterialDomain", 0) == 0 && ue::get_bool(base, L"bUsedWithSkeletalMesh") && (!over || ue::get_int(base, L"BlendMode", 0) >= 2);   // 0 opaque, 1 with holes
}

void undress(Body& b)
{
    for (Mesh& m : b.meshes) {
        if (!ue::is_object(m.mesh)) continue;
        cover(m.mesh, m.before);
        for (size_t i = 0; i < m.skins.size(); ++i) if (!m.skins[i] || ue::is_object(m.skins[i])) put_skin(m.mesh, i, m.skins[i]);
        m.skins.clear();
    }
    if (b.keeper) b.made.push_back(b.keeper);
    b.keeper = nullptr;
    for (UObject* o : b.made) {
        if (!ue::is_object(o)) continue;
        ue::Call c(o, L"K2_DestroyComponent");
        if (c) c.set_object(L"Object", o).invoke();
    }
    b.made.clear();
    b.effects.clear();
}

// Puts a look on a character. Returns what didn't work, empty if all did.
std::string dress(UObject* who, Body& b, const Look& look)
{
    undress(b);
    std::string bad;
    int colors = 0;
    for (const Part& p : look.parts) {
        if (p.kind == "own") {
            keep_skins(who, b);
            for (Mesh& m : b.meshes) for (size_t i = 0; i < m.skins.size() && ue::is_object(m.mesh); ++i) {
                int n = 0;
                UObject* mine = m.skins[i] ? recolored(m.skins[i], who, p.color, n) : nullptr;
                if (mine && n) put_skin(m.mesh, i, mine);
                colors += n;
            }
            if (!colors) bad += "no colors to change; ";
            continue;
        }
        const auto semi = p.path.find(';');
        UObject* o = game::load_asset(ue::from_utf8(p.path.substr(0, semi)).c_str());
        if (!o) { bad += "not found " + p.path + "; "; continue; }
        if (p.kind == "surface" || p.kind == "skin") {
            if (!wearable(o, p.kind == "surface")) {
                UObject* base = base_of(o);
                bad += "not for bodies " + p.path + " blend " + std::to_string(ue::get_int(base, L"BlendMode", -1)) + " moving " + std::to_string(ue::get_bool(base, L"bUsedWithSkeletalMesh")) + "; ";
                continue;
            }
            UObject* mine = p.colored ? recolored(o, who, p.color, colors) : o;
            if (!mine) mine = o;
            if (p.kind == "surface") { for (Mesh& m : b.meshes) if (!m.hair && ue::is_object(m.mesh)) cover(m.mesh, mine); }
            else {
                keep_skins(who, b);
                for (Mesh& m : b.meshes) for (size_t i = 0; !m.hair && i < m.skins.size() && ue::is_object(m.mesh); ++i) put_skin(m.mesh, i, mine);   // hair needs surfaces of its own sort
            }
        }
        else if (p.kind == "effect" && (ue::is_a(o, L"NiagaraSystem") || ue::is_a(o, L"ParticleSystem"))) colors += show_effect(who, b, o, p);
        else if (p.kind == "piece" && ue::is_a(o, L"StaticMesh")) show_piece(who, b, o, semi == std::string::npos ? nullptr : game::load_asset(ue::from_utf8(p.path.substr(semi + 1)).c_str()), p);
        else bad += "wrong kind " + p.kind + " " + p.path + "; ";
    }
    log().write("frozen_dress", JsonObj().add("who", game::char_class(who)).add("parts", static_cast<int64_t>(look.parts.size())).add("made", static_cast<int64_t>(b.made.size())).add("colors", colors).add("bad", bad));
    return bad;
}

const std::vector<Look>& chosen(bool frozen)
{
    static const std::vector<Look> both[2] = {[] { std::istringstream s(kFrost); return parse(s); }(), [] { std::istringstream s(kFrozen); return parse(s); }()};
    return both[frozen];
}

void look_at(UObject* who, Body& b)
{
    b.meshes.clear();
    ue::Call find(who, L"K2_GetComponentsByClass");
    if (find) { find.set_object(L"ComponentClass", ue::find_object(L"/Script/Engine.MeshComponent")); find.invoke(); }
    if (find) for (UObject* m : find.out_object_array(L"ReturnValue")) {
        if (!ue::is_object(m)) continue;
        const bool moves = ue::is_a(m, L"SkeletalMeshComponent"), hair = ue::is_a(m, L"GroomComponent");
        if (!moves && !hair && !ue::is_a(m, L"StaticMeshComponent")) continue;   // a panel on a character counts as a mesh as well
        b.meshes.push_back({m, ue::get_object(m, L"OverlayMaterial"), ue::get_double(m, L"GlobalAnimRateScale", 1), moves, hair, {}});
    }
}

void pace(const Body& b, bool still)
{
    for (const Mesh& m : b.meshes) if (m.skeletal && ue::is_object(m.mesh)) if (float* rate = ue::value_ptr<float>(m.mesh, L"GlobalAnimRateScale")) *rate = still ? 0.f : static_cast<float>(m.rate);
}

bool in_one_animation(const Body& b)
{
    for (const Mesh& m : b.meshes) {
        if (!m.skeletal || !ue::is_object(m.mesh)) continue;
        UObject* anim = ue::get_object(m.mesh, L"AnimScriptInstance");
        ue::Call c(anim, L"IsAnyMontagePlaying");
        if (anim && c && c.invoke() && c.out_bool(L"ReturnValue")) return true;
    }
    return false;
}

// From no effect to frost, from frost to ice, back out of it.
void change(UObject* who, Body& b, bool frozen)
{
    if (b.still) pace(b, false);
    b.still = false;
    undress(b);
    b.frozen = frozen;
    look_at(who, b);   // anew: a weapon may have come or gone since the frost
    const auto& looks = chosen(frozen);
    if (!looks.empty()) dress(who, b, looks.front());
    log().write("frozen_look", JsonObj().add("who", game::char_class(who)).add("on", true).add("frozen", frozen).add("meshes", static_cast<int64_t>(b.meshes.size())).add("dressed", !looks.empty())
                                        .add("still", frozen && std::any_of(b.meshes.begin(), b.meshes.end(), [](const Mesh& m) { return m.skeletal && ue::prop(m.mesh, L"GlobalAnimRateScale"); })));
}

void over(UObject* who, Body& b)
{
    if (!ue::is_object(who)) return;   // the fight is over, and its characters are gone
    if (b.still) pace(b, false);
    undress(b);
    log().write("frozen_look", JsonObj().add("who", game::char_class(who)).add("on", false));
}

// --- The trial (test only): the looks of a list, one after the other, each with its number on the screen. The list is a file of the test, so that other looks need no new build ---

// What the surfaces of a body are and let the mod change, once for each.
void log_body(UObject* who, const Body& b)
{
    std::vector<UObject*> seen;
    for (const Mesh& m : b.meshes) {
        if (!ue::is_object(m.mesh)) continue;
        ue::Call count(m.mesh, L"GetNumMaterials");
        const int64_t n = count && count.invoke() ? std::min<int64_t>(count.out_int(L"ReturnValue"), 64) : 0;
        for (int64_t i = 0; i < n; ++i) {
            ue::Call get(m.mesh, L"GetMaterial");
            UObject* s = get && get.set_int(L"ElementIndex", i).invoke() ? get.out_object(L"ReturnValue") : nullptr;
            if (!s || std::find(seen.begin(), seen.end(), s) != seen.end()) continue;
            seen.push_back(s);
            auto list = [&](const wchar_t* sort) { std::string out; for (const auto& x : names_of(s, sort)) out += x + "; "; return out; };
            UObject* from = ue::is_a(s, L"MaterialInstanceDynamic") ? ue::get_object(s, L"Parent") : s;
            log().write("ice_body", JsonObj().add("who", game::char_class(who)).add("mesh", ue::short_name(m.mesh)).add("surface", ue::full_name(from)).add("base", ue::full_name(base_of(s)))
                                             .add("colors", list(L"VectorParameterValues")).add("numbers", list(L"ScalarParameterValues")).add("pictures", list(L"TextureParameterValues")));
        }
    }
}

// Large, in the upper middle: Dan names the best one by its number.
void label(const std::string& s)
{
    using namespace widgets;
    UObject* screen = ue::get_object(game::battle_manager(), L"BattleScreenWidget");
    UObject* canvas = ue::get_object(screen, L"CanvasPanel_0");
    if (!canvas) return;
    for (UObject* w : ours(canvas, "E33Coop_IceLook_")) remove_widget(w);
    if (s.empty()) return;
    UObject* outer = tree_of(screen);
    UObject* fill = border(outer, {0, 0, 0, 0.85f}, 14, HCenter, VCenter, L"IceLook");
    UObject* words = text(outer, s, {1, 1, 1, 1}, 54, ue::get_object(ue::get_object(screen, L"WBP_HUD_BattleActionTooltip"), L"TitleText"));
    if (!fill || !words) return;
    add_child(fill, L"SetContent", words);
    UObject* slot = add_child(canvas, L"AddChildToCanvas", fill);
    if (ue::Call fit(slot, L"SetAutoSize"); slot && fit) fit.set_bool(L"InbAutoSize", true).invoke();
    call_vec2(slot, L"SetAlignment", L"InAlignment", 0.5, 0);
    call_vec2(slot, L"SetPosition", L"InPosition", 960, 150);
    call_int(fill, L"SetVisibility", L"InVisibility", kHitTestInvisible);
}

void tick_trial()
{
    Trial& t = g_trial;
    if (t.done || std::none_of(g_bodies.begin(), g_bodies.end(), [](const auto& x) { return x.second.frozen; })) return;
    if (t.since < 0) t.since = g_now;
    for (const auto& [who, b] : g_bodies) if (b.frozen && std::find(t.kept.begin(), t.kept.end(), who) == t.kept.end()) t.kept.push_back(who);
    if (g_now - t.since < kWait) return;
    if (!t.read) {
        t.read = true;
        std::ifstream in(std::filesystem::path(cmdline::arg(L"e33icelooks")));
        t.looks = parse(in);
        log().write("ice_looks", JsonObj().add("looks", static_cast<int64_t>(t.looks.size())));
        for (const auto& [who, b] : g_bodies) if (ue::is_object(who)) log_body(who, b);
    }
    if (t.at >= 0 && g_now - t.shown < kEach) {
        // An effect that is over quickly comes a second time.
        if (!t.again && g_now - t.shown >= kEach / 2) {
            t.again = true;
            for (auto& [who, b] : g_bodies) for (UObject* e : b.effects) if (ue::is_object(e)) { ue::Call c(e, L"Activate"); if (c) c.set_bool(L"bReset", true).invoke(); }
        }
        return;
    }
    ++t.at;
    t.again = false;
    const bool over = t.at >= static_cast<int>(t.looks.size());
    const Look none, &look = over ? none : t.looks[static_cast<size_t>(t.at)];
    std::string bad;
    int good = 0;
    for (auto& [who, b] : g_bodies) {
        if (!ue::is_object(who)) continue;
        if (!b.frozen) continue;
        const std::string x = over ? (undress(b), std::string()) : dress(who, b, look);
        if (x.empty() || look.parts.size() > 1) ++good;
        if (!x.empty()) bad = x;
    }
    t.shown = g_now;
    if (!over && !good) t.shown -= kEach;   // nothing to see: on to the next, the numbers stay those of the list
    label(over ? "" : std::to_string(t.at + 1) + "  " + look.words);
    log().write("ice_show", JsonObj().add("number", t.at + 1).add("of", static_cast<int64_t>(t.looks.size())).add("over", over).add("words", look.words).add("kind", over ? "" : look.parts[0].kind)
                                     .add("name", over ? "" : look.parts[0].path).add("bodies", good).add("bad", bad));
    if (over) { t.done = true; t.kept.clear(); }
}

bool trial_on() { return cmdline::test_mode() && !cmdline::arg(L"e33icelooks").empty(); }

} // namespace

bool showing() { return trial_on() && !g_trial.done && !g_bodies.empty() && game::in_battle(); }

void tick(double dt)
{
    g_now += dt;
    if (g_now < g_next) return;
    g_next = g_now + 0.05;
    static const bool on = cmdline::arg(L"e33frozenlook") != L"0", trial = trial_on();
    if (!on) return;
    const bool fight = game::in_battle();
    std::map<UObject*, bool> now;   // frozen, or only frost
    if (fight) for (const bool heroes : {false, true}) for (const frost::Mark& m : frost::marks(heroes)) if (m.frozen || (m.frost && !chosen(false).empty())) now[m.enemy] = m.frozen > 0;
    if (now.empty() && g_bodies.empty()) return;
    for (auto it = g_bodies.begin(); it != g_bodies.end();) {
        const bool kept = fight && ue::is_object(it->first) && std::find(g_trial.kept.begin(), g_trial.kept.end(), it->first) != g_trial.kept.end();
        if (kept) now[it->first] = true;
        if (now.count(it->first)) { ++it; continue; }
        over(it->first, it->second);
        it = g_bodies.erase(it);
    }
    for (const auto& [who, ice] : now) {
        const auto it = g_bodies.find(who);
        if (it == g_bodies.end() || it->second.frozen != ice) change(who, g_bodies[who], ice);
    }
    // An effect that is over starts again, as long as the character has its look.
    if (g_now >= g_again && !(trial && showing())) {
        g_again = g_now + 1;
        for (auto& [who, b] : g_bodies) for (UObject* e : b.effects) {
            if (!ue::is_object(e)) continue;
            ue::Call c(e, L"IsActive");
            if (!c || !c.invoke() || c.out_bool(L"ReturnValue")) continue;
            ue::Call start(e, L"Activate");
            if (start) start.set_bool(L"bReset", true).invoke();
        }
    }
    for (auto& [who, b] : g_bodies) {
        const bool still = b.frozen && !in_one_animation(b);
        if (still == b.still) continue;
        b.still = still;
        pace(b, still);
        log().write("frozen_still", JsonObj().add("who", game::char_class(who)).add("still", still));
    }
    if (trial) tick_trial();
}

} // namespace e33::frozen_look
