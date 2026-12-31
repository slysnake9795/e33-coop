// Bleed (Dan's design, December 2026): only the numbers. In Twilight, Sciel's skills leave stacks on an enemy, as many as the Sun and Moon cards that went into that Twilight. Every stack
// counts by itself: a share of what its skill took, paid out over the enemy's own turns, past its plates. Harvest and End Slice use them up.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace e33::bleed {

struct Numbers {
    double percent = 10;     // of the skill's damage, that each stack does in all
    double turns = 3;        // the enemy's own turns that a stack lasts
    double most = 12;        // stacks on one enemy
    double heal = 5, heal_most = 30;   // Harvest: percent of each hero's health for each stack, and at most
    double one_at = 4, all_at = 8;     // stacks that raise one fallen ally, and all of them. 0: never
    double raise = 30;       // percent of their health that they rise with
    double burst = 200;      // End Slice: percent of the damage that was left
    bool operator==(const Numbers&) const = default;
};

inline std::string low(std::string_view s)
{
    std::string out(s);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return out;
}

inline bool drinks(std::string_view skill) { return low(skill) == "harvest"; }
inline bool rips(std::string_view skill) { return low(skill) == "endslice"; }

// Percent of the full number of stacks that a skill leaves, by the game's name of it. "special": the lines of balance.txt, in small letters.
using Special = std::map<std::string, double>;
inline double weight(const Special& special, std::string_view skill)
{
    const std::string s = low(skill);
    if (drinks(s) || rips(s)) return 0;   // these use stacks up
    if (const auto it = special.find(s); it != special.end()) return it->second;
    auto in = [&](std::initializer_list<const char*> names) { return std::any_of(names.begin(), names.end(), [&](const char* n) { return s == n; }); };
    // Slashes: Twilight Slash, Plentiful Harvest, Delaying Slash, Sealed Fate, Phantom Blade, Spectral Sweep, Twilight Dance.
    if (in({"grimprediction", "plentifulharvest", "postponed", "sealedfate", "shadowdrop", "spectralsweep", "twilightdance"})) return 100;
    // Dark magic on several enemies, and the attacks that are more card than scythe.
    if (in({"badomen", "darkwave", "firingshadow", "oursacrifice", "shadowbringer"})) return 50;
    if (in({"foretelling2", "shadowtargeting", "searingbond", "cardweaver", "darkabsorption", "doom", "finalpath"})) return 50;
    return 0;
}

struct Group {               // the stacks that one skill left
    int64_t each = 0;        // hundredths of a health point that each stack takes at the end of each turn
    int stacks = 0, turns = 0;
    int64_t left() const { return each * stacks * turns; }
    bool operator==(const Group&) const = default;
};

struct State {
    std::vector<Group> groups;
    int stacks() const { int n = 0; for (const Group& g : groups) n += g.stacks; return n; }
    double left() const { double n = 0; for (const Group& g : groups) n += static_cast<double>(g.left()) / 100; return n; }
    double next() const { double n = 0; for (const Group& g : groups) n += static_cast<double>(g.each * g.stacks) / 100; return n; }
    bool operator==(const State&) const = default;
};

// Half as many are rounded up. weight: see above.
inline int stacks_for(int cards, double weight) { return weight > 0 ? static_cast<int>(std::ceil(cards * weight / 100 - 1e-9)) : 0; }

// lost: health that the whole skill has taken from this enemy.
inline Group wound(const Numbers& n, double lost, int cards, double weight)
{
    const int turns = static_cast<int>(n.turns), stacks = stacks_for(cards, weight);
    if (!(lost > 0) || n.percent <= 0 || turns < 1 || stacks < 1) return {};
    return {std::max<int64_t>(1, std::llround(std::min(lost, 1e9) * n.percent / turns)), stacks, turns};
}

// Over the limit, the stacks that have the least left go first.
inline State add(State s, const Group& now, const Numbers& n)
{
    if (now.stacks > 0) s.groups.push_back(now);
    while (s.stacks() > static_cast<int>(n.most)) {
        auto least = std::min_element(s.groups.begin(), s.groups.end(), [](const Group& a, const Group& b) { return a.each * a.turns < b.each * b.turns; });
        if (--least->stacks == 0) s.groups.erase(least);
    }
    return s;
}

// One of its turns ends: what it loses now.
inline int pay(State& s)
{
    const double now = s.next();
    for (Group& g : s.groups) --g.turns;
    std::erase_if(s.groups, [](const Group& g) { return g.turns <= 0; });
    return now > 0 ? std::max(1, static_cast<int>(std::lround(now))) : 0;
}

inline double heal_share(const Numbers& n, int stacks) { return std::min(n.heal * stacks, n.heal_most) / 100; }
inline int raises(const Numbers& n, int stacks, int fallen)
{
    if (n.all_at > 0 && stacks >= n.all_at) return fallen;
    return n.one_at > 0 && stacks >= n.one_at ? std::min(1, fallen) : 0;
}
inline int burst(const Numbers& n, double left) { return static_cast<int>(std::lround(std::min(left * n.burst / 100, 1e9))); }

// One group as one number, for the comparison between the PCs.
inline int64_t packed(const Group& g) { return g.each * 10000 + g.stacks * 100 + g.turns; }
inline Group unpacked(int64_t v)
{
    if (v <= 0) return {};
    const Group g{v / 10000, static_cast<int>(v / 100 % 100), static_cast<int>(v % 100)};
    return g.each > 0 && g.stacks > 0 && g.turns > 0 ? g : Group{};
}

} // namespace e33::bleed
