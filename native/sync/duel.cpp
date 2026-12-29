// Merchant fights for two (choice of the second hero: common/duel.hpp).
// The game starts such a fight with its own list of heroes, holding the one that was picked. The other player's hero is added to that list
// before the battle manager reads it, so a retry has both too. After that it is a fight like any other: the host sends the list to the other
// player, whose game starts the same fight.
// When the joining player leads, only their game starts the fight. They ask the host for it (a BattleStart without a number, as for the
// enemies of the map, D34), and the host starts it as soon as its own merchant window is closed.
#include "coop_internal.hpp"
#include "../common/duel.hpp"

namespace e33::coop::detail {

namespace {

std::map<uint8_t, std::string> g_chosen;          // player -> hero
std::optional<proto::BattleStart> g_request;      // host: fight asked for by the leading player
double g_request_until = 0, g_request_next = 0;
constexpr double kRequestWait = 20.0;

std::vector<duel::Member> team()
{
    std::vector<duel::Member> out;
    for (auto& n : game::party_names()) out.push_back({n, character_owner(n)});
    return out;
}

std::string shown(const std::string& hero) { return hero == "Frey" ? "Gustave" : hero; }   // the game's inner name

} // namespace

void duel_prepare(HookCtx& ctx, UFunction* f)
{
    if (s.role == Role::Solo) return;
    std::string encounter, id;
    std::vector<std::string> heroes;
    if (!game::start_params(ctx, f, encounter, id, heroes) || !duel::is_merchant(encounter) || heroes.size() != 1) return;
    std::string second;
    if (balance::duo_on()) {
        second = duel::second_hero(heroes[0], team(), g_chosen);
        if (!second.empty() && !game::start_params_add_hero(ctx, f, second)) {
            log().write("coop_error", JsonObj().add("what", "second hero not added to the merchant fight: " + second));
            second.clear();
        }
    }
    log().write("coop_duel", JsonObj().add("encounter", encounter).add("enemy_id", id).add("picked", heroes[0]).add("second", second));
    if (!second.empty()) { bump("duels_for_two"); heroes.push_back(second); }
    if (s.role != Role::Client || !explore::is_pilot() || s.pending_start || s.battle.active || s.now - s.battle_request_at < 10.0) return;
    proto::BattleStart rq;
    rq.encounter = encounter;
    rq.enemy_global_id = id;
    rq.party = heroes;
    for (auto& peer : s.peers) send_to(peer, rq);
    s.battle_request_at = s.now;
    bump("battle_requests_sent");
    log().write("coop_duel_request", JsonObj().add("encounter", encounter));
}

bool duel_request(uint8_t player, const proto::BattleStart& rq)
{
    if (!rq.world_enemy.empty() || !duel::is_merchant(rq.encounter)) return false;
    std::string why;
    if (player != explore::pilot()) why = "not_pilot";
    else if (s.battle.active || game::in_battle()) why = "in_battle";
    else if (!duel::valid_heroes(rq.party, team())) why = "heroes";
    log().write("coop_duel_request_received", JsonObj().add("player", static_cast<int>(player)).add("encounter", rq.encounter).add("why", why));
    bump(why.empty() ? "duel_requests_accepted" : "battle_requests_refused");
    if (!why.empty()) return true;
    g_request = rq;
    g_request_until = s.now + kRequestWait;
    g_request_next = s.now;
    // Early notice, as for the enemies of the map: the leading player's game is already on its way into the fight and needs the seed and the numbers.
    proto::BattleStart n = rq;
    n.battle_id = 0;
    n.balance = balance::mine();
    host_setup_open(true);
    n.rng_seed = s.setup.seed;
    broadcast(n);
    return true;
}

void duel_choice(uint8_t player, const std::string& hero)
{
    g_chosen[player] = hero;
    log().write("coop_duel_hero", JsonObj().add("player", static_cast<int>(player)).add("hero", hero));
}

void duel_send_choices(Peer& p)
{
    for (auto& [player, hero] : g_chosen) send_to(p, proto::DuelHero{player, hero});
}

void duel_reset() { g_chosen.clear(); g_request.reset(); }

void duel_hint()
{
    const uint8_t me = s.role == Role::Host ? 0 : s.my_player_id;
    if (!balance::duo_on()) return;
    if (const std::string h = duel::hero_of(me, team(), g_chosen); !h.empty()) ui::toast("duel_hint", {shown(h)}, 8.0);
}

void duel_tick()
{
    if (s.role == Role::Solo) return;
    static bool down = false;
    static double shown_at = -1e9;
    if (key_pressed(VK_F3, down) && !s.battle.active && !game::in_battle() && balance::duo_on()) {
        const uint8_t me = s.role == Role::Host ? 0 : s.my_player_id;
        const auto t = team();
        std::string h = duel::hero_of(me, t, g_chosen);
        if (!h.empty()) {
            if (s.now - shown_at < 8.0) {   // the first press only shows who it is now
                h = duel::next_hero(me, h, t);
                duel_choice(me, h);
                broadcast(proto::DuelHero{me, h});
            }
            shown_at = s.now;
            ui::toast("duel_hero", {shown(h)}, 8.0);
        }
    }
    if (!g_request || s.now < g_request_next) return;
    g_request_next = s.now + 0.5;
    if (s.battle.active || game::in_battle()) { g_request.reset(); return; }
    std::string err = "the game here is not ready";
    if (game::explore_pawn() && !game::map_change_in_progress() && !game_menu_open()
        && game::trigger_battle(ue::from_utf8(g_request->encounter), party_wide(g_request->party), err, g_request->enemy_global_id)) {
        bump("duels_started_for_leader");
        log().write("coop_duel_started_for_leader", JsonObj().add("encounter", g_request->encounter));
        g_request.reset();
    } else if (s.now > g_request_until) {
        log().write("coop_error", JsonObj().add("what", "merchant fight not started: " + err));
        ui::toast("duel_not_started");
        g_request.reset();
    } else if (err != "the game here is not ready") {
        g_request_next = s.now + 2.0;
    }
}

} // namespace e33::coop::detail
