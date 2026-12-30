// The mod's own menu for who plays which hero (F5): the host gives the heroes out with the arrow keys, the other player can only look.
// Nowhere else: the game's menus grey out the other player's hero (menu_lock.hpp), and the Coop panel of the pause menu only shows who has whom.
#pragma once

#include <string>

namespace e33::hero_menu {

void tick(double dt);                 // game thread, after coop::tick
bool open();
bool test_key(const std::string& key);   // test runner: "open", "up", "down", "left", "right"
int count(const std::string& name);   // opened, changes, refused, built, build_errors

} // namespace e33::hero_menu
