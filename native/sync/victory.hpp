// A player who stays on the victory screen: left alone until the other player needs them (D59).
#pragma once

#include "../protocol/messages.hpp"

namespace e33::victory {

void subscribe();
void tick();
void reset();
bool open();              // the victory screen stands here
bool just_left();         // it closed a moment ago: what the game does by itself after a fight (the talk goes on, a scene) comes first
double left_at();         // when it closed last, in the mod's own time
// Host: a fight that the other player has run into while the screen stands here. It starts once this player is back in the level. false: no such screen.
bool keep_request(uint8_t player, const proto::BattleStart& rq);

} // namespace e33::victory
