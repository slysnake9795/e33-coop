// Co-op effects of pictos (and of the same effects as Luminas): what they depend on, without the game, so that it can be tested alone. Used by sync/pictos.cpp.
#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace e33::pictos {

// The game's own names of the effects (its table of passive effects).
inline constexpr const char* kRewardingMark = "RewardingMark";
inline constexpr const char* kDeadEnergy2 = "BootyHunter";
inline constexpr const char* kEnergisingBreak = "EnergyBreak";
inline constexpr const char* kSosShell = "SosShell";
inline constexpr const char* kHealingMark = "HealingMark";
inline constexpr const char* kCleansingTint = "CleansingTint";
inline constexpr const char* kTeamwork = "Teamwork";
inline constexpr const char* kDeathBomb = "DeathBombPhysical";
inline constexpr const char* kPerilousParry = "ManOfParry";
inline constexpr const char* kCriticalBurn = "CritChanceBurn";
inline constexpr const char* kAll[] = {kRewardingMark, kDeadEnergy2, kEnergisingBreak, kSosShell, kHealingMark, kCleansingTint, kTeamwork, kDeathBomb, kPerilousParry, kCriticalBurn};

// The class of each effect, from the same table (build 84 to 95 logs). Not always "BP_LU_" and the name.
inline std::string_view effect_class(std::string_view id)
{
    if (id == kRewardingMark) return "BP_LU_rewardingMark_C";
    if (id == kDeadEnergy2) return "BP_LU_BootyHunter_C";
    if (id == kEnergisingBreak) return "BP_LU_EnergyBreak_C";
    if (id == kSosShell) return "BP_LU_SosShell_C";
    if (id == kHealingMark) return "BP_LU_HealingMark_C";
    if (id == kCleansingTint) return "BP_LU_CleansingTint_C";
    if (id == kTeamwork) return "BP_LU_Teamwork_C";
    if (id == kDeathBomb) return "BP_LU_DeathBomb_C";
    if (id == kPerilousParry) return "BP_LU_ParryApX2DamageReceivedX2_C";
    if (id == kCriticalBurn) return "BP_LU_CritChanceOnBurn_C";   // the name of its file; its row in the table is not known
    return {};
}

// Numbers to tune.
inline constexpr double kHealingMarkShare = 0.25;    // of the healed ally's own maximum
inline constexpr double kTeamworkPerAlly = 0.10;
inline constexpr double kTeamworkGame = 1.10;        // what the game itself gives while all allies are alive
inline constexpr double kPerilousCounter = 2;
inline constexpr double kCriticalBurnGame = 0.25;    // the critical chance that the game gives on a burning enemy
inline constexpr double kCriticalBurnDamage = 0.25;  // and the critical damage that it gives instead

inline bool same(std::string_view a, std::string_view b)   // the game isn't strict about capitals: BP_LU_rewardingMark_C
{
    auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return low(x) == low(y); });
}

struct Ally { int spot = -1; bool alive = true; double hp = 0, max = 1; };

// The living ally with the lowest share of health, never "self". hurt: only one that misses some. -1: none.
inline int weakest_ally(const std::vector<Ally>& team, int self, bool hurt)
{
    const Ally* best = nullptr;
    auto share = [](const Ally& a) { return a.max > 0 ? a.hp / a.max : 1.0; };
    for (const auto& a : team) {
        if (!a.alive || a.spot == self || (hurt && share(a) > 0.999)) continue;
        if (!best || share(a) < share(*best) || (share(a) == share(*best) && a.spot < best->spot)) best = &a;
    }
    return best ? best->spot : -1;
}

// Teamwork: 10 % for each living ally. What to multiply a hit by, on top of what the game does. A hero without allies keeps the game's own.
inline double teamwork_times(int allies, int living)
{
    if (allies <= 0) return 1;
    return (1 + kTeamworkPerAlly * living) / (living >= allies ? kTeamworkGame : 1);
}

// Statuses that Cleansing Tint takes off the team (without "BP_BattleBuff_" and "_C", from the game's own list of statuses).
inline bool harmful(std::string_view cls)
{
    constexpr std::string_view head = "BP_BattleBuff_", tail = "_C";
    if (!cls.starts_with(head) || !cls.ends_with(tail) || cls.size() <= head.size() + tail.size()) return false;
    cls = cls.substr(head.size(), cls.size() - head.size() - tail.size());
    static constexpr std::string_view bad[] = {"Blight", "Bound", "Burn", "Charmed", "Cursed", "Defenseless", "Dizzy", "Exhaust", "Freeze", "Frozen", "GreaterDefenseless", "GreaterPowerless",
                                               "GreaterSlow", "Inverted", "Marked", "Powerless", "Precision_Blind", "Shock", "Silence", "Slow", "Stun"};
    return std::find(std::begin(bad), std::end(bad), cls) != std::end(bad);
}

} // namespace e33::pictos
