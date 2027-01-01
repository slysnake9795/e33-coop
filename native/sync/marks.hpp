// A Mark that a hero puts on an enemy is for the others (Dan, 2027-01-01: "coop baby", docs/DECISIONS.md D74). Whoever placed it hits as if it weren't there and
// leaves it on. With every other hero down it is free for its own hero too.
#pragma once

#include "../hooks/hookbus.hpp"

namespace e33::marks {

void init(HookBus& bus);   // before everything that looks at a hit
// There is a Mark on this enemy (stats) that this hero may use.
bool usable(RC::Unreal::UObject* stats, RC::Unreal::UObject* hero);

} // namespace e33::marks
