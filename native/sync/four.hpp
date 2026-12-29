// Four heroes in a fight (the game allows three). Everything is done in memory, for this launch only: no game file is changed.
#pragma once

#include "../hooks/hookbus.hpp"

namespace e33::four {

// To call once, before any fight. -e33fourheroes=0 leaves the game's limit of three (for tests).
void init(HookBus& bus);
// Game thread: party limit and team menu.
void tick(double dt);
// The team menu's own limit, raised now (its class is loaded if needed). Number of constants found, 2 expected.
int raise_team_menu();

} // namespace e33::four
