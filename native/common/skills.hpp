// Which of a boss's skills a hit comes from, by the names of the game's functions and sequences that led to it (nearest first).
// Only what doesn't need the game, so that it can be tested alone. Used by sync/skills.cpp.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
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

} // namespace e33::skills
