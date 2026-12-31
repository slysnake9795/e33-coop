// Each player walks as their own hero and sees the others' (step 2 of free characters). On in normal play, -e33ownheroes=0 turns it off; a test says it itself.
//
// The game has followers of its own, one body per hero of the party (BP_Pawn_AICompanion_<hero>_C). On each PC the body of another player's
// hero is taken over: its behavior tree is stopped and it walks where that player's own game says they are. Measured with walk-test.ps1
// (builds 87 and 90): steering works that way and the game doesn't pull them back; pushing them with the behavior tree on doesn't.
//  - The game makes new bodies in a fight and in a loading: they are looked up again and taken over again.
//  - The hero being played has a body too, hidden. In the camp there are none until they are asked for, and then they are hidden.
//  - A body keeps the gait the game last gave it: the gait is set here, always.
//  - After a loading the game plays the first hero again: the own hero is set again.
//  - Nobody else follows (Dan's choice, 2026-12-30): each screen shows the own hero and the other players' heroes, every other body is hidden.
// One player still leads (chests, people, fights, ways out). The other one walks the leader's way, some steps behind, or freely (explore_free.cpp).
#include "explore_internal.hpp"

namespace e33::explore::detail::own {

namespace {

constexpr double kBehind = 180;          // how far behind the leader the others walk (units, about centimeters)
constexpr double kFresh = 2.0;           // a position older than this no longer steers anything
constexpr double kBodyGain = 3.0;        // catching up: speed added per unit of distance (1/s). More than for the player's own hero (kFollowGain,
constexpr double kBodyCatchUp = 1.5;     // kCatchUpMax): no camera hangs on a body, and at a sprint it stayed 3 m behind (build 95 test)
constexpr double kStep = 20;             // distance between two points of the leader's way

struct Body {
    FollowCtl c;                         // the player's positions, and the speeds of this body
    proto::PilotState last;              // the newest that came
    std::deque<proto::PilotState> next;  // not shown yet: the body is shown a moment behind, and its moves with it
    proto::PilotState now;               // the one shown at this moment
    pose::Shown pose;
    bool held = false;                   // its own movement is off, it is placed frame by frame (rope, ledge, holds, grapple)
    int specials = 0;
    double special_at = 0;
    double at = -100;
    UObject* pawn = nullptr;
    UObject* brain = nullptr;
    std::string hero;                    // whose body it is
    double look_at = 0, check_at = 0, gait_at = 0;
    double missing_since = -1, hidden_since = -1, ask_at = 0;
    int asked = 0;
    int gait = -1;
    bool in_air = false;
    double air_at = 0, air_z = 0, air_top = 0, air_their = 0, air_off = 0;   // since the player left the ground; how high each went from there
    bool hopped = false;
    int air_undone = 0;                  // the game put it back on the ground in the middle of a jump
    bool far_ok = true;                  // just taken over: may be put in place at once
    int no_walk = 0;                     // times in a row that it had to be freed without having walked in between
    bool woken = false;                  // its movement has been switched on since it was taken over
    double slow_since = -1, glide_until = -1, blocked_log_at = 0;   // held up by something on a way the player walked: see steer
    bool placing = false;                // it can't walk here (seen in the camp): put where the player is, frame by frame
    // Measures since the last line in the log
    int frames = 0, jumps = 0, placed = 0, freed = 0, taken = 0, glides = 0;
    double off_sum = 0, off_max = 0, top = 0, lag_at = 0;   // top: its fastest speed
};

std::map<uint8_t, Body> bodies;
constexpr const char* kFollowers[] = {"Frey", "Lune", "Maelle", "Sciel", "Verso", "Monoco"};
std::set<std::string> hidden;            // heroes whose body this file has hidden, to be shown again when the session ends
size_t sweep_at = 0;                     // next one to look at
int sweep_all = 0;                       // that many looks without a pause (after a fight, a loading or a scene)
double next_sweep = 0, level_at = -100;  // level_at: when this place, or the walk after a fight, began
std::deque<std::array<double, 3>> way;   // where the leader has walked, oldest first
std::string way_level;
uint8_t way_leader = 0xFF;
double next_hero = 0, next_send = 0;
std::string mine;                        // the hero this player walks as
std::string level_seen;
uint32_t seq = 0;
struct { double since = -1, worst = 0, mod_sum = 0, mod_worst = 0; int frames = 0, slow = 0; } smooth;

std::string body_class(const std::string& hero) { return "BP_Pawn_AICompanion_" + (hero == "Frey" ? std::string("Noah") : hero) + "_C"; }   // Gustave

std::string shown_hero(UObject* pawn)
{
    auto it = g_char_of.find(pawn);
    return it == g_char_of.end() ? std::string() : it->second;
}

// The hero to walk as: the one shown if it is this player's, else their first one in the party. None: nothing is changed.
std::string choose_hero(UObject* pawn)
{
    if (!s.net.owner_of) return {};
    const std::string shown = shown_hero(pawn);
    std::string first;
    for (const auto& h : game::party_names()) {
        if (s.net.owner_of(h) != s.me) continue;
        if (h == shown) return h;
        if (first.empty()) first = h;
    }
    return first;
}

bool scene_on() { return game::in_dialogue() || game::playing_cinematic(); }

UObject* controller_of(UObject* pawn)
{
    ue::Call c(pawn, STR("GetController"));
    return pawn && c && c.invoke() ? c.out_object(STR("ReturnValue")) : nullptr;
}

void pass_through(UObject* a, UObject* b, bool on)
{
    UObject* capsule = ue::get_object(a, STR("CapsuleComponent"));
    ue::Call c(capsule, STR("IgnoreActorWhenMoving"));
    if (capsule && c) c.set_object(STR("Actor"), b).set_bool(STR("bShouldIgnore"), on).invoke();
}

bool stop_mind(UObject* brain, UObject* controller)
{
    if (ue::Call m(controller, STR("StopMovement")); controller && m) m.invoke();
    ue::Call l(brain, STR("StopLogic"));
    return brain && l && l.set_string(STR("Reason"), STR("E33Coop")).invoke();
}

// In the camp a body stood still whatever it was told (build 92): its movement is switched on, and what it was like before goes in the log.
void wake(Body& b)
{
    b.woken = true;
    UObject* cmc = ue::get_object(b.pawn, STR("CharacterMovement"));
    auto ask = [](UObject* o, const wchar_t* fn) { ue::Call c(o, fn); return o && c && c.invoke() ? (c.out_bool(STR("ReturnValue")) ? 1 : 0) : -1; };
    game::MoveInfo mi;
    game::move_info(b.pawn, mi);
    const float* top = game::pawn_max_walk_speed(b.pawn);
    log().write("own_wake", JsonObj().add("hero", b.hero).add("mode", mi.move).add("attached", mi.attached).add("active", ask(cmc, STR("IsActive")))
                                .add("ticks", ask(cmc, STR("IsComponentTickEnabled"))).add("actor_ticks", ask(b.pawn, STR("IsActorTickEnabled")))
                                .add("input_ignored", ask(b.pawn, STR("IsMoveInputIgnored"))).add("max_walk", top ? static_cast<double>(*top) : -1.0));
    if (ue::Call c(b.pawn, STR("SetActorTickEnabled")); c) c.set_bool(STR("bEnabled"), true).invoke();
    if (ue::Call c(cmc, STR("SetComponentTickEnabled")); cmc && c) c.set_bool(STR("bEnabled"), true).invoke();
    if (ue::Call c(cmc, STR("SetActive")); cmc && c) c.set_bool(STR("bNewActive"), true).set_bool(STR("bReset"), false).invoke();
    if (mi.move == 0) game::set_movement_mode(b.pawn, 1);   // none -> walking
}

bool show(Body& b)
{
    const bool ok = game::set_pawn_visible(b.pawn, true);
    if (ue::Call a(b.pawn, STR("MakeCompanionAppear")); a) a.invoke();
    b.hidden_since = -1;
    b.far_ok = true;
    hidden.erase(b.hero);
    wake(b);
    bump("own_heroes_shown");
    log().write("own_shown", JsonObj().add("hero", b.hero).add("ok", ok));
    return ok;
}

void take(Body& b, UObject* pawn, uint8_t player)
{
    b.pawn = pawn;
    UObject* controller = controller_of(pawn);
    b.brain = ue::get_object(controller, STR("BrainComponent"));
    const bool quiet = stop_mind(b.brain, controller);
    b.c.speeds_ok = game::pawn_gait_speeds(pawn, b.c.speeds);
    b.c.moving = false;
    b.c.stuck_since = b.c.far_since = b.c.dz_since = -1;
    b.gait = -1;
    b.in_air = false;
    b.held = false;
    b.pose = {};
    b.far_ok = true;
    b.no_walk = 0;
    b.woken = false;
    b.slow_since = b.glide_until = -1;
    b.placing = false;
    b.check_at = s.now + 1;
    ++b.taken;
    if (UObject* me = game::explore_pawn()) {   // the two never block each other's way
        pass_through(me, pawn, true);
        pass_through(pawn, me, true);
    }
    bump("own_heroes_taken");
    log().write("own_taken", JsonObj().add("player", static_cast<int>(player)).add("hero", b.hero).add("quiet", quiet).add("hidden", ue::get_bool(pawn, STR("bHidden")))
                                 .add("walk", b.c.speeds.walk).add("run", b.c.speeds.run).add("sprint", b.c.speeds.sprint));
    if (hidden.count(b.hero) && shown_hero(game::explore_pawn()) != b.hero) show(b);   // hidden by this file while that player was away
}

// Placed frame by frame: the body's own movement is off meanwhile, or it falls a little between two frames, or snaps back to the ground.
void hold(Body& b, bool on)
{
    if (b.held == on) return;
    b.held = on;
    UObject* cmc = ue::get_object(b.pawn, STR("CharacterMovement"));
    if (ue::Call c(cmc, STR("SetComponentTickEnabled")); cmc && c) c.set_bool(STR("bEnabled"), !on).invoke();
    const bool air = b.now.move == 3;
    if (on) game::set_movement_mode(b.pawn, b.now.move <= 6 ? b.now.move : 5, b.now.custom);
    else game::set_movement_mode(b.pawn, air ? 3 : 1);
    if (on) { ++b.specials; b.special_at = s.now; bump("own_heroes_moves"); }
    log().write("own_move", JsonObj().add("hero", b.hero).add("on", on).add("move", static_cast<int>(b.now.move)).add("custom", static_cast<int>(b.now.custom)).add("montage", b.now.montage).add("pose", b.now.pose)
                                .add("s", on ? 0.0 : s.now - b.special_at).add("set_back", b.pose.set_back));
}

// alive: the body is known to be still there, so the game can have it back.
void drop(Body& b, const char* why, bool alive)
{
    if (!b.pawn) return;
    if (alive) {
        hold(b, false);
        if (b.c.speeds_ok) game::set_pawn_sprint_speed(b.pawn, b.c.speeds.sprint);
        if (UObject* me = game::explore_pawn()) { pass_through(me, b.pawn, false); pass_through(b.pawn, me, false); }
        if (ue::Call l(b.brain, STR("RestartLogic")); b.brain && l) l.invoke();
    }
    log().write("own_dropped", JsonObj().add("hero", b.hero).add("why", why).add("given_back", alive));
    b.pawn = b.brain = nullptr;
    b.look_at = s.now + 0.5;
}

// Finds the body again now and then: the game replaces bodies without a word.
void look_up(Body& b, uint8_t player)
{
    if (s.now < b.look_at || !prof::claim_heavy("own_heroes")) return;
    b.look_at = s.now + 1;
    const auto all = game::actor_instances(ue::from_utf8(body_class(b.hero)));
    if (b.pawn && std::find(all.begin(), all.end(), b.pawn) != all.end()) return;
    if (b.pawn) drop(b, "replaced", false);
    if (!all.empty()) { b.missing_since = -1; take(b, all.front(), player); return; }
    if (b.missing_since < 0) b.missing_since = s.now;
    // None in this place (the camp): asked for, a few times at most.
    if (s.now - b.missing_since < 3 || s.now < b.ask_at || b.asked >= 3) return;
    b.ask_at = s.now + 8;
    ++b.asked;
    UObject* man = ue::get_object(game::explore_pawn(), STR("BP_AICompanion_CompanionManager"));
    if (ue::Call on(man, STR("SetCompanionsEnabled")); man && on) on.set_bool(STR("Enabled"), true).invoke();
    ue::Call all_of(man, STR("SpawnAllCompanions"));
    const bool ok = man && all_of && all_of.invoke();
    bump("own_heroes_asked");
    log().write("own_asked", JsonObj().add("hero", b.hero).add("level", game::current_level()).add("called", ok).add("n", b.asked));
}

void put(Body& b, const Rendered& R, const char* why, double off)
{
    game::teleport_pawn(b.pawn, R.pos, R.yaw);
    b.c.stuck_since = b.c.far_since = b.c.dz_since = b.slow_since = b.glide_until = -1;
    b.c.teleport_at = s.now;
    ++b.jumps;
    bump("own_heroes_jumps");
    log().write("own_jump", JsonObj().add("hero", b.hero).add("why", why).add("off", std::round(off)));
}

void set_gait(Body& b, int gait)
{
    if (gait == b.gait && s.now < b.gait_at) return;
    b.gait_at = s.now + 0.5;   // the game may change it back
    if (gait == b.gait && game::pawn_gait(b.pawn, true) == gait) return;
    game::set_pawn_desired_gait(b.pawn, gait);
    b.gait = gait;
}

double sprint_pace(const Body& b) { return (b.c.speeds_ok ? b.c.speeds.sprint : 720) * kBodyCatchUp; }

void steer(Body& b, double dt)
{
    Rendered R;
    const double shown = s.now - b.c.off - (b.c.clock ? kRenderDelay : kRenderDelayNoClock);
    if (!follow_render(b.c, shown, R)) return;
    while (!b.next.empty() && (!b.c.clock || b.next.front().t_ms / 1000.0 <= shown)) { b.now = std::move(b.next.front()); b.next.pop_front(); }
    if (b.now.chr != b.hero || b.now.level != b.last.level) b.now = b.last;
    game::PawnState me;
    if (!game::pawn_state(b.pawn, me)) return;
    const double ex = R.pos[0] - me.pos[0], ey = R.pos[1] - me.pos[1], dz = R.pos[2] - me.pos[2];
    const double off = std::hypot(ex, ey), rv = std::hypot(R.vel[0], R.vel[1]), own = std::hypot(me.vel[0], me.vel[1]);
    ++b.frames;
    b.off_sum += off;
    b.off_max = std::max(b.off_max, off);
    b.top = std::max(b.top, own);
    // Ropes, holds, ledges, grapple, flying, swimming: the body has no such moves of its own. It is put where the player is, frame by frame, and shows the
    // player's animation (explore_pose.cpp).
    const uint8_t mode = b.now.move;
    if (own > 100) b.no_walk = 0;
    const bool special = pose::special(b.now) || (mode == 3 && b.in_air && b.air_undone > 3);
    hold(b, special);
    b.pose.apply(b.pawn, b.now);
    UObject* cmc = ue::get_object(b.pawn, STR("CharacterMovement"));
    double* vel = ue::value_ptr<double>(cmc, STR("Velocity"));
    bool strike = false;   // a montage that moves the body by itself (a dash, a strike): kept where the player is
    if (!special && !b.pose.playing.empty() && !b.now.montage.empty())
        if (ue::Call r(b.pawn, STR("IsPlayingRootMotion")); r && r.invoke()) strike = r.out_bool(STR("ReturnValue"));
    if (b.placing || special || strike) {
        if (special && vel) std::copy(R.vel, R.vel + 3, vel);   // its movement is off: what the animation reads
        game::teleport_pawn(b.pawn, R.pos, R.yaw);
        ++b.placed;
        b.in_air = b.in_air && mode == 3;
        b.c.stuck_since = b.c.far_since = b.c.dz_since = b.slow_since = b.glide_until = -1;
        return;
    }
    // In the air: a jump, a second one, a step off an edge. The body can't leave the ground that is marked for pathfinding by walking (navmesh), so it is
    // set to falling, and as long as it is in the air it flies the player's own curve.
    const bool air = mode == 3;
    if (air && !b.in_air) {
        b.air_at = s.now; b.air_z = me.pos[2]; b.air_top = b.air_their = b.air_off = 0;
        b.hopped = b.now.vz > 100;
        b.air_undone = 0;
        if (ue::Call j(b.pawn, STR("Jump")); b.hopped && j) { j.invoke(); bump("own_heroes_hops"); }
    }
    if (!air && b.in_air) {
        if (ue::Call j(b.pawn, STR("StopJumping")); j) j.invoke();
        if (s.now - b.air_at > 0.2)
            log().write("own_air", JsonObj().add("hero", b.hero).add("jump", b.hopped).add("s", std::round((s.now - b.air_at) * 100) / 100).add("top", std::round(b.air_top)).add("their_top", std::round(b.air_their)).add("off", std::round(b.air_off)).add("undone", b.air_undone));
    }
    b.in_air = air;
    int now_mode = static_cast<int>(ue::get_int(cmc, STR("MovementMode"), -1));
    if (air && now_mode != 3 && (b.hopped ? s.now - b.air_at > 0.03 : dz < -25 || s.now - b.air_at > 0.15)) {
        ++b.air_undone;
        game::set_movement_mode(b.pawn, 3);
        now_mode = 3;
        bump("own_heroes_falls");
    }
    if (air) {
        b.air_top = std::max(b.air_top, me.pos[2] - b.air_z);
        b.air_their = std::max(b.air_their, R.pos[2] - b.air_z);
        b.air_off = std::max(b.air_off, std::hypot(off, dz));
    }
    if (now_mode == 3 && vel && off < kTeleportDistance && std::fabs(dz) < 250) {
        vel[0] = R.vel[0] + 5 * ex;
        vel[1] = R.vel[1] + 5 * ey;
        vel[2] = R.vel[2] + 8 * dz;
        if (!air) vel[2] = std::min(vel[2], -150.0);   // the player stands again: down to the ground
    }
    // Too far, too long: put in place.
    if (b.far_ok && (off > 300 || std::fabs(dz) > 200)) { b.far_ok = false; put(b, R, "taken", off); return; }
    b.far_ok = false;
    if (off > 2 * kTeleportDistance) { put(b, R, "far", off); return; }
    auto lasts = [](double& since, bool is, double s_) { if (!is) { since = -1; return false; } if (since < 0) since = s.now; return s.now - since > s_; };
    if (lasts(b.c.far_since, off > kTeleportDistance, 1.0)) { put(b, R, "far", off); return; }
    if (lasts(b.c.dz_since, std::fabs(dz) > (air ? 400 : 250), 0.7)) { put(b, R, "height", off); return; }
    double vx = R.vel[0] + kBodyGain * ex, vy = R.vel[1] + kBodyGain * ey;
    double v = std::hypot(vx, vy);
    if (lasts(b.c.stuck_since, v > 100 && own < 40 && off > 60, 1.2)) {
        ++b.freed;
        bump("own_heroes_freed");
        put(b, R, "stuck", off);
        if (++b.no_walk == 1) wake(b);
        else if (b.no_walk >= 3) { b.placing = true; log().write("own_placing", JsonObj().add("hero", b.hero)); }
        return;
    }
    // Held up by something on a way the player has just walked: carried on past it at the pace it should have, still with its own steps.
    // Without this it scraped along at a sixth of the pace for two seconds and then jumped (build 102). What holds it is the navmesh: the game walks
    // its followers on it, and puts them back on it every frame when they are set to walk like a player (builds 104 and 106).
    if (lasts(b.slow_since, !air && v > 200 && off > 70 && own < 0.4 * std::min(v, sprint_pace(b)), 0.2) && s.now > b.glide_until) {
        b.glide_until = s.now + 0.5;
        b.slow_since = -1;
        ++b.glides;
        bump("own_heroes_glides");
        if (!b.woken) wake(b);
        if (s.now >= b.blocked_log_at) {
            b.blocked_log_at = s.now + 1;
            log().write("own_blocked", JsonObj().add("hero", b.hero).add("off", std::round(off)).add("speed", std::round(own)).add("want", std::round(v))
                                           .add("x", std::round(me.pos[0])).add("y", std::round(me.pos[1])).add("z", std::round(me.pos[2]))
                                           .add("to_x", std::round(R.pos[0])).add("to_y", std::round(R.pos[1])).add("to_z", std::round(R.pos[2])));
        }
    }
    if (s.now < b.glide_until) {
        if (off < 40 || air) b.glide_until = -1;
        else {
            const double pace = std::min(v, sprint_pace(b)), k = std::min(1.0, pace * dt / off);
            const double to[3] = {me.pos[0] + ex * k, me.pos[1] + ey * k, me.pos[2] + dz * k};
            game::teleport_pawn(b.pawn, to, me.yaw);
            if (double* vel = ue::value_ptr<double>(ue::get_object(b.pawn, STR("CharacterMovement")), STR("Velocity"))) { vel[0] = ex / off * pace; vel[1] = ey / off * pace; }
        }
    }
    if (!b.c.moving && (rv > 30 || off > 60)) b.c.moving = true;
    else if (b.c.moving && rv < 10 && off < 25) b.c.moving = false;
    const double walk = b.c.speeds_ok ? b.c.speeds.walk : 175, run = b.c.speeds_ok ? b.c.speeds.run : 350, sprint = b.c.speeds_ok ? b.c.speeds.sprint : 720;
    if (!b.c.moving || v < 1) return;
    v = std::min(v, sprint * kBodyCatchUp);
    const int gait = v > run * 1.08 || (b.gait == 2 && v > run * 1.02) ? 2 : v > walk * 1.05 || (b.gait >= 1 && v > walk * 0.95) ? 1 : 0;
    if (gait == 2 && b.gait != 2) b.c.sprint_set = std::max(own, run + 15);
    set_gait(b, gait);
    double scale = 1;
    if (gait == 2) {   // full input, or the game refuses the sprint; the pace comes from the sprint speed itself (as in follow_tick)
        const double want = std::clamp(v, run + 15, sprint * kBodyCatchUp);
        b.c.sprint_set = want > b.c.sprint_set ? b.c.sprint_set + (want - b.c.sprint_set) * std::min(1.0, dt / 0.1) : std::max(want, b.c.sprint_set - 1500 * dt);
        if (b.c.speeds_ok) game::set_pawn_sprint_speed(b.pawn, static_cast<float>(b.c.sprint_set));
    } else {
        const float* top = game::pawn_max_walk_speed(b.pawn);
        scale = std::clamp(v / (top && *top > 10 ? static_cast<double>(*top) : gait == 1 ? run : walk), 0.0, 1.0);
    }
    const double n = std::max(1.0, std::hypot(vx, vy));
    if (gait == 2 && s.now >= b.lag_at) {   // why it stays behind at a sprint: asked for against done, four times a second
        b.lag_at = s.now + 0.25;
        const float* top = game::pawn_max_walk_speed(b.pawn);
        log().write("own_lag", JsonObj().add("off", std::round(off)).add("speed", std::round(own)).add("want", std::round(v)).add("set", std::round(b.c.sprint_set)).add("limit", top ? std::round(static_cast<double>(*top)) : -1.0)
                                   .add("leader", std::round(rv)).add("gait", game::pawn_gait(b.pawn, true)).add("aim", std::round(own > 1 ? (me.vel[0] * vx + me.vel[1] * vy) / (own * n) * 100 : 0.0)));
    }
    game::move_pawn(b.pawn, vx / n, vy / n, scale);
}

void body_tick(uint8_t player, Body& b, const std::string& level, double dt)
{
    const bool can = s.now - b.at < kFresh && b.last.level == level && !b.last.chr.empty() && b.last.chr != mine && !(b.last.flags & (proto::kPilotWorldMap | proto::kPilotMount));
    if (!can) {   // that player is loading or gone for a moment: their hero is hidden at once
        if (b.pawn) sweep_all = static_cast<int>(std::size(kFollowers));
        drop(b, "no position", true);
        return;
    }
    if (b.hero != b.last.chr) { drop(b, "other hero", true); b.hero = b.last.chr; b.look_at = 0; b.missing_since = -1; }
    look_up(b, player);
    if (b.pawn && b.held && scene_on()) hold(b, false);
    if (!b.pawn || scene_on()) return;   // a scene hides and moves the followers by itself
    if (s.now >= b.check_at) {
        b.check_at = s.now + 1;
        if (ue::Call r(b.brain, STR("IsRunning")); b.brain && r && r.invoke() && r.out_bool(STR("ReturnValue"))) {
            const bool ok = stop_mind(b.brain, controller_of(b.pawn));
            bump("own_heroes_quieted");
            log().write("own_quieted", JsonObj().add("hero", b.hero).add("ok", ok));
        }
        if (!ue::get_bool(b.pawn, STR("bHidden"))) b.hidden_since = -1;
        else if (b.hidden_since < 0) b.hidden_since = s.now;
        else if (s.now - b.hidden_since > 0.7) {
            show(b);
        }
    }
    steer(b, dt);
}

// Every body that no player steers is hidden: one hero is looked at at a time, because each look goes through all objects of the game (about 1 ms).
// Only hidden, with its mind stopped: without collision it would fall through the ground, and unspawning takes the steered ones along.
void hide_others(UObject* me)
{
    if (s.now < next_sweep || !prof::claim_heavy("own_heroes")) return;
    next_sweep = sweep_all > 0 ? s.now : s.now + 1;
    if (sweep_all > 0) --sweep_all;
    const std::string hero = kFollowers[sweep_at++ % std::size(kFollowers)];
    if (hero == mine) return;   // the game hides that one itself
    for (UObject* o : game::actor_instances(ue::from_utf8(body_class(hero)))) {
        bool steered = false;
        for (const auto& [player, b] : bodies) steered |= b.pawn == o || (b.hero == hero && !b.pawn && (s.now - b.at < kFresh || s.now - level_at < 5));   // about to be taken over
        if (steered || ue::get_bool(o, STR("bHidden"))) continue;
        UObject* controller = controller_of(o);
        stop_mind(ue::get_object(controller, STR("BrainComponent")), controller);
        pass_through(me, o, true);
        for (const auto& [player, b] : bodies) if (b.pawn) pass_through(b.pawn, o, true);
        ue::Call h(o, STR("SetActorHiddenInGame"));
        const bool ok = h && h.set_bool(STR("bNewHidden"), true).invoke();
        if (hidden.insert(hero).second || !ok) log().write("own_hidden", JsonObj().add("hero", hero).add("ok", ok));
        bump("own_heroes_hidden");
    }
}

// The session is over: the game's followers are back as they were.
void unhide_all()
{
    UObject* me = world_ready() ? game::explore_pawn() : nullptr;
    const std::string shown = me ? shown_hero(me) : std::string();
    for (const auto& hero : hidden) {
        if (!me || hero == shown) continue;
        for (UObject* o : game::actor_instances(ue::from_utf8(body_class(hero)))) {
            if (ue::Call h(o, STR("SetActorHiddenInGame")); h) h.set_bool(STR("bNewHidden"), false).invoke();
            pass_through(me, o, false);
            if (UObject* brain = ue::get_object(controller_of(o), STR("BrainComponent")); brain)
                if (ue::Call l(brain, STR("RestartLogic")); l) l.invoke();
        }
    }
    if (!hidden.empty()) log().write("own_unhidden", JsonObj().add("heroes", static_cast<int64_t>(hidden.size())).add("now", me != nullptr));
    hidden.clear();
}

// This player becomes their own hero, the way the game's own hero change does it.
void hero_tick(UObject* pawn, bool world_map)
{
    if (s.now < next_hero || scene_on() || world_map) return;
    next_hero = s.now + 1;
    mine = choose_hero(pawn);
    if (mine.empty()) { mine = shown_hero(pawn); return; }
    const std::string shown = shown_hero(pawn);
    if (shown == mine) return;
    ue::Call c(pawn, STR("LoadAndActivateCharacter"));
    const bool ok = c && c.set_fname(STR("CharacterName"), ue::from_utf8(mine).c_str()).set_bool(STR("HasSwitchCharacter"), true).invoke();
    bump(ok ? "own_hero_switches" : "own_hero_switch_errors");
    log().write("own_hero", JsonObj().add("from", shown).add("to", mine).add("ok", ok));
    if (ok) g_char_of[pawn] = mine;
}

// Not leading: the others learn where this player is, too (the leader's own positions: pilot_tick).
void send_tick(UObject* pawn, const std::string& level)
{
    if (is_pilot() || s.now < next_send) return;
    next_send = std::max(next_send + kPilotPeriod, s.now - kPilotPeriod);
    game::PawnState ps;
    if (!game::pawn_state(pawn, ps)) return;
    proto::PilotState m;
    m.pilot = s.me;
    m.seq = ++seq;
    m.level = level;
    m.x = ps.pos[0]; m.y = ps.pos[1]; m.z = ps.pos[2]; m.yaw = ps.yaw;
    m.vx = ps.vel[0]; m.vy = ps.vel[1]; m.vz = ps.vel[2];
    game::MoveInfo mi;
    if (game::move_info(pawn, mi)) {
        m.move = mi.move < 0 ? proto::kMoveUnknown : static_cast<uint8_t>(mi.move);
        m.custom = static_cast<uint8_t>(mi.custom);
        m.flags = static_cast<uint8_t>((mi.mount ? proto::kPilotMount : 0) | (mi.world_map ? proto::kPilotWorldMap : 0) | (mi.attached ? proto::kPilotAttached : 0));
    }
    m.t_ms = 1 + static_cast<uint32_t>(std::fmod(s.now * 1000.0, 4.0e9));
    m.chr = shown_hero(pawn);
    pose::read(pawn, m);
    s.net.publish(m, false);
}

// Every 5 s: how smooth the game runs, the mod's share of it, and how well each body keeps up.
void log_tick(double dt)
{
    smooth.worst = std::max(smooth.worst, dt);
    ++smooth.frames;
    if (dt > 0.05) ++smooth.slow;
    smooth.mod_sum += prof::last().total_ms;
    smooth.mod_worst = std::max(smooth.mod_worst, prof::last().total_ms);
    if (smooth.since < 0) smooth.since = s.now;
    const double all = s.now - smooth.since;
    if (all < 5) return;
    std::string list = "[";
    for (auto& [player, b] : bodies) {
        if (list.size() > 1) list += ",";
        list += JsonObj().add("player", static_cast<int>(player)).add("hero", b.hero).add("steered", b.pawn != nullptr).add("frames", b.frames).add("off", b.frames ? std::round(b.off_sum / b.frames) : -1.0)
                    .add("off_max", std::round(b.off_max)).add("top_speed", std::round(b.top)).add("jumps", b.jumps).add("placed", b.placed).add("freed", b.freed).add("glides", b.glides).add("taken", b.taken).str();
        b.frames = b.jumps = b.placed = b.freed = b.taken = b.glides = 0;
        b.off_sum = b.off_max = b.top = 0;
    }
    log().write("own_state", JsonObj().add("me", mine).add("leads", is_pilot()).add("fps", std::round(smooth.frames / all)).add("worst_ms", std::round(smooth.worst * 1000)).add("slow", smooth.slow)
                                 .add("mod_ms", std::round(smooth.mod_sum / smooth.frames * 100) / 100).add("mod_worst_ms", std::round(smooth.mod_worst * 10) / 10).raw("bodies", list + "]"));
    smooth = {};
}

} // namespace

bool scene_on_here() { return scene_on(); }

bool on()
{
    static const std::wstring a = cmdline::arg(L"e33ownheroes");
    static const bool v = a == L"1" || (a.empty() && !cmdline::test_mode());
    return v;
}

void received(const proto::PilotState& p)
{
    Body& b = bodies[p.pilot];
    if (s.now - b.at < 5 && p.seq + 1000 > b.last.seq && p.seq <= b.last.seq && p.level == b.last.level && p.t_ms <= b.last.t_ms) return;   // late
    if (p.level != b.last.level || p.t_ms < b.last.t_ms) b.next.clear();
    b.last = p;
    b.next.push_back(p);
    if (b.next.size() > 60) b.next.pop_front();
    b.at = s.now;
    follow_push(b.c, p);
}

void trail(const proto::PilotState& p, const double me[3], Rendered& R)
{
    if (!on() || (p.flags & (proto::kPilotWorldMap | proto::kPilotMount))) return;
    auto gap = [](const std::array<double, 3>& a, const double* b) { return std::hypot(a[0] - b[0], a[1] - b[1]); };
    if (p.level != way_level || p.pilot != way_leader || (!way.empty() && (gap(way.back(), R.pos) > 400 || std::fabs(way.back()[2] - R.pos[2]) > 400))) {
        way.clear();
        way_level = p.level;
        way_leader = p.pilot;
    }
    if (way.empty() || gap(way.back(), R.pos) >= kStep || std::fabs(way.back()[2] - R.pos[2]) >= kStep) way.push_back({R.pos[0], R.pos[1], R.pos[2]});
    while (way.size() > 60) way.pop_front();
    // Back along the way, from where the leader is now.
    double left = kBehind;
    double at[3] = {R.pos[0], R.pos[1], R.pos[2]};
    for (size_t i = way.size(); i-- > 0;) {
        const auto& q = way[i];
        const double d = gap(q, at);
        if (d >= left && d > 1e-6) {
            const double k = left / d, dx = (at[0] - q[0]) / d, dy = (at[1] - q[1]) / d, v = std::hypot(R.vel[0], R.vel[1]);
            for (int n = 0; n < 3; ++n) R.pos[n] = at[n] + (q[n] - at[n]) * k;
            R.vel[0] = dx * v; R.vel[1] = dy * v;   // the leader's speed, in the direction the way had there
            R.yaw = std::atan2(dy, dx) * 57.29578;
            return;
        }
        left -= d;
        for (int n = 0; n < 3; ++n) at[n] = q[n];
    }
    // The leader has hardly moved here yet (after a loading, a fight, a jump): stay where this hero is, or come up to that distance.
    const double dx = me[0] - R.pos[0], dy = me[1] - R.pos[1], d = std::hypot(dx, dy);
    if (d > kBehind) { R.pos[0] += dx / d * kBehind; R.pos[1] += dy / d * kBehind; }
    else { R.pos[0] = me[0]; R.pos[1] = me[1]; }
    R.vel[0] = R.vel[1] = R.vel[2] = 0;
}

void forget(uint8_t player)
{
    if (auto it = bodies.find(player); it != bodies.end()) { drop(it->second, "player left", world_ready()); bodies.erase(it); }
    sweep_all = static_cast<int>(std::size(kFollowers));
}

void release_all(const char* why)
{
    for (auto& [player, b] : bodies) drop(b, why, world_ready());
    bodies.clear();
    way.clear();
    unhide_all();
}

void tick(double dt)
{
    static const bool measure = on() || !cmdline::arg(L"e33ownheroes").empty();   // =0: only the measures, to compare with
    if (!measure) return;
    if (!sharing()) { if (!hidden.empty()) unhide_all(); return; }   // nobody else here any more
    log_tick(dt);
    if (!on()) return;
    UObject* pawn = game::explore_pawn();
    const std::string level = pawn && !game::in_battle() && !game::map_change_in_progress() ? game::current_level() : std::string();
    if (level != level_seen) {   // a fight or a loading: the bodies are not the same ones afterwards
        level_seen = level;
        level_at = s.now;
        for (auto& [player, b] : bodies) { drop(b, level.empty() ? "fight or loading" : "new place", false); b.asked = 0; b.missing_since = b.hidden_since = -1; b.look_at = s.now + 1; }
        next_hero = std::max(next_hero, s.now + 0.5);
        hidden.clear();   // new bodies, shown
        sweep_all = 2 * static_cast<int>(std::size(kFollowers));
    }
    if (level.empty()) return;
    game::MoveInfo mi;
    const bool world_map = game::move_info(pawn, mi) && (mi.world_map || mi.mount);
    hero_tick(pawn, world_map);
    send_tick(pawn, level);
    if (world_map) return;
    for (auto& [player, b] : bodies) body_tick(player, b, level, dt);
    static bool scene_before = false;
    if (scene_on()) { scene_before = true; return; }   // a scene shows and hides them as it needs
    if (scene_before) { scene_before = false; sweep_all = static_cast<int>(std::size(kFollowers)); }
    hide_others(pawn);
}

} // namespace e33::explore::detail::own
