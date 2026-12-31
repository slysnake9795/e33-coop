// Duels for two. In the game one hero fights a merchant or a fighter of the Gestral arena alone, so the other player would only watch. Here the hero that was picked
// gets a second one, from the other player: the one that player chose for it (F3), otherwise their first in the team.
// Only the choice, without the game: sync/duel.cpp does the rest.
#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace e33::duel {

struct Member { std::string name; uint8_t owner = 0; };   // the team outside the fight, in its order

inline bool is_merchant(std::string_view encounter) { return encounter.starts_with("Merchant_"); }

// The Gestral arenas of Act 1, the hidden one and the story's tournament: a dialogue asks for a hero and starts the fight, on both sides.
// Left as in the game: Golgra, the fight that teaches Sciel's skills, and the duels that a scene is built around (prologue, Gustave's last).
inline constexpr std::string_view kArena[] = {"QUEST_BertrandBigHands*1", "QUEST_DominiqueGiantFeet*1", "QUEST_MatthieuTheColossus*1", "QUEST_JulienTinyHead*1", "GV_Sciel*1"};
inline bool is_arena(std::string_view encounter) { return std::find(std::begin(kArena), std::end(kArena), encounter) != std::end(kArena); }
// Any other fight that begins in a talk (the duel with Maelle in the prologue): that talk runs on both PCs and starts it on both, as in the arenas.
inline bool talk_starts_it(std::string_view encounter) { return !is_merchant(encounter); }
inline bool is_duel(std::string_view encounter) { return is_merchant(encounter) || is_arena(encounter); }

// Heroes picked in a dialogue, as one number of a byte: 0 for none or for a hero that isn't known here. At most two.
inline constexpr std::string_view kHeroes[] = {"Frey", "Lune", "Maelle", "Sciel", "Verso", "Monoco"};
inline int pick_code(const std::vector<std::string>& heroes)
{
    if (heroes.empty() || heroes.size() > 2) return 0;
    int code = 0;
    for (size_t i = 0; i < heroes.size(); ++i) {
        const auto it = std::find(std::begin(kHeroes), std::end(kHeroes), heroes[i]);
        if (it == std::end(kHeroes)) return 0;
        code |= static_cast<int>(it - std::begin(kHeroes) + 1) << (4 * i);
    }
    return code;
}
inline std::vector<std::string> pick_heroes(int code)
{
    std::vector<std::string> out;
    for (int c = code; c > 0; c >>= 4) {
        const int i = c & 15;
        if (i == 0 || i > static_cast<int>(std::size(kHeroes)) || out.size() == 2) return {};
        out.emplace_back(kHeroes[i - 1]);
    }
    return out;
}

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
