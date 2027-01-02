// The game doesn't ask who placed a Mark, so it is taken off the enemy's list of statuses for as long as its own hero acts on that enemy, and put back in its old place:
//  - while a skill's effect runs (ActivateActionEffect): that is where Percée, Momentum Strike, Immolation and Gustave's Memory look for a Mark;
//  - while a hit is dealt (ReceiveDamageFromObject): basic attacks, counterattacks, aimed shots, Burn, and the pictos that look at a hit.
// Both are over within one call, so nothing else of the game ever sees the list without it. game::buffs() still names it meanwhile.
// Who placed a Mark is the game's own note on the status, which StateSync already compares between the PCs: nothing more is sent.
#include "marks.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"
#include "fixed_hit.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::marks {

namespace {

const char* const kMarked = "BP_BattleBuff_Marked_C";

// One running call of the game. Each has an entry, also where nothing is hidden, so that the ends always match the beginnings.
struct Scope {
    UObject* of = nullptr;          // the object whose function runs
    bool hit = false;
    std::vector<std::pair<UObject*, UObject*>> hidden;   // enemy (stats), status
    UObject* builder = nullptr;     // told not to take the Mark off, for this hit only
    bool looked = false;            // a hit by a hero on a Marked enemy: for the log
    bool own = false, used = false; // a Mark of the attacker's own; one of somebody else's
    int spot = -1, by = -1, before = 0;
    double mult = 0;
};
std::vector<Scope> g_scopes;

bool on()
{
    auto& s = coop::s;
    return balance::skills_on() && s.role != coop::Role::Solo && s.battle.active && s.battle.turn > 0 && !s.repairing;
}

bool last_one(UObject* hero)
{
    for (UObject* h : game::players()) if (h != hero && !game::is_dead_fast(h)) return false;
    return true;
}

int count(UObject* stats)
{
    int n = 0;
    for (const auto& b : game::buffs(stats)) n += b.cls == kMarked;
    return n;
}

void hide(Scope& scope, UObject* stats, UObject* hero)
{
    for (const auto& b : game::buffs(stats))
        if (b.cls == kMarked && game::buff_source(b.instance) == hero && game::set_aside(stats, b.wrapper)) scope.hidden.emplace_back(stats, b.wrapper);
}

void show(Scope& scope)
{
    for (auto it = scope.hidden.rbegin(); it != scope.hidden.rend(); ++it) game::put_back(it->first, it->second);
    scope.hidden.clear();
    if (scope.builder) ue::set_bool(std::exchange(scope.builder, nullptr), STR("IgnoreMarkedRemoval"), false);
}

void end(UObject* of, bool hit)
{
    if (g_scopes.empty() || g_scopes.back().of != of || g_scopes.back().hit != hit) return;
    show(g_scopes.back());
    const Scope s = g_scopes.back();
    g_scopes.pop_back();
    if (!s.looked) return;
    log().write("mark_hit", JsonObj().add("by", s.by).add("enemy", s.spot).add("own", s.own).add("others", s.used).add("marks_before", s.before).add("marks_after", count(of)).add("mult", s.mult)
                                     .add("counter", ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack"))), coop::s.battle.turn);
}

} // namespace

bool usable(UObject* stats, UObject* hero)
{
    for (const auto& b : game::buffs(stats))
        if (b.cls == kMarked && (game::buff_source(b.instance) != hero || last_one(hero))) return true;
    return false;
}

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::Actions, L"ActivateActionEffect"), [](HookCtx& ctx, UFunction*) {
        Scope s;
        s.of = ctx.Context;
        if (on())
            if (UObject* hero = game::current_character(); hero && game::is_player(hero) && !last_one(hero))
                for (UObject* e : game::enemies()) hide(s, game::stats(e), hero);
        g_scopes.push_back(std::move(s));
    });
    bus.post(fn(game::path::Actions, L"ActivateActionEffect"), [](HookCtx& ctx, UFunction*) { end(ctx.Context, false); });

    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        Scope s;
        s.of = ctx.Context;
        s.hit = true;
        UObject* who = fixed_hit::paying() || !on() ? nullptr : ue::component_owner(ctx.Context);
        if (who && !game::is_player(who) && (s.before = count(ctx.Context)) > 0) {
            UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
            UObject* hero = ue::component_owner(game::damage_source_character(builder));
            if (hero && game::is_player(hero)) {
                s.looked = true;
                s.spot = game::spot(who);
                s.by = game::spot(hero);
                s.mult = ue::get_double(builder, STR("FinalDamageMultiplier"));
                for (const auto& b : game::buffs(ctx.Context)) if (b.cls == kMarked) s.own |= game::buff_source(b.instance) == hero;
                s.used = usable(ctx.Context, hero);
                if (s.own && !last_one(hero)) hide(s, ctx.Context, hero);
                // Also told in the game's own way, in case the Mark doesn't go by that list alone.
                if (s.own && !s.used && !ue::get_bool(builder, STR("IgnoreMarkedRemoval")) && ue::set_bool(builder, STR("IgnoreMarkedRemoval"), true)) s.builder = builder;
            }
        }
        g_scopes.push_back(std::move(s));
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction*) { end(ctx.Context, true); });

    // A new Mark meets the old one as in the game: what is hidden on that enemy comes back first.
    bus.pre(fn(game::path::Stats, L"ActivateBuff"), [](HookCtx& ctx, UFunction* f) {
        if (g_scopes.empty() || game::char_class(ue::read_param_object(ctx, f, STR("BuffInstance"))) != kMarked) return;
        for (Scope& s : g_scopes)
            s.hidden.erase(std::remove_if(s.hidden.begin(), s.hidden.end(), [&](const auto& h) { return h.first == ctx.Context && (game::put_back(h.first, h.second), true); }), s.hidden.end());
    });
    // Whoever marked last placed it. If the game only made the old Mark last longer, that one changes hands.
    bus.post(fn(game::path::Stats, L"ActivateBuff"), [](HookCtx& ctx, UFunction* f) {
        UObject* made = ue::read_param_object(ctx, f, STR("BuffInstance"));
        if (!made || game::char_class(made) != kMarked || !on() || !ue::read_out_bool(ctx, f, STR("Success")).value_or(false)) return;
        UObject* who = ue::component_owner(ctx.Context);
        UObject* source = ue::read_param_object(ctx, f, STR("SourceCharacter"));
        UObject* hero = ue::component_owner(source);
        if (!who || game::is_player(who) || !hero || !game::is_player(hero)) return;
        const auto all = game::buffs(ctx.Context);
        const bool is_new = std::any_of(all.begin(), all.end(), [&](const auto& b) { return b.instance == made; });
        int taken = 0;
        for (const auto& b : all)
            if (b.cls == kMarked && (is_new ? b.instance == made : true) && game::buff_source(b.instance) != hero) taken += game::set_buff_source(b.instance, source);
        log().write("mark_placed", JsonObj().add("by", game::spot(hero)).add("enemy", game::spot(who)).add("new", is_new).add("taken", taken).add("marks", count(ctx.Context)), coop::s.battle.turn);
    });

    // Never needed as far as known: a call whose end didn't come would leave its Mark hidden.
    bus.pre(fn(game::path::BattleChar, L"OnTurnEnded"), [](HookCtx&, UFunction*) {
        if (g_scopes.empty() || std::none_of(g_scopes.begin(), g_scopes.end(), [](const Scope& s) { return !s.hidden.empty(); })) return;
        log().write("mark_left_hidden", JsonObj().add("calls", static_cast<int>(g_scopes.size())), coop::s.battle.turn);
        for (auto it = g_scopes.rbegin(); it != g_scopes.rend(); ++it) show(*it);
    });
}

} // namespace e33::marks
