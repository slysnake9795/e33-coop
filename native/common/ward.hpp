// Wards (Dan's design, January 2027): an enemy's shield against ailments, beside the plates. Only the numbers and what one enemy's Wards go through.
// While one is up, its owner takes no frost, no shock and no new Burn. Damage of any element wears it down and hurts as usual; physical hits and bleed pass it by.
// Gone for the fight, but a boss gets one back after each freeze and each Overload.
#pragma once

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <string>

namespace e33::ward {

constexpr int kMaxWards = 10;

struct Numbers {
    double share = 35;   // a Ward takes as much damage as this percent of an ordinary enemy's health at the fight's level: about one good elemental hit
    double back = 1;     // Wards that a boss gets back after a freeze or an Overload, never more than it began with
    bool operator==(const Numbers&) const = default;
};

// Act 1's story bosses (Dan, 2027-01-01). Found like plates (armor::plates_for): also under a boss's other names in the story, by kind ("chromatic", "merchant"), and by "boss" and "normal".
// The Curator, the Chromatics, the merchants and the optional bosses are Claude's numbers: by speed, two at most, one for slow ones and in the meadows. A merchant is no boss for the game: its Ward doesn't come back.
inline std::map<std::string, int> default_wards()
{
    return {{"SM_Boss_Eveque", 1}, {"GO_Goblu", 2}, {"AS_PotatoBag_Boss", 2}, {"EN_Francois", 1}, {"SC_LampMaster", 3},
            {"GO_Curator_JumpTutorial", 1}, {"GO_Curator_JumpTutorial_NoTuto", 1},
            {"chromatic", 2}, {"SM_Lancelier_Alpha", 1}, {"SM_Abbest_Alpha", 1}, {"SM_Portier_ALPHA", 1}, {"SM_Volester_ALPHA", 1},
            {"SM_Boss_Eveque_Earth_ALPHA", 1}, {"SM_Boss_Eveque_Fire_ALPHA", 1}, {"SM_Boss_Eveque_Ice_ALPHA", 1}, {"SM_Boss_Eveque_Lightning_ALPHA", 1},
            {"GO_Bruler_ALPHA", 1}, {"GO_Cruler_ALPHA", 1}, {"GO_Bourgeon_ALPHA", 1}, {"SC_CultistMage_ALPHA", 1}, {"YF_Glaise_ALPHA", 1}, {"YF_Jar_ALPHA", 1},
            {"FB_Troubadour_Alpha", 2}, {"MM_Pelerin_ALPHA", 2}, {"FB_Benisseur_Alpha", 2}, {"RE_OrphelinHammer_Alpha", 1}, {"RE_OrphelinSpoon_Alpha", 1}, {"RE_OrphelinNail_Alpha", 1},
            {"GO_Bourgeon", 1}, {"GO_Bourgeon_Quest", 1}, {"AS_PotatoBag_Boss_Quest", 1}, {"SC_Hexga", 2}, {"YF_Boss_Scavenger", 2}, {"YF_Glaise_Boss", 2},
            {"merchant", 1},
            // Act 1's normal enemies (Dan, 2027-01-01: "plates and stuff for the rest of act one normal enemies. Wards as well"), one each at most, none in the meadows. YF_Gault: its colors, YF_Gault_Alternativ...
            {"GO_Luster", 1}, {"AS_PotatoBag_Mage", 1}, {"AS_PotatoBag_Ranger", 1}, {"SC_CultistDualSword", 1}, {"SC_CultistFlying", 1}, {"SC_CultistHeavy", 1}, {"SC_CultistMage", 1}, {"SC_Rocher", 1},
            {"YF_Gault", 1}, {"YF_GaultA", 1}, {"YF_GaultB", 1}, {"YF_Potier", 1}, {"YF_Sapling", 1}, {"YF_Chevaliere_A", 1}, {"YF_Chevaliere_B", 1}, {"YF_Chevaliere_C", 1}, {"YF_Jar", 1}, {"YF_Glaise", 1}};
}

// Health of an ordinary enemy by level, from the game's own table (DT_EnemyArchetype_Regular_Hard), at most 3 percent off up to level 99.
// The same on every difficulty, since what the heroes do doesn't depend on that either.
inline double usual_health(double level)
{
    static constexpr struct { double level, hp; } k[] = {{1, 150}, {2, 193}, {3, 232}, {5, 446}, {8, 780}, {12, 1448}, {16, 2413}, {20, 3733}, {25, 5723}, {33, 10136}, {45, 21698}, {60, 60227}, {80, 171672}, {99, 386350}, {150, 727740}, {300, 2050360}};
    if (level <= k[0].level) return k[0].hp;
    for (size_t i = 1; i < std::size(k); ++i)
        if (level <= k[i].level) return k[i - 1].hp * std::pow(k[i].hp / k[i - 1].hp, (level - k[i - 1].level) / (k[i].level - k[i - 1].level));
    return std::end(k)[-1].hp;
}
// Level 0: not known, then there are no Wards.
inline int strength(const Numbers& n, int level) { return level > 0 ? std::max(1, static_cast<int>(std::lround(usual_health(level) * n.share / 100))) : 0; }

struct State { int start = 0, left = 0, worn = 0; };   // worn: damage that the one that goes next has taken

inline bool wears(int element) { return element > 1; }   // EAttackType: 1 is physical, 0 nothing at all

// One hit. What is more than a Ward can take goes on to the next one. Returns how many it broke.
inline int wear(State& s, int strong, double lost)
{
    if (s.left <= 0 || strong <= 0 || lost <= 0) return 0;
    const long long all = s.worn + std::llround(std::min(lost, 1e12));
    const int broke = static_cast<int>(std::min<long long>(s.left, all / strong));
    s.left -= broke;
    s.worn = s.left > 0 ? static_cast<int>(all - static_cast<long long>(broke) * strong) : 0;
    return broke;
}

inline bool give_back(const Numbers& n, State& s)
{
    const int left = std::min(s.start, s.left + static_cast<int>(n.back));
    if (left <= s.left) return false;
    s.left = left;
    return true;
}

// Which picture the Ward that goes next has: 0 whole, 1 to 3 more and more drained.
inline int look(const State& s, int strong)
{
    if (s.worn <= 0 || strong <= 0) return 0;
    const double f = static_cast<double>(s.worn) / strong;
    return f < 0.375 ? 1 : f < 0.625 ? 2 : 3;
}

} // namespace e33::ward
