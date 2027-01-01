// Frost, freezing and what follows (Dan's design, December 2026), on heroes and enemies. The numbers are in common/frost.hpp and balance.txt.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../hooks/hookbus.hpp"

namespace e33::frost {

void init(HookBus& bus);   // after armor
void tick();               // the line on screen
// Living enemies that have frost, are frozen or brittle, for the mark at their health bar (ui/plates_ui.cpp).
struct Mark { RC::Unreal::UObject* enemy = nullptr; int spot = 0; bool boss = false; int frost = 0, needs = 0, frozen = 0, after = 0; };
std::vector<Mark> marks(bool heroes = false);   // heroes: theirs instead, for their portraits
std::vector<RC::Unreal::UObject*> frozen();      // everybody in the ice now (ui/frozen_look.cpp)
bool turn_missed();        // the turn that runs is that of a frozen one: nobody acts in it, also not in the moment until the next one begins
void test_freeze(RC::Unreal::UObject* character);   // test only: gives it just the frost that freezes it

// For the comparison between the PCs. Part of hero_skills::shared_fields and set_shared, same rules as there.
std::vector<std::pair<std::string, int64_t>> shared_fields(RC::Unreal::UObject* character);
void set_shared(RC::Unreal::UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted);

} // namespace e33::frost
