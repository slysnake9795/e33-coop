#include "follower_test.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <map>
#include <set>
#include <vector>

#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../sync/explore.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::testrunner::follower_test {

namespace {

using P3 = std::array<double, 3>;
constexpr double kPi = 3.14159265358979;
constexpr const char* kHeroes[] = {"Lune", "Noah", "Maelle", "Sciel", "Verso", "Monoco"};   // Noah: Gustave
constexpr double kReach = 130;      // end of the path reached (units, about centimeters)
constexpr double kPlaceSpeed = 350; // "place": speed along the path

struct S {
    std::map<std::string, int> counts;
    std::vector<P3> path;           // walked by the player: ground that can be walked
    std::string level;              // where the path is
    // scout
    P3 start{};
    double start_yaw = 0;
    int dir = 0;
    double dir_t = 0, stall_t = 0;
    P3 stall_from{};
    bool settling = false;
    std::vector<P3> trail;
    // walk
    std::string hero, method;
    UObject* pawn = nullptr;
    double check_at = 0, sample_at = 0;
    int stage = 0;                  // 0 steer, 1 hold, 2 given back
    double stage_t = 0, went_s = 0, closest = 1e9, travelled = 0, drift = 0, order_at = 0;
    size_t at = 0;
    P3 last{}, end{};
    bool have_last = false;
    int jumps = 0, jumps_hold = 0;
    bool reached = false, sprint = false;
    double top_speed = 0;
    std::vector<std::pair<std::string, UObject*>> known;   // followers in the level: looked up now and then, each look goes through every object of the game
    double known_at = 0;
    size_t way = 0;                 // "show": the way being tried
    double way_t = 0;
    std::map<std::string, int> score;   // method -> 0 failed, 1 arrived with jumps, 2 clean
} s;

// How smooth the game runs, by the real clock: one line a second with the frames, the longest one, and the time this file itself took.
// The same line for standing and walking steps, so the two can be compared.
struct Smooth {
    using Clock = std::chrono::steady_clock;
    static double ms(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); }
    Clock::time_point since{}, last{};
    int frames = 0, slow = 0;       // slow: over 50 ms
    double worst = 0, own = 0, own_worst = 0;
    void frame(Clock::time_point now, const std::string& what)
    {
        const double gap = ms(last, now);
        if (last == Clock::time_point{} || gap > 2000) { *this = {}; since = last = now; return; }   // after a fight or loading: a new start
        last = now;
        ++frames;
        worst = std::max(worst, gap);
        if (gap > 50) ++slow;
        const double all = ms(since, now);
        if (all < 1000) return;
        log().write("fl_smooth", JsonObj().add("what", what).add("stage", s.stage).add("fps", std::round(frames * 1000 / all)).add("worst_ms", std::round(worst)).add("slow", slow)
                                     .add("own_ms", std::round(own * 10) / 10).add("own_worst_ms", std::round(own_worst * 10) / 10));
        *this = {};
        since = last = now;
    }
    void took(double t_ms) { own += t_ms; own_worst = std::max(own_worst, t_ms); }
} smooth;

double flat(const P3& a, const P3& b) { return std::hypot(a[0] - b[0], a[1] - b[1]); }

bool where(UObject* o, P3& out)
{
    double p[3]{};
    if (!o || !game::location(o, p)) return false;
    out = {p[0], p[1], p[2]};
    return true;
}

UObject* follower(const std::string& hero)
{
    const auto all = game::actor_instances(ue::from_utf8("BP_Pawn_AICompanion_" + hero + "_C"));
    return all.empty() ? nullptr : all.front();
}

UObject* object_of(UObject* o, const wchar_t* fn)
{
    ue::Call c(o, fn);
    return o && c && c.invoke() ? c.out_object(STR("ReturnValue")) : nullptr;
}

std::string class_name(UObject* o) { return o ? ue::short_name(o->GetClassPrivate()) : std::string("null"); }

// The follower to steer: Lune if she can be seen, else another one that can (the hero being played may have a hidden one).
std::string pick_hero()
{
    std::string any;
    for (const char* h : kHeroes) {
        UObject* f = follower(h);
        if (!f) continue;
        if (!ue::get_bool(f, STR("bHidden"))) return h;
        if (any.empty()) any = h;
    }
    return any;
}

// The body the player's pawn shows: tells which hero is being played.
std::string looks_like(UObject* pawn)
{
    UObject* m = ue::get_object(pawn, STR("VisibleMesh"));
    return m ? ue::short_name(m) : std::string("?");
}

void look_up()
{
    s.known.clear();
    for (const char* h : kHeroes) if (UObject* f = follower(h)) s.known.emplace_back(h, f);
}

void sample(const char* what)
{
    UObject* me = game::explore_pawn();
    P3 mp{};
    where(me, mp);
    std::string list = "[";
    for (const auto& [h, f] : s.known) {
        game::PawnState ps;
        if (!game::pawn_state(f, ps)) continue;
        if (list.size() > 1) list += ",";
        list += JsonObj().add("hero", h).add("x", std::round(ps.pos[0])).add("y", std::round(ps.pos[1])).add("z", std::round(ps.pos[2])).add("yaw", std::round(ps.yaw))
                    .add("speed", std::round(std::hypot(ps.vel[0], ps.vel[1]))).add("hidden", ue::get_bool(f, STR("bHidden")))
                    .add("to_player", std::round(flat({ps.pos[0], ps.pos[1], ps.pos[2]}, mp))).str();
    }
    log().write("fl_pos", JsonObj().add("what", what).add("stage", s.stage).add("px", std::round(mp[0])).add("py", std::round(mp[1])).add("pz", std::round(mp[2]))
                               .add("looks_like", looks_like(me)).raw("followers", list + "]"));
}

// --- What they are made of --------------------------------------------------------------------

void dump_object(UObject* o, const std::string& as, std::vector<std::pair<std::string, UObject*>>* parts)
{
    if (!o) { log().write("fl_object", JsonObj().add("as", as).add("class", "null")); return; }
    std::string chain;
    int depth = 0;
    for (UStruct* c = o->GetClassPrivate(); c && depth < 12; c = c->GetSuperStruct(), ++depth) chain += (chain.empty() ? "" : " < ") + ue::to_utf8(c->GetName());
    const auto fns = game::function_names(o, {""}, 1500);
    log().write("fl_object", JsonObj().add("as", as).add("name", ue::full_name(o)).add("class", chain).add("functions", static_cast<int64_t>(fns.size())));
    std::string line;
    int n = 0;
    auto flush = [&](const char* ev, const char* key) {
        if (!line.empty()) log().write(ev, JsonObj().add("as", as).add(key, line));
        line.clear();
        n = 0;
    };
    for (const auto& f : fns) {
        line += (line.empty() ? "" : "; ") + game::function_signature(o, f);
        if (++n >= 60) flush("fl_functions", "functions");
    }
    flush("fl_functions", "functions");
    // Values of the simple kinds only. Soft and weak references are named without being followed: they are not plain pointers.
    for (FProperty* p : TFieldRange<FProperty>(o->GetClassPrivate(), EFieldIterationFlags::IncludeSuper)) {
        const std::string name = ue::to_utf8(p->GetName());
        const void* v = p->ContainerPtrToValuePtr<void>(o);
        std::string value = "?";
        if (auto* bp = CastField<FBoolProperty>(p)) value = bp->GetPropertyValue(const_cast<void*>(v)) ? "true" : "false";
        else if (auto* np = CastField<FNumericProperty>(p)) {
            if (np->IsFloatingPoint()) value = std::to_string(p->GetSize() == 4 ? static_cast<double>(*static_cast<const float*>(v)) : *static_cast<const double*>(v));
            else value = std::to_string(ue::get_int(o, p->GetName().c_str()));
        } else if (CastField<FObjectProperty>(p)) {
            UObject* x = *static_cast<UObject* const*>(v);
            const std::string cls = class_name(x);
            value = x ? ue::short_name(x) + ":" + cls : "null";
            if (x && parts && (cls.rfind("BP_", 0) == 0 || cls.rfind("AC_", 0) == 0 || cls.rfind("BPC_", 0) == 0)) parts->emplace_back(as + "." + name, x);
        }
        line += (line.empty() ? "" : "; ") + name + "=" + value;
        if (++n >= 80) flush("fl_values", "values");
    }
    flush("fl_values", "values");
}

void dump()
{
    std::set<std::string> done;   // one object of each class
    auto once = [&](UObject* o, const std::string& as, std::vector<std::pair<std::string, UObject*>>* parts) {
        if (o && done.insert(class_name(o)).second) dump_object(o, as, parts);
    };
    int seen = 0;
    for (const char* h : kHeroes) {
        const auto all = game::actor_instances(ue::from_utf8(std::string("BP_Pawn_AICompanion_") + h + "_C"));
        for (UObject* f : all) {
            ++seen;
            UObject* c = object_of(f, STR("GetController"));
            log().write("fl_found", JsonObj().add("hero", h).add("name", ue::short_name(f)).add("hidden", ue::get_bool(f, STR("bHidden"))).add("controller", class_name(c))
                                        .add("brain", class_name(ue::get_object(c, STR("BrainComponent")))));
        }
    }
    s.counts["seen"] = seen;
    const std::string hero = pick_hero();
    if (UObject* f = hero.empty() ? nullptr : follower(hero)) {
        std::vector<std::pair<std::string, UObject*>> parts;
        once(f, hero, &parts);
        UObject* c = object_of(f, STR("GetController"));
        once(c, hero + ".controller", &parts);
        once(ue::get_object(c, STR("BrainComponent")), hero + ".brain", nullptr);
        for (auto& [as, o] : parts) once(o, as, nullptr);
    }
    if (UObject* me = game::explore_pawn()) {
        once(ue::get_object(me, STR("BP_AICompanion_CompanionManager")), "player.manager", nullptr);
        once(ue::get_object(me, STR("BP_AICompanion_TargetPointsComponent")), "player.points", nullptr);
        std::string fns;
        for (const auto& f : game::function_names(me, {"companion"}, 60)) fns += (fns.empty() ? "" : "; ") + game::function_signature(me, f);
        log().write("fl_functions", JsonObj().add("as", "player").add("functions", fns));
    }
}

// --- Steering ---------------------------------------------------------------------------------

void tick_enabled(UObject* o, bool component, bool on)
{
    ue::Call c(o, component ? STR("SetComponentTickEnabled") : STR("SetActorTickEnabled"));
    if (o && c) c.set_bool(STR("bEnabled"), on).invoke();
}

// The follower's own mind off or on. level 2: also the ticks of its controller and of the player's follower manager.
void mind(UObject* f, bool on, int level)
{
    UObject* c = object_of(f, STR("GetController"));
    UObject* brain = ue::get_object(c, STR("BrainComponent"));
    bool stopped = false, logic = false;
    if (!on) if (ue::Call m(c, STR("StopMovement")); c && m) stopped = m.invoke();
    if (ue::Call l(brain, on ? STR("RestartLogic") : STR("StopLogic")); brain && l) {
        if (!on) l.set_string(STR("Reason"), STR("E33Coop"));
        logic = l.invoke();
    }
    if (on || level >= 2) {
        tick_enabled(c, false, on);
        tick_enabled(ue::get_object(game::explore_pawn(), STR("BP_AICompanion_CompanionManager")), true, on);
    }
    log().write("fl_mind", JsonObj().add("on", on).add("level", level).add("controller", class_name(c)).add("brain", class_name(brain)).add("stopped", stopped).add("logic", logic));
}

// AAIController.MoveToLocation: the game finds the way itself.
bool order_move(UObject* f, const P3& to)
{
    UObject* c = object_of(f, STR("GetController"));
    ue::Call m(c, STR("MoveToLocation"));
    if (!c || !m) return false;
    auto* d = static_cast<double*>(m.param_ptr(STR("Dest")));
    if (!d) return false;
    d[0] = to[0]; d[1] = to[1]; d[2] = to[2];
    if (auto* r = static_cast<float*>(m.param_ptr(STR("AcceptanceRadius")))) *r = 50.0f;
    m.set_bool(STR("bStopOnOverlap"), false).set_bool(STR("bUsePathfinding"), true).set_bool(STR("bProjectDestinationToNavigation"), true)
        .set_bool(STR("bCanStrafe"), false).set_bool(STR("bAllowPartialPath"), true);
    if (!m.invoke()) return false;
    log().write("fl_order", JsonObj().add("result", m.out_int(STR("ReturnValue"), -1)));   // 0 failed, 1 already there, 2 on the way
    return true;
}

void look_at(const P3& from, const P3& to)
{
    ue::Call c(game::controller(), STR("SetControlRotation"));
    if (!c || c.param_size(STR("NewRotation")) != 24) return;
    const double r[3] = {-12, std::atan2(to[1] - from[1], to[0] - from[0]) * 180 / kPi, 0};
    c.set_raw(STR("NewRotation"), r).invoke();
}

void put_player_home()
{
    if (UObject* me = game::explore_pawn()) {
        const double p[3] = {s.start[0], s.start[1], s.start[2]};
        game::teleport_pawn(me, p, s.start_yaw);
    }
}

bool here() { return !s.path.empty() && s.level == game::current_level(); }

// --- Steps ------------------------------------------------------------------------------------

bool scout(const json::Value& st, bool first, float dt, std::string& err)
{
    static const double kTurns[] = {0, 45, -45, 90, -90, 135, -135, 180};
    const double kFar = st["far"].as_number(1200), kEnough = kFar * 0.75, kLeast = 400;
    UObject* me = game::explore_pawn();
    P3 p{};
    if (!where(me, p)) return false;
    if (first) {
        // No fight by contact during the walk; StartBattle called by the test still works. Given back to the game before the fight.
        game::passive_world_enemies();
        game::PawnState ps;
        game::pawn_state(me, ps);
        s.start = p; s.start_yaw = ps.yaw; s.level = game::current_level();
        s.path.clear(); s.trail = {p};
        s.dir = 0; s.dir_t = s.stall_t = 0; s.stall_from = p; s.settling = false;
    }
    s.dir_t += dt;
    if (s.settling) {   // put back at the start: a moment for the game and the followers
        if (s.dir_t < 1.5) return false;
        const double best = s.path.empty() ? 0 : flat(s.path.front(), s.path.back());
        if (best >= kEnough || s.dir + 1 >= static_cast<int>(std::size(kTurns))) {
            log().write("fl_path", JsonObj().add("level", s.level).add("length", std::round(best)).add("points", static_cast<int64_t>(s.path.size())));
            s.counts["path"] = static_cast<int>(best);
            if (best < kLeast) err = "scout: no open ground around the player (best " + std::to_string(static_cast<int>(best)) + ")";
            return err.empty();
        }
        ++s.dir;
        s.settling = false; s.dir_t = s.stall_t = 0; s.stall_from = p; s.trail = {p};
        return false;
    }
    const double a = (s.start_yaw + kTurns[s.dir]) * kPi / 180;
    game::move_pawn(me, std::cos(a), std::sin(a), 1.0);
    const bool fell = std::abs(p[2] - s.trail.back()[2]) > 150;
    if (!fell && flat(p, s.trail.back()) >= 50) s.trail.push_back(p);
    s.stall_t += dt;
    bool stalled = false;
    if (s.stall_t >= 1.0) { stalled = flat(p, s.stall_from) < 60; s.stall_t = 0; s.stall_from = p; }
    const double got = flat(s.start, s.trail.back());
    const bool scene = game::in_dialogue() || game::playing_cinematic();
    if (got < kFar && !stalled && !fell && !scene && s.dir_t < 4.5 + kFar / 350) return false;
    log().write("fl_scout", JsonObj().add("turn", kTurns[s.dir]).add("got", std::round(got)).add("stalled", stalled).add("fell", fell).add("scene", scene).add("s", s.dir_t));
    if (s.path.empty() || got > flat(s.path.front(), s.path.back())) s.path = s.trail;
    put_player_home();
    s.settling = true; s.dir_t = 0;
    return false;
}

std::string best_method()
{
    std::string pick;
    int top = 0;
    for (const char* m : {"input", "quiet", "quiet2", "moveto", "place"})
        if (auto it = s.score.find(m); it != s.score.end() && it->second > top) { top = it->second; pick = m; }
    return pick.empty() ? "place" : pick;
}

void finish_walk(const char* why, double back_s)
{
    P3 p{}, mp{};
    where(s.pawn, p);
    where(game::explore_pawn(), mp);
    const int score = !s.reached ? 0 : s.jumps + s.jumps_hold > 0 || s.drift > 300 ? 1 : 2;
    if (auto [it, fresh] = s.score.try_emplace(s.method, score); !fresh) it->second = std::min(it->second, score);
    ++s.counts["walks"];
    if (s.reached) { ++s.counts["reached"]; ++s.counts["reached_" + s.method]; }
    log().write("fl_walk", JsonObj().add("method", s.method).add("hero", s.hero).add("why", why).add("reached", s.reached).add("went_s", s.went_s).add("closest", std::round(s.closest))
                                .add("path", std::round(flat(s.path.front(), s.path.back()))).add("travelled", std::round(s.travelled)).add("jumps", s.jumps)
                                .add("jumps_waiting", s.jumps_hold).add("drift_waiting", std::round(s.drift)).add("back_s", back_s).add("to_player", std::round(flat(p, mp))).add("score", score).add("top_speed", std::round(s.top_speed)));
}

// --- Another hero in the player's place -------------------------------------------------------

// The player becomes another hero, the way the game's own hero change does it (and the co-op follower, explore_follow.cpp).
bool play(const json::Value& st, bool first, double t)
{
    UObject* me = game::explore_pawn();
    if (first) {
        const std::string hero = st["hero"].as_string("Lune");   // the party's name: Gustave is Frey here
        const std::string before = looks_like(me);
        ue::Call c(me, STR("LoadAndActivateCharacter"));
        const bool ok = me && c && c.set_fname(STR("CharacterName"), ue::from_utf8(hero).c_str()).set_bool(STR("HasSwitchCharacter"), true).invoke();
        log().write("fl_play", JsonObj().add("hero", hero).add("called", ok).add("before", before));
    }
    if (t < 3) return false;
    log().write("fl_played", JsonObj().add("looks_like", looks_like(me)));
    return true;
}

bool call(UObject* o, const wchar_t* fn)
{
    ue::Call c(o, fn);
    return o && c && c.invoke();
}

// Is that hero's follower there to be seen? If not, the ways that could bring it, one after the other, until one does.
bool show(const json::Value& st, bool first, float dt)
{
    static const char* kWays[] = {"itself", "refresh", "update", "spawn_all", "active", "appear", "class"};
    constexpr double kEach = 3;
    const std::string hero = st["hero"].as_string("Noah");
    UObject* me = game::explore_pawn();
    UObject* man = ue::get_object(me, STR("BP_AICompanion_CompanionManager"));
    if (first) {
        s.way = 0; s.way_t = 0;
        ue::Call can(man, STR("CanSpawnCompanions"));
        const bool asked = man && can && can.invoke();
        log().write("fl_can_spawn", JsonObj().add("level", game::current_level()).add("manager", man != nullptr).add("asked", asked).add("can", asked && can.out_bool(STR("CanSpawn"))));
    }
    s.way_t += dt;
    if (s.way_t < kEach) return false;
    UObject* f = follower(hero);
    const bool seen = f && !ue::get_bool(f, STR("bHidden"));
    log().write("fl_show", JsonObj().add("hero", hero).add("way", kWays[s.way]).add("there", f != nullptr).add("seen", seen).add("looks_like", looks_like(me)));
    if (seen) { ++s.counts["shown"]; return true; }
    if (++s.way >= std::size(kWays)) { ++s.counts["not_shown"]; return true; }
    s.way_t = 0;
    const std::string way = kWays[s.way];
    bool ok = false;
    if (way == "refresh") ok = call(me, STR("ForceRefreshCharacterAndCompanions"));
    else if (way == "update") ok = call(man, STR("SpawnAndUpdateCompanions"));
    else if (way == "spawn_all") {
        ue::Call on(man, STR("SetCompanionsEnabled"));
        if (man && on) on.set_bool(STR("Enabled"), true).invoke();
        ok = call(man, STR("SpawnAllCompanions"));
    } else if (way == "active") {
        ue::Call a(f, STR("SetCompanionActive"));
        ok = f && a && a.set_bool(STR("IsActive"), true).invoke();
    } else if (way == "appear") ok = f && game::set_pawn_visible(f, true) && call(f, STR("MakeCompanionAppear"));
    else if (way == "class" && !f) {
        UObject* cls = ue::find_class_by_short_name("BP_Pawn_AICompanion_" + hero + "_C");
        ue::Call sp(man, STR("SpawnCompanionFromClass"));
        ok = cls && man && sp && sp.set_object(STR("Companion Class"), cls).invoke();
    }
    log().write("fl_show_try", JsonObj().add("way", way).add("called", ok));
    return false;
}

// She joins the path where she is: at the start, and after the game has moved her.
void join_path(const P3& from)
{
    double best = 1e18;
    for (size_t i = 0; i < s.path.size(); ++i) if (const double d = flat(from, s.path[i]); d < best) { best = d; s.at = i; }
}

int quiet_level() { return s.method == "input" ? 0 : s.method == "quiet2" || s.method == "place" ? 2 : 1; }

bool walk(const json::Value& st, bool first, double t, float dt, std::string& err)
{
    if (first) {
        if (!here()) { err = "walk: no path in this level"; return false; }
        s.method = st["method"].as_string("input");
        if (s.method == "best") s.method = best_method();
        s.hero = st["hero"].as_string("");
        if (s.hero.empty()) s.hero = pick_hero();
        s.pawn = s.hero.empty() ? nullptr : follower(s.hero);
        s.stage = 0; s.stage_t = s.went_s = s.travelled = s.drift = s.order_at = 0;
        s.top_speed = 0; s.closest = 1e9; s.at = 0; s.have_last = false; s.jumps = s.jumps_hold = 0; s.reached = false;
        s.check_at = t + 1;
        s.end = s.path.back();
        if (!s.pawn) { log().write("fl_walk", JsonObj().add("method", s.method).add("why", "no follower").add("reached", false)); ++s.counts["no_follower"]; return true; }
        P3 f{};
        if (where(s.pawn, f)) join_path(f);
        if (quiet_level()) mind(s.pawn, false, quiet_level());
        s.sprint = st["sprint"].as_bool(false);
        if (s.sprint) {   // the gait first, as for the player's own hero in co-op; the speed reached is in fl_pos
            const bool set = game::set_pawn_desired_gait(s.pawn, 2), key = game::pawn_sprint_action(s.pawn, true);
            log().write("fl_sprint", JsonObj().add("gait_set", set).add("action", key).add("gait", game::pawn_gait(s.pawn)).add("desired", game::pawn_gait(s.pawn, true)));
        }
        look_at(s.start, s.end);
        log().write("fl_walk_start", JsonObj().add("method", s.method).add("hero", s.hero).add("from_player", std::round(flat(f, s.start))));
    }
    if (t >= s.check_at) {   // the game may take a follower away at any time
        s.check_at = t + 1;
        const auto all = game::actor_instances(ue::from_utf8("BP_Pawn_AICompanion_" + s.hero + "_C"));
        if (std::find(all.begin(), all.end(), s.pawn) == all.end()) {
            log().write("fl_replaced", JsonObj().add("hero", s.hero).add("now", static_cast<int64_t>(all.size())));
            ++s.counts["replaced"];
            s.pawn = all.empty() ? nullptr : all.front();
            if (!s.pawn) { finish_walk("follower gone", -1); return true; }
            s.have_last = false;
            if (s.stage < 2 && quiet_level()) mind(s.pawn, false, quiet_level());
        }
    }
    P3 p{};
    if (!where(s.pawn, p)) return false;
    s.stage_t += dt;
    if (s.have_last) {
        const double d = flat(p, s.last);
        s.travelled += d;
        if (d > 150 + 1500 * dt) {
            ++(s.stage == 1 ? s.jumps_hold : s.jumps);
            log().write("fl_jump", JsonObj().add("method", s.method).add("stage", s.stage).add("distance", std::round(d)).add("x", std::round(p[0])).add("y", std::round(p[1])).add("to_end", std::round(flat(p, s.end))));
            join_path(p);
        }
    }
    s.last = p; s.have_last = true;
    const double left = flat(p, s.end);
    if (s.stage == 0) {
        s.closest = std::min(s.closest, left);
        if (game::PawnState ps; game::pawn_state(s.pawn, ps)) s.top_speed = std::max(s.top_speed, std::hypot(ps.vel[0], ps.vel[1]));
        if (left <= kReach) { s.reached = true; s.went_s = s.stage_t; }
        if (s.reached || s.stage_t > st["go_s"].as_number(14)) {
            if (!s.reached) s.went_s = s.stage_t;
            s.stage = 1; s.stage_t = 0;
            return false;
        }
        if (s.method == "moveto") {
            if (s.stage_t >= s.order_at) { s.order_at = s.stage_t + 3; if (!order_move(s.pawn, s.end)) { s.stage = 1; s.stage_t = 0; } }
            return false;
        }
        // Next point of the path: far enough ahead for a smooth line.
        while (s.at + 1 < s.path.size() && flat(p, s.path[s.at]) < 110) ++s.at;
        const P3& to = s.path[s.at];
        const double dx = to[0] - p[0], dy = to[1] - p[1], d = std::max(1.0, std::hypot(dx, dy));
        if (s.method == "place") {
            const double go = std::min(d, kPlaceSpeed * dt);
            const double pos[3] = {p[0] + dx / d * go, p[1] + dy / d * go, p[2] + (to[2] - p[2]) * std::min(1.0, go / d)};
            game::teleport_pawn(s.pawn, pos, std::atan2(dy, dx) * 180 / kPi);
            s.last = {pos[0], pos[1], pos[2]};
            s.travelled += go;
        } else game::move_pawn(s.pawn, dx / d, dy / d, 1.0);
        return false;
    }
    if (s.stage == 1 && s.sprint) {
        s.sprint = false;
        game::pawn_sprint_action(s.pawn, false);
        game::set_pawn_desired_gait(s.pawn, 1);
    }
    if (s.stage == 1) {   // left alone at the end: does the game pull her back?
        if (s.reached) s.drift = std::max(s.drift, left);
        if (s.stage_t < st["hold_s"].as_number(6)) return false;
        if (st["keep"].as_bool(false)) { finish_walk("kept away", -1); return true; }
        mind(s.pawn, true, 2);
        s.stage = 2; s.stage_t = 0;
        return false;
    }
    // Given back: does she follow the player again?
    P3 mp{};
    where(game::explore_pawn(), mp);
    const bool back = flat(p, mp) < 500;
    if (!back && s.stage_t < 12) return false;
    if (back) ++s.counts["came_back"];
    finish_walk("done", back ? s.stage_t : -1);
    return true;
}

// The player walks the kept path and comes back: something to follow for the other player's hero.
bool run(const json::Value& st, bool first, double t, std::string& err)
{
    static size_t at = 0;
    static bool back = false, sprint = false;
    static double top = 0;
    if (!here() || s.path.empty()) { err = "run: no path in this level"; return false; }
    UObject* me = game::explore_pawn();
    P3 p{};
    if (!where(me, p)) return false;
    if (first) {
        at = 0; back = false; top = 0;
        look_at(s.path.front(), s.path.back());
        sprint = st["sprint"].as_bool(false);
        if (sprint) { game::set_pawn_desired_gait(me, 2); game::pawn_sprint_action(me, true); }
    }
    if (game::PawnState ps; game::pawn_state(me, ps)) top = std::max(top, std::hypot(ps.vel[0], ps.vel[1]));
    const bool late = t > st["max_s"].as_number(35);
    if (!back && flat(p, s.path.back()) <= kReach) { back = true; at = s.path.size() - 1; }
    if (late || (back && flat(p, s.path.front()) <= kReach)) {
        if (sprint) { game::pawn_sprint_action(me, false); game::set_pawn_desired_gait(me, 1); }
        log().write("fl_run", JsonObj().add("sprint", sprint).add("arrived", !late).add("s", std::round(t * 10) / 10).add("top_speed", std::round(top)));
        ++s.counts[late ? "runs_late" : "runs"];
        return true;
    }
    if (back) while (at > 0 && flat(p, s.path[at]) < 110) --at;
    else while (at + 1 < s.path.size() && flat(p, s.path[at]) < 110) ++at;
    const double dx = s.path[at][0] - p[0], dy = s.path[at][1] - p[1], d = std::max(1.0, std::hypot(dx, dy));
    game::move_pawn(me, dx / d, dy / d, 1.0);
    return false;
}

// The real W key, held: does this player's own keyboard move their hero? Only with the game in front, else the key would go elsewhere.
bool keys(const json::Value& st, bool first, double t, std::string& err)
{
    static P3 from{};
    static bool held = false;
    static double since = 0;   // when the key went down
    auto w_key = [](bool down) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wScan = 0x11;
        in.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP);
        SendInput(1, &in, sizeof in);
    };
    DWORD pid = 0;
    HWND top = GetForegroundWindow();
    const DWORD thread = GetWindowThreadProcessId(top, &pid);
    const bool front = pid == GetCurrentProcessId();
    static double ask_at = 0;
    static int asks = 0;
    if (first) { ask_at = 0; asks = 0; }
    if (!front && !held && t >= ask_at) {   // Windows only lets the program that was used last come to the front: a tap on Alt counts as that
        ask_at = t + 1;
        ++asks;
        HWND mine = nullptr;
        EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM lp) -> BOOL {
            wchar_t cls[64]{};
            GetClassNameW(h, cls, 64);
            if (std::wstring(cls) != L"UnrealWindow" || !IsWindowVisible(h)) return TRUE;
            *reinterpret_cast<HWND*>(lp) = h;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&mine));
        if (mine) {
            const bool joined = thread && thread != GetCurrentThreadId() && AttachThreadInput(GetCurrentThreadId(), thread, TRUE);
            keybd_event(VK_MENU, 0, 0, 0);
            if (IsIconic(mine)) ShowWindow(mine, SW_RESTORE);
            BringWindowToTop(mine);
            SetForegroundWindow(mine);
            keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
            if (joined) AttachThreadInput(GetCurrentThreadId(), thread, FALSE);
        }
    }
    if (first) held = false;
    if (!held) {   // the script brings the game to the front: waited for
        if (!front && t < st["wait"].as_number(12)) return false;
        if (front) { where(game::explore_pawn(), from); since = t; w_key(true); held = true; return false; }
        where(game::explore_pawn(), from);
    }
    if (held && front && t - since < st["s"].as_number(2)) return false;
    if (held) w_key(false);
    P3 p{};
    where(game::explore_pawn(), p);
    log().write("fl_keys", JsonObj().add("pressed", held).add("still_in_front", front).add("asked", asks).add("moved", std::round(flat(from, p))).add("leads", explore::is_pilot()));
    ++s.counts[flat(from, p) > 150 ? "keys_moved" : "keys_still"];
    held = false;
    return true;
}

// Free walking: put near the closest enemy, then only that enemy and this player's own steps. The enemy has to start the fight itself.
bool fight(const json::Value& st, bool first, double t, std::string& err)
{
    static std::string name;
    UObject* me = game::explore_pawn();
    P3 p{}, e{};
    if (!where(me, p)) return false;
    static double look = 0;
    static P3 at{};
    if (first) {
        UObject* enemy = game::find_world_enemy("");
        if (!enemy || !where(enemy, e)) { err = "fight: no enemy in this level"; return false; }
        name = ue::short_name(enemy);
        const double d = std::max(1.0, flat(p, e)), away = std::min(d, st["from"].as_number(500));
        const double to[3] = {e[0] + (p[0] - e[0]) / d * away, e[1] + (p[1] - e[1]) / d * away, e[2] + 60};
        log().write("fl_fight", JsonObj().add("enemy", name).add("off", std::round(d)).add("leads", explore::is_pilot()).add("awake", explore::enemies_here())
                                    .add("detects", ue::get_bool(enemy, STR("EnableDetection"))));
        if (d > away) game::teleport_pawn(me, to, std::atan2(e[1] - p[1], e[0] - p[0]) * 180 / kPi);
        at = e;
        look = 1;
        return false;
    }
    if (t >= look) {   // it walks: where is it now
        look = t + 0.5;
        UObject* enemy = game::find_world_enemy(name);
        if (enemy) where(enemy, at);
        log().write("fl_fight_near", JsonObj().add("off", std::round(flat(p, at))).add("up", std::round(at[2] - p[2])));
    }
    if (t > st["max_s"].as_number(25)) { log().write("fl_fight_none", JsonObj().add("off", std::round(flat(p, at)))); return true; }
    if (t > 1) {
        const double dx = at[0] - p[0], dy = at[1] - p[1], d = std::max(1.0, std::hypot(dx, dy));
        game::move_pawn(me, dx / d, dy / d, 1.0);
    }
    return false;
}

} // namespace

int count(const std::string& name)
{
    auto it = s.counts.find(name);
    return it == s.counts.end() ? 0 : it->second;
}

static bool run_step(const json::Value& st, bool first, double t, float dt, std::string& err)
{
    const std::string op = st["op"].as_string("");
    // Not called during a fight or a loading: the bodies are new ones afterwards, and reading an old one crashed the game (build 103 test).
    static Smooth::Clock::time_point last{};
    const auto now = Smooth::Clock::now();
    const bool gap = Smooth::ms(last, now) > 500;
    last = now;
    if (first || gap) { s.sample_at = 0; s.known_at = t + 3; look_up(); }
    else if (t >= s.known_at) { s.known_at = t + 3; look_up(); }
    // The game opens its pause menu when its window loses the focus: closed, or nothing moves.
    if (t >= s.sample_at) {
        s.sample_at = t + 0.25;
        if (game::pause_menu_visible()) {
            ue::Call c(ue::get_object(game::controller(), STR("PauseMenuWidget")), STR("OnResumeClicked"));
            if (c) c.invoke();
            log().write("fl_pause_closed", JsonObj());
        }
        if (op != "dump" && !game::map_change_in_progress()) sample(op.c_str());
    }
    if (op == "dump") { dump(); return true; }
    if (op == "scout") return scout(st, first, dt, err);
    if (op == "run") return run(st, first, t, err);
    if (op == "play") return play(st, first, t);
    if (op == "keys") return keys(st, first, t, err);
    if (op == "fight") return fight(st, first, t, err);
    if (op == "claim") {   // free walking: takes the lead as a scene would, and gives it back by itself
        log().write("fl_claim", JsonObj().add("led_before", explore::is_pilot()).add("ok", explore::claim_lead("test")));
        return true;
    }
    if (op == "show") return show(st, first, dt);
    if (op == "watch") return t >= st["s"].as_number(4);
    if (op == "walk") return walk(st, first, t, dt, err);
    if (op == "release") {
        const std::string hero = s.hero.empty() ? pick_hero() : s.hero;
        UObject* f = hero.empty() ? nullptr : follower(hero);
        log().write("fl_release", JsonObj().add("hero", hero).add("found", f != nullptr).add("same", f && f == s.pawn));
        if (f) mind(f, true, 2);
        return true;
    }
    if (op == "home") {
        if (!here()) { err = "home: no path in this level"; return false; }
        put_player_home();
        return true;
    }
    if (op == "enemies_on") { game::restore_world_enemies(); return true; }
    err = "unknown follower op: " + op;
    return false;
}

bool step(const json::Value& st, bool first, double t, float dt, std::string& err)
{
    const auto from = Smooth::Clock::now();
    smooth.frame(from, st["op"].as_string(""));
    const bool over = run_step(st, first, t, dt, err);
    smooth.took(Smooth::ms(from, Smooth::Clock::now()));
    return over;
}

} // namespace e33::testrunner::follower_test
