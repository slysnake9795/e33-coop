// Co-op effects added to the heroes' starting skills (Dan's choices, 2026-12-29). The skills keep everything they do in the game.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../hooks/hookbus.hpp"

namespace e33::hero_skills {

void init(HookBus& bus);
void subscribe_targets(HookBus& bus);   // after the mod's own draw of a target (coop_hooks.cpp)
void test_sure_crits(const std::vector<std::string>& skills);   // test only: every hit of these hero skills is critical
void test_set_parries(int n);           // test only: Maelle's count
void tick();                            // hooks on classes whose path is read from the game, once a fight

int parry_count(int& spot);             // Maelle's parry count and place, for the tag on screen; -1: nothing to show
// The same gifts as those of the skills, for pictos.cpp.
int parry_stance_ap(RC::Unreal::UObject* hero);   // what the game adds to a parry's AP for Maelle's Defensive stance
void gift_ap(RC::Unreal::UObject* hero, const char* event);
void gift_shell(RC::Unreal::UObject* hero);
void gift_powerful(RC::Unreal::UObject* hero);
void gift_shell(RC::Unreal::UObject* stats, int turns, const char* event);  // heroes and enemies
bool add_shield(RC::Unreal::UObject* stats, int amount);
void gift_rush(RC::Unreal::UObject* stats, int turns, const char* event);   // heroes and enemies
void gift_heal(RC::Unreal::UObject* hero, RC::Unreal::UObject* by, double share, const char* event);
void gift_raise(RC::Unreal::UObject* hero, RC::Unreal::UObject* by, double share, const char* event);   // a fallen one rises with this share of its health
bool full_charge(RC::Unreal::UObject* gustave);
bool stain_spent();                             // the skill that runs has spent the Stain that its effect asks for
bool conductive();                              // the skill that runs leaves Conductive Shock (sync/shock.cpp)
bool parries_spent();                           // the skill that runs has cashed in Maelle's parries
int foretell_on(RC::Unreal::UObject* enemy_stats);
bool from_burn(HookCtx& ctx);           // Burn, bleed or what jumps from a shocked one that takes its damage, not a hit
int own_twilight(RC::Unreal::UObject* hero);    // Sciel in Twilight: the Sun and Moon cards that went into it, at least 2; else 0

// What these effects remember about one fighter between turns, for the comparison between the PCs (state.cpp): names that start with "Coop.",
// only what isn't 0, sorted by name. set_shared: takes over the host's.
std::vector<std::pair<std::string, int64_t>> shared_fields(RC::Unreal::UObject* character);
void set_shared(RC::Unreal::UObject* character, const std::vector<std::pair<std::string, int64_t>>& wanted);

int taunted_spot();                     // the hero that a running taunt sends the attacks to, -1: no taunt

} // namespace e33::hero_skills
