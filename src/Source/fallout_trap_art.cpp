#include "fallout_trap_art.hpp"

#include <algorithm>

#include "engine/load_clx.hpp"
#include "fallout_gear.hpp"
#include "fallout_traps.hpp"
#include "levels/dun_tile_data.hpp"
#include "utils/log.hpp"

namespace devilution {
namespace {

OptionalOwnedClxSpriteList TrapArt;

} // namespace

void FalloutLoadTrapArt()
{
	TrapArt = std::nullopt;
	FalloutForgetTrapRules();
	if (!FalloutGearActive())
		return;
	TrapArt = LoadOptionalClx("data\\fallout\\traps.clx");
	if (!TrapArt || TrapArt->numSprites() != 29) {
		TrapArt = std::nullopt;
		LogError("Missing or outdated traps.clx, rerun tools/fallout/convert.py");
	}
}

std::optional<FalloutTrapArt> FalloutTrapSprite(Point tile)
{
	if (!TrapArt || !IsTileVisible(tile))
		return std::nullopt;
	const FalloutTrap *trap = FalloutTrapAt(tile);
	if (trap == nullptr || trap->kind < 0 || trap->kind > 2)
		return std::nullopt;

	// traps.py stores three pressure plates, nine blast frames, five arcs and a twelve-frame fire loop.
	const bool triggered = trap->remaining > 0;
	int frame = trap->kind;
	if (triggered) {
		const int elapsed = std::max(0, 12 - trap->remaining);
		if (trap->kind == 0)
			frame = 3 + elapsed * 9 / 12;
		else if (trap->kind == 1)
			frame = 12 + elapsed * 5 / 12;
		else
			frame = 17 + (std::max(0, 60 - trap->remaining) / 2) % 12;
	}
	return FalloutTrapArt { (*TrapArt)[frame], triggered };
}

} // namespace devilution
