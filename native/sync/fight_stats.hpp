// One line per fight in the log ("fight_summary"): how long it took, who did and took how much damage, the biggest hits, who fell. Only written down,
// nothing in the fight is changed. In a test also one line per hit ("fight_hit").
#pragma once

#include <string>

#include "../hooks/hookbus.hpp"

namespace e33::fight_stats {

void init(HookBus& bus);
// Writes the line of a fight that is still going, with result -1.
void close();
// All of a fighter's stats as the game holds them, {"1":160,"3":27,…} by E_jRPG_StatType. "base": before the changes of this fight.
std::string stats_json(RC::Unreal::UObject* stats, bool base = false);

} // namespace e33::fight_stats
