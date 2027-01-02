// What wears a Ward down is the health that a hit of any element took, after plates, limit and everything else: the number that the player sees. Like frost and shock, it counts hits of
// the other side only, not Burn, bleed or what jumps from a shocked neighbor.
// The game gives Burn itself, right after the hit: the roll for it is made to fail (coop_hooks.cpp), and should it get through all the same, it is taken off again.
// frost.cpp and shock.cpp ask here before they give anything. Both PCs work this out from the same hits, so nothing is sent; what the host has at the start of a turn wins (shared_fields).
#include "ward.hpp"

#include <algorithm>
#include <chrono>
#include <map>
#include <set>

#include "../common/jsonlog.hpp"
#include "../common/ward.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../ui/ui.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"
#include "fixed_hit.hpp"
#include "hero_skills.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::ward {

namespace {

struct Unit { State s; int strong = 0; bool boss = false; };
struct Fight { uint64_t id = 0; uint32_t turn = 0; std::map<UObject*, Unit> units; };   // by stats
Fight g;

struct Blow { UObject* target = nullptr; double hp = 0; int element = 0; bool up = false; };   // up: before the hit. One that comes back during it isn't worn by it
std::vector<Blow> g_blows;
std::map<UObject*, bool> g_last;   // by stats: whether a Ward was up before the last hit of this turn. Its Burn comes when the hit is over
struct Burning { UObject* stats = nullptr; bool kept_off = false, rolled = false; };   // one running ActivateBuff each, also those that are no Burn, so that the ends match the beginnings
std::vector<Burning> g_burning;
const char* const kBurn = "BP_BattleBuff_Burn_C";

uint32_t turn() { return coop::s.battle.turn; }
const Numbers& numbers() { return balance::now().ward_numbers; }

bool ready()
{
    auto& s = coop::s;
    if (!balance::now().on || !balance::now().wards_on || s.role == coop::Role::Solo || !s.battle.active || s.battle.turn == 0) return false;
    if (g.id != s.battle.id || s.battle.turn < g.turn) { g = {}; g.id = s.battle.id; g_blows.clear(); g_last.clear(); g_burning.clear(); }
    g.turn = s.battle.turn;
    return true;
}
bool on() { return ready() && !coop::s.repairing; }

Unit& unit(UObject* stats, UObject* enemy)
{
    if (const auto it = g.units.find(stats); it != g.units.end()) return it->second;
    const std::string name = game::hardcoded_name(enemy);
    Unit u;
    u.boss = ue::get_bool(stats, STR("IsBoss"));
    const int n = std::min(armor::plates_for(balance::now().wards, name, u.boss), kMaxWards), level = balance::fight_level();
    u.strong = strength(numbers(), level);
    u.s.start = u.s.left = u.strong > 0 ? n : 0;
    if (n > 0) log().write("ward_unit", JsonObj().add("enemy", name).add("spot", game::spot(enemy)).add("boss", u.boss).add("wards", u.s.left).add("level", level).add("strong", u.strong), turn());
    return g.units[stats] = u;
}

void tell(const char* event, UObject* who, const Unit& u, const std::string& why)
{
    log().write(event, JsonObj().add("who", game::hardcoded_name(who)).add("spot", game::spot(who)).add("why", why).add("left", u.s.left).add("start", u.s.start).add("worn", u.s.worn).add("strong", u.strong), turn());
}

void after_hit(const Blow& b, HookCtx& ctx, UFunction* f)
{
    UObject* who = ue::component_owner(b.target);
    UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
    const double lost = b.hp - ue::get_double(b.target, STR("CurrentHP"));
    if (!who || !damages || lost <= 0 || game::is_dead_fast(who) || !ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false)
        || ue::read_out_bool(ctx, f, STR("ParrySuccess")).value_or(false) || ue::read_out_bool(ctx, f, STR("DodgeSuccess")).value_or(false)) return;
    const int element = static_cast<int>(ue::get_int(damages, STR("FinalAttackElement"), b.element));
    UObject* by = ue::component_owner(ue::get_object(damages, STR("SourceCharacter")));
    if (!by || !game::is_player(by) || hero_skills::from_burn(ctx)) return;
    Unit& u = unit(b.target, who);
    const State before = u.s;
    const int broke = wears(element) ? wear(u.s, u.strong, lost) : 0;
    log().write("ward_hit", JsonObj().add("who", game::hardcoded_name(who)).add("spot", game::spot(who)).add("by", game::hardcoded_name(by)).add("element", element).add("lost", lost).add("strong", u.strong)
                                .add("left_before", before.left).add("worn_before", before.worn).add("left", u.s.left).add("worn", u.s.worn).add("broke", broke), turn());
    if (!broke) return;
    if (u.s.left > 0) ui::toast("ward_broken", {std::to_string(u.s.left)}, 3.0);
    else ui::toast("wards_gone", {}, 3.0);
}

} // namespace

bool up(UObject* stats)
{
    if (!stats || !ready()) return false;
    UObject* who = ue::component_owner(stats);
    return who && !game::is_player(who) && unit(stats, who).s.left > 0;
}

bool keeps_burn_off(UObject* stats)
{
    if (!stats || !on()) return false;
    if (up(stats)) return true;
    for (const Blow& b : g_blows) if (b.target == stats && b.up) return true;   // within the hit that breaks it
    const auto it = g_last.find(stats);
    return it != g_last.end() && it->second;
}

bool fails_burn_roll()
{
    if (g_burning.empty() || !g_burning.back().kept_off || g_burning.back().rolled) return false;
    return g_burning.back().rolled = true;
}

void give_back(UObject* stats, const char* why)
{
    if (!stats || !on()) return;
    UObject* who = ue::component_owner(stats);
    if (!who || game::is_player(who) || game::is_dead_fast(who)) return;
    Unit& u = unit(stats, who);
    if (!u.boss || !give_back(numbers(), u.s)) return;
    tell("ward_back", who, u, why);
    ui::toast("ward_back", {std::to_string(u.s.left)}, 3.0);
}

std::vector<std::pair<std::string, int64_t>> shared_fields(UObject* character)
{
    std::vector<std::pair<std::string, int64_t>> out;
    if (!character || !ready() || game::is_player(character)) return out;
    const State& s = unit(game::stats(character), character).s;
    if (s.worn) out.emplace_back("Coop.WardWorn", s.worn);
    if (s.left) out.emplace_back("Coop.Wards", s.left);
    return out;
}

void set_shared(UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted)
{
    UObject* stats = character ? game::stats(character) : nullptr;
    if (!stats || !ready() || game::is_player(character)) return;
    auto value = [&](const char* name) { for (const auto& [n, v] : wanted) if (n == name) return static_cast<int>(std::clamp<int64_t>(v, 0, 1000000000)); return 0; };
    Unit& u = unit(stats, character);
    const int left = std::min(value("Coop.Wards"), kMaxWards), worn = value("Coop.WardWorn");
    if (left == u.s.left && worn == u.s.worn) return;
    u.s.left = left;
    u.s.worn = worn;
    u.s.start = std::max(u.s.start, left);
    tell("ward_from_host", character, u, "");
}

std::vector<Warded> view()
{
    std::vector<Warded> out;
    if (!ready()) return out;
    for (UObject* e : game::enemies()) {
        if (!e || game::is_dead_fast(e)) continue;
        const Unit& u = unit(game::stats(e), e);
        if (u.s.start > 0) out.push_back({e, game::spot(e), u.boss, u.s.start, u.s.left, look(u.s, u.strong)});
    }
    return out;
}

void tick()
{
    static double next = 0;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (t < next) return;
    next = t + 0.25;
    if (g.id && !coop::s.battle.active) { g = {}; g_blows.clear(); g_last.clear(); g_burning.clear(); }   // nothing of a finished fight stays, its enemies are gone
    std::string line;
    if (game::in_battle())
        for (const Warded& w : view()) line += (line.empty() ? "" : "   ·   ") + ui::text("ward_line", {std::to_string(w.left), std::to_string(w.start)});
    ui::set_status_text("ward", "ward_line", line);
}

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx&, UFunction*) {
        g_blows.clear();
        g_last.clear();
        g_burning.clear();
        if (!on()) return;
        std::set<UObject*> here;   // another enemy may get the place in memory of one that is gone
        for (UObject* e : game::enemies()) if (e) here.insert(game::stats(e));
        std::erase_if(g.units, [&](const auto& u) { return !here.count(u.first); });
    });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || !on()) return;
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        if (!builder) return;
        g_blows.push_back({ctx.Context, ue::get_double(ctx.Context, STR("CurrentHP")), static_cast<int>(ue::get_int(builder, STR("AttackElement"))), up(ctx.Context)});
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || g_blows.empty() || g_blows.back().target != ctx.Context) return;
        const Blow b = g_blows.back();
        g_blows.pop_back();
        g_last[b.target] = b.up;
        if (b.up && on()) after_hit(b, ctx, f);
    });
    bus.pre(fn(game::path::Stats, L"ActivateBuff"), [](HookCtx& ctx, UFunction* f) {
        Burning b{ctx.Context};
        b.kept_off = game::char_class(ue::read_param_object(ctx, f, STR("BuffInstance"))) == kBurn && keeps_burn_off(ctx.Context);
        g_burning.push_back(b);
    });
    bus.post(fn(game::path::Stats, L"ActivateBuff"), [](HookCtx& ctx, UFunction* f) {
        if (g_burning.empty() || g_burning.back().stats != ctx.Context) return;
        const Burning b = g_burning.back();
        g_burning.pop_back();
        UObject* made = ue::read_param_object(ctx, f, STR("BuffInstance"));
        UObject* who = ue::component_owner(ctx.Context);
        if (!made || !who || game::is_player(who) || !on() || game::char_class(made) != kBurn) return;
        const bool got = ue::read_out_bool(ctx, f, STR("Success")).value_or(false);
        const auto stacks = ue::get_int(made, STR("StackCount"));
        if (!b.kept_off) {
            if (got && unit(ctx.Context, who).s.start > 0) log().write("ward_burn_gain", JsonObj().add("spot", game::spot(who)).add("stacks", stacks), turn());
            return;
        }
        if (got) {
            game::remove_buff(ctx.Context, made);
            ue::write_out_bool(ctx, f, STR("Success"), false);
        }
        int burn = 0;
        for (const auto& x : game::buffs(ctx.Context)) if (x.cls == kBurn) burn += x.stacks;
        log().write("burn_warded", JsonObj().add("spot", game::spot(who)).add("stacks", stacks).add("rolled", b.rolled).add("taken_off", got).add("has", burn), turn());
    });
}

} // namespace e33::ward
