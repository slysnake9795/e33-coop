// Our co-op effects in the game's own skill descriptions (skill menu and battle), in the sentence they belong to or as one more paragraph.
// Only while the game is open for co-op, since the effects exist only there; otherwise the game's text comes back.
#pragma once

namespace e33::ui::skill_texts {

void tick(double dt);   // game thread

} // namespace e33::ui::skill_texts
