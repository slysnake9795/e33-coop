// Test runner steps in which a script moves this player's hero, to see how the other player's hero looks and behaves meanwhile (own-heroes.ps1).
// Only used by a test scenario ({"do":"hero_walk","op":...}), never in a normal game. Meanwhile it is written down where every hero in the level is (fl_pos)
// and how smooth the game runs (fl_smooth).
#pragma once

#include <string>

#include "../common/minijson.hpp"

namespace e33::testrunner::hero_walk {

//   {"op":"scout"}                 the hero walks out in a direction with open ground, the path is kept, and the hero is put back. "far": how far (1200)
//   {"op":"run"}                   the hero walks the kept path to its end and back ("sprint":true)
//   {"op":"home"}                  the hero is put back at the start of the path
//   {"op":"watch","s":4}           only writes down
//   {"op":"keys","s":2}            the real W key is held for that long
//   {"op":"claim"}                 takes the lead as a scene would; it is given back by itself
//   {"op":"enemies_on"}            the enemies that "scout" made harmless are given back to the game
//   {"op":"fight"}                 the hero is put near the closest enemy and walks up to it; the enemy has to start the fight
//   {"op":"people","why":"start"}  who is in the level, in the team and known to the game (prologue-test.ps1, like the next four)
//   {"op":"add","hero":"Maelle"}   the hero is put into the game with the story's starting state
//   {"op":"as","hero":"Maelle"}    the player walks as that hero
//   {"op":"team","heroes":"Frey,Maelle"}   the team, and a body for each is asked for
//   {"op":"body","hero":"Maelle"}  that body is shown
// True when the step is over. err: the step can't be done at all.
bool step(const json::Value& st, bool first, double t, float dt, std::string& err);
int count(const std::string& name);   // metric "hero_walk:<name>"

} // namespace e33::testrunner::hero_walk
