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

// The living enemies with plates. fight 0: no fight that the mod follows.
struct Plated { RC::Unreal::UObject* enemy = nullptr; int spot = 0, start = 0, left = 0; bool boss = false, broken = false; };   // boss: the game draws its health bar at the top of the screen
struct View { uint64_t fight = 0; uint32_t turn = 0; std::vector<Plated> enemies; };
View view();

// What is left of damage that jumps to this one from a neighbor (shock.cpp): its plates block their share, and its limit per attack counts.
double let_through(RC::Unreal::UObject* stats, double amount);

// Plates left and armor, for the comparison between the PCs. Part of hero_skills::shared_fields and set_shared, same rules as there.
std::vector<std::pair<std::string, int64_t>> shared_fields(RC::Unreal::UObject* character);
void set_shared(RC::Unreal::UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted);

} // namespace e33::armor
