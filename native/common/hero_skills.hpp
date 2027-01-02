// Co-op effects of the heroes' starting skills: what they depend on, without the game, so that it can be tested alone. Used by sync/hero_skills.cpp.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace e33::hero_skills {

// The game's names of the skills.
inline constexpr std::string_view kLumiereAssault = "Combo1_Gustave";
inline constexpr std::string_view kOvercharge = "UnleashCharge";
inline constexpr std::string_view kPowerful = "Powerful_Gustave";
inline constexpr std::string_view kMarkingShot = "MarkingShot_Gustave";
inline constexpr std::string_view kRecovery = "PerfectRecovery_Gustave";
inline constexpr std::string_view kFromFire = "FromFire_Gustave";
inline constexpr std::string_view kShatter = "PerfectBreak_Gustave";
inline constexpr std::string_view kStrikeStorm = "StrikeStorm_Gustave";
inline constexpr std::string_view kOffensiveSwitch = "OffensiveSwitch";
inline constexpr std::string_view kSpark = "Spark";
inline constexpr std::string_view kSwiftStride = "FireRise";
inline constexpr std::string_view kGuardUp = "GuardUp";
inline constexpr std::string_view kMezzoForte = "MezzoForte";
inline constexpr std::string_view kEgide = "Egide";
inline constexpr std::string_view kPercee = "Percee";
inline constexpr std::string_view kFleuretFury = "FleuretFury";
inline constexpr std::string_view kMomentumStrike = "MomentumStrike";
inline constexpr std::string_view kPayback = "Payback";
inline constexpr std::string_view kFocusedForetell = "Foretelling2";
inline constexpr std::string_view kTwilightSlash = "GrimPrediction";
inline constexpr std::string_view kMarkingCard = "ShadowTargeting";
inline constexpr std::string_view kSearingBond = "SearingBond";
inline constexpr std::string_view kSpectralSweep = "SpectralSweep";
inline constexpr std::string_view kSpeedUp = "SpeedUp";   // Sciel's Rush
inline constexpr std::string_view kIntervention = "Intervention";
inline constexpr std::string_view kFortunesFury = "FortunesFury";
inline constexpr std::string_view kImmolation = "Immolation";
inline constexpr std::string_view kWildfire = "Wildfire";
inline constexpr std::string_view kRockslide = "RockSlide";
inline constexpr std::string_view kRebirth = "Rebirth";
inline constexpr std::string_view kIceLance = "IceGust";
inline constexpr std::string_view kHealingLight = "HealingLight";
inline constexpr std::string_view kThunderfall = "Thunderfall";
inline constexpr std::string_view kElectrify = "Electrify";
inline constexpr std::string_view kThermalTransfer = "ThermalTransfer";
inline constexpr std::string_view kEarthRising = "Earthquake";
inline constexpr std::string_view kMayhem = "Mayhem";

// The game's name of a skill as written above. Upper and lower case don't count in the game's names: which spelling comes back depends on who used
// it first ("ThunderFall" in the logs of build 74).
inline std::string skill_name(std::string_view game)
{
    auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    for (auto ours : {kLumiereAssault, kOvercharge, kPowerful, kMarkingShot, kRecovery, kFromFire, kShatter, kStrikeStorm, kOffensiveSwitch, kSpark, kSwiftStride, kGuardUp, kMezzoForte, kEgide, kPercee, kFleuretFury, kMomentumStrike, kPayback, kFocusedForetell, kTwilightSlash, kMarkingCard, kSearingBond, kSpectralSweep, kSpeedUp, kIntervention, kFortunesFury, kImmolation, kWildfire, kRockslide, kRebirth, kIceLance, kHealingLight, kThunderfall, kElectrify, kThermalTransfer, kEarthRising, kMayhem})
        if (std::equal(ours.begin(), ours.end(), game.begin(), game.end(), [&](char a, char b) { return low(a) == low(b); })) return std::string(ours);
    return std::string(game);
}
inline constexpr double kMayhemVeryHigh = 1.5;   // from the game's "high" to its "very high"
inline constexpr double kMayhemExtreme = 2.5;    // to its "extreme": Elemental Genesis does 2400 to 3360 %, Mayhem at most 1008 % (turnbasedlovers.com)
inline constexpr int kMayhemOwnShields = 4, kMayhemAllyShields = 2;
inline constexpr int kMayhemBurn = 100, kMayhemBurnTurns = 3;   // as long as Immolation's
inline constexpr int kShellTurns = 3;   // the game's usual length: 5 with the picto that adds 2 (logs of 2026-12-29)
inline constexpr int kDefenselessTurns = 3;   // as long as the game's own (Dan's choice); one goes at the end of each of the enemy's own turns
inline constexpr int kPowerfulTurns = 3;   // as long as the game's own
inline constexpr double kFromFireHeal = 0.2;   // the game's own share of the health
inline constexpr int kRushTurns = 3;   // as long as the game's own (picto test logs)
inline constexpr int kRegenTurns = 3;   // as long as the game's own Regen from Revitalization

// EAttackType, the element of a stain. Fire, Ice, Dark and 7 seen in the logs of 2026-12-29 (7: what Ice Lance leaves beside Ice). The game's
// enum goes on after Ice with Lightning and Earth, so 7 is Light.
enum Element : int { Fire = 2, Ice = 3, Lightning = 4, Earth = 5, Dark = 6, Light = 7 };
// E_StanceType: 1 after Offensive Switch, 2 after Percée (logs of 2026-12-29). Virtuose is the only one left.
enum Stance : int { Stanceless = 0, Offensive = 1, Defensive = 2, Virtuose = 3 };

// Maelle's parries (Dan's choices, 2026-12-30). In Virtuose each one adds one to a count that some of Maelle's skills spend; a hit takes all.
inline constexpr int kMaxParries = 20;
inline constexpr int kParryBurn = 2, kParryBurnTurns = 3;   // in Offensive, on the attacker; Burn already grows with Maelle's attack
inline constexpr double kEgideHeal = 0.1;                   // share of the covered ally's health for each parry
inline constexpr int kFleuretShields = 2;
inline constexpr double kGameMarkedTimes = 2;               // what the game's Percée and Momentum Strike do to a Marked enemy (turnbasedlovers.com)
inline constexpr double kPerceeTimes = 4, kMomentumTimes = 6;   // instead of that
inline constexpr double kPaybackTimes = 4;
inline constexpr int kCurseTurns = 2;                       // Maelle's own turns after the one of Momentum Strike
inline constexpr int kSparkBurn = 3, kSparkBurnTurns = 3;   // for the second enemy: as the game's own
inline constexpr int kSwiftStrideAp = 2;

// What the skill spends, 0: none.
inline int parry_cost(std::string_view skill)
{
    if (skill == kFleuretFury) return 5;
    if (skill == kPercee) return 10;
    if (skill == kMomentumStrike) return 15;
    if (skill == kPayback) return 20;
    return 0;
}

// Only in Virtuose, only with enough of them, and for two skills only on a Marked enemy: else the skill works as in the game and nothing is spent.
inline bool spends_parries(std::string_view skill, int stance, int parries, bool target_marked)
{
    const int cost = parry_cost(skill);
    if (!cost || stance != Virtuose || parries < cost) return false;
    return target_marked || (skill != kPercee && skill != kMomentumStrike);
}

inline double parry_damage(std::string_view skill)
{
    return skill == kPercee ? kPerceeTimes / kGameMarkedTimes : skill == kMomentumStrike ? kMomentumTimes / kGameMarkedTimes : skill == kPayback ? kPaybackTimes : 1;
}

// Sciel (Dan's choices, 2026-12-30). After a Sun skill the allies' skill hits apply Foretell and heal them, after a Moon skill they use it up for damage.
enum Omen : int { NoOmen = 0, Sun = 1, Moon = 2 };          // the game's own numbers of the two cards (logs of 2026-12-29)
inline constexpr double kOmenHeal = 0.03;                   // share of the ally's health for each Foretell applied
inline constexpr double kOmenDamage = 0.2;                  // more damage for a hit that uses one up
inline constexpr double kInterventionTimes = 2;             // that much of it for the first one of the ally whom Intervention sent
inline constexpr int kFocusedPlants = 2, kMarkPlants = 5, kFirePlants = 2, kCritPlants = 3;
inline constexpr double kTwilightPerCard = 0.25, kTwilightDefault = 0.5, kTwilightMost = 1;   // the allies' share of Sciel's bonus: per card that went into it, with one Sun and one Moon, and at most
inline constexpr int kForetellTurns = 99;                   // as the game's own
inline constexpr int kForetellMost = 10;                    // if the game doesn't say

// Sun or Moon, from what the skill does in the game's own text: skills that apply Foretell and skills that use it up. 0: neither.
inline int omen_by_text(std::string_view skill)
{
    auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    auto in = [&](std::initializer_list<std::string_view> names) {
        return std::any_of(names.begin(), names.end(), [&](std::string_view n) { return std::equal(n.begin(), n.end(), skill.begin(), skill.end(), [&](char a, char b) { return low(a) == low(b); }); });
    };
    if (in({kFocusedForetell, kMarkingCard, kSearingBond, kSpectralSweep, "BadOmen", "FinalPath", "CardWeaver", "ShadowBringer"})) return Sun;
    if (in({kTwilightSlash, "Harvest", "PlentifulHarvest", "DarkAbsorption", "ShadowDrop", "FiringShadow", "SealedFate", "OurSacrifice", "DarkWave", "TwilightDance", "Postponed"})) return Moon;
    return NoOmen;
}

// The skill's own effect first, then the card that the game gave Sciel for it, then what guides say of the skills without damage (game8.co). 0: stays as it was.
inline int omen_after(std::string_view skill, bool sun_given, bool moon_given)
{
    if (const int o = omen_by_text(skill)) return o;
    if (sun_given != moon_given) return sun_given ? Sun : Moon;
    if (skill == kSpeedUp || skill == kFortunesFury) return Sun;
    return skill == kIntervention ? Moon : NoOmen;
}

// The one of these skills that omen_plants() treats differently, as a number for the other PC. 0: any other.
inline int omen_skill_id(std::string_view skill)
{
    return skill == kFocusedForetell ? 1 : skill == kMarkingCard ? 2 : skill == kSearingBond ? 3 : skill == kSpectralSweep ? 4 : 0;
}
inline std::string omen_skill_of(int id)
{
    return std::string(id == 1 ? kFocusedForetell : id == 2 ? kMarkingCard : id == 3 ? kSearingBond : id == 4 ? kSpectralSweep : std::string_view{});
}

// What these effects remember between turns (parry count, taunt, Sun and Moon...) travels with each fighter's own numbers in StateSync, under names
// that start like this. Only what isn't 0 is sent, sorted by name, after the game's own numbers.
inline constexpr std::string_view kSharedPrefix = "Coop.";
inline bool is_shared(std::string_view name) { return name.substr(0, kSharedPrefix.size()) == kSharedPrefix; }

template <class Field>
std::vector<Field> shared_only(const std::vector<Field>& all)
{
    std::vector<Field> out;
    for (const auto& f : all) if (is_shared(f.name)) out.push_back(f);
    return out;
}

template <class Field>
bool same_shared(const std::vector<Field>& a, const std::vector<Field>& b)
{
    const auto x = shared_only(a), y = shared_only(b);
    return std::equal(x.begin(), x.end(), y.begin(), y.end(), [](const Field& p, const Field& q) { return p.name == q.name && p.value == q.value; });
}

// The host's state, for a turn that is checked a moment after it began here: what changed here since then stays, the rest is the host's.
template <class Field>
void merge_shared(std::vector<Field>& host, const std::vector<Field>& start, const std::vector<Field>& now)
{
    auto value = [](const std::vector<Field>& v, const std::string& name) -> int64_t { for (const auto& f : v) if (f.name == name) return f.value; return 0; };
    std::vector<std::string> names;
    for (const std::vector<Field>* v : {static_cast<const std::vector<Field>*>(&host), &start, &now})
        for (const auto& f : *v) if (is_shared(f.name) && std::find(names.begin(), names.end(), f.name) == names.end()) names.push_back(f.name);
    std::sort(names.begin(), names.end());
    const std::vector<Field> theirs = shared_only(host);
    host.erase(std::remove_if(host.begin(), host.end(), [](const Field& f) { return is_shared(f.name); }), host.end());
    for (const auto& n : names) {
        const int64_t before = value(start, n), here = value(now, n), v = here != before ? here : value(theirs, n);
        if (v != 0) host.push_back(Field{n, v});
    }
}

// How many Foretell an ally's hit applies to the enemy it hits while the Sun is up. "sun_skill": the skill that brought it.
inline int omen_plants(std::string_view sun_skill, bool skill_hit, bool on_its_target, bool used_mark, bool fire, bool critical)
{
    if (sun_skill == kMarkingCard && on_its_target && used_mark) return kMarkPlants;   // also a hit that is no skill's
    if (!skill_hit) return 0;
    if (sun_skill == kFocusedForetell && on_its_target) return kFocusedPlants;
    if (sun_skill == kSearingBond && fire) return kFirePlants;
    if (sun_skill == kSpectralSweep && critical) return kCritPlants;
    return 1;
}

// The allies' share of Twilight, from the number of Sun and Moon cards that went into it. Measured on Sciel's own hits (build 89): 2 cards 1.5 times, 4 cards twice, whichever they are.
inline double twilight_share(int64_t cards)
{
    return cards > 0 ? std::min(kTwilightPerCard * static_cast<double>(cards), kTwilightMost) : kTwilightDefault;
}

// Stains that are in "before" and no longer in "after".
inline std::vector<int> spent(std::vector<int> before, const std::vector<int>& after)
{
    for (int a : after)
        if (auto it = std::find(before.begin(), before.end(), a); it != before.end()) before.erase(it);
    std::sort(before.begin(), before.end());
    return before;
}

// Mayhem's effect depends on what it spent: four Stains of one kind, and here a Light Stain stands in for no other (Dan's choice). 0: none.
inline int mayhem_element(const std::vector<int>& used)
{
    for (int e : {Fire, Ice, Lightning, Earth, Light}) if (std::count(used.begin(), used.end(), e) >= 4) return e;
    return 0;
}

// Mayhem with four Lightning Stains: 6 to 12 hits, from a value in [0, 1) that both PCs share. The game's own Mayhem hits once per Stain, four
// times; the others are spread over those. Together they do what four "very high" hits would, however many they are.
inline constexpr int kMayhemOwnHits = 4;
inline int mayhem_hits(double u) { return 6 + std::min(6, static_cast<int>(std::clamp(u, 0.0, 1.0) * 7)); }
inline int mayhem_added(int hits, int own) { return own < 1 || own > kMayhemOwnHits ? 0 : (hits - kMayhemOwnHits) * own / kMayhemOwnHits - (hits - kMayhemOwnHits) * (own - 1) / kMayhemOwnHits; }
inline double mayhem_share(int hits) { return kMayhemVeryHigh * kMayhemOwnHits / hits; }

// Thunderfall and Electrify: the Stain that makes their shock conductive, out of those that were there when the skill was chosen and aren't spent on its own effect. 0: none.
inline int second_stain(std::vector<int> start, const std::vector<int>& used)
{
    for (int e : used) if (const auto it = std::find(start.begin(), start.end(), e); it != start.end()) start.erase(it);
    for (int e : {Lightning, Light}) if (std::count(start.begin(), start.end(), e)) return e;
    return 0;
}

// Does a skill that spends these give Lune 1 AP back? Any Stain counts; 0 is an empty place in the game's list.
inline bool pays_back(std::string_view skill, const std::vector<int>& used)
{
    return !skill.empty() && std::any_of(used.begin(), used.end(), [](int e) { return e != 0; });
}

// Does the skill's co-op effect come on with these stains spent? A Light Stain stands in for any other in the game.
inline bool stain_effect(std::string_view skill, const std::vector<int>& used)
{
    auto has = [&](int e) { return std::find(used.begin(), used.end(), e) != used.end(); };
    if (skill == kImmolation) return has(Ice) || has(Light);
    if (skill == kIceLance) return has(Earth) || has(Light);
    if (skill == kThunderfall || skill == kElectrify) return has(Fire) || has(Light);
    if (skill == kMayhem) return mayhem_element(used) != 0;
    if (skill == kEarthRising) return has(Lightning) || has(Light);
    if (skill == kRockslide) {   // Lightning, Ice and Fire
        const auto missing = !has(Lightning) + !has(Ice) + !has(Fire);
        return std::count(used.begin(), used.end(), static_cast<int>(Light)) >= missing;
    }
    if (skill == kRebirth) return std::count_if(used.begin(), used.end(), [](int e) { return e == Lightning || e == Light; }) >= 3;
    if (skill == kWildfire) return std::count_if(used.begin(), used.end(), [](int e) { return e == Ice || e == Light; }) >= 2;
    if (skill == kHealingLight || skill == kThermalTransfer) return std::count_if(used.begin(), used.end(), [](int e) { return e == Earth || e == Light; }) >= 2;
    return false;
}

struct Hero { int spot = -1; int owner = 0; bool alive = true; double hp = 0; };

// The other player's hero that takes the taunted attacks: the one with the most health. -1: nobody left there. In a team with one player only
// (nobody has joined) it is another hero than the taunter.
inline int taunt_target(const std::vector<Hero>& team, int taunter_owner, int taunter = -1)
{
    const bool alone = std::none_of(team.begin(), team.end(), [&](const Hero& h) { return h.owner != taunter_owner; });
    const Hero* best = nullptr;
    for (const auto& h : team) {
        if (!h.alive || (alone ? taunter < 0 || h.spot == taunter : h.owner == taunter_owner)) continue;
        if (!best || h.hp > best->hp || (h.hp == best->hp && h.spot < best->spot)) best = &h;
    }
    return best ? best->spot : -1;
}

// A running taunt stays on its hero (Dan's choice, 2026-12-29) and moves only when that hero is down or gone. One onto the taunter (Gustave's
// Powerful) never moves: it ends with him.
inline int keep_target(const std::vector<Hero>& team, int current, int taunter_owner, int taunter = -1)
{
    for (const auto& h : team) if (h.spot == current && h.alive) return current;
    return current >= 0 && current == taunter ? -1 : taunt_target(team, taunter_owner, taunter);
}

// A living ally of "self", from a value in [0, 1) that both PCs share. -1: none.
inline int random_ally(const std::vector<Hero>& team, int self, double u)
{
    std::vector<int> spots;
    for (const auto& h : team) if (h.alive && h.spot != self) spots.push_back(h.spot);
    if (spots.empty()) return -1;
    std::sort(spots.begin(), spots.end());
    const double at = std::clamp(u, 0.0, 1.0) * static_cast<double>(spots.size());
    return spots[std::min(spots.size() - 1, static_cast<size_t>(at))];
}

// One more of the card that Sciel holds (Dan, 2026-12-31). Of both: the one there is more of. None, or as many of each: Sun.
inline std::string_view held_card(int sun, int moon) { return moon > sun ? "Moon" : "Sun"; }

} // namespace e33::hero_skills
