// Test runner steps for the game's own followers (BP_Pawn_AICompanion_<hero>_C): can the mod walk one where it wants?
// Only used by a test scenario ({"do":"follower","op":...}), never in a normal game. See tools/dev/walk-test.ps1.
#pragma once

#include <string>

#include "../common/minijson.hpp"

namespace e33::testrunner::follower_test {

//   {"do":"follower","op":"dump"}                         what the followers, their controller and the player's follower components are made of
//   {"do":"follower","op":"scout"}                        the player walks out in a direction with open ground, the path is kept, and he is put back
//        "far": how far (1200)
//   {"do":"follower","op":"play","hero":"Lune"}           the player becomes that hero (Gustave: "Frey")
//   {"do":"follower","op":"show","hero":"Noah"}           is that hero's follower there to be seen (Gustave: "Noah")? If not, tries ways to bring it
//   {"do":"follower","op":"watch","s":4}                  only writes down where everybody is
//   {"do":"follower","op":"walk","method":"input"}        the follower walks the kept path alone, waits at its end, and is given back to the game
//        "method": input | quiet | quiet2 | moveto | place | best ; "hold_s" ; "sprint":true ; "keep":true = not given back (for a fight while away)
//   {"do":"follower","op":"release"}                      gives the follower back to the game
//   {"do":"follower","op":"run"}                          the player walks the kept path to its end and back ("sprint":true), whatever the followers do
//   {"do":"follower","op":"home"}                         the player is put back at the start of the path
//   {"do":"follower","op":"enemies_on"}                   the enemies that "scout" made harmless are given back to the game
// True when the step is over. err: the step can't be done at all.
bool step(const json::Value& st, bool first, double t, float dt, std::string& err);
int count(const std::string& name);   // metric "follower:<name>"

} // namespace e33::testrunner::follower_test
