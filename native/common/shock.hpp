// Shock and Overloaded (Dan's design, January 2027): only the numbers and what one fighter goes through. Heroes and enemies alike.
// A critical lightning hit leaves shock, more the more health it takes. While somebody is shocked, a share of each hit on them jumps to whoever stands right next to them, more with every
// stack. Shock is over after their own next turn, Conductive Shock after three. With enough stacks they are Overloaded instead: for three turns every element hurts more, but they have Rush.
#pragma once

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>
#include <vector>

namespace e33::shock {

enum Element : int { Physical = 1, Lightning = 4 };   // EAttackType

struct Numbers {
    double per_hit = 1;          // stacks of a critical lightning hit at least
    double share = 3;            // and one more for each time it takes this many percent of the target's health; 0: none
    double mirror = 60;          // percent of a hit that jumps to each neighbor with all the stacks that it takes to overload
    double turns = 1;            // own turns that shock lasts
    double long_turns = 3;       // Conductive Shock
    double bar = 10;             // an enemy takes the percent of its health that its Break bar holds, divided by this, and "base" more
    double usual = 13;           // stacks of a hero, and of a normal enemy whose bar says nothing
    double boss = 15;            // and of such a boss
    double over_turns = 3;       // own turns that it stays Overloaded, without new shock
    double weak = 25;            // percent more damage of every element then, not physical
    double first = 25;           // percent of a hit that jumps with next to no stacks; from here it grows to "mirror"
    double base = 5;             // see "bar"
    bool operator==(const Numbers&) const = default;
};

// bar: percent of its health, as the game ships it. Over 100 no hit could ever fill it (small enemies have 120 to 160, a few others 1000 and more): that is no measure. 0: not known.
inline int needed(const Numbers& n, bool hero, double bar, bool boss)
{
    if (hero || n.bar <= 0 || bar <= 0 || bar > 100) return std::max(1, static_cast<int>(hero || !boss ? n.usual : n.boss));
    return std::max(1, static_cast<int>(std::lround(n.base + bar / n.bar)));
}

// lost: health that the critical hit took. No limit: whoever builds for it may overload somebody on the first turn (Dan).
inline int gained(const Numbers& n, double lost, double max_hp)
{
    if (lost <= 0 || max_hp <= 0) return 0;
    return static_cast<int>(n.per_hit) + (n.share > 0 ? static_cast<int>(std::min(1000.0, std::floor(lost / max_hp * 100 / n.share + 1e-9))) : 0);
}

struct State {
    int stacks = 0, turns = 0;   // turns: own turns still to end
    bool conductive = false;
    int over = 0;                // own turns still Overloaded
    bool begun = false;          // the own turn that runs now counts
    bool any() const { return stacks || over; }
};

inline void make_conductive(const Numbers& n, State& s)
{
    if (s.stacks <= 0) return;
    s.conductive = true;
    s.turns = std::max(s.turns, static_cast<int>(n.long_turns) + s.begun);
}
// New shock makes all of it last anew.
inline void add(const Numbers& n, State& s, int stacks, bool conductive)
{
    if (stacks <= 0 || s.over > 0) return;
    s.stacks += stacks;
    s.turns = std::max(s.turns, static_cast<int>(n.turns) + s.begun);
    if (conductive) make_conductive(n, s);
}
inline double mirrored(const Numbers& n, const State& s, int needs) { return needs > 0 && s.stacks > 0 ? (n.first + (n.mirror - n.first) * std::min(1.0, static_cast<double>(s.stacks) / needs)) / 100 : 0; }
inline bool overloads(const State& s, int needs) { return s.stacks > 0 && s.over == 0 && s.stacks >= needs; }
inline void overload(const Numbers& n, State& s) { s = {0, 0, false, static_cast<int>(n.over_turns) + s.begun, s.begun}; }
inline double hit_times(const Numbers& n, const State& s, int element) { return s.over > 0 && element > Physical ? 1 + n.weak / 100 : 1; }

inline void turn_begins(State& s) { s.begun = s.any(); }
inline void turn_ends(State& s)
{
    if (!s.begun) return;
    s.begun = false;
    if (s.stacks > 0 && --s.turns <= 0) { s.stacks = s.turns = 0; s.conductive = false; }
    if (s.over > 0) --s.over;
}

// Attacks that the game aims at every enemy (TargetingType 3 and 10) hit the neighbors anyway, so nothing jumps. Two of them pick their targets at random: those do.
inline bool hits_all(int targeting, std::string_view skill)
{
    if (targeting != 3 && targeting != 10) return false;
    auto same = [&](std::string_view b) { return std::equal(skill.begin(), skill.end(), b.begin(), b.end(), [](char x, char y) { return (x | 32) == (y | 32); }); };
    return !same("ThunderFall") && !same("ShadowBringer");
}

// Who stands next to whom: across the line of sight of the other side, not by the places' numbers, since an extra enemy beside a boss has a far one.
struct Stand { int id = 0; double x = 0, y = 0; bool alive = true; };
inline std::vector<int> neighbors(std::vector<Stand> side, double other_x, double other_y, int of)
{
    if (side.empty()) return {};
    double mx = 0, my = 0;
    for (const Stand& s : side) { mx += s.x / side.size(); my += s.y / side.size(); }
    const double dx = mx - other_x, dy = my - other_y, len = std::hypot(dx, dy);
    auto at = [&](const Stand& s) { return len < 1 ? 0 : std::llround((s.y * dx - s.x * dy) / len / 10); };   // steps of 10 cm: two PCs may differ by less
    std::sort(side.begin(), side.end(), [&](const Stand& a, const Stand& b) { const auto p = at(a), q = at(b); return p != q ? p < q : a.id < b.id; });
    const auto me = std::find_if(side.begin(), side.end(), [&](const Stand& s) { return s.id == of; });
    if (me == side.end()) return {};
    std::vector<int> out;
    for (auto it = me; it != side.begin();) if ((--it)->alive) { out.push_back(it->id); break; }
    for (auto it = std::next(me); it != side.end(); ++it) if (it->alive) { out.push_back(it->id); break; }
    return out;
}

} // namespace e33::shock
