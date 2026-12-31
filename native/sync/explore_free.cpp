// Both players walk freely (step 3 of free characters). On in normal play since build 106, -e33freewalk=0 turns it off; a test says it itself.
//
// One player still leads at any moment, and everything that already works for a leader who changes (F8) is used as it is:
//  - The other one's own stick and keys work, nothing steers their hero. They are only brought over when they are too far away, or when a scene
//    or a talk starts at the leader's.
//  - Who starts something (a scene, a talk, a chest, a shot, a way out) takes the lead at that moment, so the other game takes part as with any
//    leader. Once it is over the lead goes back to where it was.
//  - Ropes, climbing holds and grapple points are each player's own: not replayed for the other hero.
//  - Enemies hunt in both games (-e33freefights=0 turns it off), each the hero of the player who sits there. Who is caught asks the host for that fight, and it starts for both.
//  - The ways out of an area work for both (-e33freeexits=0 turns it off). Who walks into one takes the lead, and the other
//    game loads the same area. Not on the world map, where the leader alone moves, and not while the other player is in a scene or a talk.
// Enemies don't walk the same way on both PCs.
#include "explore_internal.hpp"

namespace e33::explore::detail::own {

namespace {

constexpr double kTooFar = 6000;         // units, about 60 m
constexpr double kNear = 600;            // close enough for a scene
constexpr double kLend = 3.0;            // the lead goes back that long after the last thing that needed it
constexpr double kSettled = 6.0;         // enemies change sides only once a player has led that long

struct {
    bool lent = false;                   // this player took the lead for one thing only
    uint8_t home = 0;                    // who led before
    double lent_at = 0;
    double far_since = -1;
    uint8_t seen = 0xFF, settled = 0;    // who leads, and who has led for a while
    double seen_at = 0;
    double brought_at = -100;
    bool walking = false;
    double walked_out_at = -100;         // this player's hero went into a way out of the area
    double scene_at = -100;              // the leader's own talk or scene began here
} w;

bool on_world_map()
{
    game::MoveInfo mi;
    return game::move_info(game::explore_pawn(), mi) && (mi.world_map || mi.mount);
}

bool bring(const char* why, double off)
{
    UObject* pawn = game::explore_pawn();
    game::PawnState me;
    if (!pawn || !s.last_pilot || !game::pawn_state(pawn, me)) return false;
    const auto& p = *s.last_pilot;
    Rendered R;
    R.pos[0] = p.x; R.pos[1] = p.y; R.pos[2] = p.z;
    R.vel[0] = R.vel[1] = R.vel[2] = 0;
    R.yaw = p.yaw;
    trail(p, me.pos, R);
    game::teleport_pawn(pawn, R.pos, R.yaw);
    w.brought_at = s.now;
    w.far_since = -1;
    bump("free_brought");
    log().write("free_brought", JsonObj().add("why", why).add("off", std::round(off)));
    return true;
}

double off_leader()
{
    game::PawnState me;
    if (!s.last_pilot || s.last_pilot->level != game::current_level() || !game::pawn_state(game::explore_pawn(), me)) return -1;
    return std::hypot(s.last_pilot->x - me.pos[0], s.last_pilot->y - me.pos[1]);
}

} // namespace

bool free_on()
{
    static const std::wstring a = cmdline::arg(L"e33freewalk");
    static const bool v = on() && (a == L"1" || (a.empty() && !cmdline::test_mode()));
    return v;
}

static bool fights_on()
{
    static const std::wstring a = cmdline::arg(L"e33freefights");
    static const bool v = free_on() && (a == L"1" || (a.empty() && !cmdline::test_mode()));
    return v;
}

// Both players in a level, each on their own two feet.
static bool both_on_foot()
{
    if (!free_on() || !sharing() || !game::explore_pawn()) return false;
    static double next = 0;
    static bool map = false;
    if (s.now >= next || s.now < next - 1) { next = s.now + 0.2; map = on_world_map(); }
    return !map;
}

bool walks_free() { return !is_pilot() && !game::in_battle() && both_on_foot(); }

bool hunted() { return settled_leader() == s.me || (fights_on() && both_on_foot()); }

// Something this player starts: the lead is theirs for as long as it lasts. false: it can't be (the other one is in a scene, no free walking).
bool claim(const char* why)
{
    if (is_pilot()) { if (std::string_view(why) == "scene") w.scene_at = s.now; return true; }
    const std::string what = why;   // a fight or a way out: the game may already be on its way there
    if (!(what == "fight" || what == "area" ? free_on() && sharing() : walks_free()) || s.replaying || !s.active || s.ended || others_in_narrative()) return false;
    if (sc.scene_rx_at >= 0 && s.now - sc.scene_rx_at < 10) return false;   // the leader's own scene, starting here
    const uint8_t home = s.pilot;
    if (s.host) { set_pilot(s.me, why); s.net.publish(proto::PilotChange{s.me}, true); }
    else { s.net.publish(proto::PilotRequest{s.me}, true); set_pilot(s.me, why); }   // the host's answer (PilotChange) has the last word
    w.lent = true;
    w.home = home;
    w.lent_at = s.now;
    bump("free_claims");
    log().write("free_claim", JsonObj().add("why", why).add("from", static_cast<int>(home)));
    return true;
}

static bool exits_on()
{
    static const std::wstring a = cmdline::arg(L"e33freeexits");
    static const bool v = free_on() && (a == L"1" || (a.empty() && !cmdline::test_mode()));
    return v;
}

// Do the ways out of this area work for this player? Off, the hero walks through them (explore_maps.cpp).
bool may_leave() { return settled_leader() == s.me || (exits_on() && both_on_foot() && !others_in_narrative() && !scene_on_here()); }

void walked_out() { w.walked_out_at = s.now; }

// A change of area that this player began: into a way out on their own feet, or while the other one had the lead for a moment. Not the one that takes
// this player along, and not one that a scene brings: the leader's game does that one, for both.
bool claim_area(const std::string& level)
{
    if (is_pilot()) return true;
    const bool out = exits_on() && s.now - w.walked_out_at < 3.0 && s.now >= w.walked_out_at;
    if (free_on()) log().write("free_area", JsonObj().add("level", level).add("walked_out", out).add("settled", static_cast<int>(settled_leader())).add("expected", s.expect_level));
    if (!free_on() || (settled_leader() != s.me && !out) || level == s.expect_level || (s.last_pilot && s.last_pilot->level == level)) return false;
    return claim("area");
}

// Host: may that player have the lead now? Both can start a talk in the same moment: the host's own one wins, also before poll_tick has seen it.
bool grants(uint8_t player)
{
    if (!free_on() || s.pilot == player || !is_pilot()) return true;
    return !s.local_narr && s.now - w.scene_at > 1.5 && !game::in_dialogue() && !game::playing_cinematic();
}

// An item lying in the level: picking it up needs no lead, so it is passed on even while the other player's talk begins.
bool item(const std::string& actor) { return free_on() && actor.find("BP_Chest") != std::string::npos; }

bool personal(const std::string& actor)
{
    return free_on() && (actor.find("BP_GPE_Rope") != std::string::npos || actor.find("BP_Holds") != std::string::npos || actor.find("BP_GrapplePoint") != std::string::npos);
}

// A scene or a talk of the leader is about to start here: this hero has to be there.
bool come_for_scene()
{
    if (!walks_free() || s.now - w.brought_at < 0.4) return s.now - w.brought_at < 0.4;
    // The one who starts it has only just taken the lead, and their first position as the leader is still on its way (build 125 test: Gustave stayed
    // 470 m away during a cutscene that Lune had started).
    if (!s.last_pilot && s.now - w.seen_at < 1.0) return true;
    const double off = off_leader();
    return off > kNear && bring("scene", off);
}

// In place of the steering in follow_tick.
void free_tick()
{
    const double off = off_leader();
    const auto& p = *s.last_pilot;
    const bool stands = s.now - s.last_pilot_at < 1 && (p.move == 1 || p.move == proto::kMoveUnknown) && !(p.flags & proto::kPilotAttached);
    s.follow_error = off;
    // The lead that the other player has only for a moment (an item far away, a shot) pulls nobody over (build 112 test: Gustave was brought 69 m to an
    // item that Lune had picked up).
    if (off <= kTooFar || !stands || scene_on_here() || settled_leader() == s.me) { w.far_since = -1; return; }
    if (w.far_since < 0) w.far_since = s.now;
    else if (s.now - w.far_since > 1) bring("too far", off);
}

void lead_tick()
{
    if (!free_on()) return;
    if (s.pilot != w.seen) { w.seen = s.pilot; w.seen_at = s.now; }
    if (s.now - w.seen_at >= kSettled || s.now < w.seen_at) w.settled = s.pilot;
    if (const bool f = walks_free(); f != w.walking) { w.walking = f; log().write("free_walk", JsonObj().add("on", f).add("leads", is_pilot())); }
    if (!w.lent) return;
    if (!is_pilot()) { w.lent = false; return; }
    if (s.local_narr || s.merchant_open || s.choice_pending || game::in_battle() || game::map_change_in_progress() || !world_ready()) { w.lent_at = s.now; return; }
    if (s.now - std::max(w.lent_at, s.last_event_at) < kLend) return;
    w.lent = false;
    if (s.host) { set_pilot(w.home, "given back"); s.net.publish(proto::PilotChange{w.home}, true); }
    else { s.net.publish(proto::PilotRequest{w.home}, true); set_pilot(w.home, "given back"); }
}

void lead_kept() { w.lent = false; }

uint8_t settled_leader() { return free_on() ? w.settled : s.pilot; }

} // namespace e33::explore::detail::own
