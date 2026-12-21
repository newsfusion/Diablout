#pragma once

#include "engine/clx_sprite.hpp"
#include "engine/point.hpp"
#include "tables/spelldat.h"

namespace devilution {
struct Player;
struct Monster;

// First slot after the six pages of learned skills. Only in Fallout's spell table.
constexpr SpellID FalloutKick = SpellID::Reflect;

void FalloutInitKick(Player &player);
ClxSprite FalloutKickSprite(const Player &player);
bool FalloutTryKick(Player &player, Point target);
bool FalloutDownTick(const Monster &monster);
ClxSprite FalloutMonsterSprite(const Monster &monster);
Displacement FalloutDownOffset(const Monster &monster);
void FalloutClearKnockdowns();
} // namespace devilution
