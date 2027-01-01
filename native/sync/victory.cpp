// The victory screen stays until its player presses a key, and the game counts as in a fight for that long. Up to build 194 the other player's next fight, scene
// or change of area went on without them, or waited for them (D59).
#include "victory.hpp"

#include <optional>

#include "../common/victory.hpp"
#include "coop_internal.hpp"

namespace e33::victory {

namespace {

using namespace e33::coop;
using namespace e33::coop::detail;

constexpr double kSettle = 2.5;        // s after it closed
constexpr double kJoinPatience = 20.0; // somebody who waits to get into this game isn't in a scene or a fight: more time to read
constexpr double kRequestMax = 30.0;

Screen g_screen;
std::string g_why;
int g_who = -1;
struct Request { uint8_t player; proto::BattleStart rq; double at; };
std::optional<Request> g_request;

// Who needs this player, and for what. Empty: nobody.
std::string needed_for(int& who)
{
    if (s.pending_start || (s.early_start && s.early_start_at > g_screen.opened && s.now - s.early_start_at < 20.0)) { who = 0; return "fight"; }
    if (g_request) { who = g_request->player; return "fight"; }
    std::string why = explore::needs_me(g_screen.opened, who);
    if (why == "join" && s.now - g_screen.opened < kJoinPatience) why.clear();
    return why;
}

// What the button on the screen does in the end. Seen in the game in every test with a fight: the level is back 0.1 s later, and a talk goes on. The keys
// are only for the case that it doesn't work.
void close(int attempt)
{
    std::string how = "OnVictoryScreenClosedFlow";
    bool ok = false;
    explore::free_paused_game();
    if (attempt % 2) {
        game::ModCall mod;
        ue::Call c(game::battle_manager(), STR("OnVictoryScreenClosedFlow"));
        ok = c && c.invoke();
    } else {
        ok = game::press_space();
        how = "SpaceBar";
    }
    bump("victory_screens_closed_for_others");
    log().write("coop_victory_close", JsonObj().add("why", g_why).add("player", g_who).add("try", attempt).add("how", how).add("ok", ok)
                                          .add("shown_s", s.now - g_screen.opened).add("needed_s", s.now - g_screen.needed));
}

void request_tick()
{
    if (!g_request || open()) return;
    if (s.now - g_request->at > kRequestMax) {
        log().write("coop_victory_request_dropped", JsonObj().add("enemy", g_request->rq.world_enemy));
        g_request.reset();
        return;
    }
    if (game::in_battle() || !game::explore_pawn() || game::map_change_in_progress() || s.now - g_screen.left < 0.5) return;
    const Request r = *g_request;
    g_request.reset();
    on_battle_request(r.player, r.rq);
}

} // namespace

bool open() { return g_screen.shown(); }
bool just_left() { return s.now - g_screen.left < kSettle; }
double left_at() { return g_screen.left; }

bool keep_request(uint8_t player, const proto::BattleStart& rq)
{
    if (!open()) return false;
    g_request = Request{player, rq, s.now};
    log().write("coop_victory_request_kept", JsonObj().add("player", static_cast<int>(player)).add("enemy", rq.world_enemy).add("encounter", rq.encounter));
    return true;
}

void reset()
{
    g_screen = Screen{};
    g_request.reset();
    ui::clear_status("victory");
}

void subscribe()
{
    auto& bus = HookBus::get();
    bus.post(game::path::fn(game::path::BattleMgr, L"RollBattleRewards"), [](HookCtx&, UFunction*) {
        if (s.role == Role::Solo || s.ended) return;
        g_screen.open(s.now);
        g_why.clear();
        g_who = -1;
        log().write("coop_victory_screen", JsonObj().add("open", true));
    });
}

void tick()
{
    if (s.role == Role::Solo || s.ended) { if (open() || g_request) reset(); return; }
    request_tick();
    if (!open()) return;
    if (!game::in_battle() || s.battle.active) {   // pressed on by the player, or closed below
        log().write("coop_victory_screen", JsonObj().add("open", false).add("shown_s", s.now - g_screen.opened).add("by_mod", g_screen.tries).add("why", g_why));
        if (g_screen.tries > 0 && g_who >= 0) ui::toast("victory_closed", {player_name(static_cast<uint8_t>(g_who))}, 6.0);
        g_screen.gone(s.now);
        ui::clear_status("victory");
        return;
    }
    if (g_screen.needed < 0) {
        int who = -1;
        const std::string why = needed_for(who);
        if (why.empty()) return;
        g_why = why;
        g_who = who;
        g_screen.need(s.now);
        bump("victory_screens_needed");
        log().write("coop_victory_needed", JsonObj().add("why", why).add("player", who).add("shown_s", s.now - g_screen.opened));
    }
    if (g_who >= 0) ui::set_status("victory", "victory_needed", {player_name(static_cast<uint8_t>(g_who))});
    if (game::pause_menu_visible()) return;   // the game's menu is open on top of it: that one is the player's to close
    if (const int n = g_screen.due(s.now)) close(n);
    else if (g_screen.stuck(s.now)) {
        bump("victory_screens_stuck");
        log().write("coop_victory_stuck", JsonObj().add("why", g_why));
        g_screen.gone(s.now);   // everything else goes on as if there were no such screen
        ui::clear_status("victory");
    }
}

} // namespace e33::victory
