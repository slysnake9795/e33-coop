// The plates of an enemy as pictures behind the end of its health bar, and the one card that explains them (Dan, 2026-12-31).
// On by default since the test of 2026-12-31 (build 158); launch option -e33platesui=0 turns both off. The line of text at the top of the screen (armor.cpp) is there either way.
#pragma once

#include <string>

namespace e33::plates_ui {

void tick(double dt);        // game thread
bool card_open();            // the card is being read here: the fight waits (explore_narrative.cpp)
double card_open_for();      // seconds
void close_card(const char* why);
int count(const std::string& name);   // for the tests

} // namespace e33::plates_ui
