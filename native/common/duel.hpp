// Merchant fights for two. In the game one hero fights a merchant alone, so the other player would only watch. Here the hero that was picked
// gets a second one, from the other player: the one that player chose for it (F3), otherwise their first in the team.
// Only the choice, without the game: sync/duel.cpp does the rest.
#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace e33::duel {

struct Member { std::string name; uint8_t owner = 0; };   // the team outside the fight, in its order

inline bool is_merchant(std::string_view encounter) { return encounter.starts_with("Merchant_"); }

// The hero this player brings along. "" : has none in the team.
inline std::string hero_of(uint8_t player, const std::vector<Member>& team, const std::map<uint8_t, std::string>& chosen)
{
    const auto want = chosen.find(player);
    std::string first;
    for (const auto& m : team) {
        if (m.owner != player) continue;
        if (want != chosen.end() && want->second == m.name) return m.name;
        if (first.empty()) first = m.name;
    }
    return first;
}

// The second hero for a fight that "picked" would do alone: from the first other player who has one. If nobody else has one
// (a game that is open with nobody connected yet), the next one of the team, since the merchant has a helper too. "" : no other hero, or
// "picked" is not in the team.
inline std::string second_hero(const std::string& picked, const std::vector<Member>& team, const std::map<uint8_t, std::string>& chosen)
{
    const auto it = std::find_if(team.begin(), team.end(), [&](const Member& m) { return m.name == picked; });
    if (it == team.end()) return {};
    std::vector<uint8_t> others;
    for (const auto& m : team) if (m.owner != it->owner) others.push_back(m.owner);
    if (others.empty()) {
        const auto next = std::find_if(team.begin(), team.end(), [&](const Member& m) { return m.name != picked; });
        return next == team.end() ? std::string{} : next->name;
    }
    return hero_of(*std::min_element(others.begin(), others.end()), team, chosen);
}

// This player's hero after "now" (F3). "now" itself if it is the only one.
inline std::string next_hero(uint8_t player, const std::string& now, const std::vector<Member>& team)
{
    std::vector<std::string> mine;
    for (const auto& m : team) if (m.owner == player) mine.push_back(m.name);
    if (mine.empty()) return {};
    const auto it = std::find(mine.begin(), mine.end(), now);
    return it == mine.end() ? mine.front() : mine[static_cast<size_t>(it - mine.begin() + 1) % mine.size()];
}

// A fight that the joining player asks the host to start: one or two different heroes of the team.
inline bool valid_heroes(const std::vector<std::string>& heroes, const std::vector<Member>& team)
{
    if (heroes.empty() || heroes.size() > 2 || (heroes.size() == 2 && heroes[0] == heroes[1])) return false;
    return std::all_of(heroes.begin(), heroes.end(), [&](const std::string& h) { return std::any_of(team.begin(), team.end(), [&](const Member& m) { return m.name == h; }); });
}

} // namespace e33::duel
