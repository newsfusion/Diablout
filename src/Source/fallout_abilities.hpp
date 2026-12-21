#pragma once

#include "engine/point.hpp"
#include "tables/spelldat.h"

namespace devilution {

struct Player;

/** Dispatch a learned ability after checking its cost and cooldown. Gear uses the original scroll route. */
bool FalloutApplyAbility(Player &player, SpellID id, Point src, Point dst, int level);

} // namespace devilution
