/**
 * @file fallout_temple.hpp
 *
 * Fallout 2 mod: Tristram's church is the entrance of the Temple of Trials (tools/fallout/temple.py). Its open doorway
 * replaces the stairs down: standing in it loads level 1, a click on the entrance walks there, the stairs up from level 1
 * come out in front of it. Tiles come from txtdata\fallout\temple.tsv; without that file (a mod folder older than the
 * engine) or without the mod the town keeps Diablo's stairs.
 */
#pragma once

#include <optional>

#include "engine/point.hpp"
#include "levels/gendung_defs.hpp"

namespace devilution {

struct Player;

/** @brief InitTownTriggers: Tristram's stairs down become the doorway's tiles, each one a way down to level 1. */
void FalloutTempleTriggers();

/** @brief CheckTriggers: a tile of the doorway counts as the threshold, the one trigger. */
Point FalloutTempleThreshold(Point tile);

/** @brief ForceTownTrig: the cursor on the entrance (or next to the doorway) points at the threshold. True if it did. */
bool FalloutTempleCursor();

/** @brief CreateTown: where the hero stands after the stairs up from level 1, in front of the temple. */
std::optional<Point> FalloutTownEntry(lvl_entry entry);

/** @brief The tile a click on the entrance walks to, while the mod's town has the temple. */
std::optional<Point> FalloutTempleTarget();

/**
 * @brief After the town's saved grids are read (LoadGame with `game`, LoadLevel without): items lying where the temple's walls
 * or doorway are now go to the nearest free ground; with `game`, a hero standing or walking there stands in front of the temple.
 */
void FalloutTempleAfterLoad(bool game);

/** @brief FALLOUT_AUTOTEST_TEMPLE is set (with FALLOUT_AUTOTEST). */
bool FalloutTempleAutotestActive();

/** @brief FALLOUT_AUTOTEST_TEMPLE: click the entrance from the road, walk in, level 1, the stairs back up, a save from before. */
void FalloutAutotestTemple(Player &player, int tick);

} // namespace devilution
