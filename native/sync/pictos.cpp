// Co-op effects of ten Act 1 pictos (Dan's choices, 2026-12-30):
//  - Rewarding Mark: when the game gives the 2 AP, the hero who placed the Mark gets 1 AP too, if that is another one;
//  - Dead Energy II, Energising Break: when the game gives the 3 AP, every other hero gets 1 AP;
//  - SOS Shell: when the game gives the Shell, the ally with the lowest share of health gets Shell too;
//  - Healing Mark: the heal goes to that ally instead; the wearer keeps it only when no ally misses health;
//  - Cleansing Tint: a Healing Tint takes the harmful statuses off the whole team, Curse too;
//  - Teamwork: 10 % more damage for each living ally instead of 10 % while all are alive;
//  - Death Bomb: when the wearer goes down, the living allies get Powerful;
//  - Perilous Parry: no AP for a parry any more, but counterattacks deal double damage. The double damage taken stays the game's;
//  - Critical Burn (Dan, 2027-01-01, because many skills play off critical hits now): on a burning enemy 25 % more critical damage instead of 25 % more critical chance.
// Where it can, each one hangs on the game's own effect, so its own conditions ("once per turn") stay, and it happens on both PCs: nothing is sent.
// The same picto on several heroes: only the hero whose picto it was counts, one time, so the gifts don't multiply.
#include "pictos.hpp"
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include "../common/jsonlog.hpp"
#include "../common/pictos.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"
#include "hero_skills.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::pictos {

namespace {

struct Life { bool alive = false, bomb = false; };
struct Fight {
    uint64_t id = 0;
    uint32_t turn = 0;
    bool looked = false;
    int mark_by = -1;               // spot of the hero who placed the Mark on the enemy hit last
    int tint = -1;                  // spot of the wearer of Cleansing Tint who is using a Healing Tint
    std::map<int, Life> lives;      // Death Bomb: each hero (spot), as last seen
};
Fight g;
bool g_busy = false;                // inside something this file does itself
struct Blow { UObject* target; UObject* builder; double had; };
std::vector<Blow> g_blows;
struct Parry { UObject* stats = nullptr; int64_t ap = 0; };
Parry g_parry;                      // Perilous Parry: its wearer and their AP, while the game gives the AP of a parry

uint32_t turn() { return coop::s.battle.turn; }

struct Busy {
    Busy() { g_busy = true; }
    ~Busy() { g_busy = false; }
    game::ModCall mod;
};

bool has(UObject* stats, const char* id)
{
    const std::string_view cls = effect_class(id);
    for (const auto& b : game::buffs(stats)) if (same(b.cls, cls)) return true;
    return false;
}

std::vector<Ally> team()
{
    std::vector<Ally> out;
    for (UObject* h : game::players()) out.push_back({game::spot(h), !game::is_dead_fast(h), ue::get_double(game::stats(h), STR("CurrentHP")), game::max_hp(h)});
    return out;
}

// Which of these effects called the running function. nullptr: none of them.
const char* caller(HookCtx& ctx, std::initializer_list<const char*> ids)
{
    FFrame* fr = ctx.TheStack.PreviousFrame();
    for (int i = 0; fr && i < 3; ++i) {
        if (UObject* o = fr->Object())
            if (const std::string cls = game::char_class(o); cls.rfind("BP_LU_", 0) == 0) {
                for (const char* id : ids) if (same(cls, effect_class(id))) return id;
                return nullptr;   // another picto's doing
            }
        FFrame* prev = fr->PreviousFrame();
        if (prev == fr) break;
        fr = prev;
    }
    return nullptr;
}

void bomb(UObject* hero)
{
    log().write("pi_death_bomb", JsonObj().add("hero", game::char_class(hero)).add("spot", game::spot(hero)), turn());
    Busy busy;
    for (UObject* h : game::players())
        if (h != hero && !game::is_dead_fast(h)) hero_skills::gift_powerful(h);
}

// A hero who was alive when last seen and isn't now.
void look_at(UObject* hero, bool with_pictos)
{
    if (!hero || !game::is_player(hero)) return;
    Life& l = g.lives[game::spot(hero)];
    const bool alive = !game::is_dead_fast(hero);
    if (l.alive && !alive && l.bomb) bomb(hero);
    l.alive = alive;
    if (alive && with_pictos) l.bomb = has(game::stats(hero), kDeathBomb);
}

bool on()
{
    auto& s = coop::s;
    if (!(balance::skills_on() && s.role != coop::Role::Solo && s.battle.active && s.battle.turn > 0 && !s.repairing)) return false;
    if (g.id != s.battle.id || s.battle.turn < g.turn) { g = {}; g.id = s.battle.id; g_blows.clear(); }
    g.turn = s.battle.turn;
    if (!g.looked) {
        g.looked = true;
        for (UObject* h : game::players()) {
            UObject* st = game::stats(h);
            std::string worn;
            for (const char* id : kAll) if (has(st, id)) worn += (worn.empty() ? "" : " ") + std::string(id);
            if (!worn.empty()) log().write("pi_worn", JsonObj().add("hero", game::char_class(h)).add("spot", game::spot(h)).add("pictos", worn).add("parry_gain", ue::get_int(st, STR("APGainParry"), -1)), turn());
            look_at(h, true);
        }
    }
    return true;
}

void heal_weakest(UObject* wearer, int spot)
{
    Busy busy;
    if (UObject* ally = game::find_unit(true, spot)) hero_skills::gift_heal(ally, wearer, kHealingMarkShare, "pi_healing_mark");
}

void cleanse()
{
    g.tint = -1;
    Busy busy;
    for (UObject* h : game::players()) {
        if (game::is_dead_fast(h)) continue;
        UObject* st = game::stats(h);
        std::string gone;
        for (int round = 0; round < 40; ++round) {   // taking one off may take others with it: the list is read anew each time
            UObject* next = nullptr;
            std::string cls;
            for (const auto& b : game::buffs(st)) if (harmful(b.cls)) { next = b.instance; cls = b.cls; break; }
            if (!next) break;
            const size_t before = game::buffs(st).size();
            const bool found = game::remove_buff(st, next);
            gone += (gone.empty() ? "" : " ") + cls;
            if (!found || game::buffs(st).size() >= before) { gone += "(stayed)"; break; }
        }
        log().write("pi_cleanse", JsonObj().add("hero", game::char_class(h)).add("spot", game::spot(h)).add("gone", gone), turn());
    }
}

UObject* burn_critter(UObject* damages)   // the wearer of Critical Burn whose hit this is, on a burning enemy
{
    UObject* st = ue::get_object(damages, STR("SourceCharacter"));
    UObject* hero = ue::component_owner(st);
    if (!hero || !game::is_player(hero) || !has(st, kCriticalBurn)) return nullptr;
    for (const auto& b : game::buffs(ue::get_object(damages, STR("TargetCharacter")))) if (b.cls == "BP_BattleBuff_Burn_C") return hero;
    return nullptr;
}

// A hero's hit that is about to be dealt: Teamwork, and Perilous Parry's counterattacks.
double times_for(UObject* hero, std::string& why)
{
    UObject* st = game::stats(hero);
    double times = 1;
    if (has(st, kTeamwork)) {
        int allies = 0, living = 0;
        for (const auto& a : team()) if (a.spot != game::spot(hero)) { ++allies; living += a.alive; }
        const double t = teamwork_times(allies, living);
        times *= t;
        why += "teamwork " + std::to_string(living) + "/" + std::to_string(allies) + " ";
    }
    if (ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack")) && has(st, kPerilousParry)) {
        times *= kPerilousCounter;
        why += "counter ";
    }
    return times;
}

} // namespace

void before_crit_roll(UObject* damages)
{
    if (!on()) return;
    UObject* hero = burn_critter(damages);
    if (!hero) return;
    const double had = ue::get_double(damages, STR("ExtraCriticalHitDamageMultiplier"));
    ue::set_double(damages, STR("ExtraCriticalHitDamageMultiplier"), had + kCriticalBurnDamage);
    log().write("pi_burn_crit", JsonObj().add("by", game::char_class(hero)).add("extra_damage_before", had).add("extra_damage", ue::get_double(damages, STR("ExtraCriticalHitDamageMultiplier")))
                                    .add("extra_chance", ue::get_double(damages, STR("ExtraCriticalHitChance"))), turn());
}

void init(HookBus& bus)
{
    using game::path::fn;
    // Critical Burn: all effects add their critical chance in here. What this one adds, 25 points, is taken off again.
    static const std::wstring chance = L"/Game/Gameplay/Buffs/BP_BattleBuffComponent.BP_BattleBuffComponent_C:ProcessDealtDamageCriticalHitChance";
    static std::vector<std::pair<UObject*, double>> before;
    auto damages_of = [](HookCtx& ctx, UFunction* f) -> UObject* {
        for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::IncludeDeprecated))
            if (p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm) && CastField<FObjectProperty>(p))
                if (UObject* o = ue::read_param_object(ctx, f, p->GetName().c_str()); o && game::char_class(o) == "BP_BattleDamages_C") return o;
        return nullptr;
    };
    bus.pre(chance, [damages_of](HookCtx& ctx, UFunction* f) {
        if (before.size() > 8) before.clear();
        if (UObject* d = on() ? damages_of(ctx, f) : nullptr) before.emplace_back(d, ue::get_double(d, STR("ExtraCriticalHitChance")));
    });
    bus.post(chance, [damages_of](HookCtx& ctx, UFunction* f) {
        if (before.empty()) return;
        UObject* d = on() ? damages_of(ctx, f) : nullptr;
        if (!d || d != before.back().first) return;
        const double was = before.back().second, now = ue::get_double(d, STR("ExtraCriticalHitChance"));
        before.pop_back();
        UObject* hero = burn_critter(d);
        if (!hero) return;
        const bool there = now - was > kCriticalBurnGame - 1e-6;
        if (there) ue::set_double(d, STR("ExtraCriticalHitChance"), now - kCriticalBurnGame);
        log().write("pi_burn_chance", JsonObj().add("by", game::char_class(hero)).add("before", was).add("game", now).add("now", ue::get_double(d, STR("ExtraCriticalHitChance"))).add("ok", there), turn());
    });
    bus.post(fn(game::path::Stats, L"ActivateBuff"), [](HookCtx& ctx, UFunction*) {
        if (g_busy || !on() || !caller(ctx, {kSosShell})) return;   // SOS Shell gives its Shell
        UObject* hero = ue::component_owner(ctx.Context);
        if (!hero || !game::is_player(hero)) return;
        const int to = weakest_ally(team(), game::spot(hero), false);
        log().write("pi_sos_shell", JsonObj().add("from", game::spot(hero)).add("to", to), turn());
        if (to < 0) return;
        Busy busy;
        hero_skills::gift_shell(game::find_unit(true, to));
    });
    // Perilous Parry's AP. It comes while the game gives the AP of the parry, by a way no hook sees (build 84: 5 AP, 1 for the parry, then 7), so it is
    // taken off again once that is over. In Defensive the game gives 1 AP more in the same way: that one stays.
    bus.pre(fn(game::path::Stats, L"GainAP"), [](HookCtx& ctx, UFunction*) {
        if (g_busy || !on()) return;
        FFrame* from = ctx.TheStack.PreviousFrame();
        UObject* hero = from && ue::short_name(from->Node()) == "OnParrySuccess" ? ue::component_owner(ctx.Context) : nullptr;
        if (hero && game::is_player(hero) && has(ctx.Context, kPerilousParry)) g_parry = {ctx.Context, std::llround(ue::get_double(ctx.Context, STR("CurrentAP")))};
    });
    bus.post(fn(game::path::Stats, L"GainAP"), [](HookCtx& ctx, UFunction* f) {
        if (g_busy || !g_parry.stats || g_parry.stats != ctx.Context) return;
        UObject* hero = ue::component_owner(ctx.Context);
        const int64_t had = g_parry.ap, game_now = std::llround(ue::get_double(ctx.Context, STR("CurrentAP")));
        g_parry = {};
        const int64_t right = had + ue::read_param_int(ctx, f, STR("Amount")).value_or(0) + hero_skills::parry_stance_ap(hero);
        if (game_now > right) {
            Busy busy;
            ue::Call c(ctx.Context, STR("SetAP"));
            if (c) c.set_int(STR("NewAP"), right).invoke();
        }
        const int64_t now = std::llround(ue::get_double(ctx.Context, STR("CurrentAP")));
        log().write("pi_parry_ap", JsonObj().add("hero", game::char_class(hero)).add("before", had).add("game", game_now).add("now", now).add("ok", now <= right), turn());
    });
    bus.post(fn(game::path::Stats, L"GainAP"), [](HookCtx& ctx, UFunction*) {
        if (g_busy || !on()) return;
        const char* id = caller(ctx, {kRewardingMark, kDeadEnergy2, kEnergisingBreak});
        UObject* hero = id ? ue::component_owner(ctx.Context) : nullptr;
        if (!hero || !game::is_player(hero)) return;
        log().write("pi_ap", JsonObj().add("picto", id).add("spot", game::spot(hero)).add("mark_by", g.mark_by), turn());
        Busy busy;
        for (UObject* h : game::players())
            if (h != hero && !game::is_dead_fast(h) && (std::string_view(id) != kRewardingMark || game::spot(h) == g.mark_by)) hero_skills::gift_ap(h, "pi_ally_ap");
    });
    bus.pre(fn(game::path::Stats, L"RecoverHP"), [](HookCtx& ctx, UFunction* f) {
        if (g_busy || !on() || !caller(ctx, {kHealingMark})) return;
        UObject* hero = ue::component_owner(ctx.Context);
        int size = 0;
        auto* amount = static_cast<double*>(ue::param_address(ctx, f, STR("RecoveryAmount"), &size));
        if (!hero || !game::is_player(hero) || !amount || size != sizeof(double)) return;
        const int to = weakest_ally(team(), game::spot(hero), true);
        log().write("pi_healing_mark_goes", JsonObj().add("from", game::spot(hero)).add("game", *amount).add("to", to), turn());
        if (to < 0) return;
        *amount = 0;
        heal_weakest(hero, to);
    });
    // Healing Tints: at the heal, or when the turn ends if nobody needed one.
    bus.pre(fn(game::path::BattleMgr, L"RequestActionExecution"), [](HookCtx&, UFunction*) {
        if (!on()) return;
        g.tint = -1;
        UObject* bm = game::battle_manager();
        UObject* cur = game::current_character();
        if (!cur || !game::is_player(cur) || ue::get_int(bm, STR("SelectedAction")) != game::ActItem) return;
        const std::string item = ue::get_name_string(bm, STR("SelectedSecondaryAction"));
        const bool cleanses = item.find("Health") != std::string::npos && has(game::stats(cur), kCleansingTint);
        log().write("pi_item", JsonObj().add("item", item).add("cleanses", cleanses), turn());
        if (cleanses) g.tint = game::spot(cur);
    });
    bus.post(fn(game::path::Stats, L"RecoverHP"), [](HookCtx& ctx, UFunction*) {
        if (g.tint < 0 || g_busy || !on() || g.tint < 0) return;
        if (UObject* who = ue::component_owner(ctx.Context); who && game::is_player(who)) cleanse();
    });
    bus.pre(fn(game::path::BattleChar, L"OnTurnEnded"), [](HookCtx& ctx, UFunction*) {
        if (g.tint >= 0 && on() && g.tint >= 0 && game::is_player(ctx.Context) && game::spot(ctx.Context) == g.tint) cleanse();
    });
    bus.post(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx&, UFunction*) {
        if (!on()) return;
        g.tint = -1;
        g_blows.clear();
        for (UObject* h : game::players()) look_at(h, true);   // also who died of a Curse
    });
    bus.post(fn(game::path::BattleChar, L"OnResurrected"), [](HookCtx& ctx, UFunction*) {
        if (!on() || !game::is_player(ctx.Context)) return;
        if (const auto it = g.lives.find(game::spot(ctx.Context)); it != g.lives.end() && it->second.alive && it->second.bomb) bomb(ctx.Context);   // down and up again at once
        look_at(ctx.Context, true);
    });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (!on()) return;
        UObject* who = ue::component_owner(ctx.Context);
        if (!who || game::is_player(who)) return;
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        UObject* hero = ue::component_owner(game::damage_source_character(builder));
        if (!hero || !game::is_player(hero)) return;
        g.mark_by = -1;   // the hit itself takes the Mark away
        for (const auto& b : game::buffs(ctx.Context))
            if (b.cls == "BP_BattleBuff_Marked_C") if (UObject* by = game::buff_source(b.instance); by && game::is_player(by)) g.mark_by = game::spot(by);
        if (hero_skills::from_burn(ctx)) return;
        std::string why;
        const double times = times_for(hero, why), had = ue::get_double(builder, STR("FinalDamageMultiplier"));
        if (std::abs(times - 1) < 1e-9 || had <= 0) return;
        ue::set_double(builder, STR("FinalDamageMultiplier"), had * times);
        g_blows.push_back({ctx.Context, builder, had});
        log().write("pi_damage", JsonObj().add("by", game::char_class(hero)).add("why", why).add("times", times).add("mult_before", had).add("mult", ue::get_double(builder, STR("FinalDamageMultiplier"))), turn());
    });
    // The builder gets back what it had, since the game may use one for several hits. Raised last, so taken back first: before hero_skills.cpp does the same.
    bus.post_first(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction*) {
        if (g_blows.empty() || g_blows.back().target != ctx.Context) return;
        ue::set_double(g_blows.back().builder, STR("FinalDamageMultiplier"), g_blows.back().had);
        g_blows.pop_back();
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction*) {
        if (g_busy || !on()) return;
        if (UObject* who = ue::component_owner(ctx.Context); who && game::is_player(who)) look_at(who, false);
    });
}

} // namespace e33::pictos
