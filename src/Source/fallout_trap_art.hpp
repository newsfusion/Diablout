#pragma once

#include <optional>

#include "engine/clx_sprite.hpp"
#include "engine/point.hpp"

namespace devilution {

void FalloutLoadTrapArt();

struct FalloutTrapArt {
	ClxSprite sprite;
	bool triggered;
};

std::optional<FalloutTrapArt> FalloutTrapSprite(Point tile);

} // namespace devilution
