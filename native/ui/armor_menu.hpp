// The heroes' armor in the game's own menus (D75): "Armor" on every picto and on the hero's page, and Defense under the name Magic Defense, since it no longer counts
// against physical hits.
#pragma once

#include <string>

namespace e33::armor_menu {

void tick(double dt);
// For a test: shows the hero's numbers and one worn picto on screen for a while, made from the game's own parts, so that both can be seen without opening a menu.
void sample(const std::string& hero, const std::string& picto, double seconds);

} // namespace e33::armor_menu
