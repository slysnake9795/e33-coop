// Co-op effects of the starting skills, Wildfire, Rockslide, Rebirth, Healing Light, Thunderfall, Electrify, Earth Rising, Thermal Transfer and Mayhem (Dan's choices, 2026-12-29):
//  - Lumière Assault: every critical hit gives a random ally a shield;
//  - Overcharge: when it breaks an enemy, each ally gets something of their own: Lune a Light Stain, Maelle Virtuose, Sciel one more of the card she holds,
//    or a Sun; nothing in Twilight, where the game most likely doesn't count new cards;
//  - Gustave's Powerful: reaches every hero, and enemies that attack one hero attack Gustave until his next turn, whatever his health;
//  - Marking Shot: the first ally to hit the enemy while it is Marked gets 1 AP, and Gustave a Charge;
//  - Recovery: a random ally gets the game's own Regen for three turns;
//  - From Fire: each heal it gives Gustave goes to every other hero too, as the same share of their health;
//  - Shatter: when it breaks an enemy, the same as Overcharge, once however many it breaks;
//  - Strike Storm: every critical hit gives a random ally 1 AP;
//  - Maelle's parries: in Defensive a full counter gives a random ally a shield; in Offensive each parry puts 2 Burn on the attacker; in Virtuose
//    each one counts, up to 20, until Maelle is hit. In Virtuose four skills spend that count: Fleuret Fury 5 (2 shields for Maelle), Percée 10
//    (4 times the damage on a Marked enemy instead of 2), Momentum Strike 15 (6 times, and the game's own Curse on Maelle), Payback 20 (4 times, sure Break);
//  - Offensive Switch: the next ally to hit the target lands a critical hit;
//  - Spark: if the target burns already, another enemy gets 3 Burn too;
//  - Swift Stride: always 2 AP back if an ally gave the target its Burn;
//  - Guard Up: reaches every hero, and enemies that attack one hero attack Maelle until Maelle's next turn;
//  - Mezzo Forte, in Defensive with every enemy both burning and Marked: Maelle goes to Virtuose and plays again;
//  - Égide: each parry for an ally heals that ally by 10 %;
//  - Sciel's last skill decides what the other heroes' skill hits do. Sun: each applies 1 Foretell and heals its hero by 3 % for it; 2 on Focused Foretell's
//    target, 5 for the hit that uses up Marking Card's Mark, 2 for Fire hits after Searing Bond (on the other burning enemies too), 3 for critical
//    ones after Spectral Sweep. Moon: each uses up 1 Foretell for 20 % more damage, the first one of the ally that Intervention sends 40 %.
//    In Twilight all heroes have Sciel's own bonus, up to 100 %;
//  - Twilight Slash: half of the Foretell it uses up comes back; Sciel's Rush reaches every hero; Fortune's Fury in Twilight: another ally gets it too;
//  - Immolation, when it spends an Ice Stain: every hero has 25 % more critical chance on that enemy while it burns;
//  - Wildfire, when it spends two Ice or Light Stains: the same, on every enemy it hits. It doesn't add to Immolation's;
//  - Rockslide, when it spends a Lightning, an Ice and a Fire Stain (Light stands in): the target is Defenseless for three turns;
//  - Rebirth, when it spends three Lightning or Light Stains: the ally it revives also gets the game's own Regen, Shell and Rush for three turns;
//  - Ice Lance, when it spends an Earth or Light Stain: enemies that attack one hero attack the other player's, until Lune's next turn;
//  - Healing Light, when it spends two Earth or Light Stains: the healed ally gets the game's own Regen for three turns;
//  - Thunderfall and Electrify, when they spend a Fire or Light Stain: every critical hit gives all heroes 1 AP; with a Lightning (or one more Light) Stain from
//    before, that one is spent too, at the end of the turn, and their shock is conductive (shock.cpp);
//  - Earth Rising, when it spends a Lightning or Light Stain: a random ally gets the game's own Shell;
//  - Thermal Transfer, when it spends two Earth or Light Stains: the target's Burn stacks double.
//  - Mayhem with four Fire Stains: very high damage, always Fire, and 100 Burn; with four Ice Stains: every enemy is Stunned and Lune plays again; with four
//    Lightning Stains: full AP for all heroes and 6 to 12 Lightning hits, very high damage together, two more for each critical one, Conductive Shock;
//    with four Earth Stains: the game's own damage, always Earth, 4 Shields for Lune, 2 Shields and Shell for each ally;
//    with four Light Stains: extreme damage, always Light, the target is Stunned, fallen heroes rise and all have full health.
// As in skills.cpp, each one hangs on something that happens on both PCs in the same turn with the same result (a critical hit, a break,
// a stain spent, an enemy's choice), so nothing is sent.
#include "hero_skills.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include "../common/hero_skills.hpp"
#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../ui/ui.hpp"
#include "armor.hpp"
#include "bleed.hpp"
#include "fixed_hit.hpp"
#include "frost.hpp"
#include "pictos.hpp"
#include "shock.hpp"
#include "balance.hpp"
#include "coop_internal.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::hero_skills {

namespace {

constexpr double kMayhemGap = 0.1;   // seconds between the hits that Mayhem adds: the game's own are 0.3 to 0.4 apart, and its turn ends 1.5 after the last
constexpr double kCritPoints = 25;   // the game's roll goes from 0 to 100
const char* const kShell = "BP_BattleBuff_Defense15_C";          // the game's Shell (logs of 2026-12-29)
const char* const kGreaterShell = "BP_BattleBuff_GreaterShell_C";   // what a picto turns it into; the game then refuses the plain one
const char* const kBurn = "BP_BattleBuff_Burn_C";
const char* const kDefenseless = "BP_BattleBuff_Defenseless_C";
const char* const kGreaterDefenseless = "BP_BattleBuff_GreaterDefenseless_C";   // with a picto, as for Shell
const char* const kRush = "BP_BattleBuff_Speed_C";   // the game's Rush (logs of 2026-12-29)
const char* const kGreaterRush = "BP_BattleBuff_GreaterSpeed_C";
const char* const kRegen = "BP_BattleBuff_Regen_C";   // the game's Regen (build 72 logs)
const char* const kStun = "BP_BattleBuff_Stun_C";
const char* const kPowerfulStatus = "BP_BattleBuff_Powerful_125_C";   // the game's Powerful (logs of 2026-12-29)
const char* const kGreaterPowerful = "BP_BattleBuff_GreaterPowerful_C";
const char* const kMarked = "BP_BattleBuff_Marked_C";
const char* const kCursed = "BP_BattleBuff_Cursed_C";   // the hero dies when it runs out (the game's list of statuses, logs of 2026-12-29)
const char* const kForetell = "BP_BattleBuff_Foretell_C";
const char* const kTwilight = "BP_BattleBuff_Foretell_Charge_Twilight_C";
const char* const kSun = "BP_BattleBuff_Foretell_Charge_Sun_C";
const char* const kMoon = "BP_BattleBuff_Foretell_Charge_Moon_C";

struct Fight {
    uint64_t id = 0;
    uint32_t turn = 0;
    int actor = -1;                 // spot of the hero whose skill is running
    std::string skill;              // "" : none
    uint16_t crits = 0;             // this turn
    bool stain_effect = false;      // this skill spent the right stain
    int owed = 0;                   // Thunderfall, Electrify: critical hits before the stain was spent (the game spends it after the first hits)
    std::vector<UObject*> targets;  // heroes (stats) that this skill was aimed at
    bool healed = false;            // Regen given for this skill
    std::vector<int> stains_at_start;   // Mayhem, Thunderfall, Electrify: the stains when the skill was chosen
    bool conductive = false;        // Thunderfall, Electrify: a second Stain makes their shock last longer
    int second_stain = 0;           // that one, still to be spent
    int mayhem = 0;                 // Fire, Ice, Lightning, Earth or Light: four of them spent by this Mayhem
    int own_hits = 0;               // the game's own hits of this Mayhem so far: one per Stain, and each takes its Stain just before
    UObject* changed = nullptr;     // the damage of its last hit, and the multiplier it was given
    double mult = 0;
    bool finished = false;          // what comes with the last of them is done
    UObject* target = nullptr;      // (stats) hit by this Mayhem
    int hits = 0, landed = 0, planned = 0, brought_two = 0, bonus = 0;   // Mayhem with Lightning: how many it is to make, all so far, added ones, critical ones that bring two, those
    std::deque<int> to_come;        // its added hits still to come, kinds as in "adding"
    std::wstring builder;           // path of the damage they repeat: the game may have thrown it away in between
    double next_hit = 0;
    int adding = 0;                 // inside a hit that Mayhem added: 1, or 2 for one that a critical hit brought
    std::set<int> raised;           // spots of the fallen heroes that Mayhem or Harvest raised, until the next turn starts
    bool burned = false;            // Mayhem gave its Burn
    bool doubled = false;           // Burn doubled by this skill
    UObject* risen = nullptr;       // the hero (stats) that Rebirth revived
    bool weakened = false;          // Rockslide made its target Defenseless
    int sure = 0;                   // test only: hits of this skill made critical
    std::set<UObject*> hit;         // enemies (stats) that this skill hit
    std::set<UObject*> marked;      // enemies (stats) that burn from an Immolation or a Wildfire that spent its Stains
    int taunter = -1;               // spot of the hero who taunts: Lune, or Gustave onto himself
    int taunt_owner = 0;
    int taunt_to = -1;              // spot of the hero that the taunt sends the attacks to
    std::map<UObject*, int> shot;   // enemies (stats) Marked by a Marking Shot that no ally has hit since, and the spot of its Gustave
    UObject* shot_hit = nullptr;    // the one of them that is being hit right now
    bool broke = false;             // this skill already gave what comes with a Break
    bool shared = false;            // From Fire: its heal went to the others
    bool sharing = false;           // inside that
    bool on_fire = false;           // it hit a burning enemy
    int parries = 0;                // Maelle's count
    int parried = 0, parry_stance = 0;   // parries this turn, and Maelle's stance at the last one
    bool countered = false;         // this turn's counter gave its shield
    int stance = 0;                 // Maelle's when the skill was chosen
    bool struck = false;            // the skill's first hit is being or was dealt
    bool ally_fire = false;         // Swift Stride: an ally gave the target its Burn
    int regained = 0;               // the AP that the game itself gave back
    bool encore = false, again = false;   // Mezzo Forte: its condition was met; the second turn was given
    bool curse = false;             // Momentum Strike spent parries
    UObject* sure_break = nullptr;  // the enemy (stats) that Payback is to break
    std::map<UObject*, int> exposed;   // enemies (stats) hit by an Offensive Switch and by no ally since, and the spot of its Maelle
    int omen = NoOmen;              // what Sciel's last skill brought
    std::string omen_skill;
    std::set<UObject*> omen_targets;   // enemies (stats) that it hit
    std::set<UObject*> sciel_hits;  // the same for the skill that is running
    bool sun_given = false, moon_given = false;   // cards the game gave Sciel for it
    bool cashed = false;                // the skill that runs has spent parries
    std::map<UObject*, int> foretold;   // Foretell on each enemy (stats) when it was chosen
    std::map<UObject*, std::set<std::string>> had;   // Fortune's Fury: classes of the heroes' statuses then
    bool twilight = false;          // it was Twilight then
    bool twilight_shown = false;
    bool card_gap = false;          // Twilight is over and Sciel hasn't used a skill since. A card added by us then leaves the game's card counter stuck: no card from skills and no
                                    // Twilight any more (builds 95 and 184). So it waits until the end of that skill.
    int cards_owed = 0;             // cards from Overcharge that wait for that
    bool sent = false;              // Intervention: the next hero to play is the one it sends
    int doubled_for = -1;           // spot of that hero
    bool looked = false;            // classes of this fight found
};
Fight g;
std::vector<int> g_before;          // stains before the game takes the ones a skill spends
std::vector<std::string> g_sure_crits;   // test only: hero skills whose hits are all critical
std::wstring g_damages_class;       // path of BP_BattleDamages_C
std::wstring g_take_param;          // the game's name for the skill, in the function that spends Stains
bool g_spending = false;            // the mod itself has the game spend a Stain

bool on()
{
    auto& s = coop::s;
    if (!(balance::skills_on() && s.role != coop::Role::Solo && s.battle.active && s.battle.turn > 0 && !s.repairing)) return false;
    if (g.id != s.battle.id || s.battle.turn < g.turn) { g = {}; g.id = s.battle.id; }
    if (g.turn != s.battle.turn) { g.turn = s.battle.turn; g.crits = 0; g.parried = 0; g.countered = false; }
    return true;
}

uint32_t turn() { return coop::s.battle.turn; }

bool is(UObject* hero, const char* name) { return hero && game::char_class(hero).find(name) != std::string::npos; }

UObject* component(UObject* hero, const char* part)
{
    for (UObject* c : ue::get_object_array(hero, STR("BlueprintCreatedComponents")))
        if (c && game::char_class(c).find(part) != std::string::npos) return c;
    return nullptr;
}

std::vector<Hero> team()
{
    std::vector<Hero> out;
    for (UObject* h : game::players()) {
        const int spot = game::spot(h);
        out.push_back({spot, coop::detail::owner_of_spot(spot), !game::is_dead_fast(h), ue::get_double(game::stats(h), STR("CurrentHP"))});
    }
    return out;
}

std::vector<int> stains(UObject* hero)
{
    std::vector<int> out;
    for (const auto& [name, v] : game::mechanic_fields(hero))
        if (name.find("StainHolder") != std::string::npos && name.find(".StainQueue[") != std::string::npos) out.push_back(static_cast<int>(v));
    return out;
}

std::string text(const std::vector<int>& v)
{
    std::string out;
    for (int x : v) out += (out.empty() ? "" : " ") + std::to_string(x);
    return out;
}

int cards(UObject* stats, const char* cls)
{
    int n = 0;
    for (const auto& b : game::buffs(stats)) if (b.cls == cls) n += std::max(1, b.stacks);
    return n;
}

bool has(UObject* stats, const char* cls)
{
    for (const auto& b : game::buffs(stats)) if (b.cls == cls) return true;
    return false;
}

bool burning(UObject* stats) { return has(stats, kBurn); }
bool has_mark(UObject* stats) { return has(stats, kMarked); }
bool stunned(UObject* stats) { return has(stats, kStun); }

// From 0 to 1, the same on both PCs: from the fight's seed, the turn, what it is for, and how many times this turn.
double draw(const char* what, uint16_t n = 0)
{
    return coop::detail::derived_uniform_seed(coop::s.battle.rng_seed, turn(), coop::detail::fnv32(std::string("hero_skills:") + what), n);
}

int64_t ap_of(UObject* stats) { return std::llround(ue::get_double(stats, STR("CurrentAP"))); }

bool gain_ap(UObject* stats, int amount)   // stops at the hero's maximum
{
    ue::Call c(stats, STR("GainAP"));
    if (c) c.set_int(STR("Amount"), amount).invoke();
    return static_cast<bool>(c);
}

} // namespace

bool add_shield(UObject* stats, int amount)
{
    ue::Call c(stats, STR("AddShieldPoints"));
    if (c) c.set_int(STR("Amount"), amount).set_string(STR("DebugReason"), STR("E33Coop")).invoke();
    return static_cast<bool>(c);
}

namespace {

bool recover(UObject* stats, double amount, UObject* source)   // stops at the hero's maximum; source: the healer's stats
{
    ue::Call c(stats, STR("RecoverHP"));
    if (c) c.set_double(STR("RecoveryAmount"), amount).set_object(STR("SourceCharacter"), source).set_bool(STR("PlayVFX"), true).set_string(STR("DebugReason"), STR("E33Coop")).invoke();
    return static_cast<bool>(c);
}

// A new number of stacks by the game's own way, which also updates the number shown. Whether that takes the new number or the difference isn't
// documented: both are handled, and what is still wrong then is set directly. "how": what it took (new, difference or field), for the log.
const char* set_stacks(const game::Buff& b, int want)
{
    auto now = [&] { return static_cast<int>(ue::get_int(b.instance, STR("StackCount"))); };
    auto change = [&](int v) { ue::Call c(b.instance, STR("ChangeStackCount")); if (c) c.set_first_int(v), c.invoke(); };
    change(want);
    if (now() == want) return "new";
    if (now() == b.stacks + want) change(-b.stacks);
    if (now() == want) return "difference";
    ue::set_int(b.instance, STR("StackCount"), want);
    return "field";
}

std::wstring class_path(UObject* o)
{
    const std::string full = o ? ue::full_name(o->GetClassPrivate()) : std::string();   // "BlueprintGeneratedClass /Game/…"
    const auto sp = full.find(' ');
    return sp == std::string::npos ? std::wstring{} : ue::from_utf8(full.substr(sp + 1));
}

std::string shown(UObject* hero) { const std::string n = game::hardcoded_name(hero); return n == "Frey" ? "Gustave" : n; }   // the game's inner name

// ---- Lumière Assault

void crit_shield()
{
    const uint16_t n = g.crits++;
    const double u = draw("crit_shield", n);
    UObject* ally = game::find_unit(true, random_ally(team(), g.actor, u));
    UObject* st = game::stats(ally);
    const int64_t before = ue::get_int(st, STR("CurrentShieldPoints"), -1);
    const bool ok = ally && add_shield(st, 1);
    log().write("hs_shield", JsonObj().add("crit", static_cast<int>(n)).add("ally", game::char_class(ally)).add("before", before)
                                 .add("after", ue::get_int(st, STR("CurrentShieldPoints"), -1)).add("ok", ok), turn());
}

// ---- Overcharge

void light_stain(UObject* hero)
{
    UObject* c = component(hero, "StainHolder");
    const auto before = stains(hero);
    ue::Call add(c, STR("CreateStainByType"));
    if (add) add.set_int(STR("StainType"), Light).set_bool(STR("PlayAnim"), true).set_int(STR("Reason"), 0).invoke();
    const auto after = stains(hero);
    const bool ok = std::count(after.begin(), after.end(), static_cast<int>(Light)) > std::count(before.begin(), before.end(), static_cast<int>(Light))
                    || (!after.empty() && after != before && after.front() == Light);   // four already: the oldest one leaves
    log().write("hs_break_gift", JsonObj().add("hero", "Lune").add("before", text(before)).add("after", text(after)).add("ok", ok), turn());
}

void virtuose(UObject* hero, const char* event = "hs_break_gift")
{
    UObject* c = component(hero, "StanceMechanic");
    const int64_t before = ue::get_int(c, STR("CurrentStance"), -1);
    ue::Call sw(c, STR("SwitchStance"));
    if (sw && before != Virtuose) sw.set_int(STR("Stance"), Virtuose).set_bool(STR("ResetToNoStanceIfSameStance"), false).set_bool(STR("ShouldPlayVFX"), true).invoke();
    const int64_t after = ue::get_int(c, STR("CurrentStance"), -1);
    std::string buff;
    for (const auto& b : game::buffs(game::stats(hero))) if (b.cls.find("_Stance_") != std::string::npos) buff += (buff.empty() ? "" : " ") + b.cls;
    log().write(event, JsonObj().add("hero", "Maelle").add("before", before).add("after", after).add("buff", buff).add("ok", after == Virtuose), turn());
}

bool in_twilight(UObject* hero);

void held_card_for(UObject* hero)
{
    if (in_twilight(hero)) { log().write("hs_break_no_card", JsonObj().add("hero", "Sciel").add("why", "Twilight"), turn()); ui::toast("twilight_no_card", {}, 3); return; }
    if (g.card_gap) {
        ++g.cards_owed;
        log().write("hs_card_owed", JsonObj().add("hero", "Sciel").add("owed", g.cards_owed), turn());
        ui::toast("card_owed", {}, 3);
        return;
    }
    UObject* st = game::stats(hero);
    UObject* c = component(hero, "UniqueMechanic_Foretell");
    const int sun = cards(st, kSun), moon = cards(st, kMoon);
    const std::string want(held_card(sun, moon));
    std::string info;
    game::add_card(c, want, info);
    const int sun2 = cards(st, kSun), moon2 = cards(st, kMoon);
    log().write("hs_break_gift", JsonObj().add("hero", "Sciel").add("want", want).add("how", info)
                                     .add("sun", sun).add("moon", moon).add("sun_after", sun2).add("moon_after", moon2)
                                     .add("ok", want == "Sun" ? sun2 > sun : moon2 > moon), turn());
}

void overcharge_break(UObject* enemy)
{
    if (g.broke) return;
    g.broke = true;
    log().write("hs_break", JsonObj().add("enemy", game::char_class(enemy)).add("spot", game::spot(enemy)), turn());
    game::ModCall mod;
    for (UObject* h : game::players()) {
        if (game::is_dead_fast(h) || game::spot(h) == g.actor) continue;
        if (is(h, "Lune")) light_stain(h);
        else if (is(h, "Maelle")) virtuose(h);
        else if (is(h, "Sciel")) held_card_for(h);
    }
}

// One of the game's own statuses that don't add up. "greater": what a picto turns it into; the game then refuses the plain one.
int status_turns(UObject* stats, const char* cls, const char* greater, int enough)
{
    int turns = 0;
    for (const auto& b : game::buffs(stats)) if (b.cls == cls || b.cls == greater) turns = std::max(turns, b.permanent ? enough : b.turns);
    return turns;
}

void give_status(UObject* st, const char* cls, const char* greater, int turns, const char* event)
{
    game::ModCall mod;
    const int before = status_turns(st, cls, greater, turns);
    std::string err;
    if (before < turns) {   // starts again, not stronger; a longer one stays
        for (const auto& b : game::buffs(st))
            if ((b.cls == cls || b.cls == greater) && !b.permanent) ue::set_int(b.instance, STR("TurnDuration"), turns);
        game::find_status_classes();
        if (before == 0) game::add_buff(st, cls, 1, turns, false, err, game::stats(game::find_unit(true, g.actor)), nullptr, true);
    }
    const int after = status_turns(st, cls, greater, turns);
    UObject* who = ue::component_owner(st);
    log().write(event, JsonObj().add(game::is_player(who) ? "ally" : "enemy", game::char_class(who)).add("spot", game::spot(who)).add("before", before).add("after", after).add("ok", after >= turns).add("err", err), turn());
}

// ---- Immolation, Wildfire

bool marks(std::string_view skill) { return skill == kImmolation || skill == kWildfire; }

void mark_burning()
{
    if (!marks(g.skill) || !g.stain_effect) return;
    for (UObject* st : g.hit)
        if (g.marked.insert(st).second) log().write("hs_mark", JsonObj().add("enemy", game::char_class(ue::component_owner(st))).add("spot", game::spot(ue::component_owner(st))), turn());
}

double roll_to_beat(UObject* damages)
{
    ue::Call c(damages, STR("GetCriticalRollToBeat"));
    return c && c.invoke() ? c.out_double(STR("Value"), -1) : -1;
}

void more_crit(UObject* damages, UObject* attacker, double points, const char* event)
{
    game::ModCall mod;
    const double had = ue::get_double(damages, STR("ExtraCriticalHitChance")), before = roll_to_beat(damages);
    ue::set_double(damages, STR("ExtraCriticalHitChance"), had + points / 100);   // it counts from 0 to 1, the roll itself to 100
    log().write(event, JsonObj().add("by", game::char_class(attacker)).add("on", game::spot(ue::component_owner(ue::get_object(damages, STR("TargetCharacter")))))
                           .add("beat_before", before).add("beat", roll_to_beat(damages)), turn());
}

void before_crit_roll(UObject* damages)
{
    pictos::before_crit_roll(damages);
    if (!on()) return;
    const bool sure = std::find(g_sure_crits.begin(), g_sure_crits.end(), g.skill) != g_sure_crits.end() && g.sure < 3 && g.adding < 2;   // a critical hit of these skills brings one more hit: never without end
    if (g.marked.empty() && g.exposed.empty() && !sure) return;
    UObject* target = ue::get_object(damages, STR("TargetCharacter"));
    UObject* attacker = ue::component_owner(ue::get_object(damages, STR("SourceCharacter")));
    if (!attacker || !game::is_player(attacker)) return;
    if (const auto it = g.marked.find(target); it != g.marked.end()) {
        if (burning(target)) more_crit(damages, attacker, kCritPoints, "hs_crit");
        else g.marked.erase(it);
    }
    if (const auto it = g.exposed.find(target); it != g.exposed.end() && game::spot(attacker) != it->second) more_crit(damages, attacker, 100, "hs_next_crit");
    if (sure && !game::is_player(ue::component_owner(target))) { ++g.sure; more_crit(damages, attacker, 100, "hs_sure_crit"); }
}

// ---- Rockslide

void give_defenseless(UObject* st)
{
    UObject* e = ue::component_owner(st);
    if (g.weakened || !e || game::is_dead_fast(e)) return;
    g.weakened = true;
    give_status(st, kDefenseless, kGreaterDefenseless, kDefenselessTurns, "hs_defenseless");
}

// ---- Thunderfall, Electrify

void give_ap(int amount)
{
    std::string before, after;
    for (UObject* h : game::players()) {
        if (game::is_dead_fast(h)) continue;
        UObject* st = game::stats(h);
        auto note = [&](std::string& to) { to += (to.empty() ? "" : " ") + std::to_string(game::spot(h)) + ":" + std::to_string(ap_of(st)); };
        note(before);
        gain_ap(st, amount);
        note(after);
    }
    log().write(amount == 1 ? "hs_ap" : "hs_full_ap", JsonObj().add("before", before).add("after", after), turn());
}

// ---- Ice Lance

void taunt_end(const char* why)
{
    if (g.taunter < 0) return;
    g.taunter = -1;
    log().write("hs_taunt", JsonObj().add("on", false).add("why", why), turn());
    ui::toast("taunt_end", {}, 3);
}

void taunt_start()
{
    const int owner = coop::detail::owner_of_spot(g.actor), to = taunt_target(team(), owner, g.actor);
    log().write("hs_taunt", JsonObj().add("on", to >= 0).add("by", g.actor).add("owner", owner).add("to", to), turn());
    if (to < 0) return;
    g.taunter = g.actor;
    g.taunt_owner = owner;
    g.taunt_to = to;
    ui::toast("taunt_start", {shown(game::find_unit(true, to))}, 5);
}

// Onto the hero whose skill it is. The newest taunt counts.
void taunt_self()
{
    g.taunter = g.taunt_to = g.actor;
    g.taunt_owner = coop::detail::owner_of_spot(g.actor);
    log().write("hs_taunt", JsonObj().add("on", true).add("by", g.actor).add("owner", g.taunt_owner).add("to", g.actor), turn());
    ui::toast("taunt_start", {shown(game::find_unit(true, g.actor))}, 5);
}

// Gustave's Powerful, at the end of his turn, before the game takes one turn off his own statuses.
void powerful_for_all()
{
    for (UObject* h : game::players())
        if (!game::is_dead_fast(h)) give_status(game::stats(h), kPowerfulStatus, kGreaterPowerful, kPowerfulTurns, "hs_powerful");
    taunt_self();
}

void retarget(HookCtx& ctx, UFunction* f, const wchar_t* out, const char* name)
{
    if (!on() || g.taunter < 0 || !coop::s.enemy_turn) return;
    UObject* natural = ue::read_out_object(ctx, f, out);
    if (!natural || !game::is_player(natural)) return;
    std::string frames;
    FFrame* fr = ctx.TheStack.PreviousFrame();
    for (int i = 0; fr && i < 6; ++i) {   // a hero's own effect that picks an ally during the enemy's turn stays as it is
        UObject* o = fr->Object();
        if (o && ue::is_a(o, STR("BP_jRPG_Character_Battle_Base_C")) && game::is_player(o)) return;
        frames += (frames.empty() ? "" : " ") + game::char_class(o) + ":" + ue::short_name(fr->Node());
        FFrame* prev = fr->PreviousFrame();
        if (prev == fr) break;
        fr = prev;
    }
    // Decided only here, where both PCs do the same thing at the same moment of the fight.
    const int spot = keep_target(team(), g.taunt_to, g.taunt_owner, g.taunter);
    UObject* to = game::find_unit(true, spot);
    if (to && spot != g.taunt_to) {
        log().write("hs_taunt_moved", JsonObj().add("from", g.taunt_to).add("to", spot), turn());
        g.taunt_to = spot;
        ui::toast("taunt_start", {shown(to)}, 5);
    }
    if (to) ue::write_out_object(ctx, f, out, to);
    log().write("hs_target", JsonObj().add("fn", name).add("enemy", game::char_class(game::current_character())).add("wanted", game::spot(natural)).add("now", to ? game::spot(to) : game::spot(natural))
                                 .add("from", frames), turn());
}

// ---- Thermal Transfer

int burn_stacks(UObject* stats)
{
    int n = 0;
    for (const auto& b : game::buffs(stats)) if (b.cls == kBurn) n += b.stacks;
    return n;
}

// What all its Burn takes at once at the start of its turn, by the game's own sum (kept in one "aggregator" for all of them). Only for the log.
double burn_damage(UObject* stats)
{
    for (const auto& b : game::buffs(stats)) {
        if (b.cls != kBurn) continue;
        ue::Call c(ue::get_object(b.instance, STR("AggregatorBuffInstance")), STR("Compute Burn Damage Total"));
        return c && c.invoke() ? c.out_double(STR("TotalDamage")) : -1;
    }
    return 0;
}

void double_burn(UObject* stats)
{
    if (g.doubled) return;
    g.doubled = true;
    game::ModCall mod;
    const int before = burn_stacks(stats);
    const double damage = burn_damage(stats);
    std::string how;
    for (const auto& b : game::buffs(stats))   // each Burn keeps its own length
        if (b.cls == kBurn && b.stacks > 0) how = set_stacks(b, 2 * b.stacks);
    const int after = burn_stacks(stats);
    log().write("hs_burn", JsonObj().add("damage_before", damage).add("damage_after", burn_damage(stats)).add("enemy", game::char_class(ue::component_owner(stats))).add("before", before).add("after", after).add("how", how).add("ok", after == 2 * before), turn());
}

// ---- Earth Rising

void give_shell(UObject* ally)
{
    if (!ally) { log().write("hs_shell", JsonObj().add("ok", false).add("err", "no ally"), turn()); return; }
    give_status(game::stats(ally), kShell, kGreaterShell, kShellTurns, "hs_shell");
}

void ally_shell()
{
    const double u = draw("shell");
    give_shell(game::find_unit(true, random_ally(team(), g.actor, u)));
}

// ---- Healing Light

const game::Buff* find(const std::vector<game::Buff>& all, const std::string& cls)
{
    for (const auto& b : all) if (b.cls == cls) return &b;
    return nullptr;
}

void give_regen(UObject* stats)
{
    game::find_status_classes();
    JsonObj o;
    o.add("unit", game::char_class(ue::component_owner(stats)));
    const auto before = game::buffs(stats);
    if (const auto* b = find(before, kRegen)) {   // starts again, not stronger
        if (!b->permanent && b->turns < kRegenTurns) ue::set_int(b->instance, STR("TurnDuration"), kRegenTurns);
        log().write("hs_regen", o.add("had_turns", b->turns).add("ok", true), turn());
        return;
    }
    std::string err;
    const bool ok = game::add_buff(stats, kRegen, 1, kRegenTurns, false, err, game::stats(game::find_unit(true, g.actor)));
    log().write("hs_regen", o.add("turns", kRegenTurns).add("ok", ok).add("err", err), turn());
}

std::map<UObject*, double> g_hp;   // health before a heal

void ally_regen();
void heal_others(double share, const char* why);

void after_heal(UObject* stats, double amount, int64_t reason)
{
    UObject* hero = ue::component_owner(stats);
    if (!hero || !game::is_player(hero)) return;
    const double now = ue::get_double(stats, STR("CurrentHP"));
    if (const auto all = game::buffs(stats); const auto* b = find(all, kRegen))
        log().write("hs_regen_heal", JsonObj().add("unit", game::char_class(hero)).add("amount", amount).add("reason", reason).add("before", g_hp[stats]).add("after", now)
                                             .add("max", game::max_hp(hero)).add("turns", b->turns), turn());
    if (!g.sharing && game::spot(hero) == g.actor) {
        if (g.skill == kRecovery) ally_regen();
        if (g.skill == kFromFire && g.on_fire && amount > 0) heal_others(amount / std::max(1.0, game::max_hp(hero)), "with his");
    }
    if (g.skill != kHealingLight || !g.stain_effect || g.healed || std::find(g.targets.begin(), g.targets.end(), stats) == g.targets.end()) return;
    g.healed = true;
    game::ModCall mod;
    give_regen(stats);
}

// ---- Recovery

void ally_regen()
{
    if (g.healed) return;
    g.healed = true;
    const double u = draw("regen");
    UObject* ally = game::find_unit(true, random_ally(team(), g.actor, u));
    if (!ally) { log().write("hs_regen", JsonObj().add("ok", false).add("err", "no ally"), turn()); return; }
    game::ModCall mod;
    give_regen(game::stats(ally));
}

// ---- From Fire

void heal_others(double share, const char* why)
{
    g.shared = g.sharing = true;
    game::ModCall mod;
    UObject* gustave = game::stats(game::find_unit(true, g.actor));
    for (UObject* h : game::players()) {
        if (game::is_dead_fast(h) || game::spot(h) == g.actor) continue;
        UObject* st = game::stats(h);
        const double max = game::max_hp(h), before = ue::get_double(st, STR("CurrentHP")), amount = share * max;
        const bool ok = recover(st, amount, gustave);
        const double after = ue::get_double(st, STR("CurrentHP"));
        log().write("hs_team_heal", JsonObj().add("ally", game::char_class(h)).add("spot", game::spot(h)).add("amount", amount).add("before", before).add("after", after).add("max", max).add("why", why)
                                         .add("ok", ok && after >= std::min(max, before + amount) - 1), turn());
    }
    g.sharing = false;
}

// ---- Marking Shot, Strike Storm

void one_ap(UObject* hero, const char* event)
{
    UObject* st = game::stats(hero);
    if (!hero) { log().write(event, JsonObj().add("ok", false).add("err", "no ally"), turn()); return; }
    const int64_t before = ap_of(st);
    const bool ok = gain_ap(st, 1);
    log().write(event, JsonObj().add("ally", game::char_class(hero)).add("spot", game::spot(hero)).add("before", before).add("after", ap_of(st)).add("ok", ok), turn());
}

void crit_ap()
{
    const uint16_t n = g.crits++;
    const double u = draw("crit_ap", n);
    one_ap(game::find_unit(true, random_ally(team(), g.actor, u)), "hs_crit_ap");
}

void mark_hit(UObject* enemy, UObject* attacker)
{
    const auto it = g.shot.find(enemy);
    if (it == g.shot.end() || !attacker || !game::is_player(attacker)) return;
    const int by = it->second;
    if (game::spot(attacker) == by) {   // Gustave himself
        if (!has_mark(enemy)) g.shot.erase(it);
        return;
    }
    g.shot.erase(it);
    game::ModCall mod;
    one_ap(attacker, "hs_mark_ap");
    UObject* gustave = game::find_unit(true, by);
    if (!gustave || game::is_dead_fast(gustave)) return;
    UObject* c = component(gustave, "UniqueMechanic_Charge");
    const int64_t before = ue::get_int(c, STR("ChargeCount"), -1), max = ue::get_int(c, STR("MaxChargeCount"), -1);
    ue::Call add(c, STR("AddCharge"));
    if (add && before < max) add.invoke();
    const int64_t after = ue::get_int(c, STR("ChargeCount"), -1);
    log().write("hs_mark_charge", JsonObj().add("spot", by).add("before", before).add("after", after).add("of", max).add("ok", after >= 0 && after == std::min(max, before + 1)), turn());
}

// What Gustave's skills give once they are over.
void gustave_turn_end()
{
    if (g.skill == kPowerful) powerful_for_all();
    if (g.skill == kRecovery) ally_regen();   // if the game had nothing to heal
    if (g.skill == kFromFire && g.on_fire && !g.shared) heal_others(kFromFireHeal, "no heal seen");
    if (g.skill == kMarkingShot)
        for (UObject* st : g.hit) {
            const bool marked = has_mark(st);
            if (marked) g.shot[st] = g.actor;
            log().write("hs_shot", JsonObj().add("enemy", game::char_class(ue::component_owner(st))).add("spot", game::spot(ue::component_owner(st))).add("ok", marked), turn());
        }
}

// ---- Rebirth

void rebirth_gift()
{
    UObject* hero = ue::component_owner(g.risen);
    if (!hero || game::is_dead_fast(hero)) return;
    log().write("hs_rebirth", JsonObj().add("ally", game::char_class(hero)).add("spot", game::spot(hero)).add("hp", ue::get_double(g.risen, STR("CurrentHP"))), turn());
    {
        game::ModCall mod;
        give_regen(g.risen);
    }
    give_shell(hero);
    give_status(g.risen, kRush, kGreaterRush, kRushTurns, "hs_rush");
    g.risen = nullptr;
}

// ---- Mayhem

void give_stun(UObject* e)
{
    if (!e || game::is_dead_fast(e)) return;
    game::ModCall mod;
    game::find_status_classes();
    UObject* st = game::stats(e);
    const bool had = stunned(st);
    std::string err;
    if (!had) game::add_buff(st, kStun, 1, 1, false, err, game::stats(game::find_unit(true, g.actor)), nullptr, true);
    log().write("hs_stun", JsonObj().add("enemy", game::char_class(e)).add("spot", game::spot(e)).add("had", had).add("ok", stunned(st)).add("is_stun", ue::get_bool(st, STR("IsStun"))).add("err", err), turn());
}

void play_again()
{
    game::ModCall mod;
    ue::Call again(game::stats(game::find_unit(true, g.actor)), STR("Force Play Again"));   // the game's own second turn
    if (again) again.set_bool(STR("ShouldPlayTooltip"), true).set_bool(STR("PreventChainedPlayAgain"), false).invoke();
    log().write("hs_second_turn", JsonObj().add("ok", again && again.out_bool(STR("HasAppliedForcePlayAgain"))).add("found", static_cast<bool>(again)), turn());
}

void mayhem_ice()
{
    game::ModCall mod;
    for (UObject* e : game::enemies()) give_stun(e);
    play_again();
}

void mayhem_burn(UObject* stats)
{
    UObject* enemy = ue::component_owner(stats);
    if (g.burned || !enemy || game::is_dead_fast(enemy)) return;
    g.burned = true;
    game::ModCall mod;
    game::find_status_classes();
    const int before = burn_stacks(stats);
    std::string err;
    game::add_buff(stats, kBurn, kMayhemBurn, kMayhemBurnTurns, false, err, game::stats(game::find_unit(true, g.actor)), nullptr, true);   // one status with 100 stacks, not 100 statuses
    const int after = burn_stacks(stats);   // the picto that doubles Burn may add more
    log().write("hs_mayhem_burn", JsonObj().add("damage_after", burn_damage(stats)).add("enemy", game::char_class(enemy)).add("before", before).add("after", after).add("ok", after >= before + kMayhemBurn).add("err", err), turn());
}

void mayhem_damage(UObject* builder, int to, double times)
{
    const double had = ue::get_double(builder, STR("FinalDamageMultiplier"));
    const int64_t element = ue::get_int(builder, STR("AttackElement"));
    const bool done = builder == g.changed && std::abs(had - g.mult) < 1e-6;   // the game may use one for all its hits: raised only once
    if (had > 0 && !done) ue::set_double(builder, STR("FinalDamageMultiplier"), had * times);
    g.changed = builder;
    g.mult = ue::get_double(builder, STR("FinalDamageMultiplier"));
    if (element != to) ue::set_int(builder, STR("AttackElement"), to);
    log().write("hs_mayhem_hit", JsonObj().add("again", done).add("mult_before", done ? had / times : had).add("mult", ue::get_double(builder, STR("FinalDamageMultiplier"))).add("element_before", element).add("element", ue::get_int(builder, STR("AttackElement")))
                                     .add("power", ue::get_double(builder, STR("AttackPowerMultiplier"))), turn());
}

void mayhem_lightning()
{
    g.hits = mayhem_hits(draw("mayhem"));
    game::ModCall mod;
    give_ap(99);
}

double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// The next added hit. They come one by one so that they can be seen, but always in the same order between the game's own hits (those wait for
// them, see the hook), so that both PCs roll their critical hits in the same order.
void mayhem_next_hit()
{
    const int kind = g.to_come.front();
    g.to_come.pop_front();
    UObject* enemy = ue::component_owner(g.target);
    if (!enemy || game::is_dead_fast(enemy)) { g.to_come.clear(); return; }
    UObject* builder = ue::find_object(g.builder.c_str());
    ue::Call c(builder, STR("DealDamages"));
    const double before = ue::get_double(g.target, STR("CurrentHP"));
    if (c) {
        g.adding = kind;
        c.invoke();
        g.adding = 0;
    }
    UObject* damages = c ? c.out_object(STR("BattleDamages")) : nullptr;
    const bool hit = damages && c.out_bool(STR("HasHit")), critical = hit && ue::get_bool(damages, STR("IsCriticalHit"));
    if (UObject* skill = hit ? builder->GetOuterPrivate() : nullptr) {   // the skill's own flash; "adding" keeps the hooks out of it
        ue::Call flash(skill, STR("FX_ImpactThunder"));
        g.adding = kind;
        if (flash) flash.invoke();
        g.adding = 0;
    }
    if (hit) { ++g.landed; ++(kind == 1 ? g.planned : g.bonus); }
    if (critical && kind == 1) { ++g.brought_two; g.to_come.insert(g.to_come.end(), 2, 2); }   // the ones a critical hit brought bring no others
    log().write("hs_mayhem_added", JsonObj().add("kind", kind).add("found", builder != nullptr).add("hit", hit).add("critical", critical).add("before", before).add("after", ue::get_double(g.target, STR("CurrentHP"))), turn());
}

void mayhem_all_hits() { while (!g.to_come.empty()) mayhem_next_hit(); }

void mayhem_more_hits(UObject* builder, bool critical)
{
    ++g.landed;
    const std::string full = ue::full_name(builder);   // "Class /Game/…"
    g.builder = ue::from_utf8(full.substr(full.find(' ') + 1));
    g.to_come.insert(g.to_come.end(), static_cast<size_t>(mayhem_added(g.hits, g.own_hits)), 1);
    if (critical) { ++g.brought_two; g.to_come.insert(g.to_come.end(), 2, 2); }
    g.next_hit = seconds() + kMayhemGap;
}

void mayhem_earth()
{
    game::ModCall mod;
    for (UObject* h : game::players()) {
        if (game::is_dead_fast(h)) continue;
        const bool lune = game::spot(h) == g.actor;
        const int amount = lune ? kMayhemOwnShields : kMayhemAllyShields;
        UObject* st = game::stats(h);
        const int64_t before = ue::get_int(st, STR("CurrentShieldPoints"), -1);
        add_shield(st, amount);
        const int64_t after = ue::get_int(st, STR("CurrentShieldPoints"), -1);
        log().write("hs_mayhem_shield", JsonObj().add("hero", game::char_class(h)).add("before", before).add("after", after).add("ok", after == before + amount), turn());
        if (!lune) give_shell(h);
    }
}

void mayhem_light()
{
    game::ModCall mod;
    UObject* lune = game::stats(game::find_unit(true, g.actor));
    for (UObject* h : game::players()) {
        UObject* st = game::stats(h);
        const double max = game::max_hp(h), before = ue::get_double(st, STR("CurrentHP"));
        const bool down = game::is_dead_fast(h);
        bool found = false;
        if (down) {   // the source is the stats component: with the character itself the game crashes (2026-12-29)
            ue::Call c(st, STR("Resurrect"));
            found = static_cast<bool>(c);
            if (c) c.set_double(STR("HP Amount"), max).set_object(STR("SourceCharacter"), lune).invoke();
            g.raised.insert(game::spot(h));   // the game may do it a moment later: looked at when the next turn starts
        } else if (before < max) {
            found = recover(st, max - before, lune);
        } else found = true;
        const double after = ue::get_double(st, STR("CurrentHP"));
        log().write("hs_mayhem_heal", JsonObj().add("hero", game::char_class(h)).add("was_down", down).add("down", game::is_dead_fast(h)).add("before", before).add("after", after).add("max", max)
                                          .add("ok", found && (down || after >= max - 1)), turn());
    }
}

// At the first hit. Mayhem takes all Stains, but one by one, each just before its hit (build 72 logs), so what it is follows from the ones it started with.
void mayhem_begin(UObject* hero)
{
    if (g.mayhem || g.own_hits > 1) return;
    g.mayhem = mayhem_element(g.stains_at_start);
    if (!g.mayhem) return;
    log().write("hs_mayhem", JsonObj().add("element", g.mayhem).add("before", text(g.stains_at_start)).add("now", text(stains(hero))), turn());
    if (g.mayhem == Lightning) mayhem_lightning();
    if (g.mayhem == Earth) mayhem_earth();
    if (g.mayhem == Light) mayhem_light();
}

// With the last hit (or at the end of the turn, if there were fewer): a Stun before that could keep the skill itself from breaking the enemy.
void mayhem_finish()
{
    if (!g.mayhem || g.finished) return;
    g.finished = true;
    if (g.mayhem == Ice) mayhem_ice();
    if (g.mayhem == Light && g.target) give_stun(ue::component_owner(g.target));
}

void mayhem_turn_end()
{
    if (g.skill != kMayhem || !g.mayhem) return;
    mayhem_all_hits();
    mayhem_finish();
    if (g.mayhem == Lightning) {
        const bool down = !g.target || game::is_dead_fast(ue::component_owner(g.target));
        log().write("hs_mayhem_hits", JsonObj().add("of", g.hits).add("own", g.own_hits).add("added", g.planned).add("crits", g.brought_two).add("bonus", g.bonus).add("landed", g.landed).add("enemy_down", down)
                                          .add("ok", down || (g.own_hits + g.planned == g.hits && g.bonus == 2 * g.brought_two)), turn());
    }
    g.mayhem = 0;
}

// ---- Maelle

int stance_of(UObject* hero) { return static_cast<int>(ue::get_int(component(hero, "StanceMechanic"), STR("CurrentStance"), 0)); }

UObject* maelle()
{
    for (UObject* h : game::players()) if (is(h, "Maelle")) return h;
    return nullptr;
}

std::string frames_of(HookCtx& ctx, int most = 10)
{
    std::string out;
    FFrame* fr = ctx.TheStack.PreviousFrame();
    for (int i = 0; fr && i < most; ++i) {
        out += (out.empty() ? "" : " ") + game::char_class(fr->Object()) + ":" + ue::short_name(fr->Node());
        FFrame* prev = fr->PreviousFrame();
        if (prev == fr) break;
        fr = prev;
    }
    return out;
}

void add_shields(UObject* hero, int amount, const char* event)
{
    game::ModCall mod;
    UObject* st = game::stats(hero);
    const int64_t before = ue::get_int(st, STR("CurrentShieldPoints"), -1);
    add_shield(st, amount);
    const int64_t after = ue::get_int(st, STR("CurrentShieldPoints"), -1);
    log().write(event, JsonObj().add("hero", game::char_class(hero)).add("spot", game::spot(hero)).add("before", before).add("after", after).add("ok", hero && after == before + amount), turn());
}

void add_burn(UObject* stats, int stacks, int turns, UObject* by, const char* event)
{
    UObject* enemy = ue::component_owner(stats);
    if (!enemy || game::is_dead_fast(enemy)) return;
    game::ModCall mod;
    game::find_status_classes();
    const int before = burn_stacks(stats);
    std::string err;
    game::add_buff(stats, kBurn, stacks, turns, false, err, game::stats(by), nullptr, true);
    const int after = burn_stacks(stats);
    log().write(event, JsonObj().add("enemy", game::char_class(enemy)).add("spot", game::spot(enemy)).add("before", before).add("after", after).add("ok", after >= before + stacks).add("err", err), turn());
}

// The ally whose place Maelle took for this hit (Égide). The game keeps it on Maelle; else it is the hero whose own hit led here.
UObject* covered_ally(HookCtx& ctx, UObject* hero)
{
    UObject* ally = ue::component_owner(ue::get_object(ctx.Context, STR("CurrentInterceptedCharacter")));
    if (ally && ally != hero && game::is_player(ally)) return ally;
    FFrame* fr = ctx.TheStack.PreviousFrame();
    for (int i = 0; fr && i < 10; ++i) {
        UObject* o = fr->Object();
        if (o && o != ctx.Context && ue::short_name(fr->Node()).find("ReceiveDamage") != std::string::npos)
            if (UObject* who = ue::component_owner(o); who && who != hero && game::is_player(who)) return who;
        FFrame* prev = fr->PreviousFrame();
        if (prev == fr) break;
        fr = prev;
    }
    return nullptr;
}

void ally_heal(UObject* ally, UObject* by, double share, const char* event)
{
    if (game::is_dead_fast(ally)) return;
    const bool was = g.sharing;
    g.sharing = true;   // not a heal of the skill that is running
    {
        game::ModCall mod;
        UObject* st = game::stats(ally);
        const double max = game::max_hp(ally), before = ue::get_double(st, STR("CurrentHP")), amount = share * max;
        const bool ok = recover(st, amount, game::stats(by));
        const double after = ue::get_double(st, STR("CurrentHP"));
        log().write(event, JsonObj().add("ally", game::char_class(ally)).add("spot", game::spot(ally)).add("amount", amount).add("before", before).add("after", after).add("max", max)
                                         .add("ok", ok && after >= std::min(max, before + amount) - 1), turn());
    }
    g.sharing = was;
}

// An enemy's hit on Maelle, after the game has decided. The result is the same on both PCs, whichever of them plays Maelle (coop_defense.cpp).
void maelle_defends(HookCtx& ctx, UFunction* f)
{
    UObject* hero = ue::component_owner(ctx.Context);
    if (!hero || !game::is_player(hero) || !is(hero, "Maelle")) return;
    UObject* from = game::damage_source_character(ue::read_param_object(ctx, f, STR("DamageBuilder")));
    UObject* enemy = ue::component_owner(from);
    if (!enemy || game::is_player(enemy)) return;
    if (ue::read_out_bool(ctx, f, STR("ParrySuccess")).value_or(false)) {
        g.parry_stance = stance_of(hero);
        ++g.parried;
        if (g.parry_stance == Virtuose) g.parries = std::min(kMaxParries, g.parries + 1);
        UObject* ally = covered_ally(ctx, hero);
        log().write("hs_parry", JsonObj().add("stance", g.parry_stance).add("parries", g.parries).add("for", ally ? game::spot(ally) : -1), turn());
        if (g.parry_stance == Offensive) add_burn(from, kParryBurn, kParryBurnTurns, hero, "hs_parry_burn");
        if (ally) ally_heal(ally, hero, kEgideHeal, "hs_egide_heal");
        return;
    }
    if (g.parries == 0 || ue::read_out_bool(ctx, f, STR("DodgeSuccess")).value_or(false) || !ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false)) return;
    UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
    if (!damages || ue::get_bool(damages, STR("IsAbsorbedByShield")) || from_burn(ctx)) return;
    log().write("hs_parry_lost", JsonObj().add("parries", g.parries).add("reason", ue::get_int(damages, STR("DamageReason"))), turn());
    g.parries = 0;
}

// Maelle's counter begins: the game starts one only when every hit was parried.
void maelle_counters(UObject* hero)
{
    if (g.countered || g.parried == 0 || g.parry_stance != Defensive) return;
    g.countered = true;
    const double u = draw("counter_shield");
    if (UObject* ally = game::find_unit(true, random_ally(team(), game::spot(hero), u))) add_shields(ally, 1, "hs_counter_shield");
}

bool every_enemy_burns_marked()
{
    int n = 0;
    for (UObject* e : game::enemies()) {
        if (game::is_dead_fast(e)) continue;
        if (!burning(game::stats(e)) || !has_mark(game::stats(e))) return false;
        ++n;
    }
    return n > 0;
}

bool burned_by_ally(UObject* stats, UObject* hero)
{
    for (const auto& b : game::buffs(stats)) {
        if (b.cls != kBurn) continue;
        UObject* by = ue::component_owner(ue::get_object(b.instance, STR("SourceCharacterStats")));
        if (by && by != hero && game::is_player(by)) return true;
    }
    return false;
}

bool one_of_maelles(std::string_view skill)
{
    return parry_cost(skill) || skill == kOffensiveSwitch || skill == kSpark || skill == kSwiftStride;
}

// Just before the first hit of one of these skills.
void maelle_strikes(UObject* stats, UObject* builder, UObject* hero)
{
    g.struck = true;
    g.on_fire = burning(stats);
    g.ally_fire = burned_by_ally(stats, hero);
    const bool marked = has_mark(stats);
    const int had = g.parries;
    const bool spend = spends_parries(g.skill, g.stance, had, marked);
    if (parry_cost(g.skill))
        log().write("hs_parry_skill", JsonObj().add("skill", g.skill).add("stance", g.stance).add("parries", had).add("marked", marked).add("spent", spend ? parry_cost(g.skill) : 0), turn());
    if (!spend) return;
    g.parries -= parry_cost(g.skill);
    g.cashed = true;
    if (g.skill == kFleuretFury) { add_shields(hero, kFleuretShields, "hs_fleuret_shields"); return; }
    const double before = ue::get_double(builder, STR("FinalDamageMultiplier")), times = parry_damage(g.skill);
    if (before > 0) ue::set_double(builder, STR("FinalDamageMultiplier"), before * times);
    log().write("hs_parry_damage", JsonObj().add("mult_before", before).add("mult", ue::get_double(builder, STR("FinalDamageMultiplier"))).add("times", times).add("ok", before > 0), turn());
    if (g.skill == kMomentumStrike) g.curse = true;
    if (g.skill == kPayback && !stunned(stats)) {   // with a full bar the skill's own Break does the rest
        const int64_t max = ue::get_int(stats, STR("StunBreakBarMax"));
        if (max > 0) { ue::set_int(stats, STR("StunBreakBarCurrent"), max); g.sure_break = stats; }
        log().write("hs_payback_bar", JsonObj().add("max", max).add("ok", max > 0), turn());
    }
}

void maelle_hit(UObject* stats, UObject* hero)
{
    if (g.skill == kOffensiveSwitch) {
        g.exposed[stats] = g.actor;
        log().write("hs_exposed", JsonObj().add("enemy", game::char_class(ue::component_owner(stats))).add("spot", game::spot(ue::component_owner(stats))), turn());
    }
    if (g.skill == kSpark && g.on_fire) {
        g.on_fire = false;   // once
        std::vector<Hero> others;
        for (UObject* e : game::enemies()) others.push_back({game::spot(e), 0, !game::is_dead_fast(e), 0});
        const double u = draw("spark");
        const int to = random_ally(others, game::spot(ue::component_owner(stats)), u);
        if (to >= 0) add_burn(game::stats(game::find_unit(false, to)), kSparkBurn, kSparkBurnTurns, hero, "hs_spark_burn");
    }
}

void maelle_turn_end()
{
    UObject* hero = game::find_unit(true, g.actor);
    UObject* st = game::stats(hero);
    if (!hero || !is(hero, "Maelle")) return;
    if (g.skill == kSwiftStride && g.ally_fire) {
        const int missing = kSwiftStrideAp - g.regained;
        const int64_t before = ap_of(st);
        if (missing > 0) {
            game::ModCall mod;
            gain_ap(st, missing);
        }
        log().write("hs_swift_ap", JsonObj().add("game_gave", g.regained).add("before", before).add("after", ap_of(st)), turn());
    }
    if (g.skill == kGuardUp) {
        for (UObject* h : game::players()) if (!game::is_dead_fast(h)) give_shell(h);
        taunt_self();
    }
    if (g.encore) {
        if (!g.again) { g.again = true; play_again(); }
        game::ModCall mod;
        virtuose(hero, "hs_mezzo_forte");
        ue::set_bool(component(hero, "StanceMechanic"), STR("HasSwitchedStanceDuringTurn"), true);   // else the game takes the stance away at the end of the turn
        g.encore = false;
    }
    if (g.curse) {   // the game takes one turn off when this one ends. A Curse that is already there stays as it is
        g.curse = false;
        if (status_turns(st, kCursed, kCursed, 99) == 0) give_status(st, kCursed, kCursed, kCurseTurns + 1, "hs_curse");
    }
    if (g.sure_break) {
        UObject* enemy = ue::component_owner(g.sure_break);
        const int64_t bar = ue::get_int(g.sure_break, STR("StunBreakBarCurrent")), max = ue::get_int(g.sure_break, STR("StunBreakBarMax"));
        const bool down = !enemy || game::is_dead_fast(enemy);
        bool ours = false;
        if (!down && !stunned(g.sure_break) && bar >= max) {   // the skill's own Break didn't come
            game::ModCall mod;
            ue::Call c(g.sure_break, STR("TryPerformBreakStun"));
            if (c) { c.set_object(STR("SourceCharacter"), st).set_int(STR("Reason"), 0).invoke(); ours = c.out_bool(STR("Success")); }
        }
        log().write("hs_payback_break", JsonObj().add("down", down).add("by_us", ours).add("ok", down || ours || stunned(g.sure_break) || bar < max), turn());
        g.sure_break = nullptr;
    }
}

// ---- Sciel

UObject* sciel()
{
    for (UObject* h : game::players()) if (is(h, "Sciel")) return h;
    return nullptr;
}

double foretell_field(UObject* hero, const char* name, double otherwise)
{
    UObject* c = component(hero, "UniqueMechanic_Foretell");
    const std::wstring field = ue::from_utf8(name);
    FProperty* p = c ? ue::prop(c, field.c_str()) : nullptr;
    if (!p) return otherwise;
    if (CastField<FFloatProperty>(p)) return *p->ContainerPtrToValuePtr<float>(c);
    return CastField<FDoubleProperty>(p) ? ue::get_double(c, field.c_str()) : static_cast<double>(ue::get_int(c, field.c_str()));
}

bool in_twilight(UObject* hero)
{
    if (!hero || game::is_dead_fast(hero)) return false;
    return cards(game::stats(hero), kTwilight) > 0 || foretell_field(hero, "CurrentTwilightDuration", 0) > 0;
}

// How many cards went into it: the status keeps that. The mechanic's own CurrentTwilighDamageBonusPercent always reads 0.
int64_t twilight_cards(UObject* hero)
{
    for (const auto& b : game::buffs(game::stats(hero))) if (b.cls == kTwilight) return ue::get_int(b.instance, STR("Multiplier"), 0);
    return 0;
}

double twilight_bonus(UObject* hero) { return twilight_share(twilight_cards(hero)); }

int plant(UObject* stats, int n, const char* why)
{
    UObject* enemy = ue::component_owner(stats);
    UObject* hero = sciel();
    if (!enemy || !hero || game::is_dead_fast(enemy) || n <= 0) return 0;
    game::ModCall mod;
    game::find_status_classes();
    const int before = cards(stats, kForetell);
    const double most = foretell_field(hero, "MaxForetellOnSingleEnemy", kForetellMost) * (in_twilight(hero) ? foretell_field(hero, "TwilightMaxForetellMultiplier", 2) : 1);
    std::string err;
    for (int i = 0; i < n && before + i < most; ++i)   // one by one, as the game does
        if (!game::add_buff(stats, kForetell, 1, kForetellTurns, false, err, game::stats(hero), nullptr, true)) break;
    const int after = cards(stats, kForetell);
    log().write("hs_foretell", JsonObj().add("enemy", game::char_class(enemy)).add("spot", game::spot(enemy)).add("why", why).add("wanted", n).add("before", before).add("after", after).add("most", most).add("err", err), turn());
    return std::max(0, after - before);
}

bool pop_one(UObject* stats)
{
    const int before = cards(stats, kForetell);
    std::string how;
    for (const auto& b : game::buffs(stats)) {
        if (b.cls != kForetell) continue;
        game::ModCall mod;
        if (b.stacks > 1) how = set_stacks(b, b.stacks - 1);
        else { game::remove_buff(stats, b.instance); how = "removed"; }
        break;
    }
    const int after = cards(stats, kForetell);
    log().write("hs_foretell_used", JsonObj().add("spot", game::spot(ue::component_owner(stats))).add("before", before).add("after", after).add("how", how).add("ok", after == before - 1), turn());
    return after < before;
}

// A hero's hit on an enemy that is being dealt: what it is raised by. The builder gets its own number back afterwards, since the game may use one for several hits.
struct Blow { UObject* target; UObject* builder; double had; bool pops; bool doubled; bool marked; };
std::vector<Blow> g_blows;

void before_blow(UObject* stats, UObject* builder, UObject* hero)
{
    Blow b{stats, builder, ue::get_double(builder, STR("FinalDamageMultiplier")), false, false, has_mark(stats)};
    UObject* she = sciel();
    const bool skill_hit = !g.skill.empty() && game::spot(hero) == g.actor;
    double times = 1, twilight = 0;
    if (g.omen == Moon && skill_hit && cards(stats, kForetell) > 0) {
        b.pops = true;
        b.doubled = g.doubled_for == g.actor;
        times += kOmenDamage * (b.doubled ? kInterventionTimes : 1);
    }
    if (in_twilight(she)) { twilight = twilight_bonus(she); times *= 1 + twilight; }
    if (times != 1 && b.had > 0) {
        ue::set_double(builder, STR("FinalDamageMultiplier"), b.had * times);
        log().write("hs_omen_damage", JsonObj().add("by", game::char_class(hero)).add("mult_before", b.had).add("mult", ue::get_double(builder, STR("FinalDamageMultiplier"))).add("pops", b.pops).add("doubled", b.doubled).add("twilight", twilight), turn());
    }
    g_blows.push_back(b);
}

void omen_heal(UObject* hero, int planted)
{
    if (planted <= 0 || game::is_dead_fast(hero)) return;
    const bool was = g.sharing;
    g.sharing = true;   // not a heal of the skill itself
    {
        game::ModCall mod;
        UObject* st = game::stats(hero);
        const double max = game::max_hp(hero), before = ue::get_double(st, STR("CurrentHP")), amount = kOmenHeal * planted * max;
        recover(st, amount, game::stats(sciel()));
        log().write("hs_omen_heal", JsonObj().add("hero", game::char_class(hero)).add("spot", game::spot(hero)).add("amount", amount).add("before", before).add("after", ue::get_double(st, STR("CurrentHP"))).add("max", max), turn());
    }
    g.sharing = was;
}

void after_blow(const Blow& b, UObject* damages, bool hit)
{
    if (b.had > 0) ue::set_double(b.builder, STR("FinalDamageMultiplier"), b.had);
    UObject* hero = ue::component_owner(ue::get_object(damages, STR("SourceCharacter")));
    if (!hit || !hero || !game::is_player(hero)) return;
    if (b.pops && pop_one(b.target) && b.doubled) g.doubled_for = -1;
    if (g.omen != Sun) return;
    const bool skill_hit = !g.skill.empty() && game::spot(hero) == g.actor, fire = ue::get_int(damages, STR("FinalAttackElement")) == Fire;
    const int n = omen_plants(g.omen_skill, skill_hit, g.omen_targets.count(b.target) > 0, b.marked && !has_mark(b.target), fire, ue::get_bool(damages, STR("IsCriticalHit")));
    int planted = plant(b.target, n, "hit");
    if (g.omen_skill == kSearingBond && skill_hit && fire)
        for (UObject* e : game::enemies())
            if (UObject* st = game::stats(e); st != b.target && !game::is_dead_fast(e) && burning(st)) planted += plant(st, kFirePlants, "burning too");
    omen_heal(hero, planted);
}

void show_twilight()
{
    UObject* she = sciel();
    const bool now = in_twilight(she);
    if (now == g.twilight_shown) return;
    g.twilight_shown = now;
    g.card_gap = !now;
    const double bonus = now ? twilight_bonus(she) : 0;
    log().write("hs_twilight", JsonObj().add("on", now).add("bonus", bonus).add("cards", now ? twilight_cards(she) : 0), turn());
    if (!now) return;
    ui::toast("twilight_start", {std::to_string(std::lround(100 * bonus))}, 5);
    if (balance::now().bleed_on) ui::toast("twilight_bleed", {std::to_string(own_twilight(she))}, 5);
}

void sciel_begins(UObject* she)
{
    g.sciel_hits.clear();
    g.foretold.clear();
    g.had.clear();
    g.sun_given = g.moon_given = false;
    g.twilight = in_twilight(she);
    for (UObject* e : game::enemies()) g.foretold[game::stats(e)] = cards(game::stats(e), kForetell);
    if (g.skill == kFortunesFury)
        for (UObject* h : game::players()) for (const auto& b : game::buffs(game::stats(h))) g.had[game::stats(h)].insert(b.cls);
}

// Fortune's Fury: what it gave its ally, found by what is new there, for one more.
void fury_for_two(UObject* she)
{
    for (UObject* h : game::players()) {
        UObject* st = game::stats(h);
        for (const auto& b : game::buffs(st)) {
            if (g.had[st].count(b.cls) || b.cls.find("Foretell") != std::string::npos || b.cls.find("_Stance_") != std::string::npos || b.permanent || game::is_helper_buff(b)) continue;
            auto others = team();
            for (auto& o : others) if (o.spot == game::spot(h)) o.alive = false;
            const double u = draw("fury");
            UObject* ally = game::find_unit(true, random_ally(others, g.actor, u));
            std::string err = "no ally";
            game::ModCall mod;
            UObject* made = nullptr;
            const bool ok = ally && game::add_buff(game::stats(ally), b.cls, std::max(1, b.stacks), std::max(1, b.turns), false, err, game::stats(she), &made, true);
            int failed = 0;
            if (ok) game::set_buff_fields(made, game::buff_fields(b.instance), failed);   // the skill may have set how strong it is
            log().write("hs_fury", JsonObj().add("class", b.cls).add("turns", b.turns).add("first", game::spot(h)).add("second", ally ? game::spot(ally) : -1).add("ok", ok).add("err", ok ? std::string() : err), turn());
            return;
        }
    }
    log().write("hs_fury", JsonObj().add("ok", false).add("err", "nothing new on any hero"), turn());
}

void sciel_turn_end()
{
    UObject* she = game::find_unit(true, g.actor);
    if (!she || !is(she, "Sciel")) return;
    if (g.skill == kTwilightSlash)
        for (UObject* e : game::enemies())
            if (const auto it = g.foretold.find(game::stats(e)); it != g.foretold.end()) plant(it->first, (it->second - cards(it->first, kForetell)) / 2, "half comes back");
    if (g.skill == kSpeedUp)
        for (UObject* h : game::players()) if (!game::is_dead_fast(h)) give_status(game::stats(h), kRush, kGreaterRush, kRushTurns, "hs_rush");
    if (g.skill == kFortunesFury && (g.twilight || in_twilight(she))) fury_for_two(she);
    if (g.skill == kIntervention) g.sent = true;
    const int omen = omen_after(g.skill, g.sun_given, g.moon_given);
    log().write("hs_omen", JsonObj().add("skill", g.skill).add("sun_given", g.sun_given).add("moon_given", g.moon_given).add("before", g.omen).add("after", omen ? omen : g.omen).add("targets", static_cast<int>(g.sciel_hits.size())), turn());
    if (omen) {
        if (omen != g.omen) ui::toast(omen == Sun ? "omen_sun" : "omen_moon", {}, 5);
        g.omen = omen;
        g.omen_skill = g.skill;
        g.omen_targets = g.sciel_hits;
    }
    if (g.card_gap && !g.twilight && !in_twilight(she)) {
        g.card_gap = false;
        game::ModCall mod;
        for (; g.cards_owed > 0; --g.cards_owed) held_card_for(she);
    }
    show_twilight();
}

// ---- Conductive Shock

// The game has no function known to us that spends one Stain of a kind. So it is asked for what Earth Rising costs: one Lightning Stain, a Light one if there is none. Only at the end of
// the turn, since it may remember what the last skill spent. If that didn't do it, the Stain is taken out of the queue by hand.
void spend_second_stain(UObject* hero)
{
    if (!g.second_stain) return;
    const int want = std::exchange(g.second_stain, 0);
    UObject* c = component(hero, "StainHolder");
    const auto before = stains(hero);
    if (!c) return;
    std::string how = "nothing to take";
    auto taken = [&] { return spent(before, stains(hero)); };
    UObject* skill = nullptr;
    std::vector<UObject*> all;
    ue::find_all_of(STR("BP_DataAsset_Skill_C"), all);
    for (UObject* s : all) if (s && ue::to_utf8(s->GetName()) == "DA_Skill_Lune_EarthQuake") skill = s;
    if (skill && !g_take_param.empty()) {
        g_spending = true;
        {
            game::ModCall mod;
            ue::Call take(c, STR("TryConsumeOverchargeStainsFromSkill"));
            if (take) take.set_object(g_take_param.c_str(), skill).invoke();
        }
        g_spending = false;
        how = "by the game";
    }
    if (taken().empty() && (std::count(before.begin(), before.end(), want) || std::count(before.begin(), before.end(), static_cast<int>(Light)))) {
        const int kind = std::count(before.begin(), before.end(), want) ? want : static_cast<int>(Light);
        auto* ap = CastField<FArrayProperty>(ue::prop(c, STR("StainQueue")));
        if (ap && ap->GetInner()->GetSize() == 1) {
            auto* arr = ap->ContainerPtrToValuePtr<FScriptArray>(c);
            auto* data = static_cast<uint8_t*>(arr->GetData());
            const int n = arr->Num();
            int at = 0;
            while (at < n && data[at] != kind) ++at;
            if (at < n) {
                std::memmove(data + at, data + at + 1, static_cast<size_t>(n - at - 1));
                reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(arr) + sizeof(void*))[0] = n - 1;   // the number of entries comes right after the pointer
                how = "by hand";
            }
        }
    }
    const auto after = stains(hero), used = spent(before, after);
    log().write("hs_second_stain", JsonObj().add("want", want).add("how", how).add("before", text(before)).add("after", text(after)).add("spent", text(used)).add("param", ue::to_utf8(g_take_param))
                                       .add("ok", before.empty() || (used.size() == 1 && (used[0] == Lightning || used[0] == Light))), turn());
}

// ----

void stains_spent(UObject* hero)
{
    const auto after = stains(hero), used = spent(g_before, after);
    const bool effect = g.actor == game::spot(hero) && stain_effect(g.skill, used);
    if (!used.empty() || !g.skill.empty())
        log().write("hs_stains", JsonObj().add("skill", g.skill).add("before", text(g_before)).add("after", text(after)).add("spent", text(used)).add("effect", effect), turn());
    if (!effect || g.stain_effect) return;
    g.stain_effect = true;
    if (g.skill == kIceLance) taunt_start();
    else if (g.skill == kEarthRising) ally_shell();
    else if (g.skill == kThermalTransfer) { if (!g.hit.empty()) double_burn(*g.hit.begin()); }   // else at the hit
    else if (g.skill == kRebirth) { if (g.risen) rebirth_gift(); }   // else when the ally rises
    else if (g.skill == kRockslide) { if (!g.hit.empty()) give_defenseless(*g.hit.begin()); }   // the same
    else if (g.skill == kThunderfall || g.skill == kElectrify) {
        g.second_stain = balance::now().shock_on ? second_stain(g.stains_at_start, used) : 0;
        g.conductive = g.second_stain != 0;
        game::ModCall mod;
        for (; g.owed > 0; --g.owed) give_ap(1);
    }
    else if (marks(g.skill)) mark_burning();   // already hit; else at the hit
}

} // namespace

bool from_burn(HookCtx& ctx) { return fixed_hit::paying() || frames_of(ctx).find("BattleBuff_Burn") != std::string::npos; }
bool full_charge(UObject* gustave)
{
    UObject* c = component(gustave, "UniqueMechanic_Charge");
    const int64_t have = ue::get_int(c, STR("ChargeCount"), -1), most = ue::get_int(c, STR("MaxChargeCount"), -1);
    return most > 0 && have >= most;
}
int own_twilight(UObject* hero) { return hero && is(hero, "Sciel") && in_twilight(hero) ? static_cast<int>(std::max<int64_t>(2, twilight_cards(hero))) : 0; }
bool stain_spent() { return g.stain_effect; }
bool conductive() { return g.conductive || (g.skill == kMayhem && g.mayhem == Lightning); }
bool parries_spent() { return g.cashed; }
int foretell_on(UObject* enemy_stats) { return cards(enemy_stats, kForetell); }
int parry_stance_ap(UObject* hero) { return hero && is(hero, "Maelle") && stance_of(hero) == Defensive ? 1 : 0; }
void gift_ap(UObject* hero, const char* event) { one_ap(hero, event); }
void gift_shell(UObject* hero) { give_shell(hero); }
void gift_powerful(UObject* hero) { give_status(game::stats(hero), kPowerfulStatus, kGreaterPowerful, kPowerfulTurns, "hs_powerful"); }
void gift_shell(UObject* stats, int turns, const char* event) { give_status(stats, kShell, kGreaterShell, turns, event); }
void gift_rush(UObject* stats, int turns, const char* event) { give_status(stats, kRush, kGreaterRush, turns, event); }
void gift_heal(UObject* hero, UObject* by, double share, const char* event) { ally_heal(hero, by, share, event); }

void gift_raise(UObject* hero, UObject* by, double share, const char* event)
{
    game::ModCall mod;
    ue::Call c(game::stats(hero), STR("Resurrect"));   // source: the stats, see mayhem_light
    if (c) c.set_double(STR("HP Amount"), std::max(1.0, std::floor(share * game::max_hp(hero)))).set_object(STR("SourceCharacter"), game::stats(by)).invoke();
    g.raised.insert(game::spot(hero));
    log().write(event, JsonObj().add("hero", game::char_class(hero)).add("spot", game::spot(hero)).add("share", share).add("found", static_cast<bool>(c)).add("down", game::is_dead_fast(hero)), turn());
}

void test_sure_crits(const std::vector<std::string>& skills) { g_sure_crits = skills; }

void test_set_parries(int n)
{
    const bool ok = on();
    if (ok) g.parries = std::clamp(n, 0, kMaxParries);
    log().write("tr_parries", JsonObj().add("set", n).add("now", g.parries).add("ok", ok), turn());
}

int parry_count(int& spot)
{
    static double next = 0;
    static int shown_spot = -1;   // Maelle's while there is something to show; looked up a few times a second
    if (!on()) return -1;
    if (seconds() >= next) {
        next = seconds() + 0.2;
        UObject* h = maelle();
        shown_spot = h && !game::is_dead_fast(h) && (g.parries > 0 || stance_of(h) == Virtuose) ? game::spot(h) : -1;
    }
    spot = shown_spot;
    return spot < 0 ? -1 : g.parries;
}

// Not on(): also read and set while the state of the fight is being corrected.
static std::vector<std::pair<std::string, int64_t>> skill_fields(UObject* character)
{
    std::vector<std::pair<std::string, int64_t>> out;
    if (!character || g.id != coop::s.battle.id || coop::s.battle.turn < g.turn) return out;   // nothing yet, or left by an earlier fight
    const int spot = game::spot(character);
    auto add = [&](const char* name, int64_t v) { if (v) out.emplace_back(name, v); };   // in the order of the names
    if (game::is_player(character)) {
        const bool she = is(character, "Sciel");
        if (she) add("Coop.CardGap", g.card_gap ? 1 + g.cards_owed : 0);
        add("Coop.DoubledFor", g.doubled_for == spot);
        if (she) {
            add("Coop.Omen", g.omen);
            add("Coop.OmenSkill", omen_skill_id(g.omen_skill));
        }
        if (is(character, "Maelle")) add("Coop.Parries", g.parries);
        if (she) add("Coop.Sent", g.sent);
        if (g.taunter == spot) add("Coop.TauntTo", g.taunt_to + 1);
        return out;
    }
    UObject* st = game::stats(character);
    auto by = [&](const std::map<UObject*, int>& m) { const auto it = m.find(st); return it == m.end() ? 0 : it->second + 1; };
    add("Coop.CritMark", g.marked.count(st));
    add("Coop.Exposed", by(g.exposed));
    add("Coop.OmenTarget", g.omen_targets.count(st));
    add("Coop.Shot", by(g.shot));
    return out;
}

std::vector<std::pair<std::string, int64_t>> shared_fields(UObject* character)
{
    auto out = skill_fields(character);
    for (auto& f : armor::shared_fields(character)) out.push_back(std::move(f));
    for (auto& f : frost::shared_fields(character)) out.push_back(std::move(f));
    for (auto& f : bleed::shared_fields(character)) out.push_back(std::move(f));
    for (auto& f : shock::shared_fields(character)) out.push_back(std::move(f));
    std::sort(out.begin(), out.end());
    return out;
}

void set_shared(UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted)
{
    if (!character) return;
    armor::set_shared(character, wanted);
    frost::set_shared(character, wanted);
    bleed::set_shared(character, wanted);
    shock::set_shared(character, wanted);
    if (g.id != coop::s.battle.id || coop::s.battle.turn < g.turn) { g = {}; g.id = coop::s.battle.id; }
    auto value = [&](const char* name) { for (const auto& [n, v] : wanted) if (n == name) return static_cast<int>(v); return 0; };
    const int spot = game::spot(character);
    if (game::is_player(character)) {
        if (value("Coop.DoubledFor")) g.doubled_for = spot;
        else if (g.doubled_for == spot) g.doubled_for = -1;
        if (is(character, "Sciel")) {
            g.omen = std::clamp(value("Coop.Omen"), static_cast<int>(NoOmen), static_cast<int>(Moon));
            if (omen_skill_id(g.omen_skill) != value("Coop.OmenSkill")) g.omen_skill = omen_skill_of(value("Coop.OmenSkill"));
            g.sent = value("Coop.Sent") != 0;
            g.card_gap = value("Coop.CardGap") > 0;
            g.cards_owed = std::max(0, value("Coop.CardGap") - 1);
        }
        if (is(character, "Maelle")) g.parries = std::clamp(value("Coop.Parries"), 0, kMaxParries);
        if (const int to = value("Coop.TauntTo")) {
            g.taunter = spot;
            g.taunt_owner = coop::detail::owner_of_spot(spot);
            g.taunt_to = to - 1;
        } else if (g.taunter == spot) g.taunter = -1;
        return;
    }
    UObject* st = game::stats(character);
    auto put = [&](std::set<UObject*>& in, const char* name) { if (value(name)) in.insert(st); else in.erase(st); };
    auto put_by = [&](std::map<UObject*, int>& in, const char* name) { if (const int v = value(name)) in[st] = v - 1; else in.erase(st); };
    put(g.marked, "Coop.CritMark");
    put_by(g.exposed, "Coop.Exposed");
    put(g.omen_targets, "Coop.OmenTarget");
    put_by(g.shot, "Coop.Shot");
}

int taunted_spot() { return on() && g.taunter >= 0 ? keep_target(team(), g.taunt_to, g.taunt_owner, g.taunter) : -1; }

void tick()
{
    static std::set<std::wstring> hooked;
    static std::wstring damages_done;
    auto& bus = HookBus::get();
    if (!g_damages_class.empty() && damages_done != g_damages_class) {
        damages_done = g_damages_class;
        bus.pre(g_damages_class + L":RollCriticalHit", [](HookCtx& ctx, UFunction*) { before_crit_roll(ctx.Context); });
    }
    const bool playing = on();
    if (playing && !g.to_come.empty() && !g.adding && seconds() >= g.next_hit) {
        g.next_hit = seconds() + kMayhemGap;
        mayhem_next_hit();
    }
    if (playing && g.parried > 0 && !g.countered && g.parry_stance == Defensive)   // if the hook on the counter's start isn't reached
        if (UObject* h = maelle(); h && ue::get_bool(h, STR("IsPerformingCounterAttack"))) maelle_counters(h);
    if (!playing || g.looked) return;
    g.looked = true;
    if (!damages_done.empty()) bus.recheck(damages_done + L":RollCriticalHit");
    for (UObject* h : game::players()) {
        if (UObject* c = component(h, "StainHolder")) {
            const std::wstring path = class_path(c), take = path + L":TryConsumeOverchargeStainsFromSkill";
            if (path.empty()) continue;
            if (!hooked.insert(path).second) { bus.recheck(take); continue; }
            bus.pre(take, [](HookCtx& ctx, UFunction* f) {
                if (!on() || g_spending) return;
                g_before = stains(ue::component_owner(ctx.Context));
                if (!g_take_param.empty() || !f) return;
                std::string params;
                for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::IncludeDeprecated)) {
                    if (!p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm)) continue;
                    UObject* o = CastField<FObjectProperty>(p) ? ue::read_param_object(ctx, f, p->GetName().c_str()) : nullptr;
                    params += ue::to_utf8(p->GetName()) + "=" + game::char_class(o) + " ";
                    if (o && g_take_param.empty() && game::char_class(o) == "BP_DataAsset_Skill_C") g_take_param = p->GetName();
                }
                log().write("hs_take_params", JsonObj().add("params", params), turn());
            });
            bus.post(take, [](HookCtx& ctx, UFunction*) { if (on() && !g_spending) stains_spent(ue::component_owner(ctx.Context)); });
        } else if (UObject* k = component(h, "UniqueMechanic_Foretell")) {
            const std::wstring path = class_path(k);
            if (path.empty()) continue;
            const std::wstring add = path + L":AddChargesInstant";
            if (!hooked.insert(path).second) { bus.recheck(add); continue; }
            bus.pre(add, [](HookCtx& ctx, UFunction* f) {   // what the game itself gives her, to compare with ours
                static int seen = 0;
                if (on() && !game::mod_call_depth() && is(game::find_unit(true, g.actor), "Sciel") && ue::read_param_int(ctx, f, STR("Reason")).value_or(-1) == 1) {   // 1: for a skill
                    const std::string given = game::param_text(ctx, f, STR("ChargesDelta"));   // "#=3, {1}=1, {2}=0, {3}=0"
                    auto has = [&](const char* card) { const size_t p = given.find(card); return p != std::string::npos && p + 4 < given.size() && given[p + 4] >= '1' && given[p + 4] <= '9'; };
                    g.sun_given |= has("{1}=");
                    g.moon_given |= has("{2}=");
                }
                if (on() && seen++ < 12) log().write("hs_cards_given", JsonObj().add("ours", game::mod_call_depth() > 0).add("cards", game::param_text(ctx, f, STR("ChargesDelta"))).add("reason", ue::read_param_int(ctx, f, STR("Reason")).value_or(-1)), turn());
            });
        }
    }
}

void init(HookBus& bus)
{
    using game::path::fn;
    bus.pre(fn(game::path::BattleMgr, L"RequestActionExecution"), [](HookCtx& ctx, UFunction* f) {
        if (!on()) return;
        UObject* bm = game::battle_manager();
        UObject* cur = game::current_character();
        g.actor = -1;
        g.skill.clear();
        g.stain_effect = g.conductive = false;
        g.second_stain = 0;
        g.owed = 0;
        g.risen = nullptr;
        g.broke = g.shared = g.on_fire = g.struck = g.ally_fire = g.encore = g.again = g.curse = false;
        g.regained = g.stance = 0;
        g.cashed = false;
        g.sure_break = nullptr;
        g.hit.clear();
        if (!cur || !game::is_player(cur) || ue::get_int(bm, STR("SelectedAction")) != game::ActSkill) return;
        g.actor = game::spot(cur);
        g.skill = skill_name(ue::get_name_string(bm, STR("SelectedSecondaryAction")));
        g.targets.clear();
        g.healed = g.weakened = g.doubled = g.burned = g.finished = false;
        g.mayhem = g.hits = g.own_hits = g.landed = g.planned = g.brought_two = g.bonus = g.adding = 0;
        g.target = g.changed = nullptr;
        g.to_come.clear();
        g.stains_at_start = g.skill == kMayhem || g.skill == kThunderfall || g.skill == kElectrify ? stains(cur) : std::vector<int>{};
        g.sure = 0;
        if (is(cur, "Sciel")) sciel_begins(cur);
        if (is(cur, "Maelle")) {
            g.stance = stance_of(cur);
            g.encore = g.skill == kMezzoForte && g.stance == Defensive && every_enemy_burns_marked();
            if (g.skill == kMezzoForte) log().write("hs_mezzo", JsonObj().add("stance", g.stance).add("effect", g.encore), turn());
        }
        if (g.skill != kHealingLight) return;
        std::vector<UObject*> to;
        if (auto* arr = static_cast<FScriptArray*>(ue::param_address(ctx, f, STR("TargetedCharacters"))))
            for (int32 i = 0; i < arr->Num(); ++i) to.push_back(static_cast<UObject**>(arr->GetData())[i]);
        if (to.empty())   // an ally picked by hand: the game passes an empty list and keeps the pick in its targeting manager
            to = ue::get_object_array(ue::get_object(game::controller(), STR("AC_jRPG_TargetingManager")), STR("TargetedCharacters"));
        std::string names;
        for (UObject* t : to) if (t && game::is_player(t)) { g.targets.push_back(game::stats(t)); names += (names.empty() ? "" : " ") + game::char_class(t); }
        log().write("hs_heal_targets", JsonObj().add("targets", names), turn());
    });
    bus.pre(fn(game::path::BattleChar, L"OnTurnEnded"), [](HookCtx& ctx, UFunction*) {
        if (g.skill.empty() || !on() || g.skill.empty() || !game::is_player(ctx.Context) || game::spot(ctx.Context) != g.actor) return;   // on() clears what an earlier fight left
        if (g.skill == kMayhem) mayhem_turn_end();
        spend_second_stain(ctx.Context);
        gustave_turn_end();
        maelle_turn_end();
        sciel_turn_end();
    });
    bus.post(fn(game::path::BattleChar, L"OnTurnStart"), [](HookCtx& ctx, UFunction*) {
        if (!on() || ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack"))) return;
        for (int spot : g.raised) {
            UObject* h = game::find_unit(true, spot);
            log().write("hs_mayhem_raised", JsonObj().add("spot", spot).add("hero", game::char_class(h)).add("hp", ue::get_double(game::stats(h), STR("CurrentHP"))).add("ok", h && !game::is_dead_fast(h)), turn());
        }
        g.raised.clear();
        g.actor = -1;
        g.skill.clear();
        g.stain_effect = g.conductive = false;
        g.second_stain = 0;
        g.hit.clear();
        if (g.parries > 0) if (UObject* h = maelle(); !h || game::is_dead_fast(h)) g.parries = 0;
        g_blows.clear();
        if (UObject* she = sciel(); g.omen && (!she || game::is_dead_fast(she))) { g.omen = NoOmen; g.omen_skill.clear(); }
        g.doubled_for = -1;   // only for the one turn that Intervention gives
        if (g.sent && game::is_player(ctx.Context)) {
            g.sent = false;
            g.doubled_for = is(ctx.Context, "Sciel") ? -1 : game::spot(ctx.Context);
            log().write("hs_intervention", JsonObj().add("ally", game::char_class(ctx.Context)).add("spot", g.doubled_for), turn());
        }
        show_twilight();
        if (g.taunter < 0) return;
        UObject* who = game::find_unit(true, g.taunter);
        if (ctx.Context == who) taunt_end("own turn");
        else if (!who || game::is_dead_fast(who)) taunt_end("down");
    });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction*) {   // the hit itself takes the Mark away
        if (fixed_hit::paying() || g.shot.empty() || !on()) return;
        g.shot_hit = nullptr;
        const auto it = g.shot.find(ctx.Context);
        if (it == g.shot.end()) return;
        if (!has_mark(ctx.Context)) g.shot.erase(it);
        else if (!coop::s.enemy_turn || ue::get_bool(game::battle_manager(), STR("HasActiveCounterAttack"))) g.shot_hit = ctx.Context;   // not a Burn that a hero gave it
    });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || g.struck || !one_of_maelles(g.skill) || !on() || !one_of_maelles(g.skill)) return;   // on() clears what an earlier fight left
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        UObject* who = ue::component_owner(ctx.Context);
        UObject* attacker = ue::component_owner(game::damage_source_character(builder));
        if (who && !game::is_player(who) && attacker && game::is_player(attacker) && game::spot(attacker) == g.actor && !from_burn(ctx)) maelle_strikes(ctx.Context, builder, attacker);
    });
    // The counter's start, for each hero that takes part.
    bus.pre(fn(game::path::BattleChar, L"SetIsCounterAttacking"), [](HookCtx& ctx, UFunction* f) {
        if (g.parried == 0 || !on() || !game::is_player(ctx.Context) || !is(ctx.Context, "Maelle") || !ue::read_param_object(ctx, f, STR("CounteredCharacter"))) return;
        maelle_counters(ctx.Context);
    });
    bus.post(fn(game::path::Stats, L"GainAP"), [](HookCtx& ctx, UFunction* f) {
        if ((g.skill != kSwiftStride && !g.encore) || !on() || game::mod_call_depth() > 0) return;
        UObject* who = ue::component_owner(ctx.Context);
        if (!who || !game::is_player(who) || game::spot(who) != g.actor) return;
        const int64_t amount = ue::read_param_int(ctx, f, STR("Amount")).value_or(0), reason = ue::read_param_int(ctx, f, STR("ChangeReason")).value_or(-1);
        const std::string frames = frames_of(ctx, 6);
        const bool other = frames.find("BP_LU_") != std::string::npos || frames.find("BP_BattleBuff_") != std::string::npos;   // a picto's or a status's
        log().write("hs_ap_seen", JsonObj().add("skill", g.skill).add("amount", amount).add("reason", reason).add("counted", !other).add("frames", frames), turn());
        if (other) return;
        if (frames.rfind("BP_StanceMechanicComponent", 0) != 0) g.regained += static_cast<int>(amount);   // the AP for changing stance isn't the skill's
        if (g.encore && !g.again) { g.again = true; play_again(); }   // while the skill still runs, as with Mayhem
    });
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || g.skill != kMayhem || g.adding || !on() || g.skill != kMayhem) return;   // an added hit uses the changed builder again; on() clears what an earlier fight left
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        UObject* who = ue::component_owner(ctx.Context);
        UObject* attacker = ue::component_owner(game::damage_source_character(builder));
        if (!who || game::is_player(who) || !attacker || !game::is_player(attacker) || game::spot(attacker) != g.actor) return;
        mayhem_all_hits();   // the added ones of the hit before this one that are still to come
        ++g.own_hits;
        g.target = ctx.Context;
        mayhem_begin(attacker);
        if (g.mayhem == Fire) mayhem_damage(builder, Fire, kMayhemVeryHigh);
        if (g.mayhem == Lightning) mayhem_damage(builder, Lightning, mayhem_share(g.hits));
        if (g.mayhem == Earth) mayhem_damage(builder, Earth, 1);
        if (g.mayhem == Light) mayhem_damage(builder, Light, kMayhemExtreme);
    });
    // Last of the changes before a hit: Sciel's Moon and Twilight, on top of what the skill's own effect did.
    bus.pre(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || !on() || (g.omen == NoOmen && !g.twilight_shown)) return;
        UObject* builder = ue::read_param_object(ctx, f, STR("DamageBuilder"));
        UObject* who = ue::component_owner(ctx.Context);
        UObject* attacker = ue::component_owner(game::damage_source_character(builder));
        if (!who || game::is_player(who) || !attacker || !game::is_player(attacker) || is(attacker, "Sciel") || from_burn(ctx)) return;
        before_blow(ctx.Context, builder, attacker);
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || g_blows.empty() || g_blows.back().target != ctx.Context) return;
        const Blow b = g_blows.back();
        g_blows.pop_back();
        if (!on()) return;
        after_blow(b, ue::read_out_object(ctx, f, STR("BattleDamages")), ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false));
    });
    bus.post(fn(game::path::Stats, L"ReceiveDamageFromObject"), [](HookCtx& ctx, UFunction* f) {
        if (fixed_hit::paying() || !on()) return;
        UObject* damages = ue::read_out_object(ctx, f, STR("BattleDamages"));
        if (g.shot_hit == ctx.Context && g.shot_hit) {
            g.shot_hit = nullptr;
            if (damages && ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false)) mark_hit(ctx.Context, ue::component_owner(ue::get_object(damages, STR("SourceCharacter"))));
        }
        maelle_defends(ctx, f);
        if (const auto it = g.exposed.find(ctx.Context); it != g.exposed.end() && damages && ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false)) {
            UObject* by = ue::component_owner(ue::get_object(damages, STR("SourceCharacter")));
            if (by && game::is_player(by) && game::spot(by) != it->second && !from_burn(ctx)) {
                log().write("hs_next_hit", JsonObj().add("by", game::char_class(by)).add("critical", ue::get_bool(damages, STR("IsCriticalHit"))), turn());
                g.exposed.erase(it);
            }
        }
        if (g.adding) return;
        if (damages && g_damages_class.empty()) g_damages_class = class_path(damages);
        if (g.skill.empty() || !damages || !ue::read_out_bool(ctx, f, STR("HasHit")).value_or(false)) return;
        UObject* who = ue::component_owner(ctx.Context);
        UObject* attacker = ue::component_owner(ue::get_object(damages, STR("SourceCharacter")));
        if (!who || game::is_player(who) || !attacker || !game::is_player(attacker) || game::spot(attacker) != g.actor) return;
        if (marks(g.skill) && g.hit.insert(ctx.Context).second) mark_burning();
        if (g.mayhem == Fire) mayhem_burn(ctx.Context);
        if (g.mayhem == Lightning) mayhem_more_hits(ue::read_param_object(ctx, f, STR("DamageBuilder")), ue::get_bool(damages, STR("IsCriticalHit")));
        if (g.own_hits >= kMayhemOwnHits) mayhem_finish();
        if (g.skill == kThermalTransfer) { g.hit.insert(ctx.Context); if (g.stain_effect) double_burn(ctx.Context); }
        if (g.skill == kRockslide) { g.hit.insert(ctx.Context); if (g.stain_effect) give_defenseless(ctx.Context); }
        if ((g.skill == kThunderfall || g.skill == kElectrify) && ue::get_bool(damages, STR("IsCriticalHit"))) {
            if (g.stain_effect) { game::ModCall mod; give_ap(1); }
            else ++g.owed;
        }
        if (is(attacker, "Sciel")) g.sciel_hits.insert(ctx.Context);
        if (g.skill == kOffensiveSwitch || g.skill == kSpark) maelle_hit(ctx.Context, attacker);
        if (g.skill == kMarkingShot) g.hit.insert(ctx.Context);
        if (g.skill == kFromFire && burning(ctx.Context)) g.on_fire = true;
        if (g.skill == kStrikeStorm && ue::get_bool(damages, STR("IsCriticalHit"))) { game::ModCall mod; crit_ap(); }
        if (g.skill == kLumiereAssault && ue::get_bool(damages, STR("IsCriticalHit"))) { game::ModCall mod; crit_shield(); }
    });
    bus.pre(fn(game::path::Stats, L"RecoverHP"), [](HookCtx& ctx, UFunction*) { if (on()) g_hp[ctx.Context] = ue::get_double(ctx.Context, STR("CurrentHP")); });
    bus.post(fn(game::path::Stats, L"RecoverHP"), [](HookCtx& ctx, UFunction* f) {
        if (!on()) return;
        const auto* amount = static_cast<const double*>(ue::param_address(ctx, f, STR("RecoveryAmount")));
        after_heal(ctx.Context, amount ? *amount : 0, ue::read_param_int(ctx, f, STR("Reason")).value_or(-1));
    });
    bus.post(fn(game::path::BattleChar, L"OnResurrected"), [](HookCtx& ctx, UFunction*) {
        if (!on() || g.skill != kRebirth || !game::is_player(ctx.Context)) return;
        g.risen = game::stats(ctx.Context);
        if (g.stain_effect) rebirth_gift();
    });
    bus.post(fn(game::path::Stats, L"TryPerformBreakStun"), [](HookCtx& ctx, UFunction* f) {
        if (!on() || (g.skill != kOvercharge && g.skill != kShatter) || !ue::read_out_bool(ctx, f, STR("Success")).value_or(false)) return;
        UObject* enemy = ue::component_owner(ctx.Context);
        if (enemy && !game::is_player(enemy)) overcharge_break(enemy);
    });
}

// The game's helpers that pick one hero. Not GetMiddleHero: attacks on the whole team use it to place the enemy.
void subscribe_targets(HookBus& bus)
{
    static const std::pair<const wchar_t*, const wchar_t*> picks[] = {
        {L"GetRandomAliveHero", L"Output"}, {L"GetSpecificHero", L"Character"}, {L"GetHeroWithHighestHealth", L"Output"}, {L"GetHeroWithLowestHealth", L"Output"},
    };
    for (const auto& [name, out] : picks)
        bus.post(game::path::fn(game::path::Targeting, name), [out = out, n = ue::to_utf8(name)](HookCtx& ctx, UFunction* f) { retarget(ctx, f, out, n.c_str()); });
}

} // namespace e33::hero_skills
