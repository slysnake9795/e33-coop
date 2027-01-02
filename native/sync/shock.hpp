// Shock, Conductive Shock and Overloaded (Dan's design, January 2027), on heroes and enemies. The numbers are in common/shock.hpp and balance.txt.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../hooks/hookbus.hpp"

namespace e33::shock {

void init(HookBus& bus);   // after armor, frost, bleed and fixed_hit
void tick();               // the line on screen
// The living ones that are shocked or Overloaded, for the mark at their health bar or portrait (ui/plates_ui.cpp).
struct Mark { RC::Unreal::UObject* who = nullptr; int spot = 0; bool boss = false; int stacks = 0, needs = 0; bool conductive = false; int over = 0; };
std::vector<Mark> marks(bool heroes = false);
bool cast_shocked();   // an enemy that this turn's skill shocked still is, so there is something for a second Stain to extend (hero_skills.cpp)
void test_shock(RC::Unreal::UObject* character);   // test only: one stack short of Overloaded

// For the comparison between the PCs. Part of hero_skills::shared_fields and set_shared, same rules as there.
std::vector<std::pair<std::string, int64_t>> shared_fields(RC::Unreal::UObject* character);
void set_shared(RC::Unreal::UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted);

} // namespace e33::shock
