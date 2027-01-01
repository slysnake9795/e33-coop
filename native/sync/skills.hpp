// Bosses whose own skills do more in a co-op fight, instead of having helpers (common/lineups.hpp). So far: Goblu.
#pragma once

#include <string>
#include <vector>

#include "../hooks/hookbus.hpp"

namespace e33::skills {

void init(HookBus& bus);

// Also for landed.cpp.
std::vector<std::string> callers(RC::Unreal::FFrame* f);          // functions and sequences that led here, nearest first
bool take_ap(RC::Unreal::UObject* hero_stats, int amount = 1);    // false: there was none to take
bool petank_helper(RC::Unreal::UObject* who);

} // namespace e33::skills
