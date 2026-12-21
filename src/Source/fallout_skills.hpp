#pragma once

#include <string_view>

#include "engine/point.hpp"
#include "fallout_hud.hpp"
#include "tables/spelldat.h"

namespace devilution {
struct Player;

// A learned ability and a consumable can occupy the same numeric slot.
bool FalloutLearnedChannel(SpellType type);
std::string_view FalloutAbilityName(SpellID id);
bool FalloutAbilityAllowedInTown(SpellID id);
bool FalloutAbilityTargeted(SpellID id);
int FalloutEnergyCost(SpellID id);
int FalloutAbilityDuration(const Player &player, SpellID id);
int FalloutLongestAbilityDuration(SpellID id);
FalloutCooldown FalloutAbilityRest(const Player &player, SpellID id);
void FalloutReduceCooldowns(Player &player, int ticks);
bool FalloutCastSkill(Player &player, SpellID id, Point src, Point dst);
void FalloutAutotestSkills(Player &player, int tick);
} // namespace devilution
