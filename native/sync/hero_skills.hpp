// Co-op effects added to the heroes' starting skills (Dan's choices, 2026-12-29). The skills keep everything they do in the game.
#pragma once

#include <string>
#include <vector>

#include "../hooks/hookbus.hpp"

namespace e33::hero_skills {

void init(HookBus& bus);
void subscribe_targets(HookBus& bus);   // after the mod's own draw of a target (coop_hooks.cpp)
void test_sure_crits(const std::vector<std::string>& skills);   // test only: every hit of these hero skills is critical
void tick();                            // hooks on classes whose path is read from the game, once a fight

int parry_count(int& spot);             // Maelle's parry count and place, for the tag on screen; -1: nothing to show
int taunted_spot();                     // the hero that a running taunt sends the attacks to, -1: no taunt

} // namespace e33::hero_skills
