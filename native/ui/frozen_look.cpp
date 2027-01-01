// Standing still: the character's animations run at speed 0 (GlobalAnimRateScale), except while a single animation (a montage: being hit, parrying, dying) plays, so that the
// fight never waits for one that doesn't end.
// The ice: a second, see-through surface over every mesh of the character (SetOverlayMaterial, Unreal 5.1 and later). The mod can't bring a surface of its own, only use one that the
// game has loaded and that is made for characters. Which one looks like ice is found out with -e33icelook=1 (frost-test.ps1 "look"): it shows the likely ones in turn and the log
// names each (ice_surface). Until one is chosen (kSurface, or -e33icemat=<path>) a frozen character only stands still.
#include "frozen_look.hpp"

#include <algorithm>
#include <cwctype>
#include <map>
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

namespace e33::frozen_look {

using namespace RC;
using namespace RC::Unreal;

namespace {

constexpr const wchar_t* kSurface = L"";   // none chosen yet
constexpr float kIce[4] = {0.16f, 0.5f, 1.0f, 1.0f};
constexpr double kEach = 4, kWait = 3;     // the trial: seconds per surface, and before the first
constexpr size_t kTried = 10;

struct Mesh { UObject* mesh = nullptr; UObject* before = nullptr; double rate = 1; bool skeletal = false; };
struct Body { std::vector<Mesh> meshes; bool still = false; };
std::map<UObject*, Body> g_bodies;
double g_now = 0, g_next = 0;

struct Trial { bool looked = false, done = false; double since = -1; int at = -1; std::vector<UObject*> surfaces; std::vector<UObject*> kept; };
Trial g_trial;

std::string lower(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

UObject* base_of(UObject* m)
{
    for (int i = 0; i < 12 && m && !ue::is_a(m, L"Material"); ++i) m = ue::get_object(m, L"Parent");
    return m && ue::is_a(m, L"Material") ? m : nullptr;
}

// A surface of the character's own shape in an icy color, as far as the surface lets its colors be changed.
UObject* icy(UObject* surface, UObject* world, int* colors)
{
    ue::Call c(ue::find_object(L"/Script/Engine.Default__KismetMaterialLibrary"), L"CreateDynamicMaterialInstance");
    if (!c) return surface;
    c.set_object(L"WorldContextObject", world).set_object(L"Parent", surface);
    UObject* mine = c.invoke() ? c.out_object(L"ReturnValue") : nullptr;
    if (!mine) return surface;
    std::vector<std::string> done;
    for (UObject* m = surface; m && ue::is_a(m, L"MaterialInstance") && done.size() < 40; m = ue::get_object(m, L"Parent"))
        for (const auto& [path, name] : reflect::field(m, L"VectorParameterValues")) {
            const std::string low = lower(name);
            if (path.size() < 5 || path.substr(path.size() - 5) != ".Name" || std::find(done.begin(), done.end(), name) != done.end()) continue;
            if (low.find("color") == std::string::npos && low.find("colour") == std::string::npos && low.find("tint") == std::string::npos && low.find("emissive") == std::string::npos) continue;
            done.push_back(name);
            ue::Call v(mine, L"SetVectorParameterValue");
            if (v && v.param_size(L"Value") == sizeof kIce) v.set_fname(L"ParameterName", ue::from_utf8(name).c_str()).set_raw(L"Value", kIce).invoke();
        }
    if (colors) *colors = static_cast<int>(done.size());
    return mine;
}

void cover(UObject* mesh, UObject* surface)
{
    ue::Call c(mesh, L"SetOverlayMaterial");
    if (c) c.set_object(L"NewOverlayMaterial", surface).invoke();
}

// The surface is made once for the whole character.
int cover_all(UObject* who, Body& b, UObject* surface)
{
    int colors = 0;
    UObject* mine = surface ? icy(surface, who, &colors) : nullptr;
    for (const Mesh& m : b.meshes) if (ue::is_object(m.mesh)) cover(m.mesh, mine ? mine : m.before);
    return colors;
}

UObject* chosen()
{
    static const std::wstring path = [] { const std::wstring a = cmdline::arg(L"e33icemat"); return a.empty() ? std::wstring(kSurface) : a; }();
    return path.empty() ? nullptr : ue::find_object(path.c_str());
}

void freeze(UObject* who)
{
    Body& b = g_bodies[who];
    ue::Call find(who, L"K2_GetComponentsByClass");
    if (find) { find.set_object(L"ComponentClass", ue::find_object(L"/Script/Engine.MeshComponent")); find.invoke(); }
    if (find) for (UObject* m : find.out_object_array(L"ReturnValue")) {
        if (!ue::is_object(m)) continue;
        b.meshes.push_back({m, ue::get_object(m, L"OverlayMaterial"), ue::get_double(m, L"GlobalAnimRateScale", 1), ue::is_a(m, L"SkeletalMeshComponent")});
    }
    UObject* surface = chosen();
    const int colors = surface ? cover_all(who, b, surface) : 0;
    log().write("frozen_look", JsonObj().add("who", game::char_class(who)).add("on", true).add("meshes", static_cast<int64_t>(b.meshes.size())).add("surface", ue::full_name(surface)).add("colors", colors)
                                        .add("still", std::any_of(b.meshes.begin(), b.meshes.end(), [](const Mesh& m) { return m.skeletal && ue::prop(m.mesh, L"GlobalAnimRateScale"); })));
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

void thaw(UObject* who, Body& b)
{
    if (!ue::is_object(who)) return;   // the fight is over, and its characters are gone
    pace(b, false);
    for (const Mesh& m : b.meshes) if (ue::is_object(m.mesh)) cover(m.mesh, m.before);
    log().write("frozen_look", JsonObj().add("who", game::char_class(who)).add("on", false));
}

// --- The trial (test only) ---

int likeness(const std::string& name)
{
    int s = 0;
    const std::string low = lower(name);
    const std::pair<const char*, int> words[] = {{"ice", 60}, {"icy", 60}, {"frost", 100}, {"froz", 100}, {"freez", 100}, {"snow", 40}, {"crystal", 50}, {"glass", 30}, {"overlay", 50}, {"fresnel", 40},
                                                 {"shield", 20}, {"rim", 10}, {"ghost", 25}, {"hologram", 25}, {"body", 10}, {"character", 10}};
    for (const auto& [w, n] : words) {
        const auto at = low.find(w);
        if (at == std::string::npos) continue;
        if (std::string(w) == "ice" && at > 0 && std::isalpha(static_cast<unsigned char>(low[at - 1])) && !std::isupper(static_cast<unsigned char>(name[at]))) continue;   // "dice", "device"
        s += n;
    }
    return s;
}

// The only search through all surfaces that the game has loaded: once per test fight, and a second time at its end for the names.
std::vector<UObject*> see_through(const char* when)
{
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(STR("MaterialInterface"), all);
    std::vector<std::pair<int, UObject*>> fit;
    int clear = 0;
    for (UObject* m : all) {
        if (!m || ue::is_a(m, L"MaterialInstanceDynamic")) continue;
        UObject* base = base_of(m);
        const int64_t blend = base ? ue::get_int(base, L"BlendMode", 0) : 0;
        if (!base || ue::get_int(base, L"MaterialDomain", 0) != 0 || blend < 2) continue;   // 0 opaque, 1 with holes
        ++clear;
        if (!ue::get_bool(base, L"bUsedWithSkeletalMesh")) continue;
        fit.emplace_back(likeness(ue::short_name(m) + " " + ue::short_name(base)), m);
    }
    std::stable_sort(fit.begin(), fit.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string names;
    for (const auto& [s, m] : fit) if (names.size() < 12000) names += std::to_string(s) + " " + ue::full_name(m) + " < " + ue::short_name(base_of(m)) + "; ";
    log().write("ice_surfaces", JsonObj().add("when", when).add("loaded", static_cast<int64_t>(all.size())).add("see_through", clear).add("for_bodies", static_cast<int64_t>(fit.size())).add("names", names));
    std::vector<UObject*> out;
    for (const auto& [s, m] : fit) if (out.size() < kTried) out.push_back(m);
    return out;
}

void tick_trial()
{
    Trial& t = g_trial;
    if (t.done || g_bodies.empty()) return;
    if (t.since < 0) t.since = g_now;
    for (const auto& [who, b] : g_bodies) if (std::find(t.kept.begin(), t.kept.end(), who) == t.kept.end()) t.kept.push_back(who);
    if (g_now - t.since < kWait) return;
    if (!t.looked) { t.looked = true; t.surfaces = see_through("frozen"); }
    const int at = static_cast<int>((g_now - t.since - kWait) / kEach);
    if (at == t.at) return;
    t.at = at;
    const bool over = at >= static_cast<int>(t.surfaces.size());
    UObject* s = over ? nullptr : t.surfaces[static_cast<size_t>(at)];
    if (s && !ue::is_object(s)) s = nullptr;
    int colors = 0;
    for (auto& [who, b] : g_bodies) if (ue::is_object(who)) colors = cover_all(who, b, s);
    log().write("ice_surface", JsonObj().add("number", at + 1).add("of", static_cast<int64_t>(t.surfaces.size())).add("over", over).add("name", ue::full_name(s)).add("colors", colors).add("bodies", static_cast<int64_t>(g_bodies.size())));
    if (over) { t.done = true; t.kept.clear(); }
}

} // namespace

void tick(double dt)
{
    g_now += dt;
    if (g_now < g_next) return;
    g_next = g_now + 0.05;
    static const bool on = cmdline::arg(L"e33frozenlook") != L"0", trial = cmdline::test_mode() && cmdline::arg(L"e33icelook") == L"1";
    if (!on) return;
    std::vector<UObject*> now;
    if (game::in_battle()) now = frost::frozen();
    if (now.empty() && g_bodies.empty()) return;
    const bool fight = game::in_battle();
    for (auto it = g_bodies.begin(); it != g_bodies.end();) {
        const bool kept = fight && ue::is_object(it->first) && std::find(g_trial.kept.begin(), g_trial.kept.end(), it->first) != g_trial.kept.end();
        if (kept || std::find(now.begin(), now.end(), it->first) != now.end()) { ++it; continue; }
        thaw(it->first, it->second);
        it = g_bodies.erase(it);
    }
    for (UObject* who : now) if (!g_bodies.count(who)) freeze(who);
    for (auto& [who, b] : g_bodies) {
        const bool still = !in_one_animation(b);
        if (still == b.still) continue;
        b.still = still;
        pace(b, still);
        log().write("frozen_still", JsonObj().add("who", game::char_class(who)).add("still", still));
    }
    if (trial) tick_trial();
}

} // namespace e33::frozen_look
