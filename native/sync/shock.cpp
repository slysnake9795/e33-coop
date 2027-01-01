// What a hit took is read when everything else has settled it (plates, limit, frost). Then, in this order: a critical lightning hit adds its shock, the share for the stacks that are
// there now jumps to the neighbors, and with enough stacks these are used up and the target is Overloaded. So the hit that overloads still jumps in full.
// What jumps is a fixed number (fixed_hit.cpp), so it can't jump on, shock anybody or count as a hit. A neighbor's plates and its limit per attack do count (armor::let_through).
// Nothing jumps from attacks that hit the whole side anyway, from Burn and bleed, or from effects that work while it is somebody else's turn.
// Both PCs work this out from the same hits, so nothing is sent; what the host has at the start of a turn wins (shared_fields).
#include "shock.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <set>

#include <Unreal/CoreUObject/UObject/UnrealType.hpp>

#include "../common/hero_skills.hpp"
#include "../common/jsonlog.hpp"
#include "../common/shock.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../ui/ui.hpp"
#include "armor.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"
#include "fixed_hit.hpp"
#include "hero_skills.hpp"
#include "ward.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::shock {

namespace {

struct Unit { State s; int needs = 0; };
struct Fight {
    uint64_t id = 0;
    uint32_t turn = 0;
    std::map<UObject*, Unit> units;     // by stats, only those that had anything
    std::map<UObject*, Stand> places;   // by stats: where each one stood at the first turn that it was there for, before any attack moved it
    bool overcharge = false;            // it is Gustave's Overcharge with full Charges
    bool all = false;                   // the attack that runs is aimed at the whole side
    std::set<UObject*> cast;            // those that the skill that runs has shocked
};
Fight g;

struct Blow { UObject* target = nullptr; UObject* builder = nullptr; double had = 0, times = 1, hp = 0; int element = 0; };
std::vector<Blow> g_blows, g_done;

uint32_t turn() { return coop::s.battle.turn; }
const Numbers& numbers() { return balance::now().shock_numbers; }

bool ready()
{
    auto& s = coop::s;
    if (!balance::now().on || !balance::now().shock_on || s.role == coop::Role::Solo || !s.battle.active || s.battle.turn == 0) return false;
    if (g.id != s.battle.id || s.battle.turn < g.turn) { g = {}; g.id = s.battle.id; g_blows.clear(); g_done.clear(); }
    g.turn = s.battle.turn;
    return true;
}
bool on() { return ready() && !coop::s.repairing; }
bool countering() { return ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack")); }

std::string label(UObject* who)
{
    std::string name = game::hardcoded_name(who);
    if (game::is_player(who)) return coop::hero_label(name);
    if (const size_t at = name.find('_'); at != std::string::npos && at <= 3) name.erase(0, at + 1);   // "SM_Portier"
    if (name.rfind("Boss_", 0) == 0) name.erase(0, 5);
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

// The game's own table, which nothing here changes: shorter or longer bars in a fight don't make anybody easier to overload. Read once. 0: not in it.
double shipped_bar(const std::string& name)
{
    static std::map<std::string, double> bars;
    if (bars.empty()) {
        std::map<std::string, double> by_name;
        for (UObject* t : game::data_tables()) {
            if (ue::to_utf8(t->GetName()).find("DT_jRPG_Enemies") == std::string::npos) continue;
            UStruct* st = nullptr;
            const auto rows = game::data_table_rows(t, st);
            FProperty *bar = ue::struct_member(st, STR("BreakBarHPPercent")), *own = ue::struct_member(st, STR("EnemyHardcodedName"));
            if (!bar || bar->GetSize() != sizeof(int32)) continue;
            for (const auto& [key, mem] : rows) {
                if (!mem) continue;
                const double v = *bar->ContainerPtrToValuePtr<int32>(mem);
                bars.emplace(key, v);
                if (own && own->GetSize() == sizeof(FName)) by_name.emplace(ue::to_utf8(own->ContainerPtrToValuePtr<FName>(mem)->ToString()), v);
            }
        }
        for (const auto& [n, v] : by_name) bars.emplace(n, v);   // a row's own key counts first
        log().write("shock_bars", JsonObj().add("rows", static_cast<int64_t>(bars.size())), turn());
    }
    const auto it = bars.find(name);
    return it == bars.end() ? 0 : it->second;
}

Unit& unit(UObject* stats)
{
    if (auto it = g.units.find(stats); it != g.units.end()) return it->second;
    UObject* who = ue::component_owner(stats);
    const bool hero = game::is_player(who), boss = ue::get_bool(stats, STR("IsBoss"));
    const double bar = hero ? 0 : shipped_bar(game::hardcoded_name(who));
    Unit u;
    u.needs = needed(numbers(), hero, bar, boss);
    log().write("shock_unit", JsonObj().add("who", game::hardcoded_name(who)).add("spot", game::spot(who)).add("enemy", !hero).add("boss", boss).add("bar", bar).add("needs", u.needs), turn());
    return g.units[stats] = u;
}

void tell(const char* event, UObject* who, const Unit& u)
{
    log().write(event, JsonObj().add("who", game::hardcoded_name(who)).add("spot", game::spot(who)).add("enemy", !game::is_player(who)).add("stacks", u.s.stacks).add("needs", u.needs)
                           .add("turns", u.s.turns).add("conductive", u.s.conductive).add("over", u.s.over), turn());
}

void overload_now(UObject* stats, UObject* who, Unit& u)
{
    overload(numbers(), u.s);
    tell("shock_overload", who, u);
    ui::toast("overload_start", {label(who), std::to_string(static_cast<int>(numbers().over_turns))}, 4.0);
    hero_skills::gift_rush(stats, static_cast<int>(numbers().over_turns), "shock_rush");
}

// The Stain for Conductive Shock is spent after a skill's first hits: what those have left becomes conductive too.
void conduct()
{
    if (g.cast.empty() || !hero_skills::conductive()) return;
    for (UObject* stats : g.cast)
        if (const auto it = g.units.find(stats); it != g.units.end() && it->second.s.stacks > 0) {
            const bool was = it->second.s.conductive;
            make_conductive(numbers(), it->second.s);
            if (!was) tell("shock_conductive", ue::component_owner(stats), it->second);
        }
}

std::map<UObject*, UObject*> here()
{
    std::map<UObject*, UObject*> out;
    for (UObject* h : game::players()) if (h) out[game::stats(h)] = h;
    for (UObject* e : game::enemies()) if (e) out[game::stats(e)] = e;
    return out;
}

// The dead lose everything, so that whoever is raised starts clean. Whoever is new is at its own place now.
void look_over()
{
    const auto all = here();
    std::erase_if(g.units, [&](const auto& u) { const auto at = all.find(u.first); return at == all.end() || game::is_dead_fast(at->second); });
    std::erase_if(g.places, [&](const auto& p) { return !all.count(p.first); });
    for (const auto& [stats, who] : all) {
        double at[3];
        if (!stats || g.places.count(stats) || !game::location(who, at)) continue;
        g.places[stats] = {game::spot(who), at[0], at[1]};
        log().write("shock_place", JsonObj().add("who", game::hardcoded_name(who)).add("spot", game::spot(who)).add("enemy", !game::is_player(who)).add("x", at[0]).add("y", at[1]), turn());
    }
}

std::vector<UObject*> beside(UObject* stats, UObject* who)
{
    const bool hero = game::is_player(who);
    std::vector<Stand> side;
    double ox = 0, oy = 0;
    int others = 0;
    for (const auto& [st, w] : here()) {
        const auto at = g.places.find(st);
        if (at == g.places.end()) continue;
        if (game::is_player(w) != hero) { ox += at->second.x; oy += at->second.y; ++others; continue; }
        Stand s = at->second;
        s.alive = !game::is_dead_fast(w);
        side.push_back(s);
    }
    std::vector<UObject*> out;
    if (others == 0) return out;
    for (int spot : neighbors(side, ox / others, oy / others, game::spot(who)))
        if (UObject* n = game::find_unit(hero, spot)) if (UObject* st = game::stats(n); st && st != stats) out.push_back(st);
    return out;
}

// Whose hit it is decides whether it jumps: that of the one whose turn it is, or a counterattack. Not what a storm or a field does in between.
const char* stays(UObject* by)
{
    if (countering()) return nullptr;
    if (g.all) return "hits all";
    return by == game::current_character() ? nullptr : "not its turn";
}

void jump(UObject* stats, UObject* who, UObject* by, double lost, double share)
{
    if (const char* why = stays(by)) { log().write("shock_stays", JsonObj().add("spot", game::spot(who)).add("why", why), turn()); return; }
    for (UObject* next : beside(stats, who)) {
        UObject* n = ue::component_owner(next);
        if (!n || game::is_dead_fast(n)) continue;
        const double asked = std::round(lost * share), amount = armor::let_through(next, asked);
        bool ok = true;
        std::string info;
        const double took = amount >= 1 ? fixed_hit::deal(next, by, amount, ok, info) : 0;
        log().write("shock_jump", JsonObj().add("from", game::spot(who)).add("to", game::spot(n)).add("who", game::hardcoded_name(n)).add("enemy", !game::is_player(n)).add("lost", lost).add("share", share)
                                      .add("asked", asked).add("wanted", amount).add("took", took).add("dead", game::is_dead_fast(n)).add("ok", ok).add("info", info), turn());
    }
}

void after_hit(const Blow& b, HookCtx& ctx, UFunction* f)
{
    UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
    const double lost = b.hp - ue::get_double(b.target, STR("CurrentHP"));
    if (!damages || lost <= 0 || !ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false) || ue::read_out_bool(ctx, f, STR("ParrySuccess")).value_or(false)
        || ue::read_out_bool(ctx, f, STR("DodgeSuccess")).value_or(false)) return;
    const int element = static_cast<int>(ue::get_int(damages, STR("FinalAttackElement"), b.element));
    UObject* who = ue::component_owner(b.target);
    UObject* by = ue::component_owner(ue::get_object(damages, STR("SourceCharacter")));
    if (!who || !by) return;
    const bool gustave = game::hardcoded_name(by) == "Frey";   // he never adds shock: his full Overcharge makes what is there conductive (Dan, 2027-01-01)
    bool shocks = element == Lightning && !gustave && ue::get_bool(damages, STR("IsCriticalHit"));
    const auto had = g.units.find(b.target);
    if (!shocks && (had == g.units.end() || !had->second.s.any())) return;
    if (game::is_player(by) == game::is_player(who) || hero_skills::from_burn(ctx)) return;
    if (shocks && ward::up(b.target)) {   // no new shock. What is there already still jumps
        shocks = false;
        log().write("shock_warded", JsonObj().add("spot", game::spot(who)).add("lost", lost), turn());
        if (had == g.units.end()) return;
    }
    Unit& u = unit(b.target);
    if (u.s.over > 0) {
        log().write("shock_over_hit", JsonObj().add("spot", game::spot(who)).add("enemy", !game::is_player(who)).add("element", b.element).add("final_element", element).add("times", b.times).add("lost", lost).add("immune", shocks), turn());
        return;
    }
    if (shocks) {
        const double max_hp = game::max_hp(who);
        const int got = gained(numbers(), lost, max_hp);
        add(numbers(), u.s, got, hero_skills::conductive());
        g.cast.insert(b.target);
        conduct();
        log().write("shock_gain", JsonObj().add("who", game::hardcoded_name(who)).add("spot", game::spot(who)).add("enemy", !game::is_player(who)).add("by", game::hardcoded_name(by)).add("lost", lost).add("max_hp", max_hp)
                                      .add("got", got).add("stacks", u.s.stacks).add("needs", u.needs).add("turns", u.s.turns).add("conductive", u.s.conductive), turn());
    }
    if (g.overcharge && gustave && u.s.stacks > 0 && by == game::current_character() && !countering()) {
        make_conductive(numbers(), u.s);   // three turns again, as many stacks as before
        tell("shock_overcharge", who, u);
    }
    if (u.s.stacks > 0) jump(b.target, who, by, lost, mirrored(numbers(), u.s, u.needs));
    if (game::is_dead_fast(who)) u.s = {};
    else if (overloads(u.s, u.needs)) overload_now(b.target, who, u);
}

void own_turn_ends(UObject* who, Unit& u)
{
    if (!u.s.begun) return;
    const State before = u.s;
    turn_ends(u.s);
    if (before.stacks > 0 && u.s.stacks == 0) tell("shock_gone", who, u);
    if (before.over > 0 && u.s.over == 0) { tell("shock_overload_gone", who, u); ward::give_back(game::stats(who), "overload"); }
}

} // namespace

std::vector<std::pair<std::string, int64_t>> shared_fields(UObject* character)
{
    std::vector<std::pair<std::string, int64_t>> out;
    if (!character || !ready()) return out;
    const auto it = g.units.find(game::stats(character));
    if (it == g.units.end() || !it->second.s.any()) return out;
    const State& s = it->second.s;
    if (s.conductive) out.emplace_back("Coop.Conductive", 1);
    if (s.over) out.emplace_back("Coop.Overloaded", s.over);
    if (s.stacks) out.emplace_back("Coop.Shock", s.stacks);
    if (s.turns) out.emplace_back("Coop.ShockTurns", s.turns);
    return out;
}

void set_shared(UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted)
{
    if (!character || !ready()) return;
    auto value = [&](const char* name) { for (const auto& [n, v] : wanted) if (n == name) return static_cast<int>(std::clamp<int64_t>(v, 0, 1000000)); return 0; };
    State s;
    s.stacks = value("Coop.Shock");
    s.turns = value("Coop.ShockTurns");
    s.conductive = value("Coop.Conductive") != 0;
    s.over = value("Coop.Overloaded");
    UObject* stats = game::stats(character);
    if (!stats || (!s.any() && !g.units.count(stats))) return;
    s.begun = s.any() && character == game::current_character() && !countering();
    Unit& u = unit(stats);
    u.s = s;
    tell("shock_from_host", character, u);
}

bool cast_shocked()
{
    return std::any_of(g.cast.begin(), g.cast.end(), [](UObject* stats) { const auto it = g.units.find(stats); return it != g.units.end() && it->second.s.stacks > 0; });
}

void test_shock(UObject* character)
{
    UObject* stats = game::stats(character);
    if (!stats || !on() || game::is_dead_fast(character)) return;
    Unit& u = unit(stats);
    if (u.s.over || u.s.stacks >= u.needs - 1) return;
    add(numbers(), u.s, u.needs - 1 - u.s.stacks, false);
    tell("shock_test", character, u);
}

std::vector<Mark> marks(bool heroes)
{
    std::vector<Mark> out;
    if (!ready() || g.units.empty()) return out;
    for (UObject* w : heroes ? game::players() : game::enemies()) {
        if (!w || game::is_dead_fast(w)) continue;
        UObject* stats = game::stats(w);
        const auto it = g.units.find(stats);
        if (it == g.units.end() || !it->second.s.any()) continue;
        const State& s = it->second.s;
        out.push_back({w, game::spot(w), ue::get_bool(stats, STR("IsBoss")), s.stacks, it->second.needs, s.conductive, s.over});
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
        for (bool heroes : {false, true})
            for (const Mark& m : marks(heroes))
                line += (line.empty() ? "" : "   ·   ") + (m.over ? ui::text("overload_line", {label(m.who), std::to_string(m.over)})
                                                                  : ui::text(m.conductive ? "conductive_line" : "shock_line", {label(m.who), std::to_string(m.stacks), std::to_string(m.needs)}));
    ui::set_status_text("_shock", "shock_line", line);
}

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx& ctx, UFunction*) {
        g_blows.clear();
        g_done.clear();
        if (!on() || countering()) return;
        g.all = g.overcharge = false;
        g.cast.clear();
        look_over();
        for (auto& [stats, u] : g.units) if (u.s.begun) own_turn_ends(ue::component_owner(stats), u);   // a turn whose end didn't come through here
        if (const auto it = g.units.find(game::stats(ctx.Context)); it != g.units.end()) turn_begins(it->second.s);
    });
    bus.pre(fn(game::path::BattleChar, L"OnTurnEnded"), [](HookCtx& ctx, UFunction*) {
        if (g.units.empty() || !on() || countering()) return;
        if (game::is_player(ctx.Context)) conduct();   // a Stain that was spent after the last hit
        g.cast.clear();
        if (const auto it = g.units.find(game::stats(ctx.Context)); it != g.units.end() && !game::is_dead_fast(ctx.Context)) own_turn_ends(ctx.Context, it->second);
    });
    bus.pre(fn(game::path::BattleMgr, L"RequestActionExecution"), [](HookCtx&, UFunction*) {
        if (!on()) return;
        g.all = g.overcharge = false;
        g.cast.clear();
        UObject* cur = game::current_character();
        if (!cur || !game::is_player(cur) || ue::get_int(game::battle_manager(), STR("SelectedAction")) != game::ActSkill) return;
        const std::string skill = ue::get_name_string(game::battle_manager(), STR("SelectedSecondaryAction"));
        int targeting = -1, cost = 0;
        game::skill_info(cur, ue::from_utf8(skill), targeting, cost);
        g.all = hits_all(targeting, skill);
        g.overcharge = hero_skills::skill_name(skill) == hero_skills::kOvercharge && hero_skills::full_charge(cur);
        log().write("shock_skill", JsonObj().add("skill", skill).add("targeting", targeting).add("all", g.all).add("overcharge", g.overcharge), turn());
    });
    // An enemy's attack on the whole team asks for all heroes, any other for one.
    static constexpr const wchar_t* kEnemy = L"/Game/jRPGTemplate/Blueprints/Basics/BP_jRPG_Enemy_Battle_Base.BP_jRPG_Enemy_Battle_Base_C:";
    bus.pre(fn(kEnemy, L"AcquireTargetAllHeroes"), [](HookCtx&, UFunction*) {
        if (!on() || g.all) return;
        g.all = true;
        log().write("shock_all_heroes", JsonObj(), turn());
    });
    for (const wchar_t* name : {L"GetRandomAliveHero", L"GetSpecificHero", L"GetHeroWithHighestHealth", L"GetHeroWithLowestHealth"})
        bus.pre(fn(game::path::Targeting, name), [](HookCtx&, UFunction*) { if (coop::s.enemy_turn) g.all = false; });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || !on()) return;
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        if (!builder) return;
        Blow b;
        b.target = ctx.Context;
        b.builder = builder;
        b.had = ue::get_double(builder, STR("FinalDamageMultiplier"));
        b.hp = ue::get_double(ctx.Context, STR("CurrentHP"));
        b.element = static_cast<int>(ue::get_int(builder, STR("AttackElement")));
        if (const auto it = g.units.find(ctx.Context); it != g.units.end() && b.had > 0) b.times = hit_times(numbers(), it->second.s, b.element);
        if (b.times != 1) ue::set_double(builder, STR("FinalDamageMultiplier"), b.had * b.times);
        g_blows.push_back(b);
    });
    // First of all: the multiplier goes back in the opposite order. What the hit did is read last.
    bus.post_first(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction*) {
        if (fixed_hit::paying() || g_blows.empty() || g_blows.back().target != ctx.Context) return;
        const Blow b = g_blows.back();
        g_blows.pop_back();
        if (b.times != 1) ue::set_double(b.builder, STR("FinalDamageMultiplier"), b.had);
        g_done.push_back(b);
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || g_done.empty() || g_done.back().target != ctx.Context) return;
        const Blow b = g_done.back();
        g_done.pop_back();
        if (on()) after_hit(b, ctx, f);
    });
}

} // namespace e33::shock
