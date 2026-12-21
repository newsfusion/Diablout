#pragma once

#include "engine/point.hpp"

namespace devilution {
int FalloutInteriorVariant();
struct VaultTiles {
	const char *cel;
	const char *min;
};
VaultTiles FalloutVaultTiles();
int FalloutVaultFloor();
bool FalloutWasteRepository();
bool FalloutContainment();
constexpr bool FalloutRunoffPiece(int piece)
{
	return (piece >= 55 && piece <= 146) || piece == 149 || piece == 151 || (piece >= 153 && piece <= 160);
}
/** Distance to visible runoff or radioactive drums, capped at three (safe). */
int FalloutWasteDistance(Point tile);
} // namespace devilution
