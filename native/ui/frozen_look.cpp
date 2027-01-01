// Standing still: the character's animations run at speed 0 (GlobalAnimRateScale), except while a single animation (a montage: being hit, parrying, dying) plays, so that the
// fight never waits for one that doesn't end.
// The ice: a second, see-through surface over every mesh of the character (SetOverlayMaterial, Unreal 5.1 and later). The mod can't bring a surface of its own, only use one that the
// game has and that is made for characters. Dan (2026-12-31): use the game's own assets, changed where that works. So -e33icelook=1 (frost-test.ps1 "look") goes through what the game
// has with ice in its name, each with a number on the screen: surfaces on the body, effects at it, pieces of ice around its feet (ice_show in the log). Until one is chosen (kSurface, or -e33icemat=<path>) a frozen character only stands still.
#include "frozen_look.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UAssetRegistry.hpp>
#include <Unreal/UAssetRegistryHelpers.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>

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

constexpr const wchar_t* kSurface = L"";   // none chosen yet
constexpr float kIce[4] = {0.16f, 0.5f, 1.0f, 1.0f};
constexpr double kEach = 4, kWait = 3;     // the trial: seconds per surface, and before the first
constexpr size_t kSurfaces = 9, kEffects = 10, kPieces = 6;

struct Mesh { UObject* mesh = nullptr; UObject* before = nullptr; double rate = 1; bool skeletal = false; };
struct Body { std::vector<Mesh> meshes; bool still = false; };
std::map<UObject*, Body> g_bodies;
double g_now = 0, g_next = 0;

struct Show { const char* kind; std::string path; UObject* asset; };   // kind: surface, effect, piece
struct Trial { bool looked = false, done = false; double since = -1; int at = -1; std::vector<Show> shows; std::vector<UObject*> kept, made; };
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
    return path.empty() ? nullptr : game::load_asset(path.c_str());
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

// Every asset of a class that the game's own list of assets names, loaded or not.
std::vector<std::string> assets_of(const wchar_t* package, const wchar_t* cls)
{
    std::vector<std::string> out;
    auto* registry = static_cast<UObject*>(UAssetRegistryHelpers::GetAssetRegistry().ObjectPointer);
    auto* fn = static_cast<UFunction*>(ue::find_object(L"/Script/AssetRegistry.AssetRegistry:GetAssetsByClass"));
    if (!registry || !fn) return out;
    ue::Call c(registry, fn);
    const FName name[2] = {FName(package, FNAME_Add), FName(cls, FNAME_Add)};
    auto* ap = CastField<FArrayProperty>(c.param_property(L"OutAssetData"));
    auto* sp = ap ? CastField<FStructProperty>(ap->GetInner()) : nullptr;
    if (!sp || c.param_size(L"ClassPathName") != sizeof name) return out;
    FProperty* pack = ue::struct_member(sp->GetStruct(), L"PackageName"), *own = ue::struct_member(sp->GetStruct(), L"AssetName");
    if (!pack || !own || !c.set_raw(L"ClassPathName", name).invoke()) return out;
    const auto* arr = static_cast<const FScriptArray*>(c.param_ptr(L"OutAssetData"));
    auto* data = static_cast<uint8_t*>(const_cast<void*>(static_cast<const void*>(arr->GetData())));
    for (int32 i = 0; i < arr->Num(); ++i) {
        void* d = data + static_cast<size_t>(i) * static_cast<size_t>(sp->GetSize());
        out.push_back(ue::to_utf8(pack->ContainerPtrToValuePtr<FName>(d)->ToString()) + "." + ue::to_utf8(own->ContainerPtrToValuePtr<FName>(d)->ToString()));
    }
    return out;   // the list itself stays in memory: once per test
}

// Those with ice in their name, the likeliest first.
std::vector<std::string> icy_ones(const wchar_t* package, const wchar_t* cls)
{
    const auto all = assets_of(package, cls);
    std::vector<std::pair<int, std::string>> fit;
    for (const auto& path : all) {
        const auto dot = path.rfind('.');
        const int s = 2 * likeness(path.substr(dot + 1)) + likeness(path.substr(0, dot)) / 2;
        if (s >= 50) fit.emplace_back(s, path);
    }
    std::stable_sort(fit.begin(), fit.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string names;
    std::vector<std::string> out;
    for (const auto& [s, path] : fit) {
        if (names.size() < 20000) names += std::to_string(s) + " " + path + "; ";
        out.push_back(path);
    }
    log().write("ice_assets", JsonObj().add("class", ue::to_utf8(cls)).add("all", static_cast<int64_t>(all.size())).add("icy", static_cast<int64_t>(fit.size())).add("names", names));
    return out;
}

// A surface that a body can wear as a second one: see-through, and made for meshes that move.
bool wearable(UObject* m)
{
    UObject* base = base_of(m);
    return base && ue::get_int(base, L"MaterialDomain", 0) == 0 && ue::get_int(base, L"BlendMode", 0) >= 2 && ue::get_bool(base, L"bUsedWithSkeletalMesh");   // 0 opaque, 1 with holes
}

// Loading takes a moment each, so only as many as are shown, or looked through for surfaces that fit.
void collect()
{
    auto add = [](const char* kind, const std::vector<std::string>& paths, size_t most, size_t look) {
        size_t have = 0;
        std::string bad;
        for (size_t i = 0; i < paths.size() && i < look && have < most; ++i) {
            UObject* o = game::load_asset(ue::from_utf8(paths[i]).c_str());
            if (!o || (std::string(kind) == "surface" && !wearable(o))) { bad += paths[i] + "; "; continue; }
            g_trial.shows.push_back({kind, paths[i], o});
            ++have;
        }
        if (!bad.empty()) log().write("ice_unfit", JsonObj().add("kind", kind).add("names", bad));
    };
    auto surfaces = icy_ones(L"/Script/Engine", L"MaterialInstanceConstant");
    const auto plain = icy_ones(L"/Script/Engine", L"Material");
    surfaces.insert(surfaces.begin(), plain.begin(), plain.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(plain.size(), 20)));
    add("surface", surfaces, kSurfaces, 80);
    add("effect", icy_ones(L"/Script/Niagara", L"NiagaraSystem"), kEffects, kEffects * 2);
    add("piece", icy_ones(L"/Script/Engine", L"StaticMesh"), kPieces, kPieces * 2);
    for (size_t i = 0; i < g_trial.shows.size(); ++i)
        log().write("ice_list", JsonObj().add("number", static_cast<int64_t>(i + 1)).add("kind", g_trial.shows[i].kind).add("name", g_trial.shows[i].path));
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

void show_effect(UObject* who, UObject* system)
{
    ue::Call root(who, L"K2_GetRootComponent");
    UObject* at = root && root.invoke() ? root.out_object(L"ReturnValue") : nullptr;
    ue::Call c(ue::find_object(L"/Script/Niagara.Default__NiagaraFunctionLibrary"), L"SpawnSystemAttached");
    if (!at || !c) return;
    c.set_object(L"SystemTemplate", system).set_object(L"AttachToComponent", at).set_int(L"LocationType", 2).set_bool(L"bAutoDestroy", false).set_bool(L"bAutoActivate", true);   // 2: at the same place
    if (!c.invoke()) return;
    if (UObject* made = c.out_object(L"ReturnValue")) g_trial.made.push_back(made);
}

// Three of them around the feet, as high as the knee or so.
void show_piece(UObject* who, UObject* mesh)
{
    double mid[3], half[3];
    ue::Call box(mesh, L"GetBounds");   // FBoxSphereBounds: middle, half size, radius
    if (!bounds(who, mid, half) || !box || !box.invoke() || box.param_size(L"ReturnValue") < 48) return;
    double size[6];
    std::memcpy(size, box.param_ptr(L"ReturnValue"), sizeof size);
    const double largest = std::max({size[3], size[4], size[5], 1.0}), scale = std::clamp(half[2] * 0.4 / largest, 0.02, 20.0), around = std::min(std::max(half[0], half[1]), half[2]) * 0.6;
    for (int i = 0; i < 3; ++i) {
        ue::Call c(who, L"AddComponentByClass");
        const size_t n = c.param_size(L"RelativeTransform");
        if (!c || n < 80) return;
        std::vector<double> t(n / sizeof(double), 0);   // FTransform: turn (4, the last is 1), place (3 and one unused), size (3)
        t[3] = t[8] = t[9] = t[10] = 1;
        c.set_object(L"Class", ue::find_object(L"/Script/Engine.StaticMeshComponent")).set_bool(L"bManualAttachment", false).set_raw(L"RelativeTransform", t.data()).set_bool(L"bDeferredFinish", false);
        UObject* made = c.invoke() ? c.out_object(L"ReturnValue") : nullptr;
        if (!made) return;
        g_trial.made.push_back(made);
        ue::Call hit(made, L"SetCollisionEnabled");
        if (hit) hit.set_int(L"NewType", 0).invoke();
        ue::Call put(made, L"SetStaticMesh");
        if (put) put.set_object(L"NewMesh", mesh).invoke();
        set_vec(made, L"SetWorldScale3D", L"NewScale", scale, scale, scale);
        const double turn = 2.1 * i + 0.5;
        set_vec(made, L"K2_SetWorldLocation", L"NewLocation", mid[0] + std::cos(turn) * around, mid[1] + std::sin(turn) * around, mid[2] - half[2] + (size[5] - size[2]) * scale);
    }
}

void clear_made()
{
    for (UObject* o : g_trial.made) {
        if (!ue::is_object(o)) continue;
        ue::Call c(o, L"K2_DestroyComponent");
        if (c) c.set_object(L"Object", o).invoke();
    }
    g_trial.made.clear();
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
    if (t.done || g_bodies.empty()) return;
    if (t.since < 0) t.since = g_now;
    for (const auto& [who, b] : g_bodies) if (std::find(t.kept.begin(), t.kept.end(), who) == t.kept.end()) t.kept.push_back(who);
    if (g_now - t.since < kWait) return;
    if (!t.looked) { t.looked = true; collect(); t.since = g_now; return; }   // loading takes a while
    const int at = static_cast<int>((g_now - t.since - kWait) / kEach);
    if (g_now - t.since < kWait || at == t.at) return;
    t.at = at;
    const bool over = at >= static_cast<int>(t.shows.size());
    const Show* s = over ? nullptr : &t.shows[static_cast<size_t>(at)];
    clear_made();
    const bool there = s && ue::is_object(s->asset);
    const std::string kind = s ? s->kind : "";
    int colors = 0;
    label(s ? std::to_string(at + 1) + (kind == "surface" ? "  ice on the body" : kind == "effect" ? "  ice effect" : "  ice at the feet") : "");
    for (auto& [who, b] : g_bodies) {
        if (!ue::is_object(who)) continue;
        const int n = cover_all(who, b, there && kind == "surface" ? s->asset : nullptr);
        colors = std::max(colors, n);
        if (there && kind == "effect") show_effect(who, s->asset);
        if (there && kind == "piece") show_piece(who, s->asset);
    }
    log().write("ice_show", JsonObj().add("number", at + 1).add("of", static_cast<int64_t>(t.shows.size())).add("over", over).add("kind", kind).add("name", s ? s->path : "").add("colors", colors)
                                     .add("made", static_cast<int64_t>(t.made.size())).add("bodies", static_cast<int64_t>(g_bodies.size())));
    if (over) { t.done = true; t.kept.clear(); }
}

bool trial_on() { return cmdline::test_mode() && cmdline::arg(L"e33icelook") == L"1"; }

} // namespace

bool showing() { return trial_on() && !g_trial.done && !g_bodies.empty() && game::in_battle(); }

void tick(double dt)
{
    g_now += dt;
    if (g_now < g_next) return;
    g_next = g_now + 0.05;
    static const bool on = cmdline::arg(L"e33frozenlook") != L"0", trial = trial_on();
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
