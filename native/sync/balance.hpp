// Stronger enemies in fights with four heroes. In memory only, on top of the chosen difficulty. The host's numbers count for everyone.
#pragma once

#include <string>
#include "../common/balance.hpp"
#include "../hooks/hookbus.hpp"

namespace e33::balance {

// To call once, before any fight. -e33balance=0 leaves the game's enemies alone (for tests).
void init(HookBus& bus);
// This game's own numbers, for the host to send with each fight.
const std::string& mine();
// Two heroes in merchant fights (sync/duel.cpp)?
bool duo_on();
// This fight: may bosses' own skills do more (sync/skills.cpp)?
bool skills_planned();   // changed skills in a fight, or outside one by this PC's own rules: for the texts in the menus
bool skills_on();
bool bleed_planned();    // the same for bleed
bool shock_planned();    // and for shock
bool frost_planned();    // and for frost
const Rules& planned();  // this fight's rules, outside one this PC's own
const Rules& now();      // this fight's rules
int fight_level();        // level of the enemies, 0: not known

} // namespace e33::balance
