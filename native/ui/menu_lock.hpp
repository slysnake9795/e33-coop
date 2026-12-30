// The other player's hero is greyed out in the game's own hero menus and can't be opened (D41). The undo in builds.cpp stays underneath.
//  - A button that stands for one hero (the row of portraits at the top of the hero pages, Q / E or mouse) is switched off and pale.
//  - The hero cards of the team page are pale; choosing one of the other player's does nothing. Not switched off: the host changes the team there.
//  - A page that shows the other player's hero anyway (the game opens the first of the team) is sent on to one's own hero.
// Heroes are given out in the mod's own menu only (hero_menu.hpp).
#pragma once

#include <string>

namespace e33::menu_lock {

void tick(double dt);                 // game thread, after coop::tick
int count(const std::string& name);   // greyed, blocked, switched, stuck

} // namespace e33::menu_lock
