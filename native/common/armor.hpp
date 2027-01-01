// Armor (Dan's design, December 2026): only the numbers. Heroes wear armor on their pictos, for physical hits; the game's Defense, shown as Magic Defense,
// then counts for all other hits (D75). Enemies have plates: each one blocks a share of every hit, and while one is up a single attack can take only a part of their health.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>

#include "hero_skills.hpp"

namespace e33::armor {

inline constexpr int kMaxPlates = 10;
inline constexpr int kPhysical = 1;           // EAttackType

struct Numbers {
    double plate = 9.5;                       // percent of a hit that each plate blocks: ten block 95
    double limit_one = 20, limit_ten = 5;     // percent of the health that one attack can take at most, with one plate and with ten
    double heavy = 18, medium = 10, light = 5;   // armor of a picto of each kind, in percent of the attack of an ordinary enemy (Hard) where pictos of that level lie
    double curve = 25;                        // a hit that has this many percent of its power equal to the armor is halved
    double broken_bonus = 20;                 // while the enemy is broken its plates are ignored, and physical hits do this many percent more
    double broken_limit = 25;                 // and one attack can take this many percent of the health; 0: no limit
    double twilight_plates = 50;              // percent of the plates that count against Sciel's own hits in Twilight, for the block and the limit
};
inline bool operator==(const Numbers& a, const Numbers& b)
{
    return a.plate == b.plate && a.limit_one == b.limit_one && a.limit_ten == b.limit_ten && a.heavy == b.heavy && a.medium == b.medium && a.light == b.light && a.curve == b.curve && a.broken_bonus == b.broken_bonus && a.broken_limit == b.broken_limit && a.twilight_plates == b.twilight_plates;
}

// Share of a hit that gets through. Halves count: Sciel in Twilight.
inline double plates_let_through(const Numbers& n, double plates)
{
    return 1 - std::clamp(n.plate * std::clamp<double>(plates, 0, kMaxPlates) / 100, 0.0, 0.99);
}

// The most health one attack can take. No plates: no limit (-1).
inline double attack_limit(const Numbers& n, double plates, double max_hp)
{
    if (plates <= 0) return -1;
    const double at = (std::min<double>(plates, kMaxPlates) - 1) / double(kMaxPlates - 1);
    return std::max(1.0, std::floor(max_hp * (n.limit_one + (n.limit_ten - n.limit_one) * at) / 100));
}

// The same while the enemy is broken. Never less than without the Break.
inline double broken_attack_limit(const Numbers& n, double plates, double max_hp)
{
    if (plates <= 0 || n.broken_limit <= 0) return -1;
    return std::max(attack_limit(n, plates, max_hp), std::floor(max_hp * n.broken_limit / 100));
}

// --- Armor of the heroes ---
// Every picto has a kind; the list (Act 1, docs/DECISIONS.md D75) is Claude's suggestion ("a good starting place", Dan, 2027-01-01); each can be changed in balance.txt: "picto HealingMark heavy", or a fixed
// number of armor, "picto HealingMark 40". Pictos that aren't in the list (later acts) count as light. Whatever the kind, a picto never has less armor than the Defense it gives, except for "none".

constexpr char low(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
inline std::string low(std::string_view s) { std::string out(s); for (char& c : out) c = low(c); return out; }

struct Picto { const char* id; const char* name; char kind; };   // the game's name inside, the one on screen in English, h m l or 0
inline constexpr Picto kPictos[] = {
    {"CleansingTint", "Cleansing Tint", 'h'}, {"SosShell", "SOS Shell", 'h'}, {"LastStandShell", "Protecting Last Stand", 'h'}, {"ReviveWithPower", "Powerful Revive", 'h'},
    {"WeakeningMark", "Enfeebling Mark", 'h'}, {"HealingTintEnergy", "Healing Tint Energy", 'h'},
    {"AugmentedAttack", "Augmented Attack", 'm'}, {"FreeAimBurnShot", "Burning Shots", 'm'}, {"FreeAimMarkingShot", "Marking Shots", 'm'}, {"RewardingMark", "Rewarding Mark", 'm'},
    {"SimpleBreaker", "Staggering Attack", 'm'}, {"AugmentedAim", "Augmented Aim", 'm'}, {"BurningMark", "Burning Mark", 'm'}, {"JumpRecovery", "Energising Jump", 'm'},
    {"StunBoost", "Stun Boost", 'm'}, {"HealingMark", "Healing Mark", 'm'}, {"Roulette", "Roulette", 'm'}, {"LastStandCritical", "Last Stand Critical", 'm'},
    {"LastStandSpeed", "Accelerating Last Stand", 'm'}, {"LastStandPowerful", "Empowering Last Stand", 'm'}, {"HealingParry", "Healing Parry", 'm'}, {"PowerOfPain", "Energising Pain", 'm'},
    {"BreakShot", "Breaking Shots", 'm'}, {"AutoShell", "Auto Shell", 'm'}, {"Teamwork", "Teamwork", 'm'}, {"DeathBombPhysical", "Death Bomb", 'm'},
    {"Dodger", "Dodger", 'l'}, {"CritChanceBurn", "Critical Burn", 'l'}, {"BootyHunter", "Dead Energy II", 'l'}, {"PowerfulStrike", "Empowering Attack", 'l'},
    {"Versatile", "Versatile", 'l'}, {"DefenslessStrike", "Exposing Attack", 'l'}, {"EnergyBreak", "Energising Break", 'l'}, {"CounterUpdragdeA", "Augmented Counter I", 'l'},
    {"AttackLifesteal", "Attack Lifesteal", 'l'}, {"InitialAp+1A", "Energising Start I", 'l'}, {"InitialAp+1B", "Energising Start II", 'l'}, {"InitialAp+1C", "Energising Start III", 'l'},
    {"Breaker", "Breaker", 'l'}, {"CriticalMoment", "Critical Moment", 'l'}, {"SoloFighter", "Solo Fighter", 'l'}, {"Augmented1stStrike", "Augmented First Strike", 'l'},
    {"FirstOffensive", "First Offensive", 'l'}, {"BreakingCounter", "Breaking Counter", 'l'}, {"FirstStrike", "First Strike", 'l'}, {"Confident", "Confident", 'l'},
    {"SosPower", "SOS Power", 'l'}, {"AP+1Attack", "Energising Attack I", 'l'},
    {"ManOfParry", "Perilous Parry", '0'}, {"LastStand", "At Death's Door", '0'}, {"AutoDeath", "Auto Death", '0'},
};
using Pictos = std::map<std::string, std::string>;   // lines of balance.txt: inside name in small letters -> heavy, medium, light, none or a number

inline bool picto_rule(const std::string& what)
{
    return what == "heavy" || what == "medium" || what == "light" || what == "none" || (!what.empty() && what.size() <= 5 && what.find_first_not_of("0123456789") == std::string::npos);
}

inline std::string picto_kind(const Pictos& own, const std::string& id)
{
    const std::string key = low(id);
    if (const auto it = own.find(key); it != own.end()) return it->second;
    for (const Picto& p : kPictos) if (low(p.id) == key) return p.kind == 'h' ? "heavy" : p.kind == 'm' ? "medium" : p.kind == '0' ? "none" : "light";
    return "light";
}

// The picto with this name on screen, "" if there is none in the list. In English only: a way out where the menu doesn't say which item it shows.
inline std::string picto_named(const std::string& shown)
{
    const std::string key = low(shown);
    for (const Picto& p : kPictos) if (low(p.name) == key) return p.id;
    return {};
}

// Attack of an ordinary enemy (DT_EnemyArchetype_Regular_Hard) at level 3, 6, 9...: a picto of level 1, 2, 3... lies in an area of that level.
inline double area_attack(int picto_level)
{
    constexpr int k[] = {81, 125, 202, 305, 439, 603, 790, 981, 1196, 1435, 1637, 1848, 2068, 2355, 2693, 3058, 3451, 3871, 4320, 4798, 5150, 5512, 5882, 6385, 6977, 7602, 8258, 8948, 9670, 10426, 11489, 12614, 13801};
    return k[std::clamp<int>(picto_level, 1, static_cast<int>(std::size(k))) - 1];
}

inline int picto_armor(const Numbers& n, const Pictos& own, const std::string& id, int level, double defense)
{
    const std::string kind = picto_kind(own, id);
    if (kind == "none") return 0;
    if (kind[0] >= '0' && kind[0] <= '9') return std::atoi(kind.c_str());
    const double share = kind == "heavy" ? n.heavy : kind == "medium" ? n.medium : n.light;
    return static_cast<int>(std::max(std::lround(area_attack(level) * share / 100), std::lround(std::max(0.0, defense))));
}


// Share of a physical hit that gets through. power: the enemy's attack times what its skill makes of it.
inline double armor_lets_through(const Numbers& n, double armor, double power)
{
    if (armor <= 0 || power <= 0) return 1;
    return 1 - armor / (armor + power * n.curve / 100);
}

// What the game's Defense lets through (measured, 2026-12-31): attack / (attack + 2 x Defense). The hit is raised by the inverse to take Defense out of it.
inline double without_defense(double attack, double defense)
{
    return attack > 0 && defense > 0 ? (attack + 2 * defense) / attack : 1;
}

// A physical hit on a hero against the same hit in the game: only armor holds it back, Defense never does, wherever it comes from (Dan, 2027-01-01: "can only work on everything that is not
// physical"). Above 1 the hit does more than in the game: without pictos, and some very big hits.
inline double physical_hit(const Numbers& n, double armor, double power, double attack, double defense)
{
    return without_defense(attack, defense) * armor_lets_through(n, armor, power);
}

// What takes plates off, by the game's name of the skill, or "counter:<hero>" for that hero's counterattack. more: when the skill has what it is built around:
// Overcharge with full charges, a skill of Maelle's that spends parries, a skill of Lune's that spends the Stain it asks for, a skill of Sciel's on an enemy with Foretell. Once per use, however many hits.
struct Breaks { int plates = 0, more = 0; };
inline bool operator==(const Breaks& a, const Breaks& b) { return a.plates == b.plates && a.more == b.more; }
using Breakers = std::map<std::string, Breaks>;

// Besides a Break, which always does. Only this one early on, and only with full charges: it is cheap, and would be used all the time (Dan, 2026-12-31). A later skill is one more entry here, or a line in balance.txt: "breaker RockSlide 2 2".
inline Breakers default_breakers()
{
    return {{std::string(hero_skills::kOvercharge), {0, 1}}};
}

inline Breaks breaks(const Breakers& all, const std::string& what)
{
    const auto it = all.find(what);
    return it == all.end() ? Breaks{} : it->second;
}

// Spring Meadows (Dan, 2026-12-31): the Portier two, Eveque three; Lancelier, Abbest, Volester and Mime none.
// SM_First_Portier is left out: the game's teaching fight, whose yellow bar needs ten times its health, so nobody can ever break it. The same fight with the game's tutorials off is
// SM_First_Portier_NoTuto, an ordinary Portier. SM_Portier is also the Portier of some later areas.
// The other story bosses of Act 1 (Dan, 2027-01-01: "all of act one story bosses"): the Curator at the Manor, Goblu, the Ultimate Sakapatate, Francois, the Lampmaster.
// None on purpose: Maelle's duel in Lumiere (a Break bar of ten times her health), the lesson in Sciel's skills after the tournament (GV_GestralScielTuto) and Renoir on the cliffs (can't be won).
inline std::map<std::string, int> default_plates()
{
    return {{"SM_Portier", 2}, {"SM_First_Portier_NoTuto", 2}, {"SM_Boss_Eveque", 3},
            // Act 1's other normal enemies (Dan, 2027-01-01: "the rest of act one normal enemies"): the heavy ones, at least 1.5 times an ordinary enemy's health and at most 1.1 times its
            // speed, and from Stone Wave Cliffs on one plate for two light ones. All others have none and get Wards (ward.hpp). Other colors (_Alternative...) go by usual_name.
            {"GO_Bruler", 1}, {"GO_Cruler", 2}, {"AS_PotatoBag_Tank", 2}, {"SC_CultistDualSword", 1}, {"SC_CultistHeavy", 3}, {"SC_CultistMage", 2},
            {"YF_Chevaliere_B", 1}, {"YF_Chevaliere_C", 3}, {"YF_Jar", 2}, {"YF_Glaise", 3},
            {"GO_Curator_JumpTutorial", 2}, {"GO_Curator_JumpTutorial_NoTuto", 2}, {"GO_Goblu", 3}, {"AS_PotatoBag_Boss", 3}, {"EN_Francois", 3}, {"SC_LampMaster", 4},
            // Act 1's Chromatics by kind (see below), the slow Bruler one more, and those from later areas that stand in Act 1: the Troubadour in Flying Waters, the Orphelins in Yellow
            // Harvest (three in one fight), and two on the continent by Gestral Village and Stone Wave Cliffs, the Pelerin and the Benisseur (the guides don't say from which act on).
            {"chromatic", 3}, {"GO_Bruler_ALPHA", 4}, {"FB_Troubadour_Alpha", 3}, {"MM_Pelerin_ALPHA", 3}, {"FB_Benisseur_Alpha", 3},
            {"RE_OrphelinHammer_Alpha", 1}, {"RE_OrphelinSpoon_Alpha", 1}, {"RE_OrphelinNail_Alpha", 1},
            // Other optional bosses. _Quest: the same enemy in a Gestral's or Nevron's quest.
            {"GO_Bourgeon", 3}, {"GO_Bourgeon_Quest", 3}, {"AS_PotatoBag_Boss_Quest", 3}, {"SC_Hexga", 2}, {"YF_Boss_Scavenger", 3}, {"YF_Glaise_Boss", 4},
            // Merchants: two heroes fight them, maybe two who can't Break yet. One plate then only means five attacks at least. The last two come when everyone can have such a skill.
            {"merchant", 1}, {"Merchant_SeaCliff", 2}, {"Merchant_YellowForest", 2},
            // The tournament in Gestral Village and the hidden arena (the same four there): also two heroes with the mod (duel.hpp).
            {"QUEST_BertrandBigHands", 1}, {"QUEST_DominiqueGiantFeet", 1}, {"QUEST_MatthieuTheColossus", 1}, {"QUEST_JulienTinyHead", 1}, {"GV_Sciel_Arena", 1}};
}

// The story has the same enemy under other names: the boss of Spring Meadows is SM_Boss_Eveque_ShieldTutorial while the game's tutorials are on (Dan's fight of 2027-01-01 had no plates),
// and a Portier of another color is SM_Portier_AlternativA to E. The name of the enemy behind such a name, or the name itself. _NoTuto isn't in here: SM_First_Portier is another fight.
inline std::string usual_name(const std::string& enemy)
{
    for (const char* mark : {"_ShieldTutorial", "LuneScript", "_Alternativ"})
        if (const size_t at = enemy.find(mark); at != std::string::npos && at > 0) return enemy.substr(0, at);
    return enemy;
}

// The name for the lines in a fight: SM_Boss_Eveque_ShieldTutorial is "Eveque", SM_Portier_AlternativA "Portier".
inline std::string shown_name(const std::string& enemy)
{
    std::string name = usual_name(enemy);
    if (const size_t at = name.find('_'); at != std::string::npos && at <= 3) name.erase(0, at + 1);
    if (name.starts_with("Boss_")) name.erase(0, 5);
    for (char& c : name) if (c == '_') c = ' ';
    return name;
}

// Kinds of enemies that share one rule, "" for the others. Wards use them too (ward.hpp).
// "chromatic": an enemy of Act 1's areas as a Chromatic one, wherever it stands. Not the Endless Tower's (..._CleaTower), not the three Chevalieres (one fight, a later area),
// and not the Sakapatates (AS_), which are one-hero duels in the hidden arena of a later act.
// "merchant": those of Act 1. Merchant_GestralVillage3 is Delsitra in Act 3; the _Minions are helpers in many fights.
inline std::string kind_of(const std::string& enemy)
{
    if (enemy.ends_with("_Alpha") || enemy.ends_with("_ALPHA"))
        for (const char* area : {"SM_", "GO_", "SC_", "YF_"})
            if (enemy.starts_with(area)) return enemy.starts_with("YF_Chevaliere_") ? "" : "chromatic";
    for (const char* name : {"Merchant_GoblusLair", "Merchant_GestralVillage1", "Merchant_GestralVillage2", "Merchant_SeaCliff", "Merchant_YellowForest"})
        if (enemy == name) return "merchant";
    return {};
}

// How many an enemy starts with: by its own name in the game's files, by its usual name, by its kind, else "boss" or "normal".
inline int plates_for(const std::map<std::string, int>& rules, const std::string& enemy, bool boss)
{
    auto it = rules.find(enemy);
    if (it == rules.end()) it = rules.find(usual_name(enemy));
    if (const std::string kind = kind_of(enemy); it == rules.end() && !kind.empty()) it = rules.find(kind);
    if (it == rules.end()) it = rules.find(boss ? "boss" : "normal");
    return it == rules.end() ? 0 : std::clamp(it->second, 0, kMaxPlates);
}

} // namespace e33::armor
