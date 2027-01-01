// Goblu in a co-op fight (Dan's choice, 2026-12-29):
//  - the three jumps: a hero hit by one of them is Defenseless after the third;
//  - the punches: each one that lands takes 1 AP;
//  - the flowers Goblu takes in: a blue one gives two shields instead of one, a red one also makes Goblu Powerful;
//  - the slam: 50 % more damage; below 30 % health Goblu is faster (the game's own Speed status, for the rest of the fight).
// Petanks: the enemy beside one makes the heroes it hits Slow or Powerless (common/skills.hpp).
// Every change hangs on something that happens on both PCs in the same turn with the same result (a hit whose defense is already shared,
// a shield gained), so nothing is sent. What the host has at the start of the next turn still wins, as for everything else.
#include "skills.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>
#include "../common/jsonlog.hpp"
#include "../common/skills.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"
#include "fixed_hit.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::skills {

namespace {

constexpr double kSlamDamage = 1.5;
constexpr double kFastBelow = 0.30;
constexpr int kDefenselessTurns = 2;   // past the hero's own next turn
constexpr int kJumps = 3;
const char* const kDefenseless = "BP_BattleBuff_Defenseless_C";
const char* const kPowerful = "BP_BattleBuff_Powerful_125_C";   // the plain name doesn't exist (logs of 2026-12-29)
const char* const kRedFlower = "BP_GobluPowerBuff_C";   // the game's own effect of a red flower, one each (logs of 2026-12-29)
constexpr int kPowerfulTurns = 3;
constexpr int kHelperTurns = 2;       // the hero's own next two turns
const char* const kSlow = "BP_BattleBuff_Slow_C";
const char* const kPowerless = "BP_BattleBuff_Powerless_C";
const char* const kSpeed = "BP_BattleBuff_Speed_C";

struct Hit { Skill skill = Skill::Unknown; std::string names; double final_mult = 0, power_mult = 0; UObject* helper = nullptr; };   // helper: stats of an enemy beside a Petank
std::map<UObject*, Hit> g_hits;                     // stats of the hero -> the hit being worked out
struct Jumped { int hits = 0; bool landed = false; };
std::map<UObject*, Jumped> g_jumped;                // this turn
uint64_t g_battle = 0;
uint32_t g_turn = 0;

bool is_goblu(UObject* who) { return who && !game::is_player(who) && game::char_class(who).find("Battle_Goblu") != std::string::npos; }

bool on()
{
    auto& s = coop::s;
    return balance::skills_on() && s.role != coop::Role::Solo && s.battle.active && s.battle.turn > 0 && !s.repairing;
}

void new_turn()
{
    auto& b = coop::s.battle;
    if (g_battle == b.id && g_turn == b.turn) return;
    g_battle = b.id;
    g_turn = b.turn;
    g_hits.clear();
    g_jumped.clear();
}

} // namespace

std::vector<std::string> callers(FFrame* f)
{
    std::vector<std::string> out;
    for (int i = 0; f && i < 16; ++i) {
        out.push_back(ue::short_name(f->Node()));
        out.push_back(game::char_class(f->Object()));
        FFrame* prev = f->PreviousFrame();
        if (prev == f) break;
        f = prev;
    }
    return out;
}

namespace {

// Longer, never shorter, when the fighter already has it.
void give(UObject* stats, const char* cls, const char* folder, int turns, bool permanent, UObject* source, const char* why)
{
    JsonObj o;
    o.add("why", why).add("buff", cls).add("unit", game::char_class(ue::component_owner(stats)));
    for (const auto& b : game::buffs(stats)) {
        if (b.cls != cls) continue;
        const int had = b.turns;
        if (!b.permanent && had < turns) ue::set_int(b.instance, STR("TurnDuration"), turns);
        log().write("skill_status", o.add("had_turns", had).add("ok", true), coop::s.battle.turn);
        return;
    }
    std::string path = std::string("/Game/Gameplay/Buffs/") + folder + cls;
    path.resize(path.size() - 2);   // without _C
    game::note_class_path(cls, path + "." + cls);
    std::string err;
    const bool ok = game::add_buff(stats, cls, 1, turns, permanent, err, source);
    log().write("skill_status", o.add("turns", turns).add("ok", ok).add("err", err), coop::s.battle.turn);
}

} // namespace

bool take_ap(UObject* stats, int amount)
{
    const double ap = ue::get_double(stats, STR("CurrentAP"));
    if (ap < 1 || amount <= 0) return false;
    ue::Call c(stats, STR("SetAP"));
    if (c) c.set_int(STR("NewAP"), std::max<int64_t>(0, std::llround(ap) - amount)).invoke();
    log().write("skill_ap", JsonObj().add("unit", game::char_class(ue::component_owner(stats))).add("before", ap).add("after", ue::get_double(stats, STR("CurrentAP"))), coop::s.battle.turn);
    return true;
}

namespace {

std::string encounter()
{
    std::string name, id;
    int engage = 0;
    return game::battle_params(name, id, engage) ? name : std::string();
}

} // namespace

bool petank_helper(UObject* who) { return who && !game::is_player(who) && !petank_helper_effect(encounter(), game::char_class(who), false).empty(); }

namespace {

void weaken(UObject* stats, UObject* source)
{
    bool slow = false;
    for (const auto& b : game::buffs(stats)) slow = slow || b.cls == kSlow || b.cls == "BP_BattleBuff_GreaterSlow_C";
    const std::string_view what = petank_helper_effect(encounter(), game::char_class(ue::component_owner(source)), slow);
    if (what == "Slow") give(stats, kSlow, "ParentClasses/", kHelperTurns, false, source, "petank helper");
    else if (what == "Powerless") give(stats, kPowerless, "StatsBuffs/", kHelperTurns, false, source, "petank helper");
}

void hit_landed(UObject* stats, Skill skill, bool landed, UObject* source)
{
    if (skill == Skill::Jumps) {
        auto& j = g_jumped[stats];
        ++j.hits;
        j.landed = j.landed || landed;
        if (j.hits >= kJumps && j.landed) give(stats, kDefenseless, "StatsBuffs/", kDefenselessTurns, false, source, "jumps");
    } else if (skill == Skill::Punches && landed) take_ap(stats);
}

} // namespace

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || !on()) return;
        UObject* who = ue::component_owner(ctx.Context);
        if (!who || !game::is_player(who)) return;
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        UObject* attacker_stats = game::damage_source_character(builder);   // stats, not the character
        UObject* attacker = ue::component_owner(attacker_stats);
        if (petank_helper(attacker)) {
            new_turn();
            Hit h;
            h.helper = attacker_stats;
            g_hits[ctx.Context] = h;
            return;
        }
        if (!is_goblu(attacker)) return;
        new_turn();
        Hit h;
        const auto names = callers(ctx.TheStack.PreviousFrame());
        h.skill = goblu_skill(names);
        for (const auto& n : names) h.names += (h.names.empty() ? "" : " ") + n;
        h.final_mult = ue::get_double(builder, STR("FinalDamageMultiplier"));
        h.power_mult = ue::get_double(builder, STR("AttackPowerMultiplier"));
        if (h.skill == Skill::Slam && h.final_mult > 0) ue::set_double(builder, STR("FinalDamageMultiplier"), h.final_mult * kSlamDamage);
        g_hits[ctx.Context] = h;
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || !on()) return;
        UObject* who = ue::component_owner(ctx.Context);
        if (is_goblu(who)) {
            const double max = game::max_hp(who), hp = ue::get_double(ctx.Context, STR("CurrentHP"));
            if (max <= 0 || hp <= 0 || hp >= max * kFastBelow || game::is_dead_fast(who)) return;
            for (const auto& b : game::buffs(ctx.Context)) if (b.cls == kSpeed && (b.permanent || b.turns > 100)) return;
            give(ctx.Context, kSpeed, "ParentClasses/", 9999, true, ctx.Context, "low health");
            return;
        }
        const auto it = g_hits.find(ctx.Context);
        if (it == g_hits.end()) return;
        const Hit h = it->second;
        g_hits.erase(it);
        const bool parried = ue::read_out_bool(ctx, f, STR("ParrySuccess")).value_or(false);
        const bool dodged = ue::read_out_bool(ctx, f, STR("DodgeSuccess")).value_or(false);
        const bool hit = ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false);
        if (h.helper) {
            const bool landed = hit && !parried && !dodged && !game::is_dead_fast(who);
            log().write("skill_helper_hit", JsonObj().add("spot", game::spot(who)).add("by", game::char_class(ue::component_owner(h.helper))).add("landed", landed), coop::s.battle.turn);
            if (landed) weaken(ctx.Context, h.helper);
            return;
        }
        const auto* dealt = static_cast<double*>(ue::out_param_address(ctx, f, STR("DamageDealt")));
        log().write("skill_hit", JsonObj().add("skill", name(h.skill)).add("spot", game::spot(who)).add("hit", hit).add("parried", parried).add("dodged", dodged)
                                     .add("damage", dealt ? *dealt : -1.0).add("final_mult", h.final_mult).add("power_mult", h.power_mult).add("from", h.names), coop::s.battle.turn);
        if (game::is_dead_fast(who)) return;
        UObject* goblu = nullptr;
        for (UObject* e : game::enemies()) if (is_goblu(e)) { goblu = e; break; }
        hit_landed(ctx.Context, h.skill, hit && !parried && !dodged, game::stats(goblu));
    });
    bus.post(fn(game::path::Stats, L"ActivateBuff"), [](HookCtx& ctx, UFunction* f) {
        if (!on() || !is_goblu(ue::component_owner(ctx.Context)) || !ue::read_out_bool(ctx, f, STR("Success")).value_or(false)) return;
        if (game::char_class(ue::read_param_object(ctx, f, STR("BuffInstance"))) == kRedFlower)
            give(ctx.Context, kPowerful, "StatsBuffs/", kPowerfulTurns, false, ctx.Context, "red flower");
    });
    // The two shields that Goblu starts with come before or in turn 1, from the game's common code for all fighters.
    bus.pre(fn(game::path::Stats, L"AddShieldPoints"), [](HookCtx& ctx, UFunction* f) {
        if (!on() || coop::s.battle.turn < 2 || !is_goblu(ue::component_owner(ctx.Context))) return;
        int size = 0;
        auto* amount = static_cast<int32*>(ue::param_address(ctx, f, STR("Amount"), &size));
        if (!amount || size != sizeof(int32) || *amount <= 0 || *amount > 50) return;
        std::string from;
        for (const auto& n : callers(ctx.TheStack.PreviousFrame())) from += (from.empty() ? "" : " ") + n;
        log().write("skill_shield", JsonObj().add("game", static_cast<int64_t>(*amount)).add("now", static_cast<int64_t>(*amount) * 2).add("from", from), coop::s.battle.turn);
        *amount *= 2;
    });
}

} // namespace e33::skills
