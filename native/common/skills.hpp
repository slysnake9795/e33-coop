// Which of a boss's skills a hit comes from, by the names of the game's functions and sequences that led to it (nearest first).
// Only what doesn't need the game, so that it can be tested alone. Used by sync/skills.cpp.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace e33::skills {

enum class Skill { Unknown, Jumps, Punches, Slam };

inline const char* name(Skill s)
{
    switch (s) {
    case Skill::Jumps: return "jumps";
    case Skill::Punches: return "punches";
    case Skill::Slam: return "slam";
    default: return "unknown";
    }
}

// Goblu. Seen in the logs: JumpAttackActionEvent, SEQ_Goblu_2hitCombo. From the game's text: 3AoECombo (the jumps), Bighit (the slam).
// The slam's event hasn't been seen: Goblu has no other attack, so any other hit from Goblu's own code or sequences is the slam.
inline Skill goblu_skill(const std::vector<std::string>& names)
{
    auto has = [&](const char* part) {
        return std::any_of(names.begin(), names.end(), [&](std::string n) {
            std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return n.find(part) != std::string::npos;
        });
    };
    if (has("jumpattackactionevent") || has("3aoe")) return Skill::Jumps;
    if (has("bighit") || has("big_hit")) return Skill::Slam;
    if (has("combo")) return Skill::Punches;
    for (const char* other : {"flower", "summon", "counter", "weakpoint"}) if (has(other)) return Skill::Unknown;
    return has("goblu") ? Skill::Slam : Skill::Unknown;
}

// The Petanks of Act 1 (Dan's choice, 2026-12-29: "helpers that just" debuff "the players"): whoever fights beside one weakens the heroes it
// hits. Blue has a Volester with Slow, Yellow a Demineur with Powerless (common/lineups.hpp). Orange calls in its own helpers and only takes
// damage once they are gone, so it gets none; the ones it calls in give Slow first, then Powerless. The status without "BP_BattleBuff_", "" : none.
inline std::string_view petank_helper_effect(std::string_view encounter, std::string_view attacker_class, bool has_slow)
{
    if (attacker_class.empty() || attacker_class.find("Petank") != std::string_view::npos) return "";
    if (encounter == "Petank_Blue") return "Slow";
    if (encounter == "Petank_Yellow") return "Powerless";
    if (encounter == "Petank_Orange") return has_slow ? "Powerless" : "Slow";
    return "";
}

} // namespace e33::skills
