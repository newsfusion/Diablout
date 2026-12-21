#include "fallout_waterline.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>

#include "engine/light_tables.hpp"
#include "engine/load_cel.hpp"
#include "engine/render/clx_render.hpp"
#include "fallout_mod.hpp"
#include "headless_mode.hpp"
#include "levels/dun_tile_data.hpp"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"
#include "levels/trigs.h"
#include "monster.h"
#include "objects.h"
#include "quests.h"
#include "utils/log.hpp"

namespace devilution {

bool FalloutWaterlineCampaign = false;

namespace {

constexpr Displacement Axes[] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
// Paired with tools/fallout/waterline.py. Scenery sits on solid tiles. Only
// footprints and painted arrows extend onto the walkable approach.
struct Scene {
	int frame;
	std::string_view observation;
};

constexpr Scene Scenes[] = {
	{ 0, "Wet tracks. The ghouls fill\ntheir cans at this leak." },
	{ 1, "Empty IV bottles beside\nthe water cans." },
	{ 2, "A toll booth. One brass tag\nper gallon." },
	{ 3, "A jackal painted over\nthe last toll mark." },
	{ 4, "The pump crew's tools.\nJackal property now." },
	{ 5, "The Vipers strip stolen\ngear for parts." },
	{ 6, "Khan repair ticket\nBlue eye for Night Raiders." },
	{ 7, "Empty cradle. The Night\nRaiders got it flying." },
	{ 8, "Teeth marks in the hoses.\nThe drain runs warm." },
	{ 8, "Claw tracks lead from\nthe drain to the pens." },
	{ 9, "P-17. The arrows point\ntoward town." },
	{ 9, "P-17 joins the town main\nabove the mine." },
	{ 10, "Lock 13. Enclave sentries\nguard P-17." },
	{ 11, "Lock 14. P-17 valve\nRemote control only." },
	{ 12, "Lock 15. P-17 tank\nIndustrial sterilant." },
	{ 13, "Lock 16. P-17 outlet\nTown water supply." },
};
constexpr Scene Treasury { 2, "Set's till. Stacks of\npunched water tags." };

OptionalOwnedClxSpriteList Art;
const Scene *Current;
Point Wall;
Point Approach;
int Overlay[MAXDUNX][MAXDUNY];
int DrawingShift;

Point Stairs(interface_mode direction)
{
	for (int i = 0; i < numtrigs; ++i) {
		if (trigs[i]._tmsg == direction)
			return trigs[i].position;
	}
	return numtrigs > 0 ? Point(trigs[0].position) : Point { 56, 56 };
}

Point Landmark()
{
	if (setlevel)
		return { 35, 47 }; // Set's original position, even after he has moved or died.
	if (currlevel == 4 || currlevel == 7 || currlevel == 8 || currlevel >= 12)
		return Stairs(WM_DIABNEXTLVL);
	return Stairs(WM_DIABPREVLVL);
}

bool Open(Point p)
{
	return InDungeonBounds(p) && IsTileWalkable(p, true);
}

// Follow corridors from the actual stair instead of picking a wall through
// the adjoining room. Use no game RNG and do not depend on monsters or loot.
std::vector<Point> Nearby(Point origin, int radius)
{
	bool seen[MAXDUNX][MAXDUNY] {};
	if (!InDungeonBounds(origin))
		return {};
	std::vector<Point> tiles { origin };
	seen[origin.x][origin.y] = true;
	for (size_t i = 0; i < tiles.size(); ++i) {
		for (const auto offset : Axes) {
			const auto p = tiles[i] + offset;
			if (p.WalkingDistance(origin) > radius || !Open(p) || seen[p.x][p.y])
				continue;
			seen[p.x][p.y] = true;
			tiles.push_back(p);
		}
	}
	return tiles;
}

bool AtTrigger(Point p, int radius)
{
	for (int i = 0; i < numtrigs; ++i) {
		if (p.WalkingDistance(trigs[i].position) <= radius)
			return true;
	}
	return false;
}

int Toward(Point from, Point to)
{
	const auto delta = to - from;
	if (std::abs(delta.deltaX) >= std::abs(delta.deltaY))
		return delta.deltaX > 0 ? 0 : 2;
	return delta.deltaY > 0 ? 1 : 3;
}

} // namespace

_monster_id WaterlineGuardType()
{
	if (!FalloutWaterlineCampaign || setlevel || !IsFalloutModActive())
		return MT_INVALID;
	if (currlevel == 8)
		return MT_GLOOM;
	if (currlevel >= 13 && currlevel <= 16)
		return MT_DEATHW;
	return MT_INVALID;
}

std::vector<Point> WaterlineGuardPosts()
{
	const Point gate = Landmark();
	std::vector<Point> posts;
	const int count = currlevel == 8 ? 1 : 2;
	// A sealed quest room can isolate the down lift. In that case guard
	// the incoming lock instead. Leave space around all player arrivals.
	for (Point origin : { gate, Stairs(WM_DIABPREVLVL) }) {
		for (const Point p : Nearby(origin, 24)) {
			if (AtTrigger(p, 3) || IsTileOccupied(p) || TileContainsSetPiece(p))
				continue;
			if (!posts.empty() && posts.front().WalkingDistance(p) < 3)
				continue;
			posts.push_back(p);
			if (static_cast<int>(posts.size()) == count)
				return posts;
		}
	}
	return posts;
}

void InitWaterline()
{
	Current = nullptr;
	Art = std::nullopt;
	if (HeadlessMode || !IsFalloutModActive() || currlevel < 1 || currlevel > 16 || (setlevel && setlvlnum != SL_SKELKING))
		return;
	Art = LoadOptionalCel("data\\fallout\\waterline", 112);
	if (!Art || Art->numSprites() != 22)
		return;

	const Point origin = Landmark();
	const bool drain = !setlevel && (currlevel == 9 || currlevel == 10);
	const bool trail = !setlevel && currlevel <= 2;
	int best = std::numeric_limits<int>::max();
	int axis = 0;
	for (const Point p : Nearby(origin, drain ? 36 : 14)) {
		if (!Open(p) || dObject[p.x][p.y] != 0 || AtTrigger(p, 1))
			continue;
		for (int side : { 0, 1 }) {
			const Point wall = p - Axes[side];
			if (!IsTileSolid(wall) || dObject[wall.x][wall.y] != 0 || AtTrigger(wall, 1))
				continue;
			int score = p.WalkingDistance(origin) * 4;
			const int piece = dPiece[wall.x][wall.y];
			// Keep the stair art clear, especially the wide temple landings.
			if (!setlevel && currlevel <= 8 && (AtTrigger(wall, 2) || (currlevel <= 4 && piece >= 106 && piece <= 145) || (currlevel >= 5 && piece == 248)))
				score += 48;
			// Deep lift cells and railing cutaways can cover a sign.
			if (currlevel >= 13 && piece > 5 && piece != 135)
				score += 80;
			if (currlevel >= 9 && currlevel <= 12) {
				// A foreground cliff can hide even a reachable drain.
				if (!Open(p + Axes[0]) || !Open(p + Axes[1]) || !Open(p + Axes[0] + Axes[1]))
					score += 96;
			}
			if (drain && !FalloutRunoffPiece(dPiece[wall.x][wall.y]))
				score += 200;
			if (trail) {
				for (int step = 1; step <= 3; ++step) {
					const Point next = p + Axes[side] * step;
					if (!Open(next) || dObject[next.x][next.y] != 0 || AtTrigger(next, 0))
						score += 50;
				}
			}
			if (score < best) {
				best = score;
				Approach = p;
				Wall = wall;
				axis = side;
			}
		}
	}
	if (best == std::numeric_limits<int>::max())
		return;
	Current = setlevel ? &Treasury : &Scenes[currlevel - 1];
	DrawingShift = axis == 0 ? 15 : -15;
	for (auto &row : Overlay)
		std::fill(std::begin(row), std::end(row), -1);
	if (trail || currlevel == 11 || currlevel == 12) {
		const int mark = trail ? 16 + axis : 18 + Toward(Approach, Stairs(WM_DIABPREVLVL));
		for (int step = 0; step < (trail ? 4 : 2); ++step) {
			const Point tile = Approach + Axes[axis] * step;
			if (!Open(tile) || dObject[tile.x][tile.y] != 0 || AtTrigger(tile, 0))
				break;
			Overlay[tile.x][tile.y] = mark;
		}
	}
}

bool DrawWaterline(const Surface &out, Point tile, Point screen, int light, bool floor)
{
	if (Current == nullptr || !InDungeonBounds(tile))
		return false;
	if (floor) {
		const int frame = Overlay[tile.x][tile.y];
		if (frame >= 0)
			ClxDrawTRN(out, screen + Displacement { -24, 0 }, (*Art)[frame], LightTables[light].data());
		return frame >= 0;
	}
	// Leave a gap beside the scene so adjacent furniture cannot cover it.
	if (tile != Wall)
		return tile.WalkingDistance(Wall) <= 1;
	ClxDrawTRN(out, screen + Displacement { -24 + DrawingShift, 6 }, (*Art)[Current->frame], LightTables[light].data());
	return true;
}

std::string_view WaterlineObservation(Point position)
{
	if (Current == nullptr || position.WalkingDistance(Approach) > 5 || !IsTileVisible(Approach))
		return {};
	return Current->observation;
}

std::optional<Point> WaterlineLocation()
{
	if (Current != nullptr)
		return Approach;
	return std::nullopt;
}

bool CheckWaterline()
{
	if (currlevel == 0)
		return true;
	if (Current == nullptr)
		return false;
	int guards = 0;
	for (size_t i = 0; i < ActiveMonsterCount; ++i)
		guards += Monsters[ActiveMonsters[i]].type().type == WaterlineGuardType();
	LogInfo("AUTOTEST waterline floor={} frame={} wall=({},{}) piece={} guards={}", currlevel, Current->frame, Wall.x, Wall.y, dPiece[Wall.x][Wall.y], guards);
	return IsTileSolid(Wall) && Open(Approach) && guards == (WaterlineGuardType() == MT_INVALID ? 0 : currlevel == 8 ? 1 : 2);
}

} // namespace devilution
