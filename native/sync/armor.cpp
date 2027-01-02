// Every hit goes through ReceiveDamageFromObject of the fighter that is hit, heroes and enemies alike. Just before it, the hit's own multiplier
// (FinalDamageMultiplier) is changed, and put back right after, since the game may use the same object for several hits.
//  - A hit on an enemy with plates: each plate blocks its share, whatever the kind of hit.
//  - A physical hit on a hero: the hero's armor (worn pictos), and the game's Defense is taken out of it, wherever it comes from (its
//    formula is known, see common/armor.hpp). Other hits are left alone: there Defense works as in the game, as magic defense.
//  Every hit on a hero is in the log with its element, armor, Defense, and the damage without protection, in the game and as it came out.
// The limit per attack needs the finished damage (critical hits, weakness, statuses), so it is applied where the game takes the health (ReduceHP).
// Damage that skips the multiplier (Burn and the like) gets its plates there too. One attack: everything that
// hits an enemy within one turn, but the aimed shots before the turn's skill or basic attack count together on their own, and so does a counterattack.
// A Break (the enemy's yellow bar) takes a plate off, whoever causes it. Until the enemy recovers (any enemy, with plates or not) its other plates are ignored, physical hits do more, and the limit is higher.
// Against Sciel's own hits in Twilight only half of the plates count, for the block and for the limit. Bleed (bleed.cpp) goes past both.
// So does a list in the rules (common/armor.hpp): some skills, and Maelle's counterattack. Once per use, when it lands or, if what it needs is only
// spent later, at the end of the turn. A piercing skill goes past plates and limit, but only when it cashes in what it builds up.
// Both PCs work this out from the same hits, so nothing is sent; what the host has at the start of a turn wins (shared_fields).
#include "armor.hpp"

#include <chrono>
#include <cmath>
#include <map>
#include <set>

#include "../common/armor.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/reflect.hpp"
#include "../hooks/ue.hpp"
#include "../ui/ui.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"
#include "fixed_hit.hpp"
#include "hero_skills.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::armor {

namespace {

constexpr int kAttackStat = 3, kDefenseStat = 6;   // E_jRPG_StatType
constexpr int kPictoPlace = 2;                     // kind of place in what a hero wears

struct Plates { int start = 0, left = 0; };
struct Attack { int number = -1; bool counter = false, acted = false; double left = 0; int taken = 0; bool struck = false; double whole = 0; bool open = false; };   // what one attack may still take from an enemy
struct Fight {
    uint64_t id = 0;
    uint32_t turn = 0;
    bool looked = false;
    int number = 0;                     // turns begun, counted here
    bool acted = false;                 // the turn's skill or basic attack has been chosen: what hits from here on is no aimed shot any more
    std::map<UObject*, Plates> plates;  // by stats
    std::map<int, int> armor;           // by the hero's spot
    std::map<UObject*, Attack> attacks;
    std::map<UObject*, int> broken;     // enemies that are broken, by stats: the turn it happened in (number)
    int actor = -1;                     // spot of the hero whose skill runs
    std::string skill;
    bool full_charge = false;
    std::map<UObject*, int> foretold;   // cards on each enemy when the skill was chosen
};
Fight g;

struct Blow {
    UObject* target = nullptr;
    UObject* builder = nullptr;
    double had = 0, times = 1, hp = 0, allowed = -1;
    bool enemy = false, physical = false, armored = false, plates_done = false, reduced = false, cut = false, pierced = false, open = false, half = false;
    double attack = 0, defense = 0, power = 0;
    int element = 0, plates = 0, armor = 0;
    std::string by;
    int64_t bar = 0;
};
std::vector<Blow> g_blows;

uint32_t turn() { return coop::s.battle.turn; }
const Numbers& numbers() { return balance::now().armor_numbers; }

double stat(UObject* stats, int which)
{
    std::vector<std::pair<void*, void*>> pairs;
    FProperty* value = nullptr;
    if (!reflect::map_pairs(stats, STR("CharacterCurrentStats"), pairs, nullptr, &value) || !value || value->GetSize() != sizeof(double)) return 0;
    for (auto& [k, v] : pairs) if (*static_cast<uint8_t*>(k) == which) return *static_cast<double*>(v);
    return 0;
}

double item_defense(UObject* item)
{
    std::vector<std::pair<void*, void*>> pairs;
    FProperty* value = nullptr;
    if (!reflect::map_pairs(item, STR("CurrentStats"), pairs, nullptr, &value) || !value || value->GetSize() != sizeof(double)) return 0;
    for (auto& [k, v] : pairs) if (*static_cast<uint8_t*>(k) == kDefenseStat) return *static_cast<double*>(v);
    return 0;
}

int hero_total(UObject* hero) { const auto it = g.armor.find(game::spot(hero)); return balance::now().hero_armor && it != g.armor.end() ? it->second : 0; }

// Once, when the fight begins: what each hero wears.
void look_at_pictos()
{
    for (UObject* h : game::players()) {
        const std::string name = game::hardcoded_name(h);
        const Wear w = wear_of(game::character_data(name), false);
        g.armor[game::spot(h)] = w.armor;
        log().write("armor_hero", JsonObj().add("hero", name).add("spot", game::spot(h)).add("armor", hero_total(h)).add("pictos", w.list)
                                            .add("defense", stat(game::stats(h), kDefenseStat)).add("max_hp", game::max_hp(h)).add("read", w.read), turn());
    }
}

// This fight's state is there and up to date. Also while the state of the fight is being corrected.
bool ready()
{
    auto& s = coop::s;
    if (!balance::now().on || !balance::now().armor_on || s.role == coop::Role::Solo || !s.battle.active || s.battle.turn == 0) return false;
    if (g.id != s.battle.id || s.battle.turn < g.turn) { g = {}; g.id = s.battle.id; g_blows.clear(); }
    g.turn = s.battle.turn;
    if (!g.looked) { g.looked = true; look_at_pictos(); }
    return true;
}
bool on() { return ready() && !coop::s.repairing; }

Plates& plates_of(UObject* stats, UObject* enemy)
{
    if (auto it = g.plates.find(stats); it != g.plates.end()) return it->second;
    const std::string name = game::hardcoded_name(enemy);
    const int n = plates_for(balance::now().plates, name, ue::get_bool(stats, STR("IsBoss")));
    if (n > 0) log().write("armor_plates", JsonObj().add("enemy", name).add("spot", game::spot(enemy)).add("plates", n).add("max_hp", game::max_hp(enemy)), turn());
    return g.plates[stats] = {n, n};
}

bool countering() { return ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack")); }

// From the Break until the enemy has recovered, which is when the game takes its Stun away: the plates are ignored.
bool is_broken(UObject* stats)
{
    const auto it = g.broken.find(stats);
    return it != g.broken.end() && (it->second == g.number || ue::get_bool(stats, STR("IsStun")));
}

double counted(int plates, bool half) { return half ? plates * numbers().twilight_plates / 100 : plates; }   // half: Sciel in Twilight

// The attack that is hitting this enemy now. Its limit is set by the first hit and stays, also when the last plate goes on the way. nullptr: no limit.
Attack* attack_on(UObject* stats, UObject* enemy, bool half = false)
{
    const bool counter = countering();
    Attack& a = g.attacks[stats];
    const double plates = counted(plates_of(stats, enemy).left, half);
    if (a.number != g.number || a.counter != counter || a.acted != g.acted) {
        a = {};
        a.number = g.number;
        a.counter = counter;
        a.acted = g.acted;
        a.left = a.whole = attack_limit(numbers(), plates, game::max_hp(enemy));
    }
    if (!a.open && a.left >= 0 && is_broken(stats)) {   // also in the middle of the attack that broke it
        a.open = true;
        const double most = broken_attack_limit(numbers(), std::max(counted(1, half), plates), game::max_hp(enemy));
        a.left = most < 0 ? -1 : std::max(0.0, most - (a.whole - a.left));
        a.whole = most;
    }
    return a.left < 0 ? nullptr : &a;
}

// The skill that runs is this hero's, and not a counterattack.
bool own_skill(UObject* hero) { return hero && !g.skill.empty() && game::is_player(hero) && game::spot(hero) == g.actor && !countering(); }

// The skill that runs has what it is built around, see Breaks.
bool built_up(UObject* stats)
{
    const auto cards = g.foretold.find(stats);
    return g.skill == hero_skills::kOvercharge ? g.full_charge : hero_skills::parries_spent() || hero_skills::stain_spent() || (cards != g.foretold.end() && cards->second > 0);
}

void hit_on_enemy(Blow& b, UObject* enemy, UObject* hero, HookCtx& ctx)
{
    const Plates& p = plates_of(b.target, enemy);
    b.half = p.left > 0 && hero && hero_skills::own_twilight(hero) > 0 && !hero_skills::from_burn(ctx);
    const Attack* a = attack_on(b.target, enemy, b.half);
    b.enemy = true;
    b.plates = p.left;
    b.allowed = a ? a->left : -1;
    b.pierced = balance::now().piercing.count(g.skill) && own_skill(hero) && built_up(b.target);
    if (b.pierced) b.allowed = -1;
    b.open = is_broken(b.target);
    if (b.had <= 0) return;
    if (p.left > 0) { b.times = b.pierced || b.open ? 1 : plates_let_through(numbers(), counted(p.left, b.half)); b.plates_done = true; }
    if (b.open && b.physical) b.times *= 1 + numbers().broken_bonus / 100;
}

void hit_on_hero(Blow& b, UObject* hero, UObject* attacker_stats, double straight)
{
    if (!attacker_stats || straight != 0 || b.had <= 0) return;
    UObject* attacker = ue::component_owner(attacker_stats);
    if (!attacker || game::is_player(attacker)) return;
    b.by = game::hardcoded_name(attacker);
    b.attack = stat(attacker_stats, kAttackStat);
    b.defense = stat(b.target, kDefenseStat);
    b.power = b.attack * b.had * ue::get_double(b.builder, STR("AttackPowerMultiplier"), 1);
    if (!balance::now().hero_armor || !b.physical) return;
    b.armor = hero_total(hero);
    b.times = physical_hit(numbers(), b.armor, b.power, b.attack, b.defense);
    b.armored = true;
}

// n is what this source would take by itself: one attack takes as many plates as its strongest source, so a skill that also breaks the enemy doesn't count twice.
void take_plates(UObject* stats, UObject* enemy, const std::string& why, int n)
{
    attack_on(stats, enemy);
    int& taken = g.attacks[stats].taken;
    n -= taken;
    if (n > 0) taken += n;
    Plates& p = plates_of(stats, enemy);
    if (p.left <= 0 || n <= 0) return;
    p.left = std::max(0, p.left - n);
    log().write("armor_plate_broken", JsonObj().add("enemy", game::hardcoded_name(enemy)).add("spot", game::spot(enemy)).add("why", why).add("plates", n).add("full_charge", g.full_charge).add("stain", hero_skills::stain_spent()).add("foretell", g.foretold.count(stats) ? g.foretold[stats] : 0).add("left", p.left), turn());
    if (p.left > 0) ui::toast("plate_broken", {std::to_string(p.left)}, 3.0);
    else ui::toast("plates_gone", {}, 3.0);
}

// The skill has hit this enemy. last: at the end of the turn, when nothing can be spent any more.
void skill_breaks(UObject* stats, UObject* enemy, Attack& a, bool last)
{
    const Breaks n = breaks(balance::now().breakers, g.skill);
    if (!balance::now().breaker_list || (n.plates <= 0 && n.more <= 0)) return;
    const bool more = built_up(stats);
    if (!more && !last && n.plates != n.more && g.skill != hero_skills::kOvercharge) return;
    a.struck = false;   // decided
    take_plates(stats, enemy, g.skill, more ? n.more : n.plates);
}

void after_hit(const Blow& b, HookCtx& ctx, UFunction* f)
{
    UObject* who = ue::component_owner(b.target);
    UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
    auto* out = static_cast<double*>(ue::out_param_address(ctx, f, STR("DamageDealt")));
    const bool hit = ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false), parried = ue::read_out_bool(ctx, f, STR("ParrySuccess")).value_or(false),
               dodged = ue::read_out_bool(ctx, f, STR("DodgeSuccess")).value_or(false);
    const bool landed = hit && !parried && !dodged, shield = damages && ue::get_bool(damages, STR("IsAbsorbedByShield"));
    if (b.enemy) {
        const double hp = ue::get_double(b.target, STR("CurrentHP")), lost = b.hp - hp;
        const auto at = g.attacks.find(b.target);
        const bool same = b.open == is_broken(b.target);   // false: this hit broke it, and the limit went up on the way
        if (same && b.allowed >= 0 && lost > b.allowed + 1) {   // the way through ReduceHP didn't hold
            const bool dead = game::is_dead_fast(who) || hp <= 0;
            if (!dead) ue::set_double(b.target, STR("CurrentHP"), b.hp - b.allowed);
            log().write("armor_limit_missed", JsonObj().add("lost", lost).add("allowed", b.allowed).add("dead", dead).add("reduced", b.reduced), turn());
        }
        if (same && !b.reduced && b.allowed >= 0 && at != g.attacks.end()) at->second.left = std::max(0.0, b.allowed - std::max(0.0, lost));
        if (b.cut && damages) {   // the number that is shown
            game::ModCall mod;
            ue::Call c(damages, STR("OverrideWithEffectiveDamage"));
            if (c) c.set_double(STR("FinalDamage"), std::max(0.0, lost)).invoke();
            if (out && *out > lost) *out = std::max(0.0, lost);
        }
        UObject* hero = damages ? ue::component_owner(ue::get_object(damages, STR("SourceCharacter"))) : nullptr;
        if (landed && !shield && hero && game::is_player(hero) && b.plates > 0 && at != g.attacks.end() && !game::is_dead_fast(who) && !hero_skills::from_burn(ctx)) {
            if (own_skill(hero)) { at->second.struck = true; skill_breaks(b.target, who, at->second, false); }
            else if (countering() && balance::now().breaker_list) {
                const std::string why = "counter:" + game::hardcoded_name(hero);
                if (const int n = breaks(balance::now().breakers, why).plates; n > 0) take_plates(b.target, who, why, n);
            }
        }
    }
    if (!b.enemy && !b.armored && b.by.empty() && !landed) return;
    if (b.enemy && b.plates == 0 && b.allowed < 0 && !b.open) return;
    const int element = damages ? static_cast<int>(ue::get_int(damages, STR("FinalAttackElement"), -1)) : -1;
    JsonObj o;
    o.add("on", game::hardcoded_name(who)).add("spot", game::spot(who)).add("enemy", b.enemy).add("skill", b.enemy ? g.skill : std::string()).add("times", b.times).add("mult", b.had)
     .add("dealt", out && std::isfinite(*out) ? *out : -1.0).add("lost", b.hp - ue::get_double(b.target, STR("CurrentHP"))).add("landed", landed).add("element", b.element).add("final_element", element);
    if (b.enemy) {   // what the game itself makes of a hit on a broken enemy shows here: dealt / (attack x mult x times), with and without the Break
        UObject* by = damages ? ue::get_object(damages, STR("SourceCharacter")) : nullptr;
        o.add("by", by ? game::hardcoded_name(ue::component_owner(by)) : std::string()).add("attack", by ? stat(by, kAttackStat) : 0.0).add("power_mult", b.power).add("critical", damages && ue::get_bool(damages, STR("IsCriticalHit")));
    }
    if (b.enemy) o.add("plates", b.plates).add("pierced", b.pierced).add("half", b.half).add("shot", !g.acted && !countering()).add("broken", b.open).add("allowed", b.allowed).add("reduced", b.reduced).add("cut", b.cut).add("bar_before", b.bar).add("break_bar", ue::get_int(b.target, STR("StunBreakBarCurrent"), -1)).add("break_max", ue::get_int(b.target, STR("StunBreakBarMax"), -1));
    else {
        // From what came out: the same hit without any protection, and as the game alone would have done it. Critical hits and statuses are in all three.
        const double dealt = out && std::isfinite(*out) ? std::max(0.0, *out) : 0, in_game = b.times > 0 ? dealt / b.times : 0;
        const auto statuses = [](UObject* st) {
            std::string all;
            for (const auto& x : game::buffs(st)) if (!game::is_helper_buff(x)) all += (all.empty() ? "" : " ") + (x.cls.starts_with("BP_BattleBuff_") ? x.cls.substr(14) : x.cls) + (x.stacks > 1 ? ":" + std::to_string(x.stacks) : "");
            return all;
        };
        UObject* source = damages ? ue::get_object(damages, STR("SourceCharacter")) : nullptr;
        if (landed) o.add("statuses", statuses(b.target)).add("by_statuses", source ? statuses(source) : std::string());   // Shell and the like change a hit too
        o.add("critical", damages && ue::get_bool(damages, STR("IsCriticalHit")));
        o.add("by", b.by).add("unprotected", in_game * without_defense(b.attack, b.defense)).add("in_game", in_game).add("hp", ue::get_double(b.target, STR("CurrentHP"))).add("max_hp", game::max_hp(who))
         .add("parried", parried).add("dodged", dodged).add("shield", shield).add("armored", b.armored).add("armor", b.armored ? b.armor : hero_total(who)).add("attack", b.attack).add("defense", b.defense).add("power", b.power)
         .add("ok", !landed || !damages || (!ue::get_bool(damages, STR("IgnoreTargetDefense")) && (element == kPhysical) == b.armored));   // false: Defense wasn't there to take out, or the kind of hit changed on the way
    }
    log().write("armor_hit", o, turn());
}

} // namespace

bool menus_planned() { const auto& r = balance::planned(); return r.on && r.armor_on && r.hero_armor; }

int armor_of(const std::string& picto, int level, double defense) { const auto& r = balance::planned(); return picto_armor(r.armor_numbers, r.pictos, picto, level, defense); }

int armor_of_item(UObject* item, bool planned)
{
    const auto& r = planned ? balance::planned() : balance::now();
    return item && r.hero_armor ? picto_armor(r.armor_numbers, r.pictos, ue::get_name_string(item, STR("ItemDefinitionID")), static_cast<int>(ue::get_int(item, STR("CurrentLevel"), 1)), item_defense(item)) : 0;
}

Wear wear_of(UObject* data, bool planned)
{
    Wear w;
    game::Worn worn;
    if (!data || !game::worn_of(data, worn)) return w;
    w.read = true;
    const auto items = game::item_instances_by_name();
    for (const auto& [place, name] : worn) {
        if (place.first != kPictoPlace) continue;
        const auto it = items.find(name);
        w.list += (w.list.empty() ? "" : ", ") + name;
        if (it == items.end()) { w.list += " not found"; continue; }
        const double defense = item_defense(it->second);
        const int armor = armor_of_item(it->second, planned);
        w.armor += armor;
        w.list += " level " + std::to_string(ue::get_int(it->second, STR("CurrentLevel"), 0)) + " " + picto_kind((planned ? balance::planned() : balance::now()).pictos, name) + ": armor " + std::to_string(armor) + ", Defense " + std::to_string(std::lround(defense));
    }
    return w;
}

std::vector<std::pair<std::string, int64_t>> shared_fields(UObject* character)
{
    std::vector<std::pair<std::string, int64_t>> out;
    if (!character || !ready()) return out;
    if (game::is_player(character)) {
        if (const auto it = g.armor.find(game::spot(character)); it != g.armor.end() && it->second) out.emplace_back("Coop.Armor", it->second);
    } else {
        const int n = plates_of(game::stats(character), character).left;
        if (is_broken(game::stats(character))) out.emplace_back("Coop.Broken", 1);
        if (n) out.emplace_back("Coop.Plates", n);
    }
    return out;
}

void set_shared(UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted)
{
    if (!character || !ready()) return;
    auto value = [&](const char* name) { for (const auto& [n, v] : wanted) if (n == name) return static_cast<int>(std::clamp<int64_t>(v, 0, 1000000)); return 0; };
    if (game::is_player(character)) g.armor[game::spot(character)] = value("Coop.Armor");
    else {
        Plates& p = plates_of(game::stats(character), character);
        p.left = std::min(value("Coop.Plates"), kMaxPlates);
        p.start = std::max(p.start, p.left);
        UObject* st = game::stats(character);
        if (!value("Coop.Broken")) g.broken.erase(st);
        else if (!is_broken(st)) g.broken[st] = g.number;
    }
}

double let_through(UObject* stats, double amount)
{
    UObject* who = ue::component_owner(stats);
    if (!who || game::is_player(who) || amount <= 0 || !ready()) return amount;
    if (!is_broken(stats)) amount *= plates_let_through(numbers(), plates_of(stats, who).left);
    amount = std::round(amount);
    if (Attack* a = attack_on(stats, who)) { amount = std::min(amount, a->left); a->left -= amount; }
    return amount;
}

View view()
{
    View v;
    if (!ready()) return v;
    v.fight = g.id;
    v.turn = turn();
    for (UObject* e : game::enemies()) {
        if (!e || game::is_dead_fast(e)) continue;
        UObject* stats = game::stats(e);
        const Plates p = plates_of(stats, e);
        if (p.start > 0) v.enemies.push_back({e, game::spot(e), p.start, p.left, ue::get_bool(stats, STR("IsBoss")), is_broken(stats)});
    }
    return v;
}

void tick()
{
    static double next = 0;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (t < next) return;
    next = t + 0.25;
    if (g.id && !coop::s.battle.active) { g = {}; g_blows.clear(); }   // nothing of a finished fight stays, its enemies are gone
    std::string line;
    bool sundered = false;
    if (game::in_battle() && ready()) {
        auto add = [&line](const std::string& part) { line += (line.empty() ? "" : "   ·   ") + part; };
        for (UObject* e : game::enemies()) {
            const Plates p = plates_of(game::stats(e), e);
            if (p.start == 0 && !game::is_dead_fast(e) && is_broken(game::stats(e))) sundered = true;
            if (p.start > 0 && !game::is_dead_fast(e)) add(ui::text(is_broken(game::stats(e)) ? "plates_open" : "plates_line", {std::to_string(p.left), std::to_string(p.start)}));
        }
        if (sundered && numbers().broken_bonus > 0) add(ui::text("sundered_line", {std::to_string(std::lround(numbers().broken_bonus))}));
        std::string heroes;
        for (UObject* h : game::players())
            if (const int a = hero_total(h); a > 0) heroes += (heroes.empty() ? "" : ", ") + coop::hero_label(game::hardcoded_name(h)) + " " + std::to_string(a);
        if (!heroes.empty()) add(ui::text("armor_line", {heroes}));
    }
    ui::set_status_text("armor", "armor_line", line);
}

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx&, UFunction*) {
        ++g.number;
        g.acted = false;
        g.actor = -1;
        g.skill.clear();
        g_blows.clear();
        if (!on()) return;
        // One that died while it was broken may be gone from memory: only those still in the fight are looked at.
        std::set<UObject*> here;
        for (UObject* e : game::enemies()) if (e && !game::is_dead_fast(e)) here.insert(game::stats(e));
        for (auto it = g.broken.begin(); it != g.broken.end();) {
            if (!here.count(it->first)) { it = g.broken.erase(it); continue; }
            if (is_broken(it->first)) { ++it; continue; }
            const int left = g.plates.count(it->first) ? g.plates[it->first].left : 0;
            log().write("armor_recovered", JsonObj().add("left", left), turn());
            if (left > 0) ui::toast("plates_back", {std::to_string(left)}, 3.0);
            it = g.broken.erase(it);
        }
    });
    bus.pre(fn(game::path::BattleMgr, L"RequestActionExecution"), [](HookCtx&, UFunction*) {
        const bool now = on();   // starts a new fight's state first
        g.acted = true;          // on both PCs once per action, after the last aimed shot (two-PC logs, build 228)
        if (!now) return;
        g.actor = -1;
        g.skill.clear();
        g.foretold.clear();
        UObject* bm = game::battle_manager();
        UObject* cur = game::current_character();
        if (!cur || !game::is_player(cur) || ue::get_int(bm, STR("SelectedAction")) != game::ActSkill) return;
        g.actor = game::spot(cur);
        g.skill = hero_skills::skill_name(ue::get_name_string(bm, STR("SelectedSecondaryAction")));
        g.full_charge = hero_skills::full_charge(cur);
        for (UObject* e : game::enemies()) g.foretold[game::stats(e)] = hero_skills::foretell_on(game::stats(e));
    });
    bus.pre(fn(game::path::BattleChar, L"OnTurnEnded"), [](HookCtx& ctx, UFunction*) {
        if (g.skill.empty() || !on() || g.skill.empty() || !own_skill(ctx.Context)) return;   // on() clears what an earlier fight left
        for (UObject* e : game::enemies()) {
            const auto it = g.attacks.find(game::stats(e));
            if (it != g.attacks.end() && it->second.number == g.number && !it->second.counter && it->second.struck && !game::is_dead_fast(e)) skill_breaks(it->first, e, it->second, true);
        }
    });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || !on()) return;
        UObject* who = ue::component_owner(ctx.Context);
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        if (!who || !builder) return;
        Blow b;
        b.target = ctx.Context;
        b.builder = builder;
        b.had = ue::get_double(builder, STR("FinalDamageMultiplier"));
        b.hp = ue::get_double(ctx.Context, STR("CurrentHP"));
        b.element = static_cast<int>(ue::get_int(builder, STR("AttackElement")));
        b.physical = b.element == kPhysical;
        b.bar = ue::get_int(ctx.Context, STR("StunBreakBarCurrent"));
        int size = 0;
        const auto* straight = static_cast<const double*>(ue::param_address(ctx, f, STR("Straight Damage (ignores calculation)"), &size));
        const double flat = (straight && size == sizeof(double) ? *straight : 0) + ue::get_double(builder, STR("StraightDamage"));
        if (game::is_player(who)) hit_on_hero(b, who, game::damage_source_character(builder), flat);
        else {
            UObject* by = game::damage_source_character(builder);
            b.power = ue::get_double(builder, STR("AttackPowerMultiplier"), 1);
            hit_on_enemy(b, who, by ? ue::component_owner(by) : nullptr, ctx);
        }
        if (b.times != 1) ue::set_double(builder, STR("FinalDamageMultiplier"), b.had * b.times);
        g_blows.push_back(b);
    });
    bus.post(fn(game::path::Stats, L"TryPerformBreakStun"), [](HookCtx& ctx, UFunction* f) {
        if (!on() || !ue::read_out_bool(ctx, f, STR("Success")).value_or(false)) return;
        UObject* who = ue::component_owner(ctx.Context);
        if (!who || game::is_player(who) || game::is_dead_fast(who)) return;
        log().write("armor_break", JsonObj().add("enemy", game::hardcoded_name(who)).add("spot", game::spot(who)).add("skill", g.skill).add("counter", countering()).add("plates", plates_of(ctx.Context, who).left), turn());
        take_plates(ctx.Context, who, "break", balance::now().break_plates);
        g.broken[ctx.Context] = g.number;
    });
    bus.pre(fn(game::path::Stats, L"ReduceHP"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || !on()) return;
        UObject* who = ue::component_owner(ctx.Context);
        if (!who || game::is_player(who)) return;
        Blow* b = !g_blows.empty() && g_blows.back().target == ctx.Context ? &g_blows.back() : nullptr;
        Attack* a = attack_on(ctx.Context, who, b && b->half);
        if (!a || (b && b->pierced)) return;
        int size = 0;
        auto* amount = static_cast<double*>(ue::param_address(ctx, f, STR("Amount"), &size));
        if (!amount || size != sizeof(double) || !std::isfinite(*amount)) {
            static bool told = false;
            if (!told) { told = true; log().write("armor_error", JsonObj().add("what", "ReduceHP has no Amount to change").add("size", size), turn()); }
            return;
        }
        if (*amount <= 0) return;
        const double asked = *amount;
        if ((!b || !b->plates_done) && !is_broken(ctx.Context)) *amount = std::round(*amount * plates_let_through(numbers(), counted(plates_of(ctx.Context, who).left, b && b->half)));
        *amount = std::min(*amount, a->left);
        a->left -= *amount;
        if (b) { b->reduced = true; b->cut = b->cut || *amount < asked; }
        log().write("armor_reduce", JsonObj().add("enemy", game::hardcoded_name(who)).add("asked", asked).add("taken", *amount).add("left", a->left).add("in_hit", b != nullptr), turn());
    });
    bus.post_first(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || g_blows.empty() || g_blows.back().target != ctx.Context) return;
        const Blow b = g_blows.back();
        g_blows.pop_back();
        if (b.times != 1) ue::set_double(b.builder, STR("FinalDamageMultiplier"), b.had);
        if (on()) after_hit(b, ctx, f);
    });
}

} // namespace e33::armor
