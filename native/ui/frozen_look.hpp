// A frozen character, hero or enemy, stands still and has an icy surface over its body (Dan, 2026-12-31: D58). Frost, shock and Overloaded have a look on the body as well (D64). Launch option -e33frozenlook=0 turns it off.
#pragma once

namespace e33::frozen_look {

void tick(double dt);   // game thread
bool showing();         // test only: the trial of looks runs, the heroes wait

} // namespace e33::frozen_look
