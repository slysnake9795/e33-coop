// Frost is counted here, the game only gets its results:
//  - Speed: the game keeps each fighter's speed in CharacterCurrentStats and works it out anew when one of its own statuses changes it (Slow). The lowered speed is written
//    there with an odd fraction, so that a value the game has set since is recognised and frost taken off that one. Done again before each place where the game picks who is next.
//  - The missed turn: the game's own counter for that (AddTurnSkip, RemoveTurnSkip), as with its Stun. The turn begins and ends at once.
//  - Damage: the hit's own multiplier (FinalDamageMultiplier), as in armor.cpp, on top of plates and armor.
// The game's own Freeze ends with the first damage, so it isn't used.
// Both PCs work this out from the same hits, so nothing is sent; what the host has at the start of a turn wins (shared_fields).
#include "frost.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <set>

#include "../common/frost.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"
#include "../ui/ui.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"
#include "hero_skills.hpp"
#include "ward.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::frost {

namespace {

constexpr int kSpeedStat = 8;           // E_jRPG_StatType
constexpr double kMark = 0.0625;        // added to a speed written here

struct Unit {
    State s;
    double own = 0, step = 0;           // its speed without anything, what one frost takes
    double game = 0, written = 0;       // the game's value under ours; written 0: nothing of ours is there
    bool skips = false;                 // our share of the game's counter of missed turns
    int thawed = -1;                    // turn (number) in which a fire skill of the other side thawed it
};
struct Fight {
    uint64_t id = 0;
    uint32_t turn = 0;
    int number = 0;                     // turns begun, counted here
    std::map<UObject*, Unit> units;     // by stats, only those that had anything
    int actor = -1;                     // spot of the hero whose skill runs
    int missed = -1;                    // turn (number) that a frozen one misses
};
Fight g;

struct Blow { UObject* target = nullptr; UObject* builder = nullptr; double had = 0, times = 1, hp = 0; int element = 0; bool burn = false, thawing = false; };
std::vector<Blow> g_blows, g_done;

uint32_t turn() { return coop::s.battle.turn; }
const Numbers& numbers() { return balance::now().frost_numbers; }

bool ready()
{
    auto& s = coop::s;
    if (!balance::now().on || !balance::now().frost_on || s.role == coop::Role::Solo || !s.battle.active || s.battle.turn == 0) return false;
    if (g.id != s.battle.id || s.battle.turn < g.turn) { g = {}; g.id = s.battle.id; g_blows.clear(); g_done.clear(); }
    g.turn = s.battle.turn;
    return true;
}
bool on() { return ready() && !coop::s.repairing; }
bool countering() { return ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack")); }

double* speed_at(UObject* stats, const wchar_t* map)
{
    std::vector<std::pair<void*, void*>> pairs;
    FProperty* value = nullptr;
    if (!reflect::map_pairs(stats, map, pairs, nullptr, &value) || !value || value->GetSize() != sizeof(double)) return nullptr;
    for (auto& [k, v] : pairs) if (*static_cast<uint8_t*>(k) == kSpeedStat) return static_cast<double*>(v);
    return nullptr;
}

Unit& unit(UObject* stats)
{
    if (auto it = g.units.find(stats); it != g.units.end()) return it->second;
    Unit u;
    const double *base = speed_at(stats, STR("CharacterBaseStats")), *now = speed_at(stats, STR("CharacterCurrentStats"));
    u.own = base && std::isfinite(*base) && *base > 0 ? *base : now ? *now : 0;
    u.step = step_of(numbers(), balance::fight_level(), u.own);
    UObject* who = ue::component_owner(stats);
    log().write("frost_unit", JsonObj().add("who", game::hardcoded_name(who)).add("spot", game::spot(who)).add("enemy", !game::is_player(who)).add("base", base ? *base : -1.0).add("now", now ? *now : -1.0)
                                  .add("level", balance::fight_level()).add("step", u.step).add("needs", needed(numbers(), u.own, u.step)), turn());
    return g.units[stats] = u;
}

double game_speed(UObject* stats, Unit& u)
{
    const double* now = speed_at(stats, STR("CharacterCurrentStats"));
    if (!now) return u.own;
    if (u.written == 0 || std::abs(*now - u.written) > 1e-6) { u.written = 0; u.game = *now; }   // the game has worked it out anew
    return u.game;
}

// Puts the speed where the game reads it. True: it changed.
bool put_speed(UObject* stats, Unit& u)
{
    const double from = game_speed(stats, u);
    double* now = speed_at(stats, STR("CharacterCurrentStats"));
    if (!now) return false;
    const double want = u.s.any() ? std::floor(speed(numbers(), u.s, from, u.step)) + kMark : from;
    u.written = u.s.any() ? want : 0;
    if (std::abs(*now - want) < 1e-6) return false;
    *now = want;
    return true;
}

// The game's counter of missed turns has our one in it while the target is frozen, and only then.
void put_skip(UObject* stats, Unit& u)
{
    const bool want = u.s.frozen > 0;
    if (want == u.skips) return;
    const int64_t before = ue::get_int(stats, STR("TurnSkipRefCount"), -1);
    bool ok = true;
    if (want || before != 0) {   // 0: the game has cleared it already
        game::ModCall mod;
        ue::Call c(stats, want ? STR("AddTurnSkip") : STR("RemoveTurnSkip"));
        ok = c && c.invoke();
    }
    u.skips = want;
    const int64_t now = ue::get_int(stats, STR("TurnSkipRefCount"), -1);
    log().write("frost_skip", JsonObj().add("spot", game::spot(ue::component_owner(stats))).add("add", want).add("before", before).add("now", now).add("ok", ok && (want ? now == before + 1 : now <= before)), turn());
}

void show_order()
{
    game::ModCall mod;
    ue::Call c(game::battle_manager(), STR("UpdateCharacterNextTurns"));
    if (c) c.invoke();
}

std::string label(UObject* who)
{
    std::string name = game::hardcoded_name(who);
    if (game::is_player(who)) return coop::hero_label(name);
    if (const size_t at = name.find('_'); at != std::string::npos && at <= 3) name.erase(0, at + 1);   // "SM_Portier"
    if (name.rfind("Boss_", 0) == 0) name.erase(0, 5);
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

void tell(const char* event, UObject* who, const Unit& u)
{
    log().write(event, JsonObj().add("who", game::hardcoded_name(who)).add("spot", game::spot(who)).add("enemy", !game::is_player(who)).add("frost", u.s.frost).add("frozen", u.s.frozen).add("after", u.s.after)
                           .add("own", u.own).add("game", u.game).add("speed", u.written).add("step", u.step), turn());
}

void changed(UObject* stats, UObject* who, Unit& u)
{
    if (freezes(numbers(), u.s, u.own, u.step)) {
        freeze(numbers(), u.s);
        put_speed(stats, u);
        tell("frost_frozen", who, u);
        ui::toast("frozen_start", {label(who)}, 3.0);
    }
    put_speed(stats, u);
    put_skip(stats, u);
    show_order();
}

void melt(UObject* stats, UObject* who, Unit& u, const char* why)
{
    thaw(u.s);
    put_speed(stats, u);
    tell(why, who, u);
    ward::give_back(stats, "freeze");
    ui::toast("frozen_thawed", {label(who)}, 3.0);
    changed(stats, who, u);
}

// Those in the fight now, by stats. One that died may be gone from memory: only these are touched.
std::map<UObject*, UObject*> here()
{
    std::map<UObject*, UObject*> out;
    for (UObject* h : game::players()) if (h) out[game::stats(h)] = h;
    for (UObject* e : game::enemies()) if (e) out[game::stats(e)] = e;
    return out;
}

// The dead lose everything, so that whoever is raised starts clean. Then the speeds.
void look_over()
{
    const auto all = here();
    for (auto it = g.units.begin(); it != g.units.end();) {
        const auto at = all.find(it->first);
        if (at == all.end()) { it = g.units.erase(it); continue; }
        Unit& u = it->second;
        if (game::is_dead_fast(at->second) && (u.s.any() || u.skips)) {
            u.s = {};
            put_speed(it->first, u);
            put_skip(it->first, u);
            tell("frost_dead", at->second, u);
        } else if (freezes(numbers(), u.s, u.own, u.step)) changed(it->first, at->second, u);
        else put_speed(it->first, u);
        ++it;
    }
}

void own_turn_ends(UObject* stats, UObject* who, Unit& u)
{
    if (!u.s.begun) return;
    const State before = u.s;
    if (turn_ends(numbers(), u.s)) {
        tell("frost_out", who, u);
        ward::give_back(stats, "freeze");
        if (u.s.after > 0) ui::toast("brittle_start", {label(who), std::to_string(u.s.after)}, 4.0);
    } else if (before.after > 0 && u.s.after == 0) tell("frost_over", who, u);
    changed(stats, who, u);
}

// A fire skill of the other side that hits a frozen one: while it is frozen, and for the rest of that skill.
bool thaws_by_hit(UObject* target, const Unit& u, UObject* by, const Blow& b)
{
    if (b.element != Fire || b.burn || !by || !numbers().by_hit || (u.s.frozen <= 0 && u.thawed != g.number)) return false;
    const bool hero = game::is_player(by);
    return hero != game::is_player(target) && !countering() && (!hero || game::spot(by) == g.actor);
}

void after_hit(const Blow& b, HookCtx& ctx, UFunction* f)
{
    UObject* who = ue::component_owner(b.target);
    if (!who) return;
    UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
    const bool landed = ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false) && !ue::read_out_bool(ctx, f, STR("ParrySuccess")).value_or(false) && !ue::read_out_bool(ctx, f, STR("DodgeSuccess")).value_or(false);
    const int element = damages ? static_cast<int>(ue::get_int(damages, STR("FinalAttackElement"), b.element)) : b.element;
    UObject* source = damages ? ue::get_object(damages, STR("SourceCharacter")) : nullptr;
    UObject* by = source ? ue::component_owner(source) : nullptr;
    const double lost = b.hp - ue::get_double(b.target, STR("CurrentHP")), max_hp = game::max_hp(who);
    const bool dead = game::is_dead_fast(who), other_side = by && game::is_player(by) != game::is_player(who);
    if (b.times != 1)
        log().write("frost_hit", JsonObj().add("on", game::hardcoded_name(who)).add("spot", game::spot(who)).add("enemy", !game::is_player(who)).add("element", b.element).add("final_element", element).add("times", b.times).add("mult", b.had)
                                     .add("lost", lost).add("landed", landed).add("thawing", b.thawing), turn());
    if (element == Fire && !b.burn && by && !countering() && (!game::is_player(by) || game::spot(by) == g.actor)) {
        // The ally who casts it: it doesn't have to hit, a parried one is fire as well.
        const auto all = here();
        for (auto& [stats, u] : g.units) {
            const auto at = all.find(stats);
            if (u.s.frozen <= 0 || at == all.end() || game::is_dead_fast(at->second) || game::is_player(at->second) != game::is_player(by)) continue;
            if (ally_thaws(numbers(), game::spot(by), game::spot(at->second))) melt(stats, at->second, u, "frost_thawed_by_ally");
        }
        if (const auto it = g.units.find(b.target); landed && other_side && !dead && numbers().by_hit && it != g.units.end() && it->second.s.frozen > 0) {
            it->second.thawed = g.number;
            melt(b.target, who, it->second, "frost_thawed_by_hit");
        }
    }
    if (element != Ice || b.burn || !landed || !other_side || dead || lost <= 0) return;
    if (ward::up(b.target)) { log().write("frost_warded", JsonObj().add("spot", game::spot(who)).add("lost", lost), turn()); return; }
    Unit& u = unit(b.target);
    if (u.s.frozen > 0 || u.s.after > 0) { log().write("frost_immune", JsonObj().add("spot", game::spot(who)).add("enemy", !game::is_player(who)).add("lost", lost), turn()); return; }
    const int n = gained(numbers(), lost, max_hp);
    if (n <= 0 || u.step <= 0) return;
    game_speed(b.target, u);
    u.s.frost += n;
    put_speed(b.target, u);
    log().write("frost_gain", JsonObj().add("who", game::hardcoded_name(who)).add("spot", game::spot(who)).add("enemy", !game::is_player(who)).add("by", game::hardcoded_name(by)).add("lost", lost).add("max_hp", max_hp)
                                  .add("got", n).add("frost", u.s.frost).add("needs", needed(numbers(), u.own, u.step)).add("own", u.own).add("game", u.game).add("speed", u.written), turn());
    changed(b.target, who, u);
}

} // namespace

std::vector<std::pair<std::string, int64_t>> shared_fields(UObject* character)
{
    std::vector<std::pair<std::string, int64_t>> out;
    if (!character || !ready()) return out;
    const auto it = g.units.find(game::stats(character));
    if (it == g.units.end() || !it->second.s.any()) return out;
    const Unit& u = it->second;
    if (u.s.after) out.emplace_back("Coop.Brittle", u.s.after);
    if (u.s.frost) out.emplace_back("Coop.Frost", u.s.frost);
    if (u.s.frost) out.emplace_back("Coop.FrostStep", std::llround(u.step * 100));
    if (u.s.frozen) out.emplace_back("Coop.Frozen", u.s.frozen);
    return out;
}

void set_shared(UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted)
{
    if (!character || !ready()) return;
    auto value = [&](const char* name) { for (const auto& [n, v] : wanted) if (n == name) return static_cast<int>(std::clamp<int64_t>(v, 0, 1000000)); return 0; };
    UObject* stats = game::stats(character);
    State s;
    s.after = value("Coop.Brittle");
    s.frost = value("Coop.Frost");
    s.frozen = value("Coop.Frozen");
    if (!stats || (!s.any() && !g.units.count(stats))) return;
    Unit& u = unit(stats);
    s.begun = character == game::current_character() && !countering() && (s.frozen > 0 || s.after > 0);
    if (s.begun && s.frozen > 0) g.missed = g.number;
    if (const int step = value("Coop.FrostStep")) u.step = step / 100.0;
    u.s = s;
    put_speed(stats, u);
    put_skip(stats, u);
    tell("frost_from_host", character, u);
    show_order();
}

bool turn_missed() { return g.missed >= 0 && g.missed == g.number && ready(); }

void test_freeze(UObject* character)
{
    UObject* stats = game::stats(character);
    if (!stats || !on() || game::is_dead_fast(character)) return;
    Unit& u = unit(stats);
    if (u.s.frozen) return;
    u.s = {};
    u.s.frost = needed(numbers(), u.own, u.step);
    tell("frost_test", character, u);
    changed(stats, character, u);
}

std::vector<Mark> marks(bool heroes)
{
    std::vector<Mark> out;
    if (!ready() || g.units.empty()) return out;
    for (UObject* e : heroes ? game::players() : game::enemies()) {
        if (!e || game::is_dead_fast(e)) continue;
        UObject* stats = game::stats(e);
        const auto it = g.units.find(stats);
        if (it == g.units.end() || !it->second.s.any()) continue;
        const Unit& u = it->second;
        out.push_back({e, game::spot(e), ue::get_bool(stats, STR("IsBoss")), u.s.frost, needed(numbers(), u.own, u.step), u.s.frozen, u.s.after});
    }
    return out;
}

void tick()
{
    static double next = 0;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (t < next) return;
    next = t + 0.25;
    if (g.id && !coop::s.battle.active) { g = {}; g_blows.clear(); g_done.clear(); }   // nothing of a finished fight stays, its enemies are gone
    std::string line;
    if (game::in_battle() && ready() && !g.units.empty())
        for (const auto& [stats, who] : here()) {
            const auto it = g.units.find(stats);
            if (it == g.units.end() || !it->second.s.any() || game::is_dead_fast(who)) continue;
            const Unit& u = it->second;
            const std::string part = u.s.frozen ? ui::text("frozen_line", {label(who)}) : u.s.after ? ui::text("brittle_line", {label(who), std::to_string(u.s.after)})
                                   : ui::text("frost_line", {label(who), std::to_string(u.s.frost), std::to_string(needed(numbers(), u.own, u.step))});
            line += (line.empty() ? "" : "   ·   ") + part;
        }
    ui::set_status_text("_frost", "frost_line", line);   // "_": in front of plates and armor, that line is long
}

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx& ctx, UFunction*) {
        ++g.number;
        g.actor = -1;
        g_blows.clear();
        g_done.clear();
        if (!on() || g.units.empty() || countering()) return;
        const auto all = here();
        for (auto& [stats, u] : g.units)   // a turn whose end didn't come through here
            if (const auto at = all.find(stats); u.s.begun && at != all.end() && !game::is_dead_fast(at->second)) own_turn_ends(stats, at->second, u);
        look_over();
        const auto it = g.units.find(game::stats(ctx.Context));
        if (it == g.units.end()) return;
        turn_begins(it->second.s);
        if (it->second.s.frozen > 0) g.missed = g.number;
        if (it->second.s.begun) tell("frost_turn", ctx.Context, it->second);
    });
    bus.pre(fn(game::path::BattleChar, L"OnTurnEnded"), [](HookCtx& ctx, UFunction*) {
        if (!on() || g.units.empty() || countering()) return;
        const auto it = g.units.find(game::stats(ctx.Context));
        if (it != g.units.end() && !game::is_dead_fast(ctx.Context)) own_turn_ends(it->first, ctx.Context, it->second);
        look_over();
    });
    bus.pre(fn(game::path::BattleMgr, L"RequestActionExecution"), [](HookCtx&, UFunction*) {
        g.actor = -1;
        if (turn_missed()) log().write("frost_acted", JsonObj(), turn());   // should never be
        UObject* cur = game::current_character();
        if (on() && cur && game::is_player(cur) && ue::get_int(game::battle_manager(), STR("SelectedAction")) == game::ActSkill) g.actor = game::spot(cur);
    });
    for (const wchar_t* name : {L"GetCharacterWithMaxInitiative", L"UpdateCharacterNextTurns"})
        bus.pre(fn(game::path::BattleMgr, name), [](HookCtx&, UFunction*) {
            if (g.units.empty() || !on()) return;
            const auto all = here();
            for (auto& [stats, u] : g.units) if ((u.s.any() || u.written != 0) && all.count(stats)) put_speed(stats, u);
        });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (!on()) return;
        UObject* who = ue::component_owner(ctx.Context);
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        if (!who || !builder) return;
        Blow b;
        b.target = ctx.Context;
        b.builder = builder;
        b.had = ue::get_double(builder, STR("FinalDamageMultiplier"));
        b.hp = ue::get_double(ctx.Context, STR("CurrentHP"));
        b.element = static_cast<int>(ue::get_int(builder, STR("AttackElement")));
        const auto it = g.units.find(ctx.Context);
        const bool matters = it != g.units.end() && (it->second.s.frozen > 0 || it->second.s.after > 0 || it->second.thawed == g.number);
        if (matters || b.element == Fire || b.element == Ice) b.burn = hero_skills::from_burn(ctx);
        if (matters) {
            UObject* source = game::damage_source_character(builder);
            b.thawing = thaws_by_hit(who, it->second, source ? ue::component_owner(source) : nullptr, b);
            b.times = hit_times(numbers(), it->second.s, b.element, b.thawing);
        }
        if (b.times != 1) ue::set_double(builder, STR("FinalDamageMultiplier"), b.had * b.times);
        g_blows.push_back(b);
    });
    // First of all: the multiplier goes back in the opposite order. What the hit gave is read last, when armor.cpp has settled the damage.
    bus.post_first(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction*) {
        if (g_blows.empty() || g_blows.back().target != ctx.Context) return;
        const Blow b = g_blows.back();
        g_blows.pop_back();
        if (b.times != 1) ue::set_double(b.builder, STR("FinalDamageMultiplier"), b.had);
        g_done.push_back(b);
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (g_done.empty() || g_done.back().target != ctx.Context) return;
        const Blow b = g_done.back();
        g_done.pop_back();
        if (on()) after_hit(b, ctx, f);
    });
}

} // namespace e33::frost
