// Plates of enemies, and the heroes' armor from their pictos (Dan's design, December 2026). The numbers are in common/armor.hpp and balance.txt.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../hooks/hookbus.hpp"

namespace e33::armor {

void init(HookBus& bus);
void tick();             // the line on screen

// The enemy with plates that is shown (the first one that lives). fight 0: no fight that the mod follows; start 0: no plates in it.
struct View { uint64_t fight = 0; uint32_t turn = 0; int start = 0, left = 0; bool broken = false; };
View view();

// Plates left and armor, for the comparison between the PCs. Part of hero_skills::shared_fields and set_shared, same rules as there.
std::vector<std::pair<std::string, int64_t>> shared_fields(RC::Unreal::UObject* character);
void set_shared(RC::Unreal::UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted);

} // namespace e33::armor
