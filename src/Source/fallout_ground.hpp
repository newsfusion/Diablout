/**
 * @file fallout_ground.hpp
 *
 * Fallout 2 mod: every inventory picture has its own picture on the ground (data: tools/fallout/ground.py). Diablo's drop
 * types (ItemCAnimTbl) still give the sounds and the length of the fall, which is all a save knows of them.
 * With the mod off there are no such pictures and everything here leaves Diablo's drop animations alone.
 */
#pragma once

#include <string_view>

#include "engine/clx_sprite.hpp"
#include "engine/point.hpp"

namespace devilution {

/**
 * @brief Reads the mod's tables (ground.tsv, groundlight.tsv) when it is active, at start and when mods change: on the main
 * thread, so that a mod folder older than the engine ends in a clean error.
 */
void FalloutLoadGroundData();

/** @brief Diablo's drop animations of all types, Hellfire's too: only FALLOUT_AUTOTEST_GROUND=diablo, to compare with before. */
bool FalloutAllDropTypes();

/** @brief Frames of the item falling (any of Diablo's lengths ends in the lying picture) and, last, its shadow; loaded when first asked for. */
OptionalClxSpriteList FalloutGroundSprites(int cursorGraphic);

/** @brief The file those frames come from, empty without the mod. */
std::string_view FalloutGroundPicture(int cursorGraphic);

void FalloutFreeGroundSprites();

/** @brief The light level to draw such a picture with: items darken like the floor of the level they lie on, at about its brightness. */
int FalloutGroundLight(int lightTableIndex);

/** @brief The item whose surroundings the mouse is in, the one in front where they overlap, or -1: the small pictures are as easy to hit as Diablo's large ones. */
int FalloutItemNear(Point tile, Point mouse);

} // namespace devilution
