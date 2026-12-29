// Four heroes in a fight. The game has a limit of three in several places:
//  - the battle manager refuses a fourth hero and has three spots to give: two constants in the bytecode, raised to four;
//  - the party (a variable of the characters manager) and the team menu (two constants too);
//  - the arenas have three places: the fourth is put past the end of the line that the other three form;
//  - the overview camera is framed for three: moved to the middle of the four and back;
//  - so are the cameras of the enemies' attacks (each attack brings its own): opened wider when they show the other three but not the fourth;
//  - the group counter's sequence has three actors that carry the heroes to the enemy: the fourth rides along with one of them, next to it.
// If a constant isn't where it is expected (game update, another mod that changes the party size), nothing is touched and the game keeps three.
#include "four.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Windows.h>

using namespace RC;
using namespace RC::Unreal;

namespace e33::four {

namespace {

constexpr int32_t kGameHeroes = 3, kHeroes = 4;
constexpr double kCameraBack = 1.25;   // times the game's distance; seen with Dan on 2026-12-29: 1.45 also fits, but everyone is smaller

bool g_wanted = false;                 // option
bool g_fights = false;                 // the battle manager accepts four
std::map<int64_t, std::array<double, 12>> g_places;   // this fight, spot -> rotation (4 doubles), position (3 + padding), scale (3 + padding)

// The limit appears as "constant, end of parameters" (last argument of a comparison or of a modulo) exactly twice in each function.
// Returns how many were found (three or already four); written only if there are exactly two of the same value. Negative: unreadable.
int raise_limit(UFunction* f, const char* what)
{
    static std::map<std::string, std::pair<UFunction*, int>> last;   // logged only when something changes
    const HANDLE self = GetCurrentProcess();
    struct { uint8_t* data; int32_t num, max; } script{};   // UStruct::Script (TArray<uint8>), after PropertiesSize and MinAlignment
    SIZE_T got = 0;
    int found = -1;
    bool written = false;
    std::vector<uint8_t> code;
    if (f && ReadProcessMemory(self, reinterpret_cast<const uint8_t*>(f) + 0x60, &script, sizeof script, &got) && got == sizeof script
        && script.data && script.num >= 100 && script.num <= script.max && script.num <= 1000000) {
        code.resize(static_cast<size_t>(script.num));
        if (!ReadProcessMemory(self, script.data, code.data(), code.size(), &got) || got != code.size() || code.back() != 0x53) code.clear();   // EX_EndOfScript
    }
    if (!code.empty()) {
        auto all = [&](int32_t value) {
            const uint8_t want[] = {0x1D, static_cast<uint8_t>(value), 0, 0, 0, 0x16};   // EX_IntConst, EX_EndFunctionParms
            std::vector<size_t> at;
            for (auto it = code.begin(); (it = std::search(it, code.end(), std::begin(want), std::end(want))) != code.end(); ++it)
                at.push_back(static_cast<size_t>(it - code.begin()));
            return at;
        };
        const auto three = all(kGameHeroes), four = all(kHeroes);
        found = static_cast<int>(three.size());
        if (three.size() == 2) {
            for (size_t i : three) std::memcpy(script.data + i + 1, &kHeroes, sizeof kHeroes);
            written = true;
        } else if (three.empty() && four.size() == 2) found = 2;   // done before
    }
    auto& l = last[what];
    if (written || l != std::make_pair(f, found)) {
        l = {f, found};
        log().write("four_limit", JsonObj().add("what", what).add("found", found).add("written", written).add("size", static_cast<int64_t>(code.size())));
    }
    return found;
}

bool raise_fights(UObject* bm)
{
    g_fights = bm && raise_limit(bm->GetFunctionByNameInChain(STR("Spawn Player Character")), "fight") == 2;
    return g_fights;
}

// The camera follows a path actor and looks at a focus point, both fixed in the arena. Both move sideways with the middle of the heroes,
// then the path goes away from that middle. Three heroes again in the same arena: the game's own position is put back.
void frame_overview_camera()
{
    struct Seen { double loc[3], focus[3], ours[3]; bool moved = false; };
    static std::map<UObject*, Seen> seen;   // only compared with the paths of the current arena, never used on its own
    const bool four_here = g_places.size() == static_cast<size_t>(kHeroes);
    if (!four_here && seen.empty()) return;
    double three[3]{}, four[3]{};
    for (const auto& [spot, t] : g_places)
        for (int i = 0; i < 3; ++i) { if (spot < kGameHeroes) three[i] += t[4 + i] / kGameHeroes; four[i] += t[4 + i] / kHeroes; }
    UObject* mgr = ue::get_object(game::controller(), STR("DynamicCameraManagerReference"));
    std::vector<std::pair<void*, void*>> paths;
    if (!mgr || !reflect::map_pairs(mgr, STR("DynamicCameraPaths"), paths, nullptr, nullptr)) return;
    for (auto& [k, v] : paths) {
        const std::string id = ue::to_utf8(static_cast<FName*>(k)->ToString());
        if (id.rfind("Overview", 0) != 0) continue;   // "Overview", "Overview_Static" (camera movement off)
        UObject* path = *static_cast<UObject**>(v);
        double at[3]{}, focus[3]{};
        if (!path || !game::location(path, at)) continue;
        const auto it = seen.find(path);
        const bool ours = it != seen.end() && it->second.moved && std::hypot(at[0] - it->second.ours[0], at[1] - it->second.ours[1], at[2] - it->second.ours[2]) < 1;
        double to[3]{};
        if (four_here) {
            if (ours) continue;
            ue::Call gf(path, STR("GetCameraFocusPoint"));
            if (!gf || !gf.invoke() || gf.param_size(STR("FocusLocation")) != 24) continue;
            Seen& s = seen[path];
            std::copy_n(at, 3, s.loc);
            std::copy_n(static_cast<const double*>(gf.param_ptr(STR("FocusLocation"))), 3, s.focus);
            for (int i = 0; i < 3; ++i) {
                const double side = four[i] - three[i];
                to[i] = s.ours[i] = four[i] + (s.loc[i] + side - four[i]) * kCameraBack;
                focus[i] = s.focus[i] + side;
            }
            s.moved = true;
        } else {
            if (!ours) continue;
            std::copy_n(it->second.loc, 3, to);
            std::copy_n(it->second.focus, 3, focus);
            it->second.moved = false;
        }
        ue::Call mv(path, STR("K2_SetActorLocation"));
        if (mv && mv.param_size(STR("NewLocation")) == 24) mv.set_raw(STR("NewLocation"), to).set_bool(STR("bSweep"), false).set_bool(STR("bTeleport"), true).invoke();
        ue::Call sf(path, STR("SetCameraFocusPoint"));
        if (sf && sf.param_size(STR("WorldLocation")) == 24) sf.set_raw(STR("WorldLocation"), focus).invoke();
        log().write("four_camera", JsonObj().add("path", id).add("four", four_here).add("from_x", at[0]).add("from_y", at[1]).add("from_z", at[2])
                                       .add("x", to[0]).add("y", to[1]).add("z", to[2]));
    }
}

// --- Cameras of the enemies' attacks -------------------------------------------------------
// Most come from the attack's own sequence, which moves them all the time, so they aren't moved here: only their angle is opened. A sequence
// camera computes its angle from its sensor size, which the sequences leave alone; the others have it as a plain value.

constexpr double kMaxWider = 1.7;      // times the shot's own width: beyond that everyone gets too small
constexpr double kEdge = 0.90;         // the fourth hero's outer side ends up at this part of the half width
constexpr double kBody = 60;           // half the width of a hero (cm)

struct Shot {
    UObject* actor = nullptr;          // camera being shown
    float own_width = 0, own_height = 0;   // sensor, or the plain angle in own_width
    bool sensor = false;
    double wider = 1, want = 1;        // applied now, wanted
    double need_max = 0, fov = 0, seconds = 0;
    int frames = 0, team_frames = 0;   // team_frames: the other three were all in view
    double at[3]{};
    std::string cls;
};
Shot g_shot;

float* sensor_size(UObject* comp)   // width, height, aspect ratio
{
    auto* p = CastField<FStructProperty>(ue::prop(comp, STR("Filmback")));
    return p && p->GetSize() >= 12 ? static_cast<float*>(p->ContainerPtrToValuePtr<void>(comp)) : nullptr;
}

void set_width(UObject* actor, const Shot& s, double wider)
{
    UObject* comp = ue::get_object(actor, STR("CameraComponent"));
    if (!comp) return;
    if (s.sensor) {
        if (float* f = sensor_size(comp)) { f[0] = static_cast<float>(s.own_width * wider); f[1] = static_cast<float>(s.own_height * wider); }
    } else if (auto* f = ue::value_ptr<float>(comp, STR("FieldOfView")))
        *f = static_cast<float>(std::atan(std::tan(s.own_width * 3.14159265358979 / 360) * wider) * 360 / 3.14159265358979);
}

// The shot is over. Its camera gets its own angle back if the game still has it: the cameras of a sequence are gone by now, and must not be touched.
void end_shot()
{
    Shot s = g_shot;
    g_shot = Shot{};
    if (!s.actor) return;
    bool there = ue::get_object(ue::get_object(game::controller(), STR("DynamicCameraManagerReference")), STR("CameraActor")) == s.actor;
    for (const auto& side : {game::players(), game::enemies()})
        for (UObject* u : side) there = there || ue::get_object(ue::get_object(u, STR("ChildActor_TargetingCamera")), STR("ChildActor")) == s.actor;
    if (there && s.wider != 1) set_width(s.actor, s, 1);
    if (s.frames > 2)
        log().write("four_shot", JsonObj().add("camera", s.cls).add("sensor", s.sensor).add("seconds", s.seconds).add("frames", s.frames).add("team_frames", s.team_frames)
                                     .add("need", s.need_max).add("wider", s.wider).add("fov", s.fov).add("given_back", there));
}

bool call_vector(UObject* o, const wchar_t* fn, double out[3])
{
    ue::Call c(o, fn);
    if (!c || !c.invoke() || c.param_size(STR("ReturnValue")) != 24) return false;
    std::copy_n(static_cast<const double*>(c.param_ptr(STR("ReturnValue"))), 3, out);
    return true;
}

void attack_camera_tick(double dt)
{
    UObject* actor_now = nullptr;
    UObject* pc = nullptr;
    if (g_places.size() == static_cast<size_t>(kHeroes) && game::in_battle()) {
        UObject* turn = game::current_character();
        if (turn && !game::is_player(turn)) {
            pc = game::controller();
            ue::Call c(pc, STR("GetViewTarget"));
            if (c && c.invoke()) actor_now = c.out_object(STR("ReturnValue"));
        }
    }
    double at[3]{}, rot[3]{};
    UObject* cm = actor_now ? ue::get_object(pc, STR("PlayerCameraManager")) : nullptr;
    if (!cm || !call_vector(cm, STR("GetCameraLocation"), at) || !call_vector(cm, STR("GetCameraRotation"), rot)) { end_shot(); return; }
    // Another camera, or the same one that jumped: a new shot.
    if (g_shot.actor != actor_now || (g_shot.frames > 1 && std::hypot(at[0] - g_shot.at[0], at[1] - g_shot.at[1], at[2] - g_shot.at[2]) > 150)) {
        end_shot();
        g_shot.actor = actor_now;
        g_shot.cls = ue::short_name(actor_now);
        std::copy_n(at, 3, g_shot.at);
        return;   // the camera manager still shows the previous shot: measured from the next frame on
    }
    Shot& s = g_shot;
    std::copy_n(at, 3, s.at);
    UObject* comp = ue::get_object(actor_now, STR("CameraComponent"));
    if (!comp) return;
    float* sensor = sensor_size(comp);
    float* angle = ue::value_ptr<float>(comp, STR("FieldOfView"));
    if (s.frames == 0) {
        s.sensor = sensor && sensor[0] > 1 && sensor[1] > 1;
        if (!s.sensor && !angle) return;
        s.own_width = s.sensor ? sensor[0] : *angle;
        s.own_height = s.sensor ? sensor[1] : 0;
    }
    ++s.frames;
    s.seconds += dt;
    ue::Call c(cm, STR("GetFOVAngle"));
    s.fov = c && c.invoke() ? c.out_double(STR("ReturnValue"), 0) : 0;
    if (!(s.fov > 5 && s.fov < 170)) return;
    constexpr double rad = 3.14159265358979 / 180;
    const double own = std::tan(s.fov * rad / 2) / s.wider;   // half width of the shot itself, one unit ahead
    const double cp = std::cos(rot[0] * rad), sp = std::sin(rot[0] * rad), cy = std::cos(rot[1] * rad), sy = std::sin(rot[1] * rad);
    int others = 0, others_seen = 0;
    double fourth = 0;   // its outer side, in half widths of the shot; 0: dead, or behind the camera
    for (UObject* h : game::players()) {
        double p[3]{};
        if (game::is_dead_fast(h) || !game::location(h, p)) continue;
        const double x = p[0] - at[0], y = p[1] - at[1], z = p[2] - at[2];
        const double ahead = (x * cy + y * sy) * cp + z * sp, side = std::fabs(y * cy - x * sy);
        const bool last = game::spot(h) == kGameHeroes;
        if (!last) ++others;
        if (ahead < 50) continue;
        if (last) fourth = (side + kBody) / ahead / own;
        else if (side / ahead / own < 1.05) ++others_seen;
    }
    // Only shots that show the team. A close-up of one hero stays as the game made it.
    if (others >= 2 && others_seen == others && fourth > 0) {
        ++s.team_frames;
        s.need_max = std::max(s.need_max, fourth / kEdge);
        if (fourth / kEdge <= kMaxWider) s.want = std::max(s.want, fourth / kEdge);   // never narrower again within a shot
    }
    if (s.want <= 1.01) return;
    s.wider = s.frames <= 3 ? s.want : s.wider + (s.want - s.wider) * std::min(1.0, dt * 6);   // at once on a cut, smoothly later
    set_width(actor_now, s, s.wider);
}

// --- Group counter ------------------------------------------------------------------------
// Skill_AOECounter_V1 attaches the countering heroes, in the order of the battle manager's list, to three actors of its own. The fourth finds
// none: it does its attack and its damage counts, but it stays at its own place, out of the picture. Once the other three are attached, it is
// put past one end of their line, attached to the same actor as the hero at that end. When the sequence is over its actors go away, which lets
// all four go, and the game walks every hero back to its place.
bool g_counter = false, g_counter_placed = false;
bool g_check_back = false;

UObject* carrier(UObject* hero)
{
    ue::Call c(hero, STR("GetAttachParentActor"));
    return c && c.invoke() ? c.out_object(STR("ReturnValue")) : nullptr;
}

// How many times wider the current shot would have to be to show this point; a big number if it is behind the camera.
double shot_needs(const double cam[3], const double rot[3], double fov, const double p[3])
{
    constexpr double rad = 3.14159265358979 / 180;
    const double x = p[0] - cam[0], y = p[1] - cam[1], z = p[2] - cam[2];
    const double cp = std::cos(rot[0] * rad), sp = std::sin(rot[0] * rad), cy = std::cos(rot[1] * rad), sy = std::sin(rot[1] * rad);
    const double ahead = (x * cy + y * sy) * cp + z * sp;
    return ahead < 50 ? 1000 : (std::fabs(y * cy - x * sy) + kBody) / ahead / std::tan(fov * rad / 2) / kEdge;
}

void group_counter_tick()
{
    UObject* bm = g_places.size() == static_cast<size_t>(kHeroes) && game::in_battle() ? game::battle_manager() : nullptr;
    if (!bm || !ue::get_bool(bm, STR("HasActiveCounterAttack"))) {
        g_check_back = g_check_back || g_counter;
        g_counter = g_counter_placed = false;
        return;
    }
    if (g_counter_placed) return;
    std::vector<UObject*> heroes;
    for (UObject* st : ue::get_object_array(bm, STR("CurrentlyCounteringCharacters"))) heroes.push_back(st ? ue::component_owner(st) : nullptr);
    if (heroes.size() != static_cast<size_t>(kHeroes) || std::count(heroes.begin(), heroes.end(), nullptr)) return;
    UObject* by[kGameHeroes]{};
    double at[kHeroes][3]{};
    for (int i = 0; i < kHeroes; ++i) if (!game::location(heroes[i], at[i])) return;
    for (int i = 0; i < kGameHeroes; ++i) if (!(by[i] = carrier(heroes[i]))) return;   // not yet: looked at again in the next frame
    g_counter_placed = true;
    UObject* own = carrier(heroes[3]);
    if (own && std::find(std::begin(by), std::end(by), own) == std::end(by)) return;   // already has one of its own (game update, another mod)
    int a = 0, b = 1;   // ends of the line
    double best = -1;
    for (int i = 0; i < kGameHeroes; ++i)
        for (int k = i + 1; k < kGameHeroes; ++k)
            if (const double d = std::hypot(at[i][0] - at[k][0], at[i][1] - at[k][1]); d > best) { best = d; a = i; b = k; }
    if (best < 1) { log().write("four_counter", JsonObj().add("err", "no line").add("length", best)); return; }
    // The end that the shot shows best; without a shot, the one closer to where the fourth hero comes from.
    UObject* cm = ue::get_object(game::controller(), STR("PlayerCameraManager"));
    double cam[3]{}, rot[3]{}, fov = 0;
    ue::Call gf(cm, STR("GetFOVAngle"));
    if (gf && gf.invoke()) fov = gf.out_double(STR("ReturnValue"), 0);
    const bool shot = fov > 5 && fov < 170 && call_vector(cm, STR("GetCameraLocation"), cam) && call_vector(cm, STR("GetCameraRotation"), rot);
    int to = a;
    double place[3]{}, score = 0;
    for (int end : {a, b}) {
        const int from = end == a ? b : a;
        double p[3]{};
        for (int i = 0; i < 3; ++i) p[i] = at[end][i] + (i < 2 ? (at[end][i] - at[from][i]) / 2 : 0);   // one gap further
        const double sc = shot ? shot_needs(cam, rot, fov, p) : std::hypot(p[0] - at[3][0], p[1] - at[3][1]);
        if (end == a || sc < score) { to = end; score = sc; std::copy_n(p, 3, place); }
    }
    double turned[3]{};
    ue::Call gr(heroes[to], STR("K2_GetActorRotation"));
    const bool have_rot = gr && gr.invoke() && gr.param_size(STR("ReturnValue")) == 24;
    if (have_rot) std::copy_n(static_cast<const double*>(gr.param_ptr(STR("ReturnValue"))), 3, turned);
    ue::Call mv(heroes[3], STR("K2_SetActorLocationAndRotation"));
    const bool moved = have_rot && mv && mv.param_size(STR("NewLocation")) == 24 && mv.param_size(STR("NewRotation")) == 24
        && mv.set_raw(STR("NewLocation"), place).set_raw(STR("NewRotation"), turned).set_bool(STR("bSweep"), false).set_bool(STR("bTeleport"), true).invoke();
    bool attached = false;
    if (moved) {
        constexpr int kKeepWorld = 1;
        ue::Call at_to(heroes[3], STR("K2_AttachToActor"));
        if (at_to) at_to.set_object(STR("ParentActor"), by[to]).set_int(STR("LocationRule"), kKeepWorld).set_int(STR("RotationRule"), kKeepWorld)
                       .set_int(STR("ScaleRule"), kKeepWorld).invoke();
        attached = carrier(heroes[3]) == by[to];
    }
    g_counter = attached;
    log().write("four_counter", JsonObj().add("hero", game::hardcoded_name(heroes[3])).add("next_to", game::hardcoded_name(heroes[to])).add("moved", moved)
                                    .add("attached", attached).add("had", own != nullptr).add("shot", shot).add("score", score).add("line", best)
                                    .add("from_x", at[3][0]).add("from_y", at[3][1]).add("x", place[0]).add("y", place[1]).add("z", place[2]));
}

// After a group counter with four, at the next turn: is every hero back at its place, and free of the sequence's actors?
void counter_back_check()
{
    if (!g_check_back) return;
    g_check_back = false;
    for (UObject* h : game::players()) {
        double p[3]{};
        const auto it = g_places.find(game::spot(h));
        if (it == g_places.end() || !game::location(h, p)) continue;
        log().write("four_counter_back", JsonObj().add("spot", game::spot(h)).add("off", std::hypot(p[0] - it->second[4], p[1] - it->second[5]))
                                             .add("held", carrier(h) != nullptr));
    }
}

} // namespace

void init(HookBus& bus)
{
    g_wanted = cmdline::arg(L"e33fourheroes") != L"0";
    log().write("four_init", JsonObj().add("on", g_wanted));
    if (!g_wanted) return;
    using game::path::fn;
    bus.pre(fn(game::path::BattleMgr, L"SpawnPlayerCharactersFromParty"), [](HookCtx& ctx, UFunction*) {
        g_places.clear();
        raise_fights(ctx.Context);
    });
    bus.post(fn(game::path::BattleMgr, L"SpawnPlayerCharactersFromParty"), [](HookCtx&, UFunction*) {
        std::string in;
        for (UObject* h : game::players()) in += (in.empty() ? "" : ",") + game::hardcoded_name(h) + ":" + std::to_string(game::spot(h));
        log().write("four_heroes_in", JsonObj().add("heroes", in).add("places", static_cast<int64_t>(g_places.size())));
    });
    // Rank in the party -> spot. The game only knows three and would give the fourth a spot that is taken.
    bus.post(L"/Game/jRPGTemplate/Blueprints/Basics/FL_jRPG_CustomFunctionLibrary.FL_jRPG_CustomFunctionLibrary_C:RemapPartyIndexToBattleSpotIndex",
             [](HookCtx& ctx, UFunction* f) {
        const auto rank = ue::read_param_int(ctx, f, STR("PartyIndex"));
        auto* spot = static_cast<int32_t*>(ue::out_param_address(ctx, f, STR("SpotIndex")));
        if (g_fights && rank && spot && *rank == kGameHeroes) *spot = kGameHeroes;
    });
    bus.post(fn(game::path::BattleMgr, L"GetProperBattleSpawnPointTransform"), [](HookCtx& ctx, UFunction* f) {
        const auto* enemy = static_cast<const uint8_t*>(ue::param_address(ctx, f, STR("EnemySpot?")));
        const auto spot = ue::read_param_int(ctx, f, STR("SpotIndex"));
        FProperty* p = nullptr;
        auto* t = static_cast<double*>(ue::out_param_address(ctx, f, STR("BattleSpotTransform"), &p));
        if (!g_fights || !enemy || *enemy || !spot || *spot < 0 || *spot > kGameHeroes || !t || !p || p->GetSize() != 96) return;
        if (*spot < kGameHeroes) { std::copy_n(t, 12, g_places[*spot].begin()); return; }
        if (!g_places.count(0) || !g_places.count(1) || !g_places.count(2)) { log().write("four_no_place", JsonObj().add("known", static_cast<int64_t>(g_places.size()))); return; }
        // The two spots farthest apart are the ends of the line; the fourth goes past one of them, one gap further.
        int a = 0, b = 1;
        double best = -1;
        for (int i = 0; i < 3; ++i)
            for (int k = i + 1; k < 3; ++k) {
                const double d = std::hypot(g_places[i][4] - g_places[k][4], g_places[i][5] - g_places[k][5]);
                if (d > best) { best = d; a = i; b = k; }
            }
        auto now = g_places[b];
        for (int i = 4; i < 7; ++i) now[i] += (g_places[b][i] - g_places[a][i]) / 2;
        std::copy_n(now.begin(), 12, t);
        g_places[*spot] = now;
        log().write("four_place", JsonObj().add("x", now[4]).add("y", now[5]).add("z", now[6]).add("gap", best / 2));
    });
    bus.pre(fn(game::path::BattleMgr, L"StartCharacterTurn"), [](HookCtx&, UFunction*) { frame_overview_camera(); counter_back_check(); });
}

int raise_team_menu()
{
    static const wchar_t* cls = L"/Game/UI/Widgets/InGame_Menu/Panel/WBP_GM_TeamOverview3D_Page.WBP_GM_TeamOverview3D_Page_C";
    if (!game::load_asset(cls)) return raise_limit(nullptr, "team menu");
    return raise_limit(static_cast<UFunction*>(ue::find_object((std::wstring(cls) + L":ExecuteUbergraph_WBP_GM_TeamOverview3D_Page").c_str())), "team menu");
}

void tick(double dt)
{
    if (!g_wanted) return;
    group_counter_tick();   // before the camera, which then sees the fourth hero at its new place
    attack_camera_tick(dt);
    static double wait = 0;
    static int menu_misses = 0;
    if ((wait += dt) < 1.0) return;
    wait = 0;
    UObject* bm = game::battle_manager();
    if (!bm || game::map_change_in_progress()) return;
    if (!g_fights && !raise_fights(bm)) return;   // the menus must not offer a fourth hero that the fights would refuse
    // The characters manager is made again with each map, with the game's own limit.
    UObject* party = ue::get_object(game::controller(), STR("AC_jRPG_CharactersManager"));
    if (ue::get_int(party, STR("MaxCharactersAmountInParty"), 0) == kGameHeroes) {
        const bool ok = ue::set_int(party, STR("MaxCharactersAmountInParty"), kHeroes);
        log().write("four_party_limit", JsonObj().add("ok", ok));
    }
    // The team menu's class only exists while the menus are in use, and comes back from the game's files unchanged.
    if (!game::pause_menu_visible()) { menu_misses = 0; return; }
    if (menu_misses < 3 && raise_team_menu() != 2) ++menu_misses;
}

} // namespace e33::four
