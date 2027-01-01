// What the enemies of Spring Meadows and all their variants gain when their attack lands (Dan's choices, 2027-01-01):
//  - Portier: the slam on everybody gives it Shell, longer the more heroes it hits; the attack on one hero, if all of it lands, gives each of its allies a shield;
//  - Lancelier: the slow attack takes 1 AP; Volester: it gets back a part of the health it takes; Abbest: its strike, if all of it lands, heals the ally that is worst off;
//  - Abbest's shot (a Ward for an ally) and Eveque's ground attack (a Ward for itself) wait for the Wards.
// AP go with the hit. All else comes when the game begins the next turn: some enemies' hits arrive seconds after their own turn's end (Lampmaster, logs of 2026-12-30),
// never after that (D36). By then the game has also taken a turn off the attacker's own statuses, so Shell for one turn lasts through its next one.
// Both PCs see the same hits with the same defense, so nothing is sent. What the host has at the start of the next turn wins, as for everything else.
#include "landed.hpp"

#include <algorithm>
#include <cmath>

#include "../common/jsonlog.hpp"
#include "../common/landed.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../ui/ui.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"
#include "fixed_hit.hpp"
#include "hero_skills.hpp"
#include "skills.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::landed {

namespace {

struct Blow { UObject* target = nullptr; int attacker = -1; std::vector<Effect> effects; double hp = 0; };
std::vector<Blow> g_blows;      // hits being worked out

struct Running {
    uint64_t fight = 0;
    uint32_t turn = 0;
    int attacker = -1;          // its place
    std::vector<Effect> effects;
    Attack hits;
};
Running g;

uint32_t turn() { return coop::s.battle.turn; }
const Numbers& numbers() { return balance::now().landed_numbers; }

bool on()
{
    auto& s = coop::s;
    return balance::now().on && balance::now().landed_on && s.role != coop::Role::Solo && s.battle.active && s.battle.turn > 0 && !s.repairing;
}

std::string label(UObject* enemy)
{
    const std::string c = game::char_class(enemy);
    for (const char* n : {"Portier", "Lancelier", "Volester"}) if (c.find(n) != std::string::npos) return n;
    return "Abbest";
}

std::string names(const std::vector<Effect>& all)
{
    std::string out;
    for (Effect e : all) out += (out.empty() ? "" : " ") + std::string(name(e));
    return out;
}

std::vector<UObject*> allies(UObject* who)
{
    std::vector<UObject*> out;
    for (UObject* e : game::enemies()) if (e && e != who && !game::is_dead_fast(e)) out.push_back(e);
    std::sort(out.begin(), out.end(), [](UObject* a, UObject* b) { return game::spot(a) < game::spot(b); });
    return out;
}

double health(UObject* who) { return ue::get_double(game::stats(who), STR("CurrentHP")); }

void shield_allies(UObject* who)
{
    const int amount = static_cast<int>(numbers().shields);
    const auto to = allies(who);
    if (amount <= 0 || to.empty()) return;
    for (UObject* e : to) {
        UObject* st = game::stats(e);
        const int64_t before = ue::get_int(st, STR("CurrentShieldPoints"), -1);
        hero_skills::add_shield(st, amount);
        const int64_t after = ue::get_int(st, STR("CurrentShieldPoints"), -1);
        log().write("landed_shield", JsonObj().add("enemy", game::hardcoded_name(e)).add("spot", game::spot(e)).add("before", before).add("after", after).add("ok", after == before + amount), turn());
    }
    ui::toast("landed_shields", {label(who)}, 3.0);
}

void leech(UObject* who, double taken)
{
    const double max = game::max_hp(who), amount = taken * numbers().leech / 100;
    if (max <= 0 || amount < 1 || health(who) >= max) return;
    hero_skills::gift_heal(who, who, std::min(1.0, amount / max), "landed_leech");
    ui::toast("landed_leech", {label(who)}, 3.0);
}

void heal_ally(UObject* who)
{
    UObject* to = nullptr;
    double least = 1;
    for (UObject* e : allies(who)) {
        const double max = game::max_hp(e), share = max > 0 ? health(e) / max : 1;
        if (share < least) { least = share; to = e; }
    }
    if (!to || numbers().heal <= 0) return;
    hero_skills::gift_heal(to, who, numbers().heal / 100, "landed_heal");
    ui::toast("landed_heal", {label(who)}, 3.0);
}

// The attack is over: what it earned.
void settle()
{
    const Running a = std::move(g);
    g = {};
    UObject* who = game::find_unit(false, a.attacker);
    const int aimed = static_cast<int>(a.hits.size()), hit = heroes_hit(a.hits);
    const bool alive = who && !game::is_dead_fast(who), all = whole(a.hits);   // dead: by a counterattack
    log().write("landed_attack", JsonObj().add("by", who ? game::hardcoded_name(who) : std::string()).add("spot", a.attacker).add("effect", names(a.effects)).add("aimed", aimed).add("hit", hit).add("whole", all)
                                     .add("taken", health_taken(a.hits)).add("alive", alive), turn());
    if (!alive || hit == 0) return;
    for (Effect e : a.effects) {
        if (e == Effect::AllyShields && aimed > 1) e = Effect::Shell;   // a variant's attack on several heroes whose name doesn't say so
        switch (e) {
        case Effect::Shell:
            if (const int turns = shell_turns(numbers(), hit, aimed); turns > 0) {
                hero_skills::gift_shell(game::stats(who), turns, "landed_shell");
                ui::toast("landed_shell", {label(who), std::to_string(turns)}, 3.0);
            }
            break;
        case Effect::AllyShields: if (all) shield_allies(who); break;
        case Effect::Leech: leech(who, health_taken(a.hits)); break;
        case Effect::HealAlly: if (all) heal_ally(who); break;
        case Effect::WardAlly:
        case Effect::WardSelf:
            static_assert(!kWardsExist, "give the Ward here: WardAlly to the ally that is worst off, WardSelf to the attacker");
            log().write("landed_ward_waits", JsonObj().add("effect", name(e)).add("spot", a.attacker), turn());
            break;
        default: break;   // TakeAP went with the hit
        }
    }
}

} // namespace

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::BattleMgr, L"StartCharacterTurn"), [](HookCtx&, UFunction*) {
        g_blows.clear();
        if (g.attacker < 0) return;
        if (!on() || g.fight != coop::s.battle.id) { g = {}; return; }
        if (ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack"))) return;   // a hero strikes back first
        settle();
    });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || !on()) return;
        UObject* who = ue::component_owner(ctx.Context);
        if (!who || !game::is_player(who)) return;
        UObject* attacker = ue::component_owner(game::damage_source_character(ue::read_param_object(ctx, f, STR("DamageBuilder"))));
        if (!attacker || game::is_player(attacker) || skills::petank_helper(attacker) || hero_skills::from_burn(ctx)) return;
        auto e = effects(game::char_class(attacker), game::hardcoded_name(attacker), skills::callers(ctx.TheStack.PreviousFrame()));
        if (!e.empty()) g_blows.push_back({ctx.Context, game::spot(attacker), std::move(e), ue::get_double(ctx.Context, STR("CurrentHP"))});
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || g_blows.empty() || g_blows.back().target != ctx.Context) return;
        const Blow b = g_blows.back();
        g_blows.pop_back();
        if (!on()) return;
        auto out = [&](const wchar_t* what) { return ue::read_out_bool(ctx, f, what).value_or(false); };
        UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
        const bool shield = damages && ue::get_bool(damages, STR("IsAbsorbedByShield"));
        const bool landed = out(STR("HasHit")) && !out(STR("ParrySuccess")) && !out(STR("DodgeSuccess")) && !shield;
        if (g.fight != coop::s.battle.id || g.turn != turn() || g.attacker != b.attacker) { g = {}; g.fight = coop::s.battle.id; g.turn = turn(); g.attacker = b.attacker; }
        for (Effect e : b.effects) if (std::find(g.effects.begin(), g.effects.end(), e) == g.effects.end()) g.effects.push_back(e);
        UObject* who = ue::component_owner(ctx.Context);
        Hits& h = g.hits[game::spot(who)];
        ++h.all;
        if (landed) ++h.landed;
        h.lost += landed ? std::max(0.0, b.hp - std::max(0.0, ue::get_double(ctx.Context, STR("CurrentHP")))) : 0.0;
        log().write("landed_hit", JsonObj().add("by", b.attacker).add("effect", names(b.effects)).add("on", game::spot(who)).add("landed", landed).add("shield", shield), turn());
        if (!landed || h.drained || std::find(b.effects.begin(), b.effects.end(), Effect::TakeAP) == b.effects.end() || game::is_dead_fast(who)) return;   // once per attack
        h.drained = true;
        if (skills::take_ap(ctx.Context, static_cast<int>(numbers().ap))) ui::toast("landed_ap", {label(game::find_unit(false, b.attacker)), coop::hero_label(game::hardcoded_name(who))}, 3.0);
    });
}

} // namespace e33::landed
