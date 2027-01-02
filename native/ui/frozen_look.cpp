// Two layers on one body, each of which comes and goes by itself: ice (frost, frozen) and lightning (shock, Overloaded). Where both would change the body's surface, ice wins.
// Standing still, only while frozen: the character's animations run at speed 0 (GlobalAnimRateScale), except while a single animation (a montage: being hit, parrying, dying) plays, so that the
// fight never waits for one that doesn't end.
// The ice: only what the game itself has, changed where that works (Dan, 2026-12-31): a second, see-through surface over the body (SetOverlayMaterial), another surface in place of its
// own, its own ones in blue, effects at it, pieces of ice around its feet. Dan picks them from a list of looks that are shown one after the other: -e33icelooks=<file> (frost-test.ps1 "look") or
// -e33shocklooks=<file> (shock-test.ps1 "look").
#include "frozen_look.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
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
#include "../sync/shock.hpp"
#include "widgets.hpp"

namespace e33::frozen_look {

using namespace RC;
using namespace RC::Unreal;

namespace {

// The looks, in the same words as a line of the trial's list (see parse). Empty: none chosen yet.
constexpr const char* kFrozen = "skin|/Game/FX/FX_Leo/Materials/MI_Ice_Eveque_Alpha.MI_Ice_Eveque_Alpha";   // Dan's pick from the trial (2026-12-31)
constexpr const char* kFrost = "effect|/Game/FX/FX_Leo/FX/ElementalFX/Ice/FX_PermeateIce.FX_PermeateIce||||0.6";   // while there is frost but no ice yet: cold wisps, slower than the game has them ("it went a little fast")
constexpr const char* kShock = "effect|/Game/FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning.FX_PermeateLightning|||||more\n";   // Dan's pick from the trial (2027-01-01)
constexpr const char* kConductive =        // the game's outline of a body, with four times the sparks (Dan liked it, 2027-01-01)
    "surface|/Game/FX/FX_Leo/Materials/M_MimeFXOverlay.M_MimeFXOverlay||1,0.8,0.15\n"
    "+effect|/Game/FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning.FX_PermeateLightning|||||4";
constexpr const char* kOverloaded =        // the lightning Eveque's bright surface and four times the sparks (look 23; Dan liked 19, the dark metal, which a Portier only looks burnt in), and one burst as it happens
    "skin|/Game/Characters/Enemies/SpringMeadows/Eveque_Boss/Alpha_Mat/MI_Eveque_Wood_Lightning_Alpha.MI_Eveque_Wood_Lightning_Alpha\n"
    "+effect|/Game/FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning.FX_PermeateLightning|||||4\n"
    "+effect|/Game/FX/FX_Leo/FX/ElementalFX/Lightning/FX_ExplosionLightning.FX_ExplosionLightning|||0.6||once";
constexpr int kSpread = 5;                 // how many of a "spread" effect
constexpr double kEach = 4, kWait = 3;     // the trial: seconds per look, and before the first

// One thing of a look.
struct Part {
    std::string kind, path;      // surface: a second surface over the body, skin: in place of the body's own, own: the body's own surfaces in another color, effect, piece: 5 of them around the feet
    bool colored = false;        // otherwise it stays as the game has it (own: icy blue). An effect can be colored only as far as its maker lets it (see knobs)
    float color[4] = {0.16f, 0.5f, 1.0f, 1.0f};
    double size = 1, speed = 1;
    bool feet = false;           // effect: at the feet, not at the middle
    bool spread = false;         // effect: several of them all over the body, each one somewhere else whenever it starts again
    bool more = false;           // effect: several of them on a large body, where one looks thin
    int count = 1;               // effect: so many of them, a number in the same place; still more on a large body
    bool once = false;           // effect: only as the look begins
};
struct Look { std::string words; std::vector<Part> parts; };
enum Kind { Ice, Lightning, Kinds };   // a layer's state: 0 nothing, Ice 1 frost 2 frozen, Lightning 1 shock 2 Overloaded 3 Conductive Shock

struct Mesh { UObject* mesh = nullptr; UObject* before = nullptr; float rate = 1; bool skeletal = false, hair = false; std::vector<UObject*> skins; };   // skins: its own, while others are on
struct Effect { UObject* what = nullptr; bool spread = false, once = false; };
struct Layer { int state = 0; const Look* look = nullptr; std::vector<UObject*> made; std::vector<Effect> effects; };
struct Body { std::vector<Mesh> meshes; std::array<Layer, Kinds> layers; UObject* keeper = nullptr; bool still = false; bool frozen() const { return layers[Ice].state == 2; } };
std::map<UObject*, Body> g_bodies;
double g_now = 0, g_next = 0, g_again = 0, g_spread = 0;

struct Trial { bool read = false, done = false; double since = -1, shown = 0; int at = -1; std::vector<Look> looks; std::vector<UObject*> kept; };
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
        p.spread = f[6] == "spread";
        p.more = f[6] == "more";
        p.once = f[6] == "once";
        p.count = std::clamp(std::atoi(f[6].c_str()), 1, 8);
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

double capsule(UObject* who, const wchar_t* fn)
{
    ue::Call c(ue::get_object(who, L"CapsuleComponent"), fn);
    const double v = c && c.invoke() ? c.out_double(L"ReturnValue", 0) : 0;
    return v > 1 && v < 5000 ? v : 0;
}

// Middle and half size of a character. A hero's from its capsule, an enemy's from its main mesh: all of them have a person's capsule, even a Portier (build 224). The bounds of the whole actor
// count its weapon and every effect on it, so that what was put at their middle stood beside the body (build 221).
bool bounds(UObject* who, double mid[3], double half[3])
{
    if (!game::is_player(who)) {
        ue::Call c(ue::find_object(L"/Script/Engine.Default__KismetSystemLibrary"), L"GetComponentBounds");
        UObject* mesh = ue::get_object(who, L"Mesh");
        if (c && mesh && c.param_size(L"Origin") == 24 && c.param_size(L"BoxExtent") == 24 && c.set_object(L"Component", mesh).invoke()) {
            std::memcpy(mid, c.param_ptr(L"Origin"), 24);
            std::memcpy(half, c.param_ptr(L"BoxExtent"), 24);
            if (half[2] > 1) return true;
        }
    }
    const double r = capsule(who, L"GetScaledCapsuleRadius"), h = capsule(who, L"GetScaledCapsuleHalfHeight");
    if (r && h && game::location(who, mid)) { half[0] = half[1] = r; half[2] = h; return true; }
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

// Somewhere on the body. Random numbers of its own: the game's must stay alike on both PCs.
void put_anywhere(UObject* who, UObject* effect)
{
    static std::minstd_rand dice(1);
    std::uniform_real_distribution<double> any(-1, 1);
    double mid[3], half[3];
    if (!bounds(who, mid, half)) return;
    const double wide = std::min({half[0], half[1], half[2]}) * 0.6;
    const double x = any(dice), y = any(dice), z = any(dice);
    set_vec(effect, L"K2_SetWorldLocation", L"NewLocation", mid[0] + x * wide, mid[1] + y * wide, mid[2] + z * half[2] * 0.75);
}

// How many of an effect a body needs to look as full of it as a hero does with one.
int fill(UObject* who)
{
    double mid[3], half[3];
    if (game::is_player(who) || !bounds(who, mid, half)) return 1;
    return std::clamp(static_cast<int>(std::lround(std::max(half[0], half[1]) * half[2] / (60.0 * 95.0))), 1, 4);   // about a hero's, in cm
}

// What an effect lets the mod change, by name ("User.Color"), and the value that it has in the game where that is a single number (0: none, or something else). Only its list of names and
// the numbers behind them are read, the rest of that structure is the engine's own business.
struct Knob { std::string name; float value = 0; };
const std::vector<Knob>& knobs(UObject* system)
{
    static std::map<std::string, std::vector<Knob>> known;
    const std::string name = ue::full_name(system);
    if (const auto it = known.find(name); it != known.end()) return it->second;
    std::vector<Knob>& out = known[name];
    auto* store = CastField<FStructProperty>(system->GetPropertyByNameInChain(L"ExposedParameters"));
    FProperty *list = nullptr, *numbers = nullptr;   // it belongs to the structure that this one comes from, which ue::struct_member doesn't look through
    if (store) for (FProperty* p : TFieldRange<FProperty>(store->GetStruct(), EFieldIterationFlags::IncludeSuper)) {
        if (p->GetName() == L"SortedParameterOffsets") list = p;
        if (p->GetName() == L"ParameterData") numbers = p;
    }
    if (!list) { log().write("look_effect", JsonObj().add("name", name).add("knobs", "").add("bad", store ? "no list" : "no parameters")); return out; }
    reflect::Leaves all;
    void* in = store->ContainerPtrToValuePtr<void>(system);
    reflect::flatten(list, list->ContainerPtrToValuePtr<void>(in), "", all);
    struct Bytes { const uint8_t* data; int32_t count, room; } bytes{};   // an array of bytes
    if (numbers && numbers->GetSize() == sizeof bytes) std::memcpy(&bytes, numbers->ContainerPtrToValuePtr<void>(in), sizeof bytes);
    std::map<std::string, int> starts;   // by the entry in the list: where its value begins
    for (const auto& [path, value] : all) if (path.ends_with(".Offset")) starts[path.substr(0, path.size() - 7)] = std::atoi(value.c_str());
    std::string line;
    for (const auto& [path, value] : all) {
        if (!path.ends_with(".Name")) continue;
        Knob k{value};
        if (const auto at = starts.find(path.substr(0, path.size() - 5)); at != starts.end() && bytes.data && at->second >= 0) {
            int end = bytes.count;
            for (const auto& [entry, start] : starts) if (start > at->second && start % 4 == 0) end = std::min(end, start);
            float x = 0;
            if (end - at->second == 4) std::memcpy(&x, bytes.data + at->second, 4);   // a single number takes four bytes up to the next one
            if (std::isfinite(x) && x > 0.0001f && x < 1e6f) k.value = x;
        }
        line += value + (k.value ? "=" + std::to_string(k.value) : "") + "; ";
        out.push_back(k);
    }
    log().write("look_effect", JsonObj().add("name", name).add("knobs", line));
    return out;
}

int show_effect(UObject* who, Layer& l, UObject* system, const Part& p)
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
    l.made.push_back(made);
    l.effects.push_back({made, p.spread, p.once});
    double mid[3], half[3];
    if (p.spread) put_anywhere(who, made);
    else if (bounds(who, mid, half)) set_vec(made, L"K2_SetWorldLocation", L"NewLocation", mid[0], mid[1], p.feet ? mid[2] - half[2] : mid[2]);
    if (p.size != 1) set_vec(made, L"SetWorldScale3D", L"NewScale", p.size, p.size, p.size);
    if (ue::Call fast(made, L"SetCustomTimeDilation"); p.speed != 1 && fast) fast.set_real(L"Dilation", p.speed).invoke();
    int colors = 0;
    if (!old && p.colored) for (const auto& [name, value] : knobs(system)) {
        if (!is_color(name)) continue;
        ue::Call v(made, L"SetVariableLinearColor");
        if (v && v.param_size(L"InValue") == sizeof p.color) { v.set_fname(L"InVariableName", ue::from_utf8(name).c_str()).set_raw(L"InValue", p.color).invoke(); ++colors; }
    }
    // On a large enemy a hero's sparks are specks (Portier, build 225): as much larger as it is taller, and more of them.
    if (!old && (p.more || p.count > 1) && !game::is_player(who) && bounds(who, mid, half)) {
        const double tall = std::clamp(half[2] / 95, 1.0, 3.0);
        std::string set;
        if (tall > 1.1) for (const auto& [name, value] : knobs(system)) {
            const bool size = name.ends_with("Size"), rate = name.ends_with("SpawnRate");
            ue::Call v(made, L"SetVariableFloat");
            if (!value || !(size || rate) || !v || v.param_size(L"InValue") != 4) continue;
            const float more = static_cast<float>(value * (size ? tall : std::min(tall, 2.0)));
            v.set_fname(L"InVariableName", ue::from_utf8(name).c_str()).set_raw(L"InValue", &more).invoke();
            set += name + "=" + std::to_string(more) + "; ";
        }
        if (l.made.size() == 1) log().write("look_larger", JsonObj().add("who", game::char_class(who)).add("tall", tall).add("set", set));
    }
    return colors;
}

// Five of them around the feet, as high as the knee or so at size 1, each turned another way and leaning out a little.
void show_piece(UObject* who, Layer& l, UObject* mesh, UObject* surface, const Part& p)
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
        l.made.push_back(made);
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

void destroy(UObject* o)
{
    if (!ue::is_object(o)) return;
    ue::Call c(o, L"K2_DestroyComponent");
    if (c) c.set_object(L"Object", o).invoke();
}

// The body's own surfaces again.
void skins_off(Body& b)
{
    for (Mesh& m : b.meshes) {
        if (!ue::is_object(m.mesh)) continue;
        cover(m.mesh, m.before);
        for (size_t i = 0; i < m.skins.size(); ++i) if (!m.skins[i] || ue::is_object(m.skins[i])) put_skin(m.mesh, i, m.skins[i]);
        m.skins.clear();
    }
    if (b.keeper) destroy(b.keeper);
    b.keeper = nullptr;
}

void clear(Layer& l)
{
    for (UObject* o : l.made) destroy(o);
    l.made.clear();
    l.effects.clear();
    l.look = nullptr;
}

bool on_skin(const Part& p) { return p.kind == "own" || p.kind == "surface" || p.kind == "skin"; }
bool on_skin(const Look* look) { return look && std::any_of(look->parts.begin(), look->parts.end(), [](const Part& p) { return on_skin(p); }); }

bool trial_on() { return cmdline::test_mode() && (!cmdline::arg(L"e33icelooks").empty() || !cmdline::arg(L"e33shocklooks").empty()); }

UObject* load(const std::string& path, std::string& bad)
{
    UObject* o = game::load_asset(ue::from_utf8(path).c_str());
    if (!o) bad += "not found " + path + "; ";
    return o;
}

// What a look does to the body's surface. Returns how many colors it changed.
int skin_on(UObject* who, Body& b, const Part& p, std::string& bad)
{
    int colors = 0;
    if (p.kind == "own") {
        keep_skins(who, b);
        for (Mesh& m : b.meshes) for (size_t i = 0; i < m.skins.size() && ue::is_object(m.mesh); ++i) {
            int n = 0;
            UObject* mine = m.skins[i] ? recolored(m.skins[i], who, p.color, n) : nullptr;
            if (mine && n) put_skin(m.mesh, i, mine);
            colors += n;
        }
        if (!colors) bad += "no colors to change; ";
        return colors;
    }
    UObject* o = load(p.path, bad);
    if (!o) return 0;
    if (!wearable(o, p.kind == "surface")) {
        UObject* base = base_of(o);
        bad += "not for bodies " + p.path + " blend " + std::to_string(ue::get_int(base, L"BlendMode", -1)) + " moving " + std::to_string(ue::get_bool(base, L"bUsedWithSkeletalMesh")) + "; ";
        return 0;
    }
    UObject* mine = p.colored ? recolored(o, who, p.color, colors) : o;
    if (!mine) mine = o;
    if (p.kind == "surface") { for (Mesh& m : b.meshes) if (!m.hair && ue::is_object(m.mesh)) cover(m.mesh, mine); }
    else {
        keep_skins(who, b);
        for (Mesh& m : b.meshes) for (size_t i = 0; !m.hair && i < m.skins.size() && ue::is_object(m.mesh); ++i) put_skin(m.mesh, i, mine);   // hair needs surfaces of its own sort
    }
    return colors;
}

void look_at(UObject* who, Body& b);
void pace(const Body& b, bool still);

// Puts a look on one layer of a character, none: takes it off. The other layer stays. Returns what didn't work, empty if all did.
std::string dress(UObject* who, Body& b, Kind kind, const Look* look)
{
    Layer& l = b.layers[kind];
    const bool skins = on_skin(l.look) || on_skin(look);
    std::string bad;
    int colors = 0;
    clear(l);
    l.look = look;
    if (skins || b.meshes.empty()) {
        if (b.still) pace(b, false);
        b.still = false;
        skins_off(b);
        look_at(who, b);   // anew: a weapon may have come or gone since
        for (const Kind k : {Lightning, Ice}) if (const Look* x = b.layers[k].look) for (const Part& p : x->parts) if (on_skin(p)) colors += skin_on(who, b, p, bad);
    }
    if (!look) return bad;
    for (const Part& p : look->parts) {
        if (on_skin(p)) continue;
        const auto semi = p.path.find(';');
        UObject* o = load(p.path.substr(0, semi), bad);
        if (!o) continue;
        if (trial_on() && ue::is_a(o, L"NiagaraSystem")) knobs(o);   // into the log, for the next time that one is to be changed
        if (p.kind == "effect" && (ue::is_a(o, L"NiagaraSystem") || ue::is_a(o, L"ParticleSystem"))) for (int i = 0, n = p.spread ? kSpread : p.more ? fill(who) : p.count > 1 ? std::min(p.count * fill(who), 10) : 1; i < n; ++i) colors += show_effect(who, l, o, p);
        else if (p.kind == "piece" && ue::is_a(o, L"StaticMesh")) show_piece(who, l, o, semi == std::string::npos ? nullptr : game::load_asset(ue::from_utf8(p.path.substr(semi + 1)).c_str()), p);
        else bad += "wrong kind " + p.kind + " " + p.path + "; ";
    }
    double mid[3], half[3] = {0, 0, 0};
    bounds(who, mid, half);
    log().write("frozen_dress", JsonObj().add("wide", half[0]).add("high", half[2]).add("who", game::char_class(who)).add("kind", kind == Ice ? "ice" : "lightning").add("parts", static_cast<int64_t>(look->parts.size()))
                                         .add("made", static_cast<int64_t>(l.made.size())).add("colors", colors).add("bad", bad));
    return bad;
}

// The look that belongs to a state, null if none is chosen.
const Look* chosen(Kind kind, int state)
{
    static const auto read = [](const char* words) { std::istringstream s(words); return parse(s); };
    static const std::vector<Look> all[Kinds][3] = {{read(kFrost), read(kFrozen), {}}, {read(kShock), read(kOverloaded), read(kConductive)}};
    return state < 1 || state > 3 || all[kind][state - 1].empty() ? nullptr : &all[kind][state - 1].front();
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
        // A float: read as a double it gave a wrong number, most likely about 0: a thawed body stayed in one pose and its next attack never ended (build 268).
        const float* rate = moves ? ue::value_ptr<float>(m, L"GlobalAnimRateScale") : nullptr;
        b.meshes.push_back({m, ue::get_object(m, L"OverlayMaterial"), rate ? *rate : 1.f, moves, hair, {}});
    }
}

void pace(const Body& b, bool still)
{
    for (const Mesh& m : b.meshes) if (m.skeletal && ue::is_object(m.mesh)) if (float* rate = ue::value_ptr<float>(m.mesh, L"GlobalAnimRateScale")) *rate = still ? 0.f : m.rate;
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

// From no effect to frost or shock, from there to ice or Overloaded, back out of it.
void change(UObject* who, Body& b, Kind kind, int state)
{
    b.layers[kind].state = state;
    const Look* look = chosen(kind, state);
    dress(who, b, kind, look);
    JsonObj o;
    o.add("who", game::char_class(who)).add("on", state > 0).add("meshes", static_cast<int64_t>(b.meshes.size())).add("dressed", look != nullptr);
    if (kind == Lightning) o.add("overloaded", state == 2).add("conductive", state == 3);
    else o.add("frozen", state == 2).add("still", state == 2 && std::any_of(b.meshes.begin(), b.meshes.end(), [](const Mesh& m) { return m.skeletal && ue::prop(m.mesh, L"GlobalAnimRateScale"); }));
    log().write(kind == Ice ? "frozen_look" : "shock_look", o);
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
            log().write("look_body", JsonObj().add("who", game::char_class(who)).add("mesh", ue::short_name(m.mesh)).add("surface", ue::full_name(from)).add("base", ue::full_name(base_of(s)))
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

// The layer that the trial is about, and its list.
Kind trial_kind() { return cmdline::arg(L"e33shocklooks").empty() ? Ice : Lightning; }
bool in_trial(const Body& b) { const int state = b.layers[trial_kind()].state; return trial_kind() == Ice ? state == 2 : state > 0; }

void tick_trial()
{
    Trial& t = g_trial;
    if (t.done || std::none_of(g_bodies.begin(), g_bodies.end(), [](const auto& x) { return in_trial(x.second); })) return;
    const Kind kind = trial_kind();
    if (t.since < 0) t.since = g_now;
    for (const auto& [who, b] : g_bodies) if (in_trial(b) && std::find(t.kept.begin(), t.kept.end(), who) == t.kept.end()) t.kept.push_back(who);
    if (g_now - t.since < kWait) return;
    if (!t.read) {
        t.read = true;
        std::ifstream in(std::filesystem::path(cmdline::arg(kind == Ice ? L"e33icelooks" : L"e33shocklooks")));
        t.looks = parse(in);
        log().write("looks_read", JsonObj().add("looks", static_cast<int64_t>(t.looks.size())));
        for (const auto& [who, b] : g_bodies) if (ue::is_object(who)) log_body(who, b);
    }
    if (t.at >= 0 && g_now - t.shown < kEach) return;
    if (++t.at == 0 && !cmdline::arg(L"e33lookfirst").empty()) t.at = std::max(0, std::atoi(ue::to_utf8(cmdline::arg(L"e33lookfirst")).c_str()) - 1);   // from that number on
    const bool over = t.at >= static_cast<int>(t.looks.size());
    const Look* look = over ? nullptr : &t.looks[static_cast<size_t>(t.at)];
    std::string bad;
    int good = 0;
    for (auto& [who, b] : g_bodies) {
        if (!ue::is_object(who) || !in_trial(b)) continue;
        const std::string x = dress(who, b, kind, over ? chosen(kind, b.layers[kind].state) : look);
        if (x.empty() || (look && look->parts.size() > 1)) ++good;
        if (!x.empty()) bad = x;
    }
    t.shown = g_now;
    if (!over && !good) t.shown -= kEach;   // nothing to see: on to the next, the numbers stay those of the list
    label(over ? "" : std::to_string(t.at + 1) + "  " + look->words);
    log().write("look_show", JsonObj().add("number", t.at + 1).add("of", static_cast<int64_t>(t.looks.size())).add("over", over).add("words", over ? "" : look->words).add("kind", over ? "" : look->parts[0].kind)
                                      .add("name", over ? "" : look->parts[0].path).add("bodies", good).add("bad", bad));
    if (over) { t.done = true; t.kept.clear(); }
}


} // namespace

bool showing() { return trial_on() && g_trial.since >= 0 && !g_trial.done && game::in_battle(); }

void tick(double dt)
{
    g_now += dt;
    if (g_now < g_next) return;
    g_next = g_now + 0.05;
    static const bool on = cmdline::arg(L"e33frozenlook") != L"0", trial = trial_on();
    if (!on) return;
    const bool fight = game::in_battle();
    std::map<UObject*, std::array<int, Kinds>> now;   // the states of its layers. One without a look counts only where it does something else: a frozen one stands still, and the trial needs its bodies
    if (fight) for (const bool heroes : {false, true}) {
        for (const frost::Mark& m : frost::marks(heroes)) if (const int state = m.frozen ? 2 : m.frost ? 1 : 0; state == 2 || chosen(Ice, state)) now[m.enemy][Ice] = state;
        for (const shock::Mark& m : shock::marks(heroes)) if (const int state = m.over ? 2 : !m.stacks ? 0 : m.conductive ? 3 : 1; state && (trial || chosen(Lightning, state))) now[m.who][Lightning] = state;
    }
    if (now.empty() && g_bodies.empty()) return;
    if (fight) for (UObject* who : g_trial.kept) if (const auto b = g_bodies.find(who); b != g_bodies.end() && ue::is_object(who)) now[who][trial_kind()] = b->second.layers[trial_kind()].state;   // as it was until the trial is over
    for (auto it = g_bodies.begin(); it != g_bodies.end();) {
        if (!ue::is_object(it->first)) { it = g_bodies.erase(it); continue; }   // the fight is over, and its characters are gone
        now.try_emplace(it->first);   // new ones are made of zeros: nothing on it any more
        ++it;
    }
    for (const auto& [who, states] : now) {
        Body& b = g_bodies[who];
        for (const Kind kind : {Ice, Lightning}) if (b.layers[kind].state != states[kind]) change(who, b, kind, states[kind]);
        if (states[Ice] || states[Lightning]) continue;
        if (b.still) {
            pace(b, false);
            double slowest = 99;   // read back from the body
            for (const Mesh& m : b.meshes) if (m.skeletal && ue::is_object(m.mesh)) if (const float* rate = ue::value_ptr<float>(m.mesh, L"GlobalAnimRateScale")) slowest = std::min<double>(slowest, *rate);
            log().write("frozen_still", JsonObj().add("who", game::char_class(who)).add("still", false).add("speed", slowest));
        }
        g_bodies.erase(who);
    }
    // An effect that is over starts again, as long as the character has its look. Those all over the body one at a time, or they would all flash at once.
    const bool again = g_now >= g_again, spread = g_now >= g_spread;
    if (again) g_again = g_now + 1;
    if (spread) g_spread = g_now + 0.15;
    if (again || spread) for (auto& [who, b] : g_bodies) for (Layer& l : b.layers) {
        bool one = false;
        for (const Effect& e : l.effects) {
            if (e.once || !(e.spread ? spread && !one : again) || !ue::is_object(e.what)) continue;
            ue::Call c(e.what, L"IsActive");
            if (!c || !c.invoke() || c.out_bool(L"ReturnValue")) continue;
            if (e.spread) { put_anywhere(who, e.what); one = true; }
            ue::Call start(e.what, L"Activate");
            if (start) start.set_bool(L"bReset", true).invoke();
        }
    }
    for (auto& [who, b] : g_bodies) {
        const bool still = b.frozen() && !in_one_animation(b);
        if (still == b.still) continue;
        b.still = still;
        pace(b, still);
        log().write("frozen_still", JsonObj().add("who", game::char_class(who)).add("still", still));
    }
    if (trial) tick_trial();
}

} // namespace e33::frozen_look
