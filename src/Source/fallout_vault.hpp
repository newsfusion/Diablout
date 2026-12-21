#pragma once

#include <utility>

#include "engine/light_tables.hpp"
#include "engine/load_cel.hpp"
#include "engine/render/clx_render.hpp"
#include "fallout_mod.hpp"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"

namespace devilution {

// Only the visual lookup changes. The three free-standing stations have
// identical solid footprints. Keep their map IDs intact for gameplay.
inline uint16_t FalloutVaultArt(Point tile, uint16_t piece)
{
	if ((piece != 304 && piece != 308 && piece != 314) || leveltype != DTYPE_HELL
	    || setlevel || currlevel < 13 || currlevel > 16 || !IsFalloutModActive())
		return piece;
	constexpr uint16_t Stations[] = { 304, 308, 314 };
	return Stations[(tile.x / 2 + 2 * (tile.y / 2) + currlevel) % 3];
}

// Show only the foot of a foreground wall when the hero passes behind it.
// Include corner blocks and end caps, leaving lift doors and their signs intact.
inline bool FalloutVaultCutWall(Point tile)
{
	if (leveltype != DTYPE_HELL || setlevel || MyPlayer == nullptr || currlevel < 13 || currlevel > 16)
		return false;
	const int piece = dPiece[tile.x][tile.y];
	if (!(piece <= 44 || (piece >= 162 && piece <= 259)) || !IsTileSolid(tile))
		return false;
	const int dx = tile.x - MyPlayer->position.tile.x;
	const int dy = tile.y - MyPlayer->position.tile.y;
	return dx + dy > 0 && dx + dy <= 7 && dx - dy >= -3 && dx - dy <= 3 && IsFalloutModActive();
}

// Each entrance has two fixed equipment bays on solid tiles. Cable runs
// occupy only the clear apron in front of the threshold, never a wall.
inline void FalloutDrawVaultLanding(const Surface &out, Point tile, Point screen, int light)
{
	if (leveltype != DTYPE_HELL || setlevel || currlevel < 13 || currlevel > 16 || !IsFalloutModActive())
		return;
	const int piece = dPiece[tile.x][tile.y];
	int slot;
	if (FalloutVaultCutWall(tile)) {
		slot = piece == 4 || piece == 5 ? 21 : 20;
	} else if ((piece == 0 || piece == 4) && !TransList[dTransVal[tile.x][tile.y]]) {
		const int along = piece == 0 ? tile.y : tile.x;
		const int across = piece == 0 ? tile.x : tile.y;
		if ((along / 2 + across + currlevel) % 3 != 0)
			return;
		slot = piece == 0 ? 22 : 23;
	} else if (piece == 91 || piece == 87) {
		slot = piece == 91 ? 0 : 1;
		if (piece == 91)
			screen.x -= 28;
	} else {
		if (IsTileSolid(tile) || tile.y < 1)
			return;
		int distance = 1;
		while (distance <= 5 && tile.y >= distance) {
			const Point previous { tile.x, tile.y - distance };
			if (dPiece[previous.x][previous.y] == 82)
				break;
			if (IsTileSolid(previous))
				return;
			++distance;
		}
		if (distance > 5 || tile.y < distance)
			return;
		slot = distance == 1 ? 2 : distance == 5 ? 4 : 3;
	}

	static const OptionalOwnedClxSpriteList Landing = []() -> OptionalOwnedClxSpriteList {
		auto loaded = LoadCelWithStatus("data\\fallout\\vaultlanding", 64);
		if (loaded && loaded->numSprites() == 24)
			return std::move(*loaded);
		return {};
	}();
	if (slot < 5)
		slot += 5 * (currlevel - 13);
	if (Landing)
		ClxDrawTRN(out, screen, (*Landing)[slot], LightTables[light].data());
}

} // namespace devilution
