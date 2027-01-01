// Each player walks as their own hero and sees the others' (step 2 of free characters). Always on.
//
// The game has followers of its own, one body per hero of the party (BP_Pawn_AICompanion_<hero>_C). On each PC the body of another player's
// hero is taken over: its behavior tree is stopped, its own movement is off, and it is put where that player's own game says they are, frame by frame,
// with their speed and way of moving, from which the game's animation makes the steps (docs/DECISIONS.md D44).
//  - The game makes new bodies in a fight, in a loading and after some cutscenes: they are looked up again and taken over again. An old one is destroyed
//    at once but thrown away up to a minute later, so each body is checked in every frame (D61).
//  - Both play the same hero while the team has only one (the prologue: Gustave). Then that hidden body shows the other player.
//  - The hero being played has a body too, hidden. In the camp there are none until they are asked for, and then they are hidden.
//  - A body keeps the gait the game last gave it: the gait is set here, always.
//  - After a loading the game plays the first hero again: the own hero is set again.
//  - Nobody else follows (Dan's choice, 2026-12-30): each screen shows the own hero and the other players' heroes, every other body is hidden.
// A player without a hero of their own only watches: watch_tick.
// Who leads, and what the other players can do meanwhile: explore_free.cpp.
#include "explore_internal.hpp"
#include "coop.hpp"

namespace e33::explore::detail::own {

namespace {

constexpr double kFresh = 2.0;           // a position older than this no longer steers anything
constexpr double kCut = 300;             // moved further than this within a frame, or faster than kTooFast: put there, not walked there
constexpr double kTooFast = 3000;

struct Body {
    FollowCtl c;                         // the player's positions, and the speeds of this body
    proto::PilotState last;              // the newest that came
    std::deque<proto::PilotState> next;  // not shown yet: the body is shown a moment behind, and its moves with it
    proto::PilotState now;               // the one shown at this moment
    pose::Shown pose;
    bool held = false;                   // its own movement is off
    int mode = -1, custom = 0;           // the way of moving it was given
    double mode_at = 0, taller = 0;      // taller: its middle is that much higher above the ground than the player's
    double pos[3]{};                     // where it was put last
    bool put_once = false;
    double special_at = 0;
    double at = -100;
    UObject* pawn = nullptr;
    ue::Kept kept;                       // the same: the game can destroy a body at any time, and then it is let go before anything uses it
    ue::Kept stuck;                      // a body that didn't go where it was put; not taken again before stuck_until
    double stuck_until = 0, off_since = -1;
    std::string hero;                    // whose body it is
    double look_at = 0, check_at = 0, gait_at = 0;
    double missing_since = -1, hidden_since = -1, ask_at = 0;
    int asked = 0;
    int gait = -1;
    // Measures since the last line in the log
    int frames = 0, jumps = 0, taken = 0;
    double off_sum = 0, off_max = 0, top = 0, look_log_at = 0;   // off: how far the game itself moved it between two frames; top: its fastest speed
};

std::map<uint8_t, Body> bodies;
constexpr const char* kFollowers[] = {"Frey", "Lune", "Maelle", "Sciel", "Verso", "Monoco"};
std::set<std::string> hidden;            // heroes whose body this file has hidden, to be shown again when the session ends
size_t sweep_at = 0;                     // next one to look at
int sweep_all = 0;                       // that many looks without a pause (after a fight, a loading or a scene)
double next_sweep = 0, level_at = -100;  // level_at: when this place, or the walk after a fight, began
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

UObject* brain_of(UObject* pawn) { return ue::get_object(controller_of(pawn), STR("BrainComponent")); }

bool stop_mind(UObject* brain, UObject* controller)
{
    if (ue::Call m(controller, STR("StopMovement")); controller && m) m.invoke();
    ue::Call l(brain, STR("StopLogic"));
    return brain && l && l.set_string(STR("Reason"), STR("E33Coop")).invoke();
}

// A body can be asleep (in the camp, or right after a loading): then its animation doesn't run either. What it was like before goes in the log.
void wake(Body& b)
{
    UObject* cmc = ue::get_object(b.pawn, STR("CharacterMovement"));
    auto ask = [](UObject* o, const wchar_t* fn) { ue::Call c(o, fn); return o && c && c.invoke() ? (c.out_bool(STR("ReturnValue")) ? 1 : 0) : -1; };
    game::MoveInfo mi;
    game::move_info(b.pawn, mi);
    const float* top = game::pawn_max_walk_speed(b.pawn);
    log().write("own_wake", JsonObj().add("hero", b.hero).add("mode", mi.move).add("attached", mi.attached).add("active", ask(cmc, STR("IsActive")))
                                .add("ticks", ask(cmc, STR("IsComponentTickEnabled"))).add("actor_ticks", ask(b.pawn, STR("IsActorTickEnabled")))
                                .add("input_ignored", ask(b.pawn, STR("IsMoveInputIgnored"))).add("max_walk", top ? static_cast<double>(*top) : -1.0));
    if (ue::Call c(b.pawn, STR("SetActorTickEnabled")); c) c.set_bool(STR("bEnabled"), true).invoke();
    if (ue::Call c(cmc, STR("SetActive")); cmc && c) c.set_bool(STR("bNewActive"), true).set_bool(STR("bReset"), false).invoke();
    b.held = false;   // that may have switched its movement on again
    b.mode = -1;
}

bool show(Body& b)
{
    const bool ok = game::set_pawn_visible(b.pawn, true);
    if (ue::Call a(b.pawn, STR("MakeCompanionAppear")); a) a.invoke();
    b.hidden_since = -1;
    hidden.erase(b.hero);
    wake(b);
    bump("own_heroes_shown");
    log().write("own_shown", JsonObj().add("hero", b.hero).add("ok", ok));
    return ok;
}

void take(Body& b, UObject* pawn, uint8_t player)
{
    b.pawn = pawn;
    b.kept = ue::Kept(pawn);
    b.off_since = -1;
    UObject* controller = controller_of(pawn);
    const bool quiet = stop_mind(ue::get_object(controller, STR("BrainComponent")), controller);
    b.c.speeds_ok = game::pawn_gait_speeds(pawn, b.c.speeds);
    b.gait = -1;
    b.held = b.put_once = false;
    b.mode = -1;
    b.pose = {};
    auto half = [](UObject* p) {
        ue::Call c(ue::get_object(p, STR("CapsuleComponent")), STR("GetScaledCapsuleHalfHeight"));
        return p && c && c.invoke() ? c.out_double(STR("ReturnValue"), 0) : 0.0;
    };
    const double its = half(pawn), mine_is = half(game::explore_pawn());   // the player's own hero there is of the same kind as the one here
    b.taller = its > 0 && mine_is > 0 && std::fabs(its - mine_is) < 60 ? its - mine_is : 0;
    b.check_at = s.now + 1;
    ++b.taken;
    if (UObject* me = game::explore_pawn()) {   // the two never block each other's way
        pass_through(me, pawn, true);
        pass_through(pawn, me, true);
    }
    bump("own_heroes_taken");
    log().write("own_taken", JsonObj().add("player", static_cast<int>(player)).add("hero", b.hero).add("quiet", quiet).add("hidden", ue::get_bool(pawn, STR("bHidden")))
                                 .add("walk", b.c.speeds.walk).add("run", b.c.speeds.run).add("sprint", b.c.speeds.sprint).add("half", its).add("my_half", mine_is));
    wake(b);
    if (hidden.count(b.hero) && shown_hero(game::explore_pawn()) != b.hero) show(b);   // hidden by this file while that player was away
}

// While it is placed frame by frame, the body's own movement is off, or it falls a little between two frames, or snaps back to the ground.
void hold(Body& b, bool on)
{
    if (b.held == on) return;
    b.held = on;
    b.mode = -1;
    UObject* cmc = ue::get_object(b.pawn, STR("CharacterMovement"));
    if (ue::Call c(cmc, STR("SetComponentTickEnabled")); cmc && c) c.set_bool(STR("bEnabled"), !on).invoke();
    if (!on) game::set_movement_mode(b.pawn, 1);
}

// The way of moving (walking, in the air, a rope, a wall), from which the game's animation takes the pose.
void set_mode(Body& b, UObject* cmc)
{
    const int want = b.now.move == proto::kMoveUnknown || b.now.move == 2 ? 1 : b.now.move, custom = want == 6 ? b.now.custom : 0;
    if (want == b.mode && custom == b.custom) {
        if (s.now < b.mode_at) return;
        b.mode_at = s.now + 0.25;   // the game may change it back; walking has two numbers
        const int is = static_cast<int>(ue::get_int(cmc, STR("MovementMode"), -1));
        if (is == want || (want == 1 && is == 2)) return;
        bump("own_heroes_mode_again");
    }
    const bool leaves = want == 3 && b.mode == 1, was = b.mode == 6 || b.mode == 0, is_special = want == 6 || want == 0;
    if (was != is_special || (is_special && (want != b.mode || custom != b.custom))) {
        if (is_special) { b.special_at = s.now; bump("own_heroes_moves"); }
        log().write("own_move", JsonObj().add("hero", b.hero).add("on", is_special).add("move", want).add("custom", custom).add("montage", b.now.montage).add("pose", b.now.pose)
                                    .add("s", is_special ? 0.0 : s.now - b.special_at).add("set_back", b.pose.set_back));
    }
    b.mode = want;
    b.custom = custom;
    b.mode_at = s.now + 0.25;
    game::set_movement_mode(b.pawn, want, custom);
    if (leaves && b.now.vz > 100)
        if (ue::Call j(b.pawn, STR("OnJumped")); j) { j.invoke(); bump("own_heroes_hops"); }   // what the game tells its animation at a jump
}

void set_hidden(UObject* pawn, bool on)
{
    if (ue::Call h(pawn, STR("SetActorHiddenInGame")); pawn && h) h.set_bool(STR("bNewHidden"), on).invoke();
}

// alive: the body is known to be still there, so the game can have it back.
void drop(Body& b, const char* why, bool alive)
{
    if (!b.pawn) return;
    alive = alive && b.kept.get();
    if (b.pawn == game::explore_pawn()) {   // watch_tick
        hold(b, false);
    } else if (alive) {
        hold(b, false);
        if (UObject* me = game::explore_pawn()) { pass_through(me, b.pawn, false); pass_through(b.pawn, me, false); }
        if (b.hero == mine) set_hidden(b.pawn, true);   // the game keeps the body of the played hero hidden, asleep
        else if (UObject* brain = brain_of(b.pawn)) { if (ue::Call l(brain, STR("RestartLogic")); l) l.invoke(); }
    }
    log().write("own_dropped", JsonObj().add("hero", b.hero).add("why", why).add("given_back", alive));
    b.pawn = nullptr;
    b.kept = {};
    b.look_at = s.now + 0.5;
}

// Finds the body again now and then: the game replaces bodies without a word.
void look_up(Body& b, uint8_t player)
{
    if (s.now < b.look_at || !prof::claim_heavy("own_heroes")) return;
    b.look_at = s.now + 1;
    auto all = game::actor_instances(ue::from_utf8(body_class(b.hero)));
    if (s.now < b.stuck_until) std::erase_if(all, [&](UObject* o) { return b.stuck.is(o); });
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

void set_gait(Body& b, int gait)
{
    if (gait == b.gait && s.now < b.gait_at) return;
    b.gait_at = s.now + 0.5;   // the game may change it back
    if (gait == b.gait && game::pawn_gait(b.pawn, true) == gait) return;
    game::set_pawn_desired_gait(b.pawn, gait);
    b.gait = gait;
}

void place(Body& b, double dt)
{
    Rendered R;
    const double shown = s.now - b.c.off - (b.c.clock ? kRenderDelay : kRenderDelayNoClock);
    if (!follow_render(b.c, shown, R)) return;
    while (!b.next.empty() && (!b.c.clock || b.next.front().t_ms / 1000.0 <= shown)) { b.now = std::move(b.next.front()); b.next.pop_front(); }
    if (b.now.chr != b.hero || b.now.level != b.last.level) b.now = b.last;
    game::PawnState me;
    if (!game::pawn_state(b.pawn, me)) return;
    hold(b, true);
    UObject* cmc = ue::get_object(b.pawn, STR("CharacterMovement"));
    set_mode(b, cmc);
    const double to[3] = {R.pos[0], R.pos[1], R.pos[2] + b.taller};
    const double step = std::hypot(to[0] - b.pos[0], to[1] - b.pos[1], to[2] - b.pos[2]);
    const bool cut = !b.put_once || (step > kCut && step > kTooFast * dt);
    const bool ground = b.mode == 1;
    const double v = std::hypot(R.vel[0], R.vel[1]);
    ++b.frames;
    if (b.put_once) {
        const double off = std::hypot(me.pos[0] - b.pos[0], me.pos[1] - b.pos[1], me.pos[2] - b.pos[2]);
        b.off_sum += off;
        b.off_max = std::max(b.off_max, off);
        // It doesn't go where it is put: a body that the game has given up. Another one is looked for, or the player's hero would be nowhere to be seen.
        if (off < 300) b.off_since = -1;
        else if (b.off_since < 0) b.off_since = s.now;
        else if (s.now - b.off_since > 0.5 && b.pawn != game::explore_pawn()) {
            bump("own_heroes_stuck");
            b.stuck = b.kept;
            b.stuck_until = s.now + 10;
            drop(b, "stays where it is", false);
            b.look_at = 0;
            return;
        }
        if (cut) { ++b.jumps; bump("own_heroes_jumps"); log().write("own_jump", JsonObj().add("hero", b.hero).add("off", std::round(step))); }
    }
    b.top = std::max(b.top, v);
    // What the animation reads: the speed, whether the player steers (or it brakes), and the gait.
    if (double* vel = ue::value_ptr<double>(cmc, STR("Velocity"))) { vel[0] = R.vel[0]; vel[1] = R.vel[1]; vel[2] = ground ? 0 : R.vel[2]; }
    if (double* push = ue::value_ptr<double>(cmc, STR("Acceleration"))) {
        push[0] = v > 30 ? R.vel[0] / v * 1500 : 0;
        push[1] = v > 30 ? R.vel[1] / v * 1500 : 0;
        push[2] = 0;
    }
    if (ground && v > 10) {
        const double walk = b.c.speeds_ok ? b.c.speeds.walk : 175, run = b.c.speeds_ok ? b.c.speeds.run : 350;
        set_gait(b, v > run * 1.08 || (b.gait == 2 && v > run * 1.02) ? 2 : v > walk * 1.05 || (b.gait >= 1 && v > walk * 0.95) ? 1 : 0);
    }
    b.pose.apply(b.pawn, b.now);
    game::teleport_pawn(b.pawn, to, R.yaw, cut);
    std::copy(to, to + 3, b.pos);
    b.put_once = true;
    if (s.now >= b.look_log_at && v > 100) {   // now and then: does the game see it walk
        b.look_log_at = s.now + 2;
        log().write("own_look", JsonObj().add("hero", b.hero).add("theirs", std::round(v)).add("speed", std::round(std::hypot(me.vel[0], me.vel[1]))).add("mode", b.mode).add("gait", game::pawn_gait(b.pawn)).add("wanted", b.gait)
                                    .add("state", ue::get_int(b.pawn, STR("MovementState"), -1)).add("input", ue::get_bool(b.pawn, STR("bHasMovementInput"))).add("yaw_off", std::round(std::remainder(me.yaw - R.yaw, 360.0))));
    }
}

void body_tick(uint8_t player, Body& b, const std::string& level, double dt)
{
    const bool can = s.now - b.at < kFresh && b.last.level == level && !b.last.chr.empty() && !(b.last.flags & (proto::kPilotWorldMap | proto::kPilotMount));
    if (!can) {   // that player is loading or gone for a moment: their hero is hidden at once
        if (b.pawn) sweep_all = static_cast<int>(std::size(kFollowers));
        drop(b, "no position", true);
        return;
    }
    if (b.hero != b.last.chr) { drop(b, "other hero", true); b.hero = b.last.chr; b.look_at = 0; b.missing_since = -1; }
    if (b.pawn && !b.kept.get()) {
        bump("own_heroes_gone");
        drop(b, "destroyed by the game", false);
        b.look_at = 0;
        b.asked = 0;
        b.missing_since = b.hidden_since = -1;
    }
    if (b.pawn || !scene_on()) look_up(b, player);   // in a scene the game still makes and destroys bodies
    if (b.pawn && b.held && scene_on()) {
        hold(b, false);
        if (b.hero == mine) set_hidden(b.pawn, true);   // no second Gustave in a scene; shown again after it
    }
    if (!b.pawn || scene_on()) return;   // a scene hides and moves the followers by itself
    if (s.now >= b.check_at) {
        b.check_at = s.now + 1;
        UObject* brain = brain_of(b.pawn);
        if (ue::Call r(brain, STR("IsRunning")); brain && r && r.invoke() && r.out_bool(STR("ReturnValue"))) {
            const bool ok = stop_mind(brain, controller_of(b.pawn));
            bump("own_heroes_quieted");
            log().write("own_quieted", JsonObj().add("hero", b.hero).add("ok", ok));
        }
        if (!ue::get_bool(b.pawn, STR("bHidden"))) b.hidden_since = -1;
        else if (b.hidden_since < 0) b.hidden_since = s.now;
        else if (s.now - b.hidden_since > 0.7) {
            show(b);
        }
    }
    place(b, dt);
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
    if (is_pilot() || watching() || s.now < next_send) return;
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

// The camera turns behind the hero again when nobody has touched it for a while.
void watch_camera(double yaw, double speed, double dt)
{
    static double set = 0, touched = -100;
    UObject* pc = game::controller();
    ue::Call g(pc, STR("GetControlRotation"));
    if (!pc || !g || g.param_size(STR("ReturnValue")) != 24 || !g.invoke()) return;
    double r[3];
    std::memcpy(r, g.param_ptr(STR("ReturnValue")), sizeof r);   // pitch, yaw, roll
    if (std::fabs(std::remainder(r[1] - set, 360.0)) > 0.5) touched = s.now;
    set = r[1];
    if (s.now - touched < 3 || speed < 100) return;
    const double off = std::remainder(yaw - r[1], 360.0);
    r[1] = set = r[1] + std::clamp(off * std::min(1.0, dt * 1.5), -90 * dt, 90 * dt);
    ue::Call c(pc, STR("SetControlRotation"));
    if (c && c.param_size(STR("NewRotation")) == sizeof r) c.set_raw(STR("NewRotation"), r).invoke();
}

// This player only watches: their own hero is put where the one who plays has theirs, frame by frame like the other heroes' bodies.
void watch_tick(UObject* pawn, const std::string& level, double dt)
{
    static bool was = false;
    static UObject* held = nullptr;
    const bool on = watching() && !is_pilot();
    if (on != was) {
        was = on;
        log().write("own_watch", JsonObj().add("on", on).add("player", only_player()));
        if (on) {
            const auto team = game::party_names();
            if (team.size() == 1) ui::toast("watching", {s.net.name_of(static_cast<uint8_t>(only_player())), e33::coop::hero_label(team.front())}, 8.0);
        } else {
            if (auto it = std::find_if(bodies.begin(), bodies.end(), [&](auto& e) { return e.second.pawn == pawn; }); it != bodies.end()) drop(it->second, "plays now", true);
            UObject* cmc = held == pawn ? ue::get_object(pawn, STR("CharacterMovement")) : nullptr;   // a fight or a loading may have come in between
            if (ue::Call c(cmc, STR("SetComponentTickEnabled")); cmc && c) { c.set_bool(STR("bEnabled"), true).invoke(); game::set_movement_mode(pawn, 1); }
            held = nullptr;
        }
    }
    if (!on) return;
    const auto it = bodies.find(static_cast<uint8_t>(only_player()));
    if (it == bodies.end()) return;
    Body& b = it->second;
    const bool can = s.now - b.at < kFresh && b.last.level == level && !scene_on();
    if (b.pawn != pawn) {
        if (b.pawn) drop(b, "watched", true);
        if (!can) return;
        b.pawn = held = pawn;
        b.kept = ue::Kept(pawn);
        b.hero = b.last.chr;
        b.c.speeds_ok = game::pawn_gait_speeds(pawn, b.c.speeds);
        b.gait = b.mode = -1;
        b.held = b.put_once = false;
        b.taller = 0;
        b.pose = {};
        log().write("own_watched", JsonObj().add("player", only_player()).add("hero", b.hero));
    }
    if (!can) { hold(b, false); return; }   // a scene moves the hero by itself
    place(b, dt);
    watch_camera(b.now.yaw, std::hypot(b.now.vx, b.now.vy), dt);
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
                    .add("off_max", std::round(b.off_max)).add("top_speed", std::round(b.top)).add("jumps", b.jumps).add("taken", b.taken).str();
        b.frames = b.jumps = b.taken = 0;
        b.off_sum = b.off_max = b.top = 0;
    }
    log().write("own_state", JsonObj().add("me", mine).add("leads", is_pilot()).add("fps", std::round(smooth.frames / all)).add("worst_ms", std::round(smooth.worst * 1000)).add("slow", smooth.slow)
                                 .add("mod_ms", std::round(smooth.mod_sum / smooth.frames * 100) / 100).add("mod_worst_ms", std::round(smooth.mod_worst * 10) / 10).raw("bodies", list + "]"));
    smooth = {};
}

} // namespace

bool scene_on_here() { return scene_on(); }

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

bool place_of(uint8_t player, const std::string& level, double pos[3])
{
    const auto it = bodies.find(player);
    if (it == bodies.end() || s.now - it->second.at > kFresh || it->second.last.level != level) return false;
    pos[0] = it->second.last.x; pos[1] = it->second.last.y; pos[2] = it->second.last.z;
    return true;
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
    unhide_all();
}

void tick(double dt)
{
    if (!sharing()) { if (!hidden.empty()) unhide_all(); return; }   // nobody else here any more
    log_tick(dt);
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
    watch_tick(pawn, level, dt);
    for (auto& [player, b] : bodies) if (!watching() || player != only_player()) body_tick(player, b, level, dt);
    static bool scene_before = false;
    if (scene_on()) { scene_before = true; return; }   // a scene shows and hides them as it needs
    if (scene_before) { scene_before = false; sweep_all = static_cast<int>(std::size(kFollowers)); }
    hide_others(pawn);
}

} // namespace e33::explore::detail::own
