// What a skill of Sciel's takes from an enemy in Twilight is added up, and a share of it stays as stacks of bleed (common/bleed.hpp), each with its own damage and turns.
// It is paid at the end of each of the enemy's own turns, before the game looks who has died and who is next. Not at the start, like Burn: an enemy that dies there, before
// the turn is known to the other PC, would be gone while both PCs still agree on it.
// Harvest and End Slice, in Twilight, use up the stacks of the enemy they hit. What comes of it happens at the end of Sciel's turn, for the same reason: Harvest heals all heroes and
// with enough stacks raises the fallen (also when it killed the enemy), End Slice deals what was left at once, and more.
// The damage goes through the game's own ReceiveDamage, as Burn's does (no attack, only a fixed number), so that the number, the death and a boss's phases come with it.
// Plates and the limit per attack don't count for it (armor.cpp asks paying()).
// Both PCs work this out from the same hits, so nothing is sent; what the host has at the start of a turn wins (shared_fields).
#include "bleed.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <set>

#include "../common/bleed.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../ui/ui.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"
#include "hero_skills.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::bleed {

namespace {

struct Unit { State s, before; double lost = 0; bool hit = false, cash = false; };   // all but s: for the skill that runs. cash: it uses the stacks up
struct Fight {
    uint64_t id = 0;
    uint32_t turn = 0;
    std::map<UObject*, Unit> units;   // by stats
    int actor = -1;                   // spot of Sciel while a skill of hers runs
    std::string skill;
    int cards = 0;                    // of the Twilight that the skill began in: the card that a skill brings can end Twilight between two of its hits (logs of 2026-12-30)
};
Fight g;
struct Hit { UObject* target = nullptr; double hp = 0; int cards = 0; };
std::vector<Hit> g_hits;
UObject* g_paying = nullptr;          // stats of the enemy that bleeds right now
double g_pays = 0;
// How the game is told that only the fixed number counts. The health is right either way (ReduceHP below); this is about the number that the game shows in the air.
// Seen: BypassModifiers with the multiplier at 0 added one plain hit of Sciel's (build 177); the multiplier and the attack at 0 without it made 0 of everything (build 184).
// When the game makes another number of it, the next bleed takes the next way. Once a test has shown the right one, the others go.
enum Way { BypassNoAttack, NullifyBase, NoAttack, Ways };
int g_way = BypassNoAttack;

uint32_t turn() { return coop::s.battle.turn; }

bool ready()
{
    auto& s = coop::s;
    if (!balance::now().on || !balance::now().bleed_on || s.role == coop::Role::Solo || !s.battle.active || s.battle.turn == 0) return false;
    if (g.id != s.battle.id || s.battle.turn < g.turn) { g = {}; g.id = s.battle.id; g_hits.clear(); }
    g.turn = s.battle.turn;
    return true;
}
bool on() { return ready() && !coop::s.repairing; }
bool countering() { return ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack")); }

std::string label(UObject* who)
{
    std::string name = game::hardcoded_name(who);
    if (const size_t at = name.find('_'); at != std::string::npos && at <= 3) name.erase(0, at + 1);   // "SM_Portier"
    if (name.rfind("Boss_", 0) == 0) name.erase(0, 5);
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

void forget_skill()
{
    g.actor = -1;
    g.cards = 0;
    g.skill.clear();
    g_hits.clear();
    for (auto& [stats, u] : g.units) { u.before = {}; u.lost = 0; u.hit = u.cash = false; }
}

UObject* sciel()
{
    for (UObject* h : game::players()) if (h && game::hardcoded_name(h) == "Sciel") return h;
    return nullptr;
}

void take(UObject* stats, UObject* enemy, int amount, const char* event, int stacks)
{
    if (amount <= 0) return;
    const double before = ue::get_double(stats, STR("CurrentHP"));
    std::string info;
    g_paying = stats;
    g_pays = amount;
    const int way = g_way;
    const bool called = game::fixed_damage(stats, sciel(), amount, info);
    g_paying = nullptr;
    const double lost = before - ue::get_double(stats, STR("CurrentHP"));
    log().write(event, JsonObj().add("enemy", game::hardcoded_name(enemy)).add("spot", game::spot(enemy)).add("wanted", amount).add("lost", lost).add("hp_before", before).add("stacks", stacks)
                           .add("way", way).add("dead", game::is_dead_fast(enemy)).add("ok", called && std::abs(lost - std::min<double>(amount, before)) <= 1).add("info", info), turn());
}

void harvest(int stacks)
{
    const Numbers& n = balance::now().bleed_numbers;
    std::vector<UObject*> fallen;
    for (UObject* h : game::players()) {
        if (!h) continue;
        if (game::is_dead_fast(h)) fallen.push_back(h);
        else hero_skills::gift_heal(h, sciel(), heal_share(n, stacks), "bleed_heal");
    }
    std::sort(fallen.begin(), fallen.end(), [](UObject* a, UObject* b) { return game::spot(a) < game::spot(b); });   // the same one on both PCs
    const int up = raises(n, stacks, static_cast<int>(fallen.size()));
    for (int i = 0; i < up; ++i) hero_skills::gift_raise(fallen[i], sciel(), n.raise / 100, "bleed_raise");
    log().write("bleed_harvest", JsonObj().add("stacks", stacks).add("heal", heal_share(n, stacks)).add("fallen", static_cast<int64_t>(fallen.size())).add("raised", up), turn());
    ui::toast(up ? "bleed_raise" : "bleed_drink", {std::to_string(stacks), std::to_string(std::lround(100 * heal_share(n, stacks)))}, 4.0);
}

// End of Sciel's turn.
void cash_in()
{
    bool fighting = false;
    for (UObject* e : game::enemies()) fighting = fighting || (e && !game::is_dead_fast(e));
    int drunk = 0;
    for (auto& [stats, u] : g.units) {
        if (!u.cash) continue;
        u.cash = false;
        const int stacks = u.s.stacks(), amount = burst(balance::now().bleed_numbers, u.s.left());
        u.s = u.before = {};
        if (drinks(g.skill)) { drunk += stacks; continue; }
        UObject* enemy = ue::component_owner(stats);
        if (!enemy || game::is_dead_fast(enemy) || stacks <= 0) continue;
        ui::toast("bleed_burst", {std::to_string(amount)}, 3.0);
        take(stats, enemy, amount, "bleed_burst", stacks);
    }
    if (drunk > 0 && fighting) harvest(drunk);   // not after the last enemy has fallen
}

void after_hit(const Hit& h, HookCtx& ctx, UFunction* f)
{
    UObject* enemy = ue::component_owner(h.target);
    UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
    const double lost = h.hp - ue::get_double(h.target, STR("CurrentHP"));
    if (!enemy || lost <= 0 || !ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false) || (damages && ue::get_bool(damages, STR("IsAbsorbedByShield")))) return;
    if (drinks(g.skill) || rips(g.skill)) {
        if (const auto it = g.units.find(h.target); it != g.units.end() && it->second.s.stacks() > 0) it->second.cash = true;
        return;
    }
    if (game::is_dead_fast(enemy)) return;
    Unit& u = g.units[h.target];
    if (!u.hit) { u.hit = true; u.before = u.s; }
    u.lost += lost;
    const double w = weight(balance::now().bleeds, g.skill);
    const Numbers& n = balance::now().bleed_numbers;
    const Group now = wound(n, u.lost, h.cards, w);
    const bool first = u.s == u.before;
    u.s = add(u.before, now, n);
    log().write("bleed_hit", JsonObj().add("enemy", game::hardcoded_name(enemy)).add("spot", game::spot(enemy)).add("skill", g.skill).add("cards", h.cards).add("weight", w).add("lost", lost).add("all", u.lost)
                                 .add("new_stacks", now.stacks).add("each", static_cast<double>(now.each) / 100).add("turns", now.turns).add("before", u.before.stacks()).add("stacks", u.s.stacks()).add("left", u.s.left()), turn());
    if (first && !(u.s == u.before)) ui::toast("bleed_start", {label(enemy), std::to_string(u.s.stacks())}, 3.0);   // once per skill
}

} // namespace

bool paying() { return g_paying != nullptr; }

int stacks_on(UObject* stats)
{
    if (!ready()) return 0;
    const auto it = g.units.find(stats);
    return it == g.units.end() ? 0 : it->second.s.stacks();
}

std::vector<Mark> marks()
{
    std::vector<Mark> out;
    if (!ready() || g.units.empty()) return out;
    for (UObject* e : game::enemies())
        if (e && !game::is_dead_fast(e)) if (const int n = stacks_on(game::stats(e)); n > 0) out.push_back({e, game::spot(e), ue::get_bool(game::stats(e), STR("IsBoss")), n});
    return out;
}

std::vector<std::pair<std::string, int64_t>> shared_fields(UObject* character)
{
    std::vector<std::pair<std::string, int64_t>> out;
    if (!character || game::is_player(character) || !ready()) return out;
    const auto it = g.units.find(game::stats(character));
    if (it == g.units.end()) return out;
    int i = 0;
    for (const Group& w : it->second.s.groups) { out.emplace_back("Coop.Bleed" + std::to_string(i / 10) + std::to_string(i % 10), packed(w)); ++i; }
    return out;
}

void set_shared(UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted)
{
    if (!character || game::is_player(character) || !ready()) return;
    State s;
    for (const auto& [name, v] : wanted)   // sorted by name
        if (name.rfind("Coop.Bleed", 0) == 0) if (const Group w = unpacked(v); w.stacks) s.groups.push_back(w);
    UObject* stats = game::stats(character);
    if (stats && (!s.groups.empty() || g.units.count(stats))) g.units[stats].s = s;
}

void tick()
{
    static double next = 0;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (t < next) return;
    next = t + 0.25;
    if (g.id && !coop::s.battle.active) { g = {}; g_hits.clear(); }   // nothing of a finished fight stays, its enemies are gone
    std::string line;
    if (game::in_battle() && ready() && !g.units.empty())
        for (UObject* e : game::enemies()) {
            const auto it = e ? g.units.find(game::stats(e)) : g.units.end();
            if (it == g.units.end() || it->second.s.stacks() <= 0 || game::is_dead_fast(e)) continue;
            line += (line.empty() ? "" : "   ·   ") + ui::text("bleed_line", {label(e), std::to_string(it->second.s.stacks()), std::to_string(std::lround(it->second.s.next()))});
        }
    ui::set_status_text("_bleed", "bleed_line", line);
}

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx&, UFunction*) {
        if (!on()) return;
        forget_skill();
        // Whoever has died loses it, so that a raised one starts clean; one that is gone from memory is never touched.
        std::set<UObject*> here;
        for (UObject* e : game::enemies()) if (e && !game::is_dead_fast(e)) here.insert(game::stats(e));
        std::erase_if(g.units, [&](const auto& u) { return !here.count(u.first); });
    });
    bus.pre(fn(game::path::BattleMgr, L"RequestActionExecution"), [](HookCtx&, UFunction*) {
        if (!on()) return;
        forget_skill();
        UObject* cur = game::current_character();
        if (!cur || !game::is_player(cur) || game::hardcoded_name(cur) != "Sciel" || ue::get_int(game::battle_manager(), STR("SelectedAction")) != game::ActSkill) return;
        g.actor = game::spot(cur);
        g.cards = hero_skills::own_twilight(cur);
        g.skill = ue::get_name_string(game::battle_manager(), STR("SelectedSecondaryAction"));
    });
    // The other places that listen to a turn's end (frost, plates) come first.
    bus.pre(fn(game::path::BattleChar, L"OnTurnEnded"), [](HookCtx& ctx, UFunction*) {
        if (g.units.empty() || !on() || countering() || !ctx.Context) return;
        if (game::is_player(ctx.Context)) {
            if (!g.skill.empty() && game::spot(ctx.Context) == g.actor) cash_in();
            return;
        }
        const auto it = g.units.find(game::stats(ctx.Context));
        if (it == g.units.end() || game::is_dead_fast(ctx.Context)) return;
        const int amount = pay(it->second.s);
        take(it->first, ctx.Context, amount, "bleed_tick", it->second.s.stacks());
    });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        if (g_paying) {
            if (g_paying != ctx.Context) return;
            // Only the fixed number counts. It doesn't use up a Mark or a shield and doesn't fill the yellow bar.
            for (const wchar_t* name : {STR("IgnoreMarkedRemoval"), STR("IgnoreShields")})
                if (!ue::set_bool(builder, name, true)) log().write("bleed_error", JsonObj().add("what", "no " + ue::to_utf8(name)), turn());
            if (!ue::set_double(builder, STR("INPUT_BreakBarMultiplier"), 0)) log().write("bleed_error", JsonObj().add("what", "no INPUT_BreakBarMultiplier"), turn());
            if (!ue::set_double(builder, STR("FinalDamageMultiplier"), 1)) log().write("bleed_error", JsonObj().add("what", "no FinalDamageMultiplier"), turn());
            if (g_way == NullifyBase) {
                ue::Call none(builder, STR("NullifyBaseDamage"));
                if (!none || !none.invoke()) log().write("bleed_error", JsonObj().add("what", "no NullifyBaseDamage"), turn());
            } else if (!ue::set_double(builder, STR("AttackPowerMultiplier"), 0)) log().write("bleed_error", JsonObj().add("what", "no AttackPowerMultiplier"), turn());
            if (g_way == BypassNoAttack && !ue::set_bool(builder, STR("BypassModifiers"), true)) log().write("bleed_error", JsonObj().add("what", "no BypassModifiers"), turn());
            return;
        }
        if (g.skill.empty() || !on() || g.skill.empty() || countering()) return;
        UObject* who = ue::component_owner(ctx.Context);
        UObject* by = ue::component_owner(game::damage_source_character(builder));
        if (!who || game::is_player(who) || !by || !game::is_player(by) || game::spot(by) != g.actor || hero_skills::from_burn(ctx)) return;
        const int cards = g.cards;
        if (cards > 0 && (drinks(g.skill) || rips(g.skill) || weight(balance::now().bleeds, g.skill) > 0)) g_hits.push_back({ctx.Context, ue::get_double(ctx.Context, STR("CurrentHP")), cards});
    });
    // Whatever the game makes of the number on the way, a bleed takes what it says.
    bus.pre(fn(game::path::Stats, L"ReduceHP"), [](HookCtx& ctx, UFunction* f) {
        if (!g_paying || g_paying != ctx.Context) return;
        int size = 0;
        auto* amount = static_cast<double*>(ue::param_address(ctx, f, STR("Amount"), &size));
        if (!amount || size != sizeof(double) || !std::isfinite(*amount)) return;
        if (std::abs(*amount - g_pays) > 0.5) {
            log().write("bleed_changed", JsonObj().add("wanted", g_pays).add("game", *amount).add("way", g_way), turn());
            g_way = (g_way + 1) % Ways;
        }
        *amount = g_pays;
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {   // when armor.cpp has settled the damage
        if (g_paying || g_hits.empty() || g_hits.back().target != ctx.Context) return;
        const Hit h = g_hits.back();
        g_hits.pop_back();
        if (on()) after_hit(h, ctx, f);
    });
}

} // namespace e33::bleed
