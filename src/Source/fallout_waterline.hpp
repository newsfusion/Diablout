#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "engine/point.hpp"
#include "engine/surface.hpp"
#include "tables/monstdat.h"

namespace devilution {

extern bool FalloutWaterlineCampaign;
_monster_id WaterlineGuardType();
std::vector<Point> WaterlineGuardPosts();
void InitWaterline();
bool DrawWaterline(const Surface &out, Point tile, Point screen, int light, bool floor);
std::string_view WaterlineObservation(Point position);
std::optional<Point> WaterlineLocation();
bool CheckWaterline();

} // namespace devilution
