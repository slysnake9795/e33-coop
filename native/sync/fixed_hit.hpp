// Damage of the mod's own that is no hit: an exact number of health, past shields and the game's own sums (bleed.cpp, shock.cpp).
#pragma once

#include <string>

#include "../hooks/hookbus.hpp"

namespace e33::fixed_hit {

void init(HookBus& bus);   // after everything that changes a hit
bool paying();             // the damage that arrives right now is such a number: whatever looks at hits leaves it alone
// Through the game's own ReceiveDamage, so that the number in the air, the death and a boss's phases come with it. Returns the health that it took.
double deal(RC::Unreal::UObject* stats, RC::Unreal::UObject* source, double amount, bool& ok, std::string& info);

} // namespace e33::fixed_hit
