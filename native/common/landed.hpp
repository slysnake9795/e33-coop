// What the enemies of Spring Meadows and all their variants gain when their attack lands (Dan's choices, 2027-01-01: "so you get punished for sucking"). Only the rules and numbers, tested alone.
// Used by sync/landed.cpp. A hit that is parried, dodged, jumped over or taken by a shield doesn't land.
// Seen in the fight logs (about 330 attacks): Portier Effect_AOE (everyone) and Effect_SingleJump (one hero, one hit), Lancelier Effect_FastHit and Effect_SlowHit,
// Abbest Effect_Close and Effect_RangeHit, Volester one hit, fast or slow, Eveque Effect_SkillAOE_Single twice, then Effect_SkillAOE_Everyone.
// The Portier's melee combo and the Abbest's double strike exist as files, but no meadow enemy used them: their effects sit on the attack on one hero, whatever its number of hits.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace e33::landed {

struct Numbers {
    double shell = 3;      // turns of Shell for the Portier when its slam hits everybody, 1 when it hits one
    double shields = 1;    // shields for each ally of a Portier
    double ap = 1;         // AP that the Lancelier's slow attack takes
    double leech = 50;     // percent of the health a Volester takes that it gets back
    double heal = 20;      // percent of an ally's health that an Abbest gives it
    bool operator==(const Numbers&) const = default;
};

enum class Effect { None, Shell, AllyShields, TakeAP, Leech, HealAlly, WardAlly, WardSelf };
// Wards aren't built yet: these two are recognized and logged, and do nothing until then.
inline constexpr bool kWardsExist = false;

inline const char* name(Effect e)
{
    switch (e) {
    case Effect::Shell: return "shell";
    case Effect::AllyShields: return "ally_shields";
    case Effect::TakeAP: return "take_ap";
    case Effect::Leech: return "leech";
    case Effect::HealAlly: return "heal_ally";
    case Effect::WardAlly: return "ward_ally";
    case Effect::WardSelf: return "ward_self";
    default: return "none";
    }
}

// What an attack does: for the enemies whose class or name holds "who", when one of "parts" is in the names of the functions and sequences that led to the hit
// (small letters; none: every attack) and none of "but". All rows that fit count, and each effect once per attack.
// The rows here are the basics of a whole family, in every area (Dan, 2027-01-01: "the bare basics they get now"). A variant gets something on top with a row
// of its own, such as {"Portier_ALPHA", {"delayedaoe"}, {}, Effect::...}.
struct Rule { const char* who; std::vector<const char*> parts, but; Effect effect; };
inline const std::vector<Rule>& rules()
{
    static const std::vector<Rule> all = {
        {"Portier", {"aoe", "crashingdown"}, {}, Effect::Shell},
        {"Portier", {}, {"aoe", "crashingdown"}, Effect::AllyShields},
        {"Lancelier", {"slowhit", "attackslow"}, {}, Effect::TakeAP},
        {"Volester", {}, {}, Effect::Leech},
        {"Abbest", {}, {"range"}, Effect::HealAlly},
        {"Abbest", {"range"}, {}, Effect::WardAlly},
        {"Eveque", {"skillaoe", "aoe_ground"}, {}, Effect::WardSelf},
    };
    return all;
}

// attacker: its class. enemy: its name in the game's tables.
inline std::vector<Effect> effects(std::string attacker, std::string_view enemy, std::vector<std::string> names)
{
    if (enemy == "SM_First_Portier") return {};   // the story's first one only teaches the shot at its weak spot (D53)
    if (attacker.find("ElementalGrunt") != std::string::npos) attacker += " Abbest";   // the class name of most of them
    for (auto& n : names) std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    auto any = [&](const std::vector<const char*>& parts) {
        return std::any_of(parts.begin(), parts.end(), [&](const char* part) { return std::any_of(names.begin(), names.end(), [&](const std::string& n) { return n.find(part) != std::string::npos; }); });
    };
    std::vector<Effect> out;
    for (const Rule& r : rules())
        if ((attacker.find(r.who) != std::string::npos || enemy.find(r.who) != std::string_view::npos) && (r.parts.empty() || any(r.parts)) && !any(r.but)
            && std::find(out.begin(), out.end(), r.effect) == out.end()) out.push_back(r.effect);
    return out;
}

// One attack, hero by hero (by place).
struct Hits { int all = 0, landed = 0; double lost = 0; bool drained = false; };   // drained: its AP went already
using Attack = std::map<int, Hits>;

inline int heroes_hit(const Attack& a) { return static_cast<int>(std::count_if(a.begin(), a.end(), [](const auto& h) { return h.second.landed > 0; })); }
// Every hit of it landed: one parry in a combo is enough to stop the effect.
inline bool whole(const Attack& a) { return !a.empty() && std::all_of(a.begin(), a.end(), [](const auto& h) { return h.second.landed == h.second.all; }); }
inline double health_taken(const Attack& a) { double sum = 0; for (const auto& h : a) sum += h.second.lost; return sum; }

// 1 turn for one hero, the most for everybody the attack was aimed at, in between for the rest.
inline int shell_turns(const Numbers& n, int hit, int aimed)
{
    const int most = static_cast<int>(n.shell);
    if (hit <= 0 || most <= 0) return 0;
    if (hit == 1 || most == 1) return 1;
    if (hit >= aimed) return most;
    return std::clamp(1 + static_cast<int>(std::lround((most - 1.0) * (hit - 1) / (aimed - 1))), 1, std::max(1, most - 1));
}

} // namespace e33::landed
