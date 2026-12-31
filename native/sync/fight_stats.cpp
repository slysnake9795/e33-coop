#include "fight_stats.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

#include "../common/cmdline.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"

using namespace RC::Unreal;

namespace e33::fight_stats {

namespace {

using Clock = std::chrono::steady_clock;

struct Unit {
    std::string name;
    int spot = -1;
    bool hero = false;
    int64_t level = -1;
    double max_hp = 0, dealt = 0, taken = 0;
    int turns = 0, hits_taken = 0, parried = 0, dodged = 0;
    bool fell = false;
    std::string stats;
};

struct Best { double damage = 0, share = 0; std::string by, on; int turn = 0; };

struct Fight {
    bool on = false;
    std::string encounter;
    Clock::time_point begin;
    int turns = 0, hero_turns = 0, enemy_turns = 0;
    std::map<UObject*, Unit> units;               // by stats component
    std::vector<UObject*> order;
    std::map<UObject*, double> this_turn;         // damage on each target since the turn began
    Best hero_hit, enemy_hit, hero_turn, enemy_turn;
    std::string actor;
};
Fight g;

Unit* unit_of(UObject* stats)
{
    if (!stats) return nullptr;
    if (auto it = g.units.find(stats); it != g.units.end()) return &it->second;
    UObject* who = ue::component_owner(stats);
    if (!who || game::spot(who) < 0) return nullptr;
    Unit u;
    u.hero = game::is_player(who);
    u.name = game::hardcoded_name(who);
    u.spot = game::spot(who);
    u.level = u.hero ? game::hero_level(u.name) : -1;
    u.max_hp = game::max_hp(who);
    u.stats = stats_json(stats);
    g.order.push_back(stats);
    return &(g.units[stats] = std::move(u));
}

void keep(Best& best, double damage, double max_hp, const std::string& by, const std::string& on)
{
    const double share = max_hp > 0 ? damage / max_hp : 0;
    if (share > best.share) best = {damage, share, by, on, g.turns};
}

void close_turn()
{
    for (const auto& [stats, damage] : g.this_turn)
        if (Unit* u = unit_of(stats)) keep(u->hero ? g.enemy_turn : g.hero_turn, damage, u->max_hp, g.actor, u->name);
    g.this_turn.clear();
}

std::string best_json(const Best& b)
{
    return JsonObj().add("damage", b.damage).add("pct", std::round(b.share * 1000) / 10).add("by", b.by).add("on", b.on).add("turn", b.turn).str();
}

void begin()
{
    g = {};
    g.on = true;
    g.begin = Clock::now();
    std::string id;
    int engage = 0;
    game::battle_params(g.encounter, id, engage);
    for (UObject* h : game::players()) unit_of(game::stats(h));
    for (UObject* e : game::enemies()) unit_of(game::stats(e));
}

void finish(int result)
{
    if (!g.on) return;
    close_turn();
    g.on = false;
    std::string heroes = "[", enemies = "[";
    int count = 0;
    for (UObject* s : g.order) {
        const Unit& u = g.units[s];
        count += u.hero;
        std::string& list = u.hero ? heroes : enemies;
        if (list.size() > 1) list += ",";
        JsonObj o;
        o.add("name", u.name).add("spot", u.spot).add("max_hp", u.max_hp);
        if (u.hero) o.add("level", u.level);
        o.add("turns", u.turns).add("dealt", u.dealt).add("taken", u.taken).add("hits_taken", u.hits_taken).add("parried", u.parried).add("dodged", u.dodged).add("fell", u.fell).raw("stats", u.stats);
        list += o.str();
    }
    log().write("fight_summary", JsonObj().add("encounter", g.encounter).add("result", result).add("turns", g.turns).add("hero_turns", g.hero_turns).add("enemy_turns", g.enemy_turns)
        .add("rounds", count ? std::round(10.0 * g.hero_turns / count) / 10 : 0.0)
        .add("seconds", static_cast<int64_t>(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - g.begin).count()))
        .raw("hero_best_hit", best_json(g.hero_hit)).raw("hero_best_turn", best_json(g.hero_turn))
        .raw("enemy_best_hit", best_json(g.enemy_hit)).raw("enemy_best_turn", best_json(g.enemy_turn))
        .raw("heroes", heroes + "]").raw("enemies", enemies + "]"));
}

} // namespace

std::string stats_json(UObject* stats, bool base)
{
    JsonObj o;
    std::vector<std::pair<void*, void*>> pairs;
    FProperty* value = nullptr;
    if (reflect::map_pairs(stats, base ? STR("CharacterBaseStats") : STR("CharacterCurrentStats"), pairs, nullptr, &value) && value && value->GetSize() == sizeof(double)) {
        std::map<int, double> sorted;
        for (auto& [k, v] : pairs) sorted[*static_cast<uint8_t*>(k)] = *static_cast<double*>(v);
        for (auto& [k, v] : sorted) o.add(std::to_string(k), v);
    }
    return o.str();
}

void close() { finish(-1); }

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::BattleMgr, L"SpawnEnemies"), [](HookCtx&, UFunction*) { g = {}; });
    bus.post(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx& ctx, UFunction*) {
        if (!g.on) begin();
        else close_turn();
        const bool counter = ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack"));
        Unit* u = unit_of(game::stats(ctx.Context));
        g.actor = u ? u->name : std::string();
        ++g.turns;
        if (!u || counter) return;
        ++u->turns;
        ++(u->hero ? g.hero_turns : g.enemy_turns);
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (!g.on) return;
        Unit* on = unit_of(ctx.Context);
        if (!on) return;
        UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
        UObject* from = damages ? ue::get_object(damages, STR("SourceCharacter")) : nullptr;
        const std::string target = on->name;
        Unit* by = unit_of(from);   // may add a unit
        on = unit_of(ctx.Context);
        const auto* out = static_cast<const double*>(ue::out_param_address(ctx, f, STR("DamageDealt")));
        const double dealt = out && std::isfinite(*out) ? std::max(0.0, *out) : 0;
        const bool hit = ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false), parried = ue::read_out_bool(ctx, f, STR("ParrySuccess")).value_or(false),
                   dodged = ue::read_out_bool(ctx, f, STR("DodgeSuccess")).value_or(false);
        const std::string who = by ? by->name : std::string();
        if (parried) ++on->parried;
        else if (dodged) ++on->dodged;
        else if (dealt > 0) {
            ++on->hits_taken;
            on->taken += dealt;
            if (by) by->dealt += dealt;
            keep(on->hero ? g.enemy_hit : g.hero_hit, dealt, on->max_hp, who, target);
            g.this_turn[ctx.Context] += dealt;
        }
        if (!cmdline::test_mode()) return;
        JsonObj o;
        o.add("by", who).add("by_spot", by ? by->spot : -1).add("on", target).add("on_spot", on->spot).add("hero", by && by->hero).add("actor", g.actor)
         .add("dealt", dealt).add("hit", hit).add("parried", parried).add("dodged", dodged).add("hp_after", ue::get_double(ctx.Context, STR("CurrentHP"), -1)).add("max_hp", on->max_hp);
        if (damages) {
            JsonObj mods;
            for (const auto& [k, v] : reflect::field(damages, STR("ActiveModifiers"))) mods.add(k, v);
            o.add("base", ue::get_double(damages, STR("DamageBaseBeforeTargetHPClamp"), -1)).add("critical", ue::get_bool(damages, STR("IsCriticalHit"))).add("shield", ue::get_bool(damages, STR("IsAbsorbedByShield")))
             .add("input_mult", ue::get_double(damages, STR("InputDamageMultiplier"), -1)).add("element", ue::get_int(damages, STR("FinalAttackElement"), -1)).add("affinity", ue::get_int(damages, STR("BaseTypeAffinity"), -1))
             .add("ignore_defense", ue::get_bool(damages, STR("IgnoreTargetDefense"))).raw("mods", mods.str());
        }
        o.raw("by_stats", stats_json(from)).raw("on_stats", stats_json(ctx.Context));
        log().write("fight_hit", o, g.turns);
    });
    bus.post(fn(game::path::BattleChar, L"OnDeath"), [](HookCtx& ctx, UFunction*) {
        if (Unit* u = g.on ? unit_of(game::stats(ctx.Context)) : nullptr) u->fell = true;
    });
    bus.pre(fn(game::path::BattleMgr, L"StartBattleEndFlow"), [](HookCtx& ctx, UFunction* f) { finish(static_cast<int>(ue::read_param_int(ctx, f, STR("BattleEndResult")).value_or(-1))); });
}

} // namespace e33::fight_stats
