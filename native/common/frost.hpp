// Frost and freezing (Dan's design, December 2026): only the numbers and what one fighter goes through. Heroes and enemies alike.
// Ice damage gives frost, each frost takes the same amount of speed, whoever has it, so a fast one needs more of it. At half of its own speed it is frozen: it misses
// its turn, takes less physical damage and more from fire. A fire skill thaws it, and nothing follows. Otherwise it comes out by itself: slowed, no frost for some turns, and brittle.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iterator>

namespace e33::frost {

enum Element : int { Physical = 1, Fire = 2, Ice = 3, Earth = 5 };   // EAttackType

struct Numbers {
    double step = 5;             // speed that one frost takes, in percent of the usual speed of an enemy of the fight's level
    double per_hit = 1;          // frost of an ice hit at least
    double share = 3;            // and one more for each time it takes this many percent of the target's health; 0: none
    double most = 40;            // but one hit gives at most this many percent of the frost that freezes this target
    double at = 50;              // frozen once the speed is down to this many percent of its own
    double turns = 1;            // own turns that it misses
    double physical = 75;        // while frozen: percent less physical damage
    double fire = 50;            // and percent more fire damage, for the whole skill that thaws it
    double after_turns = 3;      // own turns that it is slowed, brittle and without frost for, once it comes out by itself
    double after_slow = 25;      // percent of its speed
    double brittle = 25;         // percent more physical and earth damage
    bool by_ally = true;         // an ally's fire skill thaws it, whoever that skill is meant for
    bool only_next = false;      // only an ally right next to it
    bool by_hit = true;          // a fire skill of the other side that hits it thaws it
    bool operator==(const Numbers&) const = default;
};

// Speed of an ordinary enemy by level, from the game's own table (DT_EnemyArchetype_Regular). Heroes of that level are about as fast.
inline double usual_speed(double level)
{
    static constexpr struct { double level, speed; } k[] = {{1, 200}, {3, 221}, {5, 241}, {9, 287}, {12, 326}, {17, 399}, {25, 528}, {33, 671}, {45, 905}, {60, 1225}, {80, 1689}, {99, 2165}, {150, 3572}, {300, 8503}};
    if (level <= k[0].level) return k[0].speed;
    for (size_t i = 1; i < std::size(k); ++i)
        if (level <= k[i].level) return k[i - 1].speed + (k[i].speed - k[i - 1].speed) * (level - k[i - 1].level) / (k[i].level - k[i - 1].level);
    return std::end(k)[-1].speed;
}

// What one frost takes in this fight. Level not known: as if the target were an ordinary one.
inline double step_of(const Numbers& n, int level, double own_speed) { return (level > 0 ? usual_speed(level) : own_speed) * n.step / 100; }

// Frost that freezes a target whose speed nothing else has changed.
inline int needed(const Numbers& n, double own_speed, double step)
{
    return step > 0 ? std::max(1, static_cast<int>(std::ceil(own_speed * (1 - n.at / 100) / step - 1e-9))) : 0;
}

// The same with the speed as the game has it now: fewer while it is slowed. For what is shown.
inline int needed_now(const Numbers& n, double game, double own_speed, double step)
{
    return step > 0 ? std::max(1, static_cast<int>(std::ceil((game - own_speed * n.at / 100) / step - 1e-9))) : 0;
}

// lost: health that the hit took.
inline int gained(const Numbers& n, double lost, double max_hp, double own_speed, double step)
{
    if (lost <= 0 || max_hp <= 0 || step <= 0) return 0;
    const int got = static_cast<int>(n.per_hit) + (n.share > 0 ? static_cast<int>(std::min(1000.0, std::floor(lost / max_hp * 100 / n.share + 1e-9))) : 0);
    return std::min(got, std::max(1, static_cast<int>(std::floor(needed(n, own_speed, step) * n.most / 100))));
}

struct State {
    int frost = 0;
    int frozen = 0;        // own turns still to miss
    int after = 0;         // own turns still slowed, brittle and without frost
    bool begun = false;    // the own turn that runs now counts
    bool any() const { return frost || frozen || after; }
};

// game: the speed as the game has it now, with its own Slow or Rush.
inline double speed(const Numbers& n, const State& s, double game, double step)
{
    if (s.after > 0) return std::max(1.0, game * (1 - n.after_slow / 100));
    return std::max(1.0, game - s.frost * step);
}

// Any loss of speed counts, also the game's own Slow, but there has to be frost.
inline bool freezes(const Numbers& n, const State& s, double game, double own, double step)
{
    return s.frost > 0 && !s.frozen && !s.after && n.turns >= 1 && own > 0 && speed(n, s, game, step) <= own * n.at / 100 + 1e-6;
}

inline void freeze(const Numbers& n, State& s) { s.frozen = static_cast<int>(n.turns); s.begun = false; }
inline void thaw(State& s) { s = {}; }

// Its own turn begins; at its end, what is over. True: it has just come out of the ice by itself.
inline void turn_begins(State& s) { s.begun = s.frozen > 0 || s.after > 0; }
inline bool turn_ends(const Numbers& n, State& s)
{
    if (!s.begun) return false;
    s.begun = false;
    if (s.frozen > 0) {
        if (--s.frozen > 0) return false;
        s.frost = 0;
        s.after = static_cast<int>(n.after_turns);
        return true;
    }
    if (s.after > 0) --s.after;
    return false;
}

// What a hit is multiplied by. thawing: a fire hit of a skill that is thawing it, also the hits after the one that did.
inline double hit_times(const Numbers& n, const State& s, int element, bool thawing)
{
    if (thawing) return 1 + n.fire / 100;
    if (s.frozen > 0) return element == Physical ? 1 - n.physical / 100 : 1;
    if (s.after > 0 && (element == Physical || element == Earth)) return 1 + n.brittle / 100;
    return 1;
}

inline bool ally_thaws(const Numbers& n, int caster_spot, int frozen_spot)
{
    return n.by_ally && caster_spot != frozen_spot && (!n.only_next || std::abs(caster_spot - frozen_spot) == 1);
}

} // namespace e33::frost
