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
//   {"op":"enemy","from":1100}     near the closest enemy: writes down how the stand-in's game moves it, then meets it ("max_s": 70)
//                                  "catches":true: once it stands still, the hero waits in front of it and the enemy has to come and catch it
// True when the step is over. err: the step can't be done at all.
bool step(const json::Value& st, bool first, double t, float dt, std::string& err);
int count(const std::string& name);   // metric "hero_walk:<name>"
// The closest spot that the game marks as walkable, within 60 to the sides and `height` up or down.
bool walkable(const double around[3], double out[3], double height = 200);

} // namespace e33::testrunner::hero_walk
