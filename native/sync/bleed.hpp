// Bleed that Sciel's skills leave in Twilight (Dan's design, December 2026). The numbers are in common/bleed.hpp and balance.txt.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../hooks/hookbus.hpp"

namespace e33::bleed {

void init(HookBus& bus);   // after armor and frost
void tick();               // the line on screen
bool paying();             // the damage that arrives right now is bleed, not a hit

// Living enemies that bleed, for the mark at their health bar (ui/plates_ui.cpp).
struct Mark { RC::Unreal::UObject* enemy = nullptr; int spot = 0; bool boss = false; int stacks = 0; };
std::vector<Mark> marks();
int stacks_on(RC::Unreal::UObject* enemy_stats);

// For the comparison between the PCs. Part of hero_skills::shared_fields and set_shared, same rules as there.
std::vector<std::pair<std::string, int64_t>> shared_fields(RC::Unreal::UObject* character);
void set_shared(RC::Unreal::UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted);

} // namespace e33::bleed
