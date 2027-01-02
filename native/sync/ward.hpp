// Wards: an enemy's shield against frost, shock and Burn (Dan's design, January 2027). The numbers are in common/ward.hpp and balance.txt.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../hooks/hookbus.hpp"

namespace e33::ward {

void init(HookBus& bus);   // after frost and shock: they still see the Ward that a hit breaks, so that hit gives nothing yet
void tick();               // the line on screen

bool up(RC::Unreal::UObject* stats);                      // no frost and no shock for this one
bool keeps_burn_off(RC::Unreal::UObject* stats);          // no new Burn, also not from the hit that has just broken the last Ward. Burn that is there already goes on
bool fails_burn_roll();                                   // the game rolls for a status right now, and it is a Burn that a Ward keeps off (once for each)
void give_back(RC::Unreal::UObject* stats, const char* why);   // a freeze or an Overload is over: a boss gets one back

// The living enemies that have or had Wards, for their pictures (ui/plates_ui.cpp). look: see common/ward.hpp.
struct Warded { RC::Unreal::UObject* enemy = nullptr; int spot = 0; bool boss = false; int start = 0, left = 0, look = 0; };
std::vector<Warded> view();

// For the comparison between the PCs. Part of hero_skills::shared_fields and set_shared, same rules as there.
std::vector<std::pair<std::string, int64_t>> shared_fields(RC::Unreal::UObject* character);
void set_shared(RC::Unreal::UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted);

} // namespace e33::ward
