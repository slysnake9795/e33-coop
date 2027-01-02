// Enemies walking around a level are in the same place on every PC (docs/DECISIONS.md D73).
//
// The game runs its enemies for one player: they only know the hero who is played on that PC, and only the part of the level around that hero is loaded. So
// neither PC can run them all. Each enemy is run by one of the games (common/enemy_hold.hpp: the one whose hero it is after, else the closest), which tells
// the others where it is. There the enemy's own movement is off, and it is put where it was told frame by frame, as the other players' heroes are (D44).
//  - It goes on watching and can still be touched on those PCs. Once it sees the hero there, and isn't after another one, that game takes it over, and it
//    hunts by itself from where it stands. So nothing has to be made up for an enemy to notice either player.
//  - Its mind keeps running meanwhile. It only can't walk, so nothing has to be woken up when this game takes it.
//  - An enemy far from a hero sleeps in that game, parked at the level's zero point. It is left alone there, and nobody is told that place.
//  - In a fight, a scene, a loading or a pause this game runs none and moves none.
#include "explore_internal.hpp"

#include "../common/enemy_hold.hpp"

namespace e33::explore::detail::enemies {

namespace {

namespace hold = enemy_hold;

constexpr double kSee = 7000;            // units, 70 m: closer enemies are looked at 10 times a second and shown in every frame, others now and then
constexpr int kHunts = 2;                // CurrentAiState of an enemy that is after the hero. Also seen: 4 at its post, 6 notices somebody, 9 after its fight
constexpr double kScan = 3.0;            // s between two searches for enemies that were loaded meanwhile (about 1 ms each)
constexpr size_t kBytes = 1000;          // a message has to fit into one packet

struct Enemy {
    std::string name;
    ue::Kept kept;
    hold::Claim claim;
    hold::Track track;
    hold::Blend blend;
    hold::Pose is;                       // as last looked at
    double off_me = 1e9;
    hold::Pose safe;                     // where it last stood or walked, not falling
    double post[3]{};                    // where it was first seen awake
    bool seen = false;                   // post is known
    bool lost = false;                   // asleep, parked or falling here: this game can't run it, and nobody else may follow it there
    bool after_me = false, gone = false; // gone: beaten or hidden
    int ai = -1;
    std::string montage;
    float montage_pos = 0, montage_rate = 1;
    double look_at = 0;
    // told to the others
    double told_at = -100;
    hold::Pose told;
    std::string told_montage;
    bool told_alert = false;
    // shown here for another player's game
    bool shown = false, ticked = true;
    double show_at = 0, hold_at = 0;
    hold::Pose put;
    pose::Shown pose;
    proto::PilotState act;               // only its montage counts
};

std::map<uint32_t, Enemy> known;
std::map<uint8_t, hold::Clock> clocks;
std::string level_is;
struct Sleeper { ue::Kept kept; bool ticked; };
std::vector<Sleeper> sleepers;           // given back asleep: their movement goes on again once the game has woken them
double next_wake_look = 0;
double next_scan = 0, fight_at = -100, state_at = 0;
bool paused = false, was_able = false;
double next_pause_look = 0;
std::set<std::string> told_odd;
struct { int shown = 0, jumps = 0, taken = 0, yielded = 0, again = 0, looks = 0; double off_sum = 0, off_max = 0, way = 0; } tally;

double dist(const double a[3], const double b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

bool ticks(UObject* cmc)
{
    ue::Call c(cmc, STR("IsComponentTickEnabled"));
    return cmc && c && c.invoke() && c.out_bool(STR("ReturnValue"));
}

void set_ticks(UObject* cmc, bool on)
{
    if (ue::Call c(cmc, STR("SetComponentTickEnabled")); cmc && c) c.set_bool(STR("bEnabled"), on).invoke();
}

void set_velocity(UObject* cmc, const double v[3])
{
    if (double* vel = ue::value_ptr<double>(cmc, STR("Velocity"))) std::copy(v, v + 3, vel);
    if (double* push = ue::value_ptr<double>(cmc, STR("Acceleration"))) {
        const double s2 = std::hypot(v[0], v[1]);
        push[0] = s2 > 30 ? v[0] / s2 * 1500 : 0;
        push[1] = s2 > 30 ? v[1] / s2 * 1500 : 0;
        push[2] = 0;
    }
}

// The mind says it at once, the looks at it are up to a second apart.
bool asleep(UObject* o) { return static_cast<int>(ue::get_int(o, STR("CurrentAiState"), -1)) == hold::kAsleep; }

// The game itself switches the movement of far enemies off, and on again when the hero comes near. That may have happened meanwhile.
void walks_again(bool ticked, UObject* o) { set_ticks(ue::get_object(o, STR("CharacterMovement")), ticked || !ue::get_bool(o, STR("LODOptimizationActive"))); }

// Also while nobody else is there any more.
void wake_sleepers()
{
    if (sleepers.empty() || s.now < next_wake_look) return;
    next_wake_look = s.now + 0.25;
    std::erase_if(sleepers, [](const Sleeper& w) {
        UObject* o = w.kept.get();
        if (o && asleep(o)) return false;
        if (o) walks_again(w.ticked, o);
        return true;
    });
}

// The game has the enemy back: it walks by itself again.
void give_back(Enemy& e, const char* why)
{
    if (!e.shown) return;
    e.shown = false;
    UObject* o = e.kept.get();
    if (!o) return;
    e.act.montage.clear();
    e.pose.apply(o, e.act);
    e.pose = {};
    UObject* cmc = ue::get_object(o, STR("CharacterMovement"));
    const double none[3]{};
    set_velocity(cmc, none);
    if (asleep(o)) sleepers.push_back({e.kept, e.ticked});   // no ground under it now: walking it would fall
    else walks_again(e.ticked, o);
    log().write("enemy_back", JsonObj().add("enemy", e.name).add("why", why).add("off_me", std::round(e.off_me)).add("ticked", e.ticked));
}

void give_all_back(const char* why) { for (auto& [id, e] : known) give_back(e, why); }

proto::EnemyState words(uint32_t id, const Enemy& e, uint8_t flags)
{
    proto::EnemyState m;
    m.id = id;
    m.number = e.claim.number();
    m.flags = flags;
    m.x = static_cast<float>(e.is.pos[0]); m.y = static_cast<float>(e.is.pos[1]); m.z = static_cast<float>(e.is.pos[2]);
    m.yaw = static_cast<float>(e.is.yaw);
    m.vx = static_cast<float>(e.is.vel[0]); m.vy = static_cast<float>(e.is.vel[1]); m.vz = static_cast<float>(e.is.vel[2]);
    m.montage = e.montage; m.montage_pos = e.montage_pos; m.montage_rate = e.montage_rate;
    return m;
}

void send(std::vector<proto::EnemyState>& list, bool reliable)
{
    size_t at = 0;
    while (at < list.size()) {
        proto::EnemyStates m;
        m.player = s.me;
        m.t_ms = 1 + static_cast<uint32_t>(std::fmod(s.now * 1000.0, 4.0e9));
        m.level = level_is;
        size_t bytes = 16 + m.level.size();
        while (at < list.size() && m.list.size() < proto::kEnemiesMax) {
            const size_t more = 48 + list[at].montage.size();
            if (!m.list.empty() && bytes + more > kBytes) break;
            bytes += more;
            m.list.push_back(std::move(list[at++]));
        }
        s.net.publish(m, reliable);
        bump("enemy_messages");
    }
    list.clear();
}

// This game can't run enemies for a while: the others can have them at once.
void let_all_go(const char* why)
{
    std::vector<proto::EnemyState> list;
    for (auto& [id, e] : known) {
        if (e.claim.holder() != s.me) continue;
        list.push_back(words(id, e, proto::kEnemyLetGo));
        list.back().montage.clear();
        e.claim.drop();
    }
    if (list.empty()) return;
    log().write("enemies_let_go", JsonObj().add("why", why).add("n", static_cast<int64_t>(list.size())));
    send(list, true);
}

void scan()
{
    if (s.now < next_scan || !prof::claim_heavy("enemies")) return;
    next_scan = s.now + kScan;
    std::vector<UObject*> all;
    ue::find_all_of(STR("BP_jRPG_Enemy_World_Base_Seamless_C"), all);
    std::set<uint32_t> here;
    int passed_over = 0;
    for (UObject* o : all) {
        const std::string name = ue::short_name(o);
        if (!hold::same_everywhere(name)) { if (name.rfind("Default__", 0) != 0) ++passed_over; continue; }
        const uint32_t id = hold::id_of(name);
        here.insert(id);
        auto [it, fresh] = known.try_emplace(id);
        Enemy& e = it->second;
        if (!fresh && e.kept.is(o)) continue;
        if (!fresh && e.kept.get()) { ++passed_over; continue; }   // two of the same name in one place: the first one counts
        if (fresh) {
            e.name = name;
            e.claim = hold::Claim(s.now);
            e.look_at = s.now + (id % 10) * 0.01;   // not all of them in the same frame
        }
        e.kept = ue::Kept(o);   // the game has made it anew
        e.shown = false;
        e.pose = {};
    }
    std::vector<proto::EnemyState> lost;
    for (auto it = known.begin(); it != known.end();) {
        if (here.count(it->first)) { ++it; continue; }
        if (it->second.claim.holder() == s.me) { lost.push_back(words(it->first, it->second, proto::kEnemyLetGo)); lost.back().montage.clear(); }
        it = known.erase(it);
    }
    if (!lost.empty()) send(lost, true);
    static int last = -1, last_over = -1;
    if (static_cast<int>(known.size()) != last || passed_over != last_over) {
        last = static_cast<int>(known.size());
        last_over = passed_over;
        log().write("enemies_known", JsonObj().add("level", level_is).add("n", last).add("only_here", passed_over));
    }
}

const double* post_of(const Enemy& e) { return e.seen ? e.post : nullptr; }
bool astray(const Enemy& e, const double pos[3], double vz) { return hold::parked(pos, post_of(e)) || hold::falling(pos[2], vz, post_of(e)); }

// player: whose game has it there. Every enemy sleeps when its hero is far, so only what shouldn't happen is written.
void told_astray(const Enemy& e, int player, const double pos[3], double vz)
{
    static int written = 0;
    bump("enemies_astray");
    if (++written <= 200)
        log().write("enemy_astray", JsonObj().add("enemy", e.name).add("player", player).add("x", std::round(pos[0])).add("y", std::round(pos[1])).add("z", std::round(pos[2])).add("vz", std::round(vz)).add("ai", e.ai).add("seen", e.seen).add("post_z", std::round(e.post[2])).add("off_me", std::round(e.off_me)));
}

// Where it is, and whether it is after this player's hero.
void look(Enemy& e, UObject* o, const double me[3])
{
    game::PawnState ps;
    if (!game::pawn_state(o, ps)) return;
    std::copy(ps.pos, ps.pos + 3, e.is.pos);
    std::copy(ps.vel, ps.vel + 3, e.is.vel);
    e.is.yaw = ps.yaw;
    e.off_me = dist(ps.pos, me);
    e.gone = ue::get_bool(o, STR("bHidden")) || ue::get_bool(o, STR("IsInBattle"));
    const bool chases = ue::get_bool(o, STR("IsChasingPlayer")), sees = ue::get_bool(o, STR("HasCharacterInVisionCones")) && ue::get_double(o, STR("DetectionProgress")) > 0;
    const bool stunned = ue::get_bool(o, STR("IsStunned")) || ue::get_bool(o, STR("IsStun"));
    const int ai = static_cast<int>(ue::get_int(o, STR("CurrentAiState"), -1));
    const bool sleeps = ai == hold::kAsleep, strays = !sleeps && astray(e, ps.pos, ps.vel[2]);
    if (strays && !e.lost) told_astray(e, static_cast<int>(s.me), ps.pos, ps.vel[2]);
    e.lost = sleeps || strays;
    if (!e.lost) {
        if (!e.seen) { e.seen = true; std::copy(ps.pos, ps.pos + 3, e.post); }
        if (std::fabs(ps.vel[2]) < 300) e.safe = e.is;
    }
    // While it runs at the hero the game says neither "chases" nor always "sees", only its state does (test of build 262).
    e.after_me = !e.gone && !e.lost && (chases || sees || stunned || ai == kHunts);
    if (ai != e.ai) {
        static int written = 0;
        if (e.ai >= 0 && ++written <= 400)
            log().write("enemy_mind", JsonObj().add("enemy", e.name).add("from", e.ai).add("to", ai).add("chases", chases).add("sees", sees).add("stunned", stunned).add("holder", static_cast<int>(e.claim.holder())).add("off_me", std::round(e.off_me)));
        e.ai = ai;
    }
    e.montage.clear();
    if (e.claim.holder() == s.me && !e.gone) pose::montage_of(o, e.montage, e.montage_pos, e.montage_rate);
}

bool news(const Enemy& e)
{
    if (s.now - e.told_at > 1.0) return true;
    const double v = std::hypot(e.is.vel[0], e.is.vel[1]), was = std::hypot(e.told.vel[0], e.told.vel[1]);
    return v > 5 || was > 5 || dist(e.is.pos, e.told.pos) > 3 || std::fabs(std::remainder(e.is.yaw - e.told.yaw, 360.0)) > 2 || e.after_me != e.told_alert || e.montage != e.told_montage;
}

// Put where its holder's game has it.
void show(Enemy& e, UObject* o)
{
    const auto clock = clocks.find(e.claim.holder());
    if (clock == clocks.end() || e.track.empty()) return;
    hold::Pose want = e.track.at(s.now - clock->second.here(0) - hold::kDelay);
    UObject* cmc = ue::get_object(o, STR("CharacterMovement"));
    bool jump = false;
    if (!e.shown) {
        game::PawnState ps;
        if (!game::pawn_state(o, ps)) return;
        std::copy(ps.pos, ps.pos + 3, e.is.pos);
        e.is.yaw = ps.yaw;
        const double off = dist(e.is.pos, want.pos);
        jump = !e.blend.begin(e.is, want, s.now);
        e.shown = true;
        e.ticked = ticks(cmc);
        std::erase_if(sleepers, [&](const Sleeper& w) { if (!w.kept.is(o)) return false; e.ticked = w.ticked; return true; });
        set_ticks(cmc, false);
        e.hold_at = s.now + 1;
        e.put = e.is;
        ++tally.taken;
        if (jump) ++tally.jumps;
        bump("enemies_shown");
        log().write("enemy_shown", JsonObj().add("enemy", e.name).add("player", static_cast<int>(e.claim.holder())).add("off", std::round(off)).add("jump", jump).add("off_me", std::round(e.off_me)).add("ticked", e.ticked));
    } else if (s.now >= e.hold_at) {
        e.hold_at = s.now + 1;
        if (ticks(cmc)) { set_ticks(cmc, false); e.ticked = true; ++tally.again; }   // the game woke it up: this hero came near
    }
    e.blend.apply(want, s.now);
    const double step = dist(want.pos, e.put.pos);
    if (step > 600) jump = true;   // put somewhere else there, too
    tally.way += jump ? 0 : step;
    set_velocity(cmc, want.vel);
    if (e.off_me < kSee) e.pose.apply(o, e.act);
    game::teleport_pawn(o, want.pos, want.yaw, jump);
    e.put = want;
    ++tally.shown;
}

void state_line()
{
    if (s.now - state_at < 5) return;
    state_at = s.now;
    int mine = 0, others = 0, free = 0, alert = 0;
    for (const auto& [id, e] : known) {
        if (e.claim.holder() == s.me) ++mine; else if (e.claim.heard(s.now)) ++others; else ++free;
        alert += e.after_me;
    }
    if (known.empty()) return;
    log().write("enemy_state", JsonObj().add("mine", mine).add("theirs", others).add("nobodys", free).add("after_me", alert).add("put", tally.shown).add("taken_up", tally.taken).add("yielded", tally.yielded).add("jumps", tally.jumps)
                                   .add("woken", tally.again).add("way", std::round(tally.way)).add("off", tally.looks ? std::round(tally.off_sum / tally.looks * 10) / 10 : -1.0).add("off_max", std::round(tally.off_max)));
    tally = {};
}

} // namespace

void received(const proto::EnemyStates& m)
{
    if (m.level != level_is || !was_able) return;
    hold::Clock& clock = clocks[m.player];
    const double t = m.t_ms / 1000.0;
    clock.heard(t, s.now);
    for (const auto& w : m.list) {
        const auto it = known.find(w.id);
        if (it == known.end()) continue;   // not loaded here: this hero is far from it
        Enemy& e = it->second;
        if (w.flags & proto::kEnemyLetGo) { e.claim.let_go(m.player, w.number); e.track.clear(); continue; }
        const uint8_t before = e.claim.holder();
        if (const double at[3]{w.x, w.y, w.z}; astray(e, at, w.vz)) {   // not there with it: back to where it last stood, and this game runs it
            if (before != m.player) continue;
            told_astray(e, static_cast<int>(m.player), at, w.vz);
            if (UObject* o = e.shown ? e.kept.get() : nullptr) {
                const bool sleeps = asleep(o);
                give_back(e, "astray there");
                if (!sleeps && e.seen) game::teleport_pawn(o, e.safe.pos, e.safe.yaw, true);
            }
            e.claim.drop();
            e.track.clear();
            continue;
        }
        if (!e.claim.hear(m.player, w.number, (w.flags & proto::kEnemyAlert) != 0, s.now, s.me)) continue;
        if (before != m.player) {
            e.track.clear();
            give_back(e, "another holder");
            if (before == s.me) ++tally.yielded;
            bump("enemies_handed_over");
            log().write("enemy_theirs", JsonObj().add("enemy", e.name).add("player", static_cast<int>(m.player)).add("before", before == hold::kNobody ? -1 : static_cast<int>(before)).add("n", w.number).add("after_them", (w.flags & proto::kEnemyAlert) != 0)
                                           .add("off_me", std::round(e.off_me)));
        }
        // Alive there and close by, but beaten here: a fight that only one of the games counted.
        if (e.gone && e.off_me < kSee && told_odd.size() < 50 && told_odd.insert(e.name).second) log().write("enemy_only_there", JsonObj().add("enemy", e.name).add("player", static_cast<int>(m.player)));
        hold::Pose p;
        p.pos[0] = w.x; p.pos[1] = w.y; p.pos[2] = w.z;
        p.vel[0] = w.vx; p.vel[1] = w.vy; p.vel[2] = w.vz;
        p.yaw = w.yaw;
        e.track.add(t, p);
        ++e.act.seq;
        e.act.move = 1;
        e.act.montage = w.montage; e.act.montage_pos = w.montage_pos; e.act.montage_rate = w.montage_rate;
    }
}

// An enemy starts a fight here, before the game has got anything ready for it.
void fight_begins()
{
    if (known.empty()) return;
    fight_at = s.now;
    give_all_back("fight");
}

void forget(uint8_t player)
{
    for (auto& [id, e] : known) if (e.claim.holder() == player) { give_back(e, "player left"); e.claim.drop(); e.track.clear(); }
    clocks.erase(player);
}

void release_all(const char* why)
{
    give_all_back(why);
    known.clear();
    clocks.clear();
    level_is.clear();
    was_able = false;
}

void tick()
{
    wake_sleepers();
    if (!sharing()) { if (!known.empty()) release_all("alone"); return; }
    UObject* pawn = game::explore_pawn();
    const bool world = pawn && !game::in_battle() && !game::map_change_in_progress();
    const std::string level = world ? game::current_level() : std::string();
    if (world && level != level_is) {   // other enemies, and the old ones are gone
        known.clear();
        clocks.clear();
        told_odd.clear();
        level_is = level;
        next_scan = s.now + 0.5;
    }
    const bool able = world && !own::scene_on_here() && s.now - fight_at > 3.0;
    if (able != was_able) {
        was_able = able;
        if (!able) {
            give_all_back(!world ? "fight or loading" : "scene");
            if (world) let_all_go("scene or fight");
        }
        // Afterwards everybody listens first who has which enemy. Words from before count no more.
        for (auto& [id, e] : known) { e.claim = hold::Claim(s.now); e.track.clear(); }
        if (able) next_scan = s.now;
    }
    if (!able) return;
    scan();
    game::PawnState ps;
    if (!game::pawn_state(pawn, ps)) return;
    if (s.now >= next_pause_look) {
        next_pause_look = s.now + 0.1;
        const bool p = game::is_game_paused() || game::pause_menu_visible();
        if (p && !paused) let_all_go("pause");
        paused = p;
    }
    const bool may = !paused && own::hunted();   // a player who only watches, and on the world map who doesn't lead: the other game runs them
    std::vector<proto::EnemyState> list, lost;
    for (auto& [id, e] : known) {
        UObject* o = e.kept.get();
        if (!o) { e.shown = false; continue; }   // the next search takes it off the list
        if (s.now >= e.look_at) {
            e.look_at = s.now + (e.off_me < kSee ? 0.1 : 1.0);
            look(e, o, ps.pos);
            if (e.shown) {
                const double off = dist(e.is.pos, e.put.pos);
                ++tally.looks;
                tally.off_sum += off;
                tally.off_max = std::max(tally.off_max, off);
            }
            hold::Seen seen;
            seen.may = may && !e.gone && !e.lost;
            if (e.lost && e.claim.holder() == s.me) { lost.push_back(words(id, e, proto::kEnemyLetGo)); lost.back().montage.clear(); lost.back().vz = 0; }
            seen.after_me = e.after_me;
            seen.mine = e.off_me;
            double at[3];
            if (own::place_of(e.claim.holder(), level_is, at)) seen.theirs = dist(e.is.pos, at);
            const uint8_t before = e.claim.holder();
            if (e.claim.decide(s.me, seen, s.now)) {
                give_back(e, "taken over");
                e.track.clear();
                e.told_at = -100;
                if (before != hold::kNobody || e.after_me)
                    log().write("enemy_mine", JsonObj().add("enemy", e.name).add("before", before == hold::kNobody ? -1 : static_cast<int>(before)).add("n", e.claim.number()).add("after_me", e.after_me).add("off_me", std::round(e.off_me)).add("off_them", std::round(seen.theirs)));
                bump("enemies_taken");
            }
            if (e.claim.holder() == s.me && news(e)) {
                list.push_back(words(id, e, e.after_me ? proto::kEnemyAlert : 0));
                e.told_at = s.now;
                e.told = e.is;
                e.told_montage = e.montage;
                e.told_alert = e.after_me;
            }
        }
        if (e.claim.holder() == s.me) continue;
        if (!e.claim.heard(s.now) || e.gone) { give_back(e, e.gone ? "gone" : "nobody has it"); continue; }
        if (e.shown && e.off_me >= kSee && s.now < e.show_at) continue;
        e.show_at = s.now + 0.3;
        if (e.lost || asleep(o)) { give_back(e, "asleep here"); continue; }   // this game wakes it where it was
        show(e, o);
    }
    if (!lost.empty()) send(lost, true);
    if (!list.empty()) send(list, false);
    state_line();
}

// For the test runner: how the closest enemy that another player's game runs looks here.
std::string closest_shown()
{
    const Enemy* best = nullptr;
    for (const auto& [id, e] : known) if (e.shown && (!best || e.off_me < best->off_me)) best = &e;
    UObject* o = best ? best->kept.get() : nullptr;
    game::PawnState ps;
    if (!o || !game::pawn_state(o, ps)) return {};
    return JsonObj().add("enemy", best->name).add("x", std::round(ps.pos[0])).add("y", std::round(ps.pos[1])).add("z", std::round(ps.pos[2])).add("yaw", std::round(ps.yaw)).add("speed", std::round(std::hypot(ps.vel[0], ps.vel[1])))
        .add("off", std::round(dist(ps.pos, best->put.pos))).add("off_me", std::round(best->off_me)).add("drawn", [&] { ue::Call c(o, STR("WasRecentlyRendered")); return c && c.set_real(STR("Tolerance"), 0.3).invoke() && c.out_bool(STR("ReturnValue")); }()).str();
}

} // namespace e33::explore::detail::enemies
