// The card that explains plates comes once per playthrough. The mod's file only keeps the team's level when it was seen (0: never).
#pragma once

namespace e33::plates_card {

// A new game begins at level 1, long before the first enemy with plates.
inline bool new_playthrough(int seen_at_level, int level_now) { return seen_at_level > 0 && level_now > 0 && level_now < seen_at_level; }

} // namespace e33::plates_card
