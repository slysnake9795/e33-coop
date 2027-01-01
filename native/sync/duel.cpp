// Duels for two, merchants and arena (choice of the second hero: common/duel.hpp).
// The game starts such a fight with its own list of heroes, holding the one that was picked. The other player's hero is added to that list
// before the battle manager reads it, so a retry has both too. After that it is a fight like any other: the host sends the list to the other
// player, whose game starts the same fight.
// When the joining player leads, only their game starts the fight. They ask the host for it (a BattleStart without a number, as for the
// enemies of the map, D34), and the host starts it as soon as its own merchant window is closed.
// In the arena a dialogue asks for the hero and starts the fight, and that dialogue runs on both sides (explore_replay.cpp makes the same
// pick there). So both games start the fight by themselves, and the dialogue gets the result on both sides: rounds, scenes and rewards go on
// as in the game, which goes by the hero that was picked. The second hero is only in the fight. The joining player's game waits for the
// host's notice, which has the seed, the numbers and the two heroes.
#include "coop_internal.hpp"
#include "../common/duel.hpp"

namespace e33::coop::detail {

namespace {

std::map<uint8_t, std::string> g_chosen;          // player -> hero
std::optional<proto::BattleStart> g_request;      // host: fight asked for by the leading player
double g_request_until = 0, g_request_next = 0;
constexpr double kRequestWait = 20.0, kArenaWait = 60.0, kNoticeWait = 10.0, kTalkWait = 30.0;
double g_dialogue_at = -1e9;                      // host: last time a dialogue was seen here
std::optional<proto::BattleStart> g_notice;       // host: duel that starts right now

std::vector<duel::Member> team()
{
    std::vector<duel::Member> out;
    for (auto& n : game::party_names()) out.push_back({n, character_owner(n)});
    return out;
}

// The heroes of this duel as the other side already knows them. nullptr: not known yet.
const std::vector<std::string>* agreed_heroes(const std::string& encounter, const std::string& picked)
{
    const proto::BattleStart* p = nullptr;
    if (s.role == Role::Host) p = g_request ? &*g_request : nullptr;
    else if (s.pending_start) p = &*s.pending_start;
    else if (s.early_start && s.now - s.early_start_at < 30.0) p = &*s.early_start;
    return p && p->encounter == encounter && !p->party.empty() && p->party[0] == picked ? &p->party : nullptr;
}

void wait_for_notice(const std::string& encounter, const std::string& picked)
{
    if (s.role != Role::Client || !s.accepted || !duel::is_arena(encounter)) return;
    if (!wait_for("duel_notice", [&] { return agreed_heroes(encounter, picked) != nullptr; }, kNoticeWait)) bump("duel_notices_missing");
}

// A fight that a talk begins, with the heroes the game gives it (the duel with Maelle in the prologue). Both games start it by themselves; the joining
// player's waits for the host's notice with the seed. Before, that player's fight ran 25 s ahead of the host's and the two never met (logs of 2026-12-31).
void talk_fight(const std::string& encounter, const std::string& id, const std::vector<std::string>& heroes)
{
    if (!game::in_dialogue() || !explore::shared()) return;
    explore::talk_goes_to_fight();
    if (s.role == Role::Host) {
        g_notice.emplace();
        g_notice->encounter = encounter;
        g_notice->enemy_global_id = id;
        g_notice->party = heroes.empty() ? game::party_names() : heroes;
        return;
    }
    if (!s.accepted) return;
    const double from = s.now;
    auto known = [&] {
        return (s.pending_start && s.pending_start->encounter == encounter)
            || (s.early_start && s.now - s.early_start_at < 30.0 && s.early_start->encounter == encounter);
    };
    bool ok = known() || wait_for("talk_fight", known, kNoticeWait);
    while (!ok && s.now - from < kTalkWait && explore::others_in_scene()) ok = wait_for("talk_fight", known, 1.0);   // the host is still in that talk
    bump(ok ? "talk_fights_together" : "talk_fights_alone");
    log().write("coop_talk_fight", JsonObj().add("encounter", encounter).add("host_there", ok).add("waited_s", s.now - from));
}

} // namespace

void duel_prepare(HookCtx& ctx, UFunction* f)
{
    if (s.role == Role::Solo) return;
    std::string encounter, id;
    std::vector<std::string> heroes;
    if (!game::start_params(ctx, f, encounter, id, heroes)) return;
    if (!duel::is_duel(encounter)) talk_fight(encounter, id, heroes);
    if (heroes.size() != 1) return;
    if (!duel::is_duel(encounter)) {   // left as in the game, but worth knowing: one player only watches this one
        if (team().size() > 1) log().write("coop_one_hero_fight", JsonObj().add("encounter", encounter).add("hero", heroes[0]));
        return;
    }
    const bool leads = explore::is_pilot();
    if (!leads) wait_for_notice(encounter, heroes[0]);
    const auto* agreed = agreed_heroes(encounter, heroes[0]);
    std::string second;
    if (agreed || balance::duo_on()) {
        second = !agreed ? duel::second_hero(heroes[0], team(), g_chosen) : agreed->size() == 2 ? (*agreed)[1] : std::string{};
        if (!second.empty() && !game::start_params_add_hero(ctx, f, second)) {
            log().write("coop_error", JsonObj().add("what", "second hero not added to the duel: " + second));
            second.clear();
        }
    }
    log().write("coop_duel", JsonObj().add("encounter", encounter).add("enemy_id", id).add("picked", heroes[0]).add("second", second).add("agreed", agreed != nullptr));
    if (!second.empty()) { bump("duels_for_two"); heroes.push_back(second); }
    if (s.role == Role::Host && duel::is_arena(encounter)) {
        g_notice.emplace();
        g_notice->encounter = encounter;
        g_notice->enemy_global_id = id;
        g_notice->party = heroes;
    }
    if (s.role != Role::Client || !leads || s.pending_start || s.battle.active || s.now - s.battle_request_at < 10.0) return;
    proto::BattleStart rq;
    rq.encounter = encounter;
    rq.enemy_global_id = id;
    rq.party = heroes;
    for (auto& peer : s.peers) send_to(peer, rq);
    s.battle_request_at = s.now;
    bump("battle_requests_sent");
    log().write("coop_duel_request", JsonObj().add("encounter", encounter));
    wait_for_notice(encounter, heroes[0]);
}

namespace { constexpr const char* kScene = "scene"; }

bool scene_notice(const proto::BattleStart& n) { return n.battle_id == 0 && n.enemy_global_id == kScene; }

// A scene that ends in a fight starts it on both PCs at the same moment. The second player's ran 0.2 s ahead of the host's first turn in the Volester's tutorial
// fight and chose another target (two PCs, 2027-01-01). With the notice it has the seed and waits for the host at the first turn.
void scene_fight_notice(HookCtx& ctx, UFunction* f)
{
    if (s.setup.from_notice || s.battle.active || !explore::shared()) return;   // enemies of the map, retries and asked-for duels have theirs
    std::string encounter, id;
    std::vector<std::string> heroes;
    if (!game::start_params(ctx, f, encounter, id, heroes) || encounter.empty()) return;
    g_notice.emplace();
    g_notice->encounter = encounter;
    g_notice->enemy_global_id = kScene;
    g_notice->party = heroes.empty() ? game::party_names() : heroes;
}

// The notice came while this PC was already setting up that fight: its seed still counts, unless the game has drawn without it.
void late_notice(const proto::BattleStart& n)
{
    auto& u = s.setup;
    if (!scene_notice(n) || n.rng_seed == 0 || !u.open || !u.bm_started || u.seeded || s.now - u.opened_at > 30.0) return;
    const bool ok = u.natural_logs == 0 && !s.battle.active;
    if (ok) { u.seed = n.rng_seed; u.seeded = true; u.source = "late notice"; }
    log().write("coop_setup_late_notice", JsonObj().add("encounter", n.encounter).add("after_s", s.now - u.opened_at).add("taken", ok));
}

void duel_notice(HookCtx& ctx, UFunction* f)
{
    if (!g_notice) scene_fight_notice(ctx, f);
    if (!g_notice) return;
    proto::BattleStart n = *g_notice;
    g_notice.reset();
    n.battle_id = 0;
    n.balance = balance::mine();
    n.rng_seed = s.setup.seed;
    broadcast(n);
    bump("battle_notices_sent");
    log().write("coop_battle_notice", JsonObj().add("enemy", "").add("why", scene_notice(n) ? "scene" : "duel").add("encounter", n.encounter));
}

bool duel_request(uint8_t player, const proto::BattleStart& rq)
{
    if (!rq.world_enemy.empty() || !duel::is_duel(rq.encounter)) return false;
    std::string why;
    if (player != explore::pilot()) why = "not_pilot";
    else if (s.battle.active || game::in_battle()) why = "in_battle";
    else if (!duel::valid_heroes(rq.party, team())) why = "heroes";
    log().write("coop_duel_request_received", JsonObj().add("player", static_cast<int>(player)).add("encounter", rq.encounter).add("why", why));
    bump(why.empty() ? "duel_requests_accepted" : "battle_requests_refused");
    if (!why.empty()) return true;
    g_request = rq;
    g_request_until = s.now + (duel::is_arena(rq.encounter) ? kArenaWait : kRequestWait);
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

void duel_reset() { g_chosen.clear(); g_request.reset(); g_notice.reset(); }

void duel_hint()
{
    const uint8_t me = s.role == Role::Host ? 0 : s.my_player_id;
    if (!balance::duo_on()) return;
    if (const std::string h = duel::hero_of(me, team(), g_chosen); !h.empty()) ui::toast("duel_hint", {shown_hero(h)}, 8.0);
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
            ui::toast("duel_hero", {shown_hero(h)}, 8.0);
        }
    }
    if (!g_request || s.now < g_request_next) return;
    g_request_next = s.now + 0.5;
    if (s.battle.active || game::in_battle()) { g_request.reset(); return; }
    std::string err = "the game here is not ready";
    // Arena: the dialogue here starts the fight. Only if there is none (any more) does the mod do it.
    if (duel::is_arena(g_request->encounter) && game::in_dialogue()) g_dialogue_at = s.now;
    if (s.now - g_dialogue_at < 5.0) {
        if (s.now > g_request_until) g_request.reset();
        return;
    }
    if (game::explore_pawn() && !game::map_change_in_progress() && !game_menu_open()
        && game::trigger_battle(ue::from_utf8(g_request->encounter), party_wide(g_request->party), err, g_request->enemy_global_id)) {
        bump("duels_started_for_leader");
        log().write("coop_duel_started_for_leader", JsonObj().add("encounter", g_request->encounter));
        g_request.reset();
    } else if (s.now > g_request_until) {
        log().write("coop_error", JsonObj().add("what", "duel not started: " + err));
        ui::toast("duel_not_started");
        g_request.reset();
    } else if (err != "the game here is not ready") {
        g_request_next = s.now + 2.0;
    }
}

} // namespace e33::coop::detail
