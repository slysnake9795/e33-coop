// During enemy turns, four times a second: a line from the attacker and from each living hero to the camera. What it meets on the way, other than
// a fighter, stands in the picture or has the camera inside it. The lines start at the fighters, because one that starts inside a rock doesn't see it.
//  - fight_camera: one line per shot in which the attacker or half of the heroes were hidden for two looks or more
//  - fight_camera_sum: one line per fight, so that a log without fight_camera says something too
#include "camera_watch.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::camera_watch {

namespace {

constexpr double kEvery = 0.25;
constexpr double kChest = 40;      // above the middle of a fighter (cm): the ground doesn't count

struct Shot {
    UObject* camera = nullptr;     // only compared
    std::string attacker;
    int looks = 0, attacker_hidden = 0, heroes_hidden = 0, blocked = 0;
    double at[3]{};                // camera, at the first look with something in the way
    double nearest = -1;           // from the camera to what is in the way (cm)
    std::map<std::string, int> what;
};
Shot g_shot;
int g_shots = 0, g_shots_blocked = 0, g_looks = 0, g_failed = 0;
std::string g_encounter;

void end_shot()
{
    const Shot s = std::exchange(g_shot, Shot{});
    if (!s.looks) return;
    ++g_shots;
    if (s.blocked < 2) return;
    ++g_shots_blocked;
    const auto top = std::max_element(s.what.begin(), s.what.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    log().write("fight_camera", JsonObj().add("encounter", g_encounter).add("attacker", s.attacker).add("looks", s.looks).add("blocked", s.blocked)
                                    .add("attacker_hidden", s.attacker_hidden).add("heroes_hidden", s.heroes_hidden)
                                    .add("by", top == s.what.end() ? std::string() : top->first).add("nearest", s.nearest)
                                    .add("x", s.at[0]).add("y", s.at[1]).add("z", s.at[2]));
}

void end_fight()
{
    end_shot();
    if (g_looks || g_failed)
        log().write("fight_camera_sum", JsonObj().add("encounter", g_encounter).add("shots", g_shots).add("blocked", g_shots_blocked)
                                            .add("looks", g_looks).add("failed", g_failed));
    g_shots = g_shots_blocked = g_looks = g_failed = 0;
    g_encounter.clear();
}

bool fighter(UObject* actor)
{
    for (const auto& side : {game::players(), game::enemies()})
        if (std::find(side.begin(), side.end(), actor) != side.end()) return true;
    return false;
}

// 1: something is in the way, 0: nothing is, -1: the game can't say.
int hidden(UObject* who, const double cam[3])
{
    double from[3]{};
    if (!who || !game::location(who, from)) return -1;
    from[2] += kChest;
    ue::Call c(ue::find_object(STR("/Script/Engine.Default__KismetSystemLibrary")), STR("LineTraceSingle"));
    if (!c || c.param_size(STR("Start")) != 24 || c.param_size(STR("End")) != 24) return -1;
    c.set_object(STR("WorldContextObject"), who).set_raw(STR("Start"), from).set_raw(STR("End"), cam)
        .set_int(STR("TraceChannel"), 0)                 // visibility
        .set_bool(STR("bTraceComplex"), true)            // the shape that is drawn, not its simple box
        .set_int(STR("DrawDebugType"), 0).set_bool(STR("bIgnoreSelf"), true);
    if (!c.invoke()) return -1;
    if (!c.out_bool(STR("ReturnValue"))) return 0;
    ue::Call b(ue::find_object(STR("/Script/Engine.Default__GameplayStatics")), STR("BreakHitResult"));
    if (!b || !b.param_size(STR("Hit")) || b.param_size(STR("Hit")) != c.param_size(STR("OutHit"))) return -1;
    if (!b.set_raw(STR("Hit"), c.param_ptr(STR("OutHit"))).invoke()) return -1;
    UObject* actor = b.out_object(STR("HitActor"));
    if (fighter(actor)) return 0;
    UObject* comp = b.out_object(STR("HitComponent"));
    UObject* mesh = ue::get_object(comp, STR("StaticMesh"));
    ++g_shot.what[mesh ? ue::short_name(mesh) : actor ? ue::short_name(actor) : std::string("?")];
    const double left = std::hypot(cam[0] - from[0], cam[1] - from[1], cam[2] - from[2]) - b.out_double(STR("Distance"), 0);
    if (g_shot.nearest < 0 || left < g_shot.nearest) g_shot.nearest = left;
    return 1;
}

} // namespace

void tick(double dt)
{
    static double wait = 0;
    if ((wait += dt) < kEvery) return;
    wait = 0;
    if (!game::in_battle()) { if (!g_encounter.empty() || g_shot.looks) end_fight(); return; }
    UObject* attacker = game::current_character();
    if (!attacker || game::is_player(attacker)) { end_shot(); return; }
    UObject* pc = game::controller();
    UObject* cm = ue::get_object(pc, STR("PlayerCameraManager"));
    ue::Call view(pc, STR("GetViewTarget")), at(cm, STR("GetCameraLocation"));
    if (!view || !view.invoke() || !at || !at.invoke() || at.param_size(STR("ReturnValue")) != 24) return;
    double cam[3];
    std::copy_n(static_cast<const double*>(at.param_ptr(STR("ReturnValue"))), 3, cam);
    if (g_encounter.empty()) {
        std::string id;
        int engage = 0;
        if (!game::battle_params(g_encounter, id, engage)) g_encounter = "?";
    }
    if (UObject* camera = view.out_object(STR("ReturnValue")); camera != g_shot.camera) {
        end_shot();
        g_shot.camera = camera;
        g_shot.attacker = game::char_class(attacker);
        return;   // the camera manager may still show the shot before
    }
    const int a = hidden(attacker, cam);
    if (a < 0) { ++g_failed; return; }
    int heroes = 0, away = 0;
    for (UObject* h : game::players()) {
        if (game::is_dead_fast(h)) continue;
        ++heroes;
        if (hidden(h, cam) == 1) ++away;
    }
    ++g_looks;
    ++g_shot.looks;
    if (a == 1) ++g_shot.attacker_hidden;
    const bool half = heroes && away * 2 >= heroes;
    if (half) ++g_shot.heroes_hidden;
    if ((a == 1 || half) && g_shot.blocked++ == 0) std::copy_n(cam, 3, g_shot.at);
}

} // namespace e33::camera_watch
