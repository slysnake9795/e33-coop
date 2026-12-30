// The other player's hero is greyed out in the game's own hero menus and can't be opened (D41). The undo in builds.cpp stays underneath.
//  - The functions that show a hero get one's own instead of the other player's, so no page ever begins to show the other.
//  - Q / E go on to one's next own hero, or do nothing. The other's portrait is pale and switched off.
//  - The hero cards of the team page are pale; choosing one of the other player's does nothing. Not switched off: the host changes the team there.
//  - A picto that the other player's hero wears is pale and can't be taken.
//  - Any other page where something is spent on hero cards (the Curator's Lumina page): the other's cards are pale, switched off, and a click isn't answered.
// In the hero menus and at the Curator in the camp.
// Heroes are given out in the mod's own menu only (hero_menu.hpp).
#pragma once

#include <string>

namespace e33::menu_lock {

void tick(double dt);                 // game thread, after coop::tick
int count(const std::string& name);   // greyed, blocked, redirected, put_back, stuck

} // namespace e33::menu_lock
