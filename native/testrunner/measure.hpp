// Test runner only: reads the game's own numbers (tables, heroes' stats, pictos, what Defense does) and sets heroes and enemies to a chosen level, for data-test.ps1.
// Everything happens in memory, no save is written.
#pragma once

#include <string>

#include "../common/minijson.hpp"
#include "../hooks/hookbus.hpp"

namespace e33::testrunner::measure {

// "builds": {"Frey": {"level": 8, "weapon": 3, "attributes": "damage"|"tank"|"mixed", "pictos": ["Dodger"], "picto_level": 3}}
bool apply_builds(const json::Value& builds, std::string& err);
// "enemy_level": 19 for the fight, whatever area it is started in; 0: the game decides
void set_enemy_level(const std::string& encounter, int level);
// {"do":"measure","what":"tables"|"pictos"|"heroes"}: true when it is over
bool step(const json::Value& st, bool first);
// "defense_curve": true: the enemy's Defense is changed from one turn of a hero to the next, and the game's own formula is asked
void init(HookBus& bus, const json::Value& scenario);
void on_turn(RC::Unreal::UObject* actor, bool counter, int turn);

} // namespace e33::testrunner::measure
