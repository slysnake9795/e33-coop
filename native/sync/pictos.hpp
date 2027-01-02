// Co-op effects of ten Act 1 pictos (Dan's choices, 2026-12-30). They follow the effect, so a Lumina does the same.
#pragma once

#include "../hooks/hookbus.hpp"

namespace e33::pictos {

void before_crit_roll(RC::Unreal::UObject* damages);   // Critical Burn
void init(HookBus& bus);   // after hero_skills::init: see the note on the damage multiplier in pictos.cpp

} // namespace e33::pictos
