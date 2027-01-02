// The state of the world on two PCs, compared: which differences matter, and which are remembered instead of loading the host's game again (docs/DECISIONS.md D78).
#pragma once

#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace e33::world_diff {

using Leaves = std::vector<std::pair<std::string, std::string>>;

// Enemies beaten: without the count, and without a duel with a merchant. The mod starts that one under a name of its own on the PC that the
// talk didn't start it on, and the host's whole game was loaded again for it (two PCs, 2027-01-01, 19:21).
inline Leaves battled(Leaves in)
{
    std::erase_if(in, [](const auto& kv) { return kv.first.find('#') != std::string::npos || kv.first.find("{E33CoopTest}") != std::string::npos; });
    return in;
}

// Things used in the levels that are there on one PC only.
struct Kept {
    std::set<std::string> only_host, only_here;
    bool empty() const { return only_host.empty() && only_here.empty(); }
    void clear() { only_host.clear(); only_here.clear(); }
};

inline bool chest(std::string_view key) { return key.find("ChestID_") != std::string_view::npos; }

inline Kept difference(const Leaves& here, const Leaves& host)
{
    Kept k;
    std::set<std::string> a, b;
    for (const auto& [n, v] : here) a.insert(n);
    for (const auto& [n, v] : host) b.insert(n);
    for (const auto& n : b) if (!a.count(n)) k.only_host.insert(n);
    for (const auto& n : a) if (!b.count(n)) k.only_here.insert(n);
    return k;
}

// A chest that only one PC has opened is worth loading the host's game for. A door, a target or a journal isn't: 5 to 8 seconds of standing still, and the
// next one differs again.
inline bool worth_loading(const Kept& k)
{
    return std::any_of(k.only_host.begin(), k.only_host.end(), [](const auto& n) { return chest(n); })
        || std::any_of(k.only_here.begin(), k.only_here.end(), [](const auto& n) { return chest(n); });
}

// This PC's list as the host's would be if nothing but the remembered differences stood between them. One that has come to both by now no longer counts
// here, so the lists differ once more and are compared anew.
inline Leaves as_on_host(Leaves here, const Kept& k)
{
    std::erase_if(here, [&](const auto& kv) { return k.only_here.count(kv.first) != 0; });
    for (const auto& n : k.only_host)
        if (std::none_of(here.begin(), here.end(), [&](const auto& kv) { return kv.first == n; })) here.emplace_back(n, "1");
    std::sort(here.begin(), here.end());
    return here;
}

} // namespace e33::world_diff
