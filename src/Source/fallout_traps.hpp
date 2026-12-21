#pragma once

#include <vector>

#include "engine/point.hpp"
#include "tables/spelldat.h"

namespace devilution {

struct Player;
struct Monster;

// Kind follows the final three entries of skills.ABILITIES. Zero ticks means armed.
struct FalloutTrap {
	Point tile;
	int kind;
	int level;
	int remaining;
};

std::vector<FalloutTrap> &FalloutTraps();
const FalloutTrap *FalloutTrapAt(Point tile);
bool FalloutTrapSlowed(const Monster &monster);
bool FalloutPlaceTrap(Player &player, SpellID id, Point tile, int level);
void FalloutTrapTick();
/** Reads traprules.tsv again on next use (called with the ground data at start and when mods change). */
void FalloutForgetTrapRules();
void FalloutAutotestTraps(Player &player, int tick);
bool FalloutTrapHit(const Player &player, Monster &monster, const FalloutTrap &trap, int damage);

constexpr bool IsFalloutTrapSkill(SpellID id)
{
	return id >= SpellID::LightningWall && id <= SpellID::Warp;
}

} // namespace devilution
