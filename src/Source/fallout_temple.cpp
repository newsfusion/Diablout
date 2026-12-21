/**
 * @file fallout_temple.cpp
 *
 * Fallout 2 mod: the Temple of Trials' entrance in town (see fallout_temple.hpp, tools/fallout/temple.py).
 */
#include "fallout_temple.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include <SDL.h>

#include "capture.h"
#include "control/control.hpp"
#include "cursor.h"
#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "game_mode.hpp"
#include "engine/backbuffer_state.hpp"
#include "engine/path.h"
#include "fallout_mod.hpp"
#include "gamemenu.h"
#include "items.h"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"
#include "levels/trigs.h"
#include "loadsave.h"
#include "msg.h"
#include "player.h"
#include "portal.h"
#include "utils/is_of.hpp"
#include "utils/language.h"
#include "utils/log.hpp"

namespace devilution {

namespace {

struct TempleTable {
	bool loaded = false;
	std::vector<Point> doors;  // The doorway's tiles: standing on any of them is standing on the threshold.
	std::vector<Point> clicks; // Tiles the mouse finds on the doorway's dark picture (behind the wall line) and the doorway.
	Point target;              // The threshold, the one trigger.
	Point back;                // Where the stairs up from level 1 come out.
};

const TempleTable &Table()
{
	static TempleTable table;
	static bool read = false;
	if (read)
		return table;
	read = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\temple.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogError("Fallout temple: no {}, the town keeps Diablo's stairs (rerun tools/fallout/convert.py)", Filename);
		return table;
	}
	dataFile->skipHeaderOrDie(Filename);
	bool target = false;
	bool back = false;
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string kind;
		int x = 0;
		int y = 0;
		reader.readString("kind", kind);
		reader.readInt("x", x);
		reader.readInt("y", y);
		const Point tile { x, y };
		if (kind == "door") {
			table.doors.push_back(tile);
		} else if (kind == "click") {
			table.clicks.push_back(tile);
		} else if (kind == "target") {
			table.target = tile;
			target = true;
		} else if (kind == "return") {
			table.back = tile;
			back = true;
		}
	}
	table.loaded = target && back && !table.doors.empty();
	return table;
}

bool Contains(const std::vector<Point> &tiles, Point tile)
{
	return std::find(tiles.begin(), tiles.end(), tile) != tiles.end();
}

} // namespace

std::optional<Point> FalloutTempleTarget()
{
	if (!FalloutIsTown() || !Table().loaded)
		return std::nullopt;
	return Table().target;
}

void FalloutTempleTriggers()
{
	const std::optional<Point> target = FalloutTempleTarget();
	if (!target)
		return;
	for (int i = 0; i < numtrigs; i++) {
		if (trigs[i]._tmsg == WM_DIABNEXTLVL)
			trigs[i].position = *target;
	}
}

Point FalloutTempleThreshold(Point tile)
{
	if (const std::optional<Point> target = FalloutTempleTarget(); target && Contains(Table().doors, tile))
		return *target;
	return tile;
}

bool FalloutTempleCursor()
{
	const std::optional<Point> target = FalloutTempleTarget();
	if (!target)
		return false;
	if (!Contains(Table().clicks, cursPosition) && cursPosition.WalkingDistance(*target) > 1)
		return false;
	InfoString = _("Down to dungeon");
	cursPosition = *target;
	return true;
}

std::optional<Point> FalloutTownEntry(lvl_entry entry)
{
	if (entry != ENTRY_PREV || !IsFalloutModActive() || !Table().loaded)
		return std::nullopt;
	return Table().back;
}

namespace {

/** Ground the temple took: solid now (its walls, the bollards), or the doorway, where standing loads level 1. */
bool Blocked(Point tile)
{
	return IsTileSolid(tile) || Contains(Table().doors, tile);
}

/** The tiles a saved walk path still leads through, from the step the hero is in. */
bool PathBlocked(const Player &player)
{
	Point at = player.position.future;
	for (const int8_t step : player.walkpath) {
		switch (step) {
		case WALK_N: at += Direction::North; break;
		case WALK_NE: at += Direction::NorthEast; break;
		case WALK_E: at += Direction::East; break;
		case WALK_SE: at += Direction::SouthEast; break;
		case WALK_S: at += Direction::South; break;
		case WALK_SW: at += Direction::SouthWest; break;
		case WALK_W: at += Direction::West; break;
		case WALK_NW: at += Direction::NorthWest; break;
		default: return false;
		}
		if (!InDungeonBounds(at) || IsTileSolid(at)) // A path to or through the doorway is a valid way in.
			return true;
	}
	return false;
}

void MoveItems()
{
	for (int i = 0; i < ActiveItemCount; i++) {
		const int index = ActiveItems[i];
		Item &item = Items[index];
		const Point from = item.position;
		// Also from the doorway (on purpose): picking it up there would load level 1 instead.
		if (!InDungeonBounds(from) || !Blocked(from))
			continue;
		const std::optional<Point> free = FindClosestValidPosition(
		    [](Point tile) { return ItemSpaceOk(tile) && !Contains(Table().doors, tile); }, from, 1, 50);
		if (!free)
			continue;
		if (dItem[from.x][from.y] == index + 1)
			dItem[from.x][from.y] = 0;
		item.position = *free;
		dItem[free->x][free->y] = static_cast<int8_t>(index + 1);
		LogInfo("Fallout temple: an item lay at ({},{}), where the temple stands now; moved to ({},{})", from.x, from.y, free->x, free->y);
	}
}

void MoveHero(Player &player)
{
	const Point from = player.position.tile;
	// Standing in the doorway would load level 1 at once; a step into it is a valid way in.
	const bool stuck = Blocked(from) || IsTileSolid(player.position.future);
	if (!stuck && !PathBlocked(player))
		return;
	// Every trace of the saved walk goes: its tiles in dPlayer, the rest of the path, what it was walking to.
	const int8_t id = static_cast<int8_t>(player.getId() + 1);
	for (int x = 0; x < MAXDUNX; x++) {
		for (int y = 0; y < MAXDUNY; y++) {
			if (dPlayer[x][y] == id || dPlayer[x][y] == -id)
				dPlayer[x][y] = 0;
		}
	}
	ClrPlrPath(player);
	player.destAction = ACTION_NONE;
	Point to = from;
	if (stuck) {
		// Saved where the church was walkable, or in the doorway: out in front of the temple.
		const std::optional<Point> free = FindClosestValidPosition(
		    [&player](Point tile) { return PosOkPlayer(player, tile) && !Contains(Table().doors, tile); }, Table().back, 0, 50);
		if (!free)
			return;
		to = *free;
	}
	player.position.tile = to;
	player.position.future = to;
	player.position.old = to;
	player.position.temp = to;
	StartStand(player, player._pdir); // Occupies the tile, sets the camera on him.
	LogInfo("Fallout temple: the saved hero at ({},{}) {}; stands at ({},{})", from.x, from.y, stuck ? "was inside the temple's walls" : "had a path through them", to.x, to.y);
}

} // namespace

void FalloutTempleAfterLoad(bool game)
{
	if (!FalloutIsTown() || !Table().loaded)
		return;
	MoveItems();
	if (game)
		MoveHero(*MyPlayer);
}

// ---------------------------------------------------------------------------------------------------- autotest

bool FalloutTempleAutotestActive()
{
	static const bool Active = FalloutAutotestActive() && std::getenv("FALLOUT_AUTOTEST_TEMPLE") != nullptr;
	return Active;
}

namespace {

void Shot(const char *what, int tick)
{
	LogInfo("AUTOTEST screenshot {} at tick {}", what, tick);
	CaptureScreen();
}

void Put(Player &player, Point tile)
{
	dPlayer[player.position.tile.x][player.position.tile.y] = 0;
	player.position.tile = tile;
	player.position.future = tile;
	player.position.old = tile;
	dPlayer[tile.x][tile.y] = static_cast<int8_t>(player.getId() + 1);
	FixPlayerLocation(player, Direction::South);
	StartStand(player, Direction::South);
	ViewPosition = tile;
	RedrawEverything();
}

void PushClick(Point mouse)
{
	for (const bool down : { true, false }) {
		SDL_Event event {};
		event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
		event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
		event.button.button = SDL_BUTTON_LEFT;
		event.button.x = mouse.x;
		event.button.y = mouse.y;
		SDL_PushEvent(&event);
	}
}

// Tristram's open ground that the temple walls in on every side (its old collision: tools/fallout/town.py).
constexpr Point OldGroundA { 31, 23 };
constexpr Point OldGroundB { 18, 26 };

/** An item dropped at `free`, then put on `tile`, as an old save would have it there. */
bool DropAt(Point tile, Point free)
{
	SpawnQuestItem(IDI_HEAL, free, 0, SelectionRegion::None, false);
	const int index = dItem[free.x][free.y] - 1;
	if (index < 0)
		return false;
	dItem[free.x][free.y] = 0;
	Items[index].position = tile;
	dItem[tile.x][tile.y] = static_cast<int8_t>(index + 1);
	return true;
}

/** No item left on `tile`, and every item where dItem says. */
bool ItemMovedFrom(Point tile)
{
	bool consistent = true;
	Point moved { -1, -1 };
	for (int i = 0; i < ActiveItemCount; i++) {
		const Item &item = Items[ActiveItems[i]];
		consistent = consistent && dItem[item.position.x][item.position.y] == ActiveItems[i] + 1;
		if (item.IDidx == IDI_HEAL && item.position.WalkingDistance(tile) <= 3 && !IsTileSolid(item.position))
			moved = item.position;
	}
	LogInfo("AUTOTEST temple item from ({},{}) at ({},{}) left={} consistent={} reachable={}", tile.x, tile.y, moved.x, moved.y, dItem[tile.x][tile.y] != 0, consistent,
	    moved.x >= 0 && !IsTileSolid(moved));
	return dItem[tile.x][tile.y] == 0 && consistent && moved.x >= 0;
}

/** After a reload: standing on free ground, no path left, one tile in dPlayer, the camera on him. */
bool HeroSettled(const Player &player, std::string_view how)
{
	const Point at = player.position.tile;
	int cells = 0;
	for (int x = 0; x < MAXDUNX; x++) {
		for (int y = 0; y < MAXDUNY; y++)
			cells += dPlayer[x][y] != 0 ? 1 : 0;
	}
	const bool own = dPlayer[at.x][at.y] == player.getId() + 1;
	LogInfo("AUTOTEST temple reload ({}) at ({},{}) solid={} future=({},{}) mode={} path={} dPlayer_cells={} own={} camera=({},{}) distance={}", how, at.x, at.y,
	    IsTileSolid(at), player.position.future.x, player.position.future.y, static_cast<int>(player._pmode), static_cast<int>(player.walkpath[0]), cells, own,
	    ViewPosition.x, ViewPosition.y, at.WalkingDistance(Table().back));
	return !IsTileSolid(at) && !Contains(Table().doors, at) && player.position.future == at && player._pmode == PM_STAND && player.walkpath[0] == WALK_NONE
	    && cells == 1 && own && ViewPosition == at;
}

} // namespace

void FalloutAutotestTemple(Player &player, int tick)
{
	static int step = 0;
	static int since = 0;     // Tick the current step began.
	static Point start;       // Where the hero stood for the click.
	static Point mouse;       // The click on the entrance.
	static bool doorwayShot = false;
	static bool sawDoorway = false;
	static Point returned;
	static Point wallSide;     // Free ground along the temple's east wall.
	const auto fail = [](std::string_view what) {
		LogInfo("AUTOTEST FAIL temple: {}", what);
		diablo_quit(1);
	};
	const auto next = [&tick](int to) {
		step = to;
		since = tick;
	};
	if (player.hasNoLife())
		return fail("the hero died");
	if (tick - since > 600)
		return fail("step " + std::to_string(step) + " timed out");

	switch (step) {
	case 0: {
		if (leveltype != DTYPE_TOWN)
			return fail("needs FALLOUT_START_LEVEL=0");
		if (gbIsSpawn) {
			const Portal saved = Portals[0];
			Portals[0] = { true, player.position.tile, 5, DTYPE_CATACOMBS, false };
			StartWarpLvl(player, 0);
			Portals[0] = saved;
			if (!player.isOnLevel(0) || player._pmode == PM_NEWLVL)
				return fail("return radio bypassed demo limit");
		}
		const std::optional<Point> target = FalloutTempleTarget();
		if (!target)
			return fail("no temple.tsv");
		const TempleTable &table = Table();
		int down = 0;
		for (int i = 0; i < numtrigs; i++)
			down += trigs[i]._tmsg == WM_DIABNEXTLVL && trigs[i].position == *target ? 1 : 0;
		int solidDoors = 0;
		for (const Point door : table.doors)
			solidDoors += IsTileSolid(door) ? 1 : 0;
		LogInfo("AUTOTEST temple table doors={} clicks={} target=({},{}) return=({},{}) trigger={} solid_doors={} return_solid={}", table.doors.size(),
		    table.clicks.size(), target->x, target->y, table.back.x, table.back.y, down, solidDoors, IsTileSolid(table.back));
		if (down != 1 || solidDoors != 0 || IsTileSolid(table.back) || IsTileSolid(*target))
			return fail("doorway or return blocked");
		// The facade in full light (town is always lit), the hero where the stairs up bring him.
		Put(player, table.back);
		MousePosition = { 1270, 300 }; // Over the town's edge, away from the entrance: no label in the shot.
		next(1);
		break;
	}
	case 1:
		if (tick - since == 4) {
			CheckCursMove(); // The game looks at the mouse only while its window has the focus; the info text stays until redrawn.
			if (!trigflag)
				InfoString = StringOrView {};
			Shot("temple_facade", tick);
		}
		if (tick - since == 6) {
			// The road in front: some tiles south of the forecourt, the click comes from there.
			const std::optional<Point> far = FindClosestValidPosition(
			    [&player](Point tile) { return PosOkPlayer(player, tile); }, Table().back + Displacement { 1, 6 }, 0, 10);
			if (!far)
				return fail("no free tile in front of the temple");
			start = *far;
			Put(player, start);
			next(2);
		}
		break;
	case 2:
		if (tick - since == 3) {
			// The mouse searches the screen for the entrance: every spot that shows "Down to dungeon" and points at the threshold.
			const Point target = Table().target;
			int spots = 0;
			bool found = false;
			Point low { 9999, 9999 };
			Point high { -1, -1 };
			std::vector<Point> hits;
			for (int y = 8; y < 600; y += 4) {
				for (int x = 8; x < 1272; x += 4) {
					MousePosition = { x, y };
					CheckCursMove();
					if (!trigflag || cursPosition != target)
						continue;
					spots++;
					hits.push_back({ x, y });
					low = { std::min(low.x, x), std::min(low.y, y) };
					high = { std::max(high.x, x), std::max(high.y, y) };
				}
			}
			// The click: the spot nearest a point a quarter down the area, high in the dark doorway, far from the threshold's ground.
			const Point aim { (low.x + high.x) / 2, low.y + (high.y - low.y) / 4 };
			for (const Point hit : hits) {
				if (!found || hit.ManhattanDistance(aim) < mouse.ManhattanDistance(aim))
					mouse = hit;
				found = true;
			}
			LogInfo("AUTOTEST temple entrance spots={} area=({},{})-({},{}) click=({},{}) from=({},{}) distance={}", spots, low.x, low.y, high.x, high.y,
			    mouse.x, mouse.y, start.x, start.y, start.WalkingDistance(target));
			if (!found || spots < 200)
				return fail("the entrance is not under the mouse");
			MousePosition = mouse;
			CheckCursMove();
			LogInfo("AUTOTEST temple hover text='{}' cursor=({},{})", InfoString.str(), cursPosition.x, cursPosition.y);
			PushClick(mouse);
			next(3);
		}
		break;
	case 3: {
		// He walks in by himself; the threshold loads level 1.
		const Point target = Table().target;
		if (leveltype == DTYPE_TOWN) {
			if (player.position.tile.WalkingDistance(target) <= 2 || player.position.future == target)
				sawDoorway = true;
			if (!doorwayShot && (player.position.future == target || Contains(Table().doors, player.position.future))) {
				doorwayShot = true;
				Shot("temple_doorway", tick);
			}
			if (tick - since == 2)
				LogInfo("AUTOTEST temple walking={} mode={}", player.position.tile != start || player._pmode == PM_WALK_NORTHWARDS || player._pmode == PM_WALK_SOUTHWARDS || player._pmode == PM_WALK_SIDEWAYS, static_cast<int>(player._pmode));
			break;
		}
		LogInfo("AUTOTEST temple entered level={} type={} after={} ticks doorway_seen={} doorway_shot={}", currlevel, static_cast<int>(leveltype), tick - since,
		    sawDoorway, doorwayShot);
		if (currlevel != 1 || !sawDoorway || !doorwayShot)
			return fail("level 1 did not load from the doorway");
		next(gbIsSpawn ? 30 : 4);
		break;
	}
	case 30:
	case 31:
	case 32: {
		if (tick - since < 6 || currlevel != (step == 30 ? 1 : 2))
			break;
		const auto direction = step == 32 ? WM_DIABPREVLVL : WM_DIABNEXTLVL;
		for (int i = 0; i < numtrigs; ++i) {
			if (trigs[i]._tmsg != direction)
				continue;
			Put(player, trigs[i].position);
			if (step == 31) {
				ClrDiabloMsg();
				CheckTriggers();
				const auto messages = DiabloMsgTexts();
				if (messages.size() != 1 || messages.front().find("Diablout demo") == std::string::npos || !player.isOnLevel(2))
					return fail("demo exit did not show the limit");
				StartNewLvl(player, WM_DIABTOWNWARP, 5);
				if (!player.isOnLevel(2))
					return fail("shaft bypassed demo limit");
				LogInfo("AUTOTEST demo blocked level 3 and shaft");
				Shot("demo_limit", tick);
			}
			next(step == 32 ? 4 : step + 1);
			return;
		}
		return fail("missing demo stairs");
	}
	case 4:
		if (tick - since == 6) {
			// The stairs up.
			for (int i = 0; i < numtrigs; i++) {
				if (trigs[i]._tmsg == WM_DIABPREVLVL) {
					LogInfo("AUTOTEST temple stairs up at ({},{})", trigs[i].position.x, trigs[i].position.y);
					Put(player, trigs[i].position);
					next(5);
					return;
				}
			}
			return fail("no stairs up on level 1");
		}
		break;
	case 5:
		if (leveltype != DTYPE_TOWN)
			break;
		if (tick - since < 5) // Still loading the next tick or two; then stand.
			break;
		returned = player.position.tile;
		LogInfo("AUTOTEST temple returned to ({},{}) return=({},{}) distance={} solid={} on_trigger={}", returned.x, returned.y, Table().back.x, Table().back.y,
		    returned.WalkingDistance(Table().back), IsTileSolid(returned), Contains(Table().doors, returned) || returned == Table().target);
		if (returned.WalkingDistance(Table().back) > 1 || Contains(Table().doors, returned) || returned == Table().target)
			return fail("not in front of the temple after the stairs up");
		Shot("temple_return", tick);
		next(6);
		break;
	case 6:
		if (tick - since == 2) {
			// A town saved before the temple. Both tiles were Tristram's open ground and are walled in by the temple now.
			for (const Point tile : { OldGroundA, OldGroundB }) {
				LogInfo("AUTOTEST temple old ground ({},{}) solid={}", tile.x, tile.y, IsTileSolid(tile));
				if (!IsTileSolid(tile))
					return fail("the old ground is not inside the temple");
			}
			if (!DropAt(OldGroundB, returned))
				return fail("no item to drop");
			Put(player, OldGroundA); // The hero stood there.
			SaveGame();
			gamemenu_load_game(true);
			next(7);
		}
		break;
	case 7:
		if (tick - since == 4) {
			if (leveltype != DTYPE_TOWN || !HeroSettled(player, "stood inside"))
				return fail("the old save left the hero inside the walls");
			if (!ItemMovedFrom(OldGroundB))
				return fail("the item inside the walls was not moved");
			// A save taken mid-walk, with the rest of the path leading into the east wall.
			for (int y = 13; y <= 26 && wallSide.x == 0; y++) {
				const Point wall { 32, y };
				if (IsTileSolid(wall) && PosOkPlayer(player, wall + Direction::SouthEast) && PosOkPlayer(player, wall + Displacement { 2, 0 }))
					wallSide = { 33, y };
			}
			if (wallSide.x == 0)
				return fail("no free ground along the east wall");
			Put(player, wallSide + Direction::SouthEast);
			NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, wallSide);
			next(8);
		}
		break;
	case 8:
		if (IsAnyOf(player._pmode, PM_WALK_NORTHWARDS, PM_WALK_SOUTHWARDS, PM_WALK_SIDEWAYS)) {
			player.walkpath[0] = WALK_NW; // From the east wall's side into the wall.
			player.walkpath[1] = WALK_NONE;
			LogInfo("AUTOTEST temple saving mid-walk at ({},{}) to ({},{}) mode={}", player.position.tile.x, player.position.tile.y, player.position.future.x,
			    player.position.future.y, static_cast<int>(player._pmode));
			SaveGame();
			gamemenu_load_game(true);
			next(9);
		}
		break;
	case 9:
		if (tick - since == 4) {
			if (!HeroSettled(player, "walked into the wall"))
				return fail("the mid-walk save left a path into the wall");
			next(20);
		}
		break;
	case 20: {
		// Occlusion: the hero beside the left dome, along the west, rear and east walls, at the east corner, walking.
		static const Point Around[] = { { 16, 27 }, { 16, 19 }, { 24, 11 }, { 33, 18 }, { 33, 27 } };
		static const char *const Names[] = { "temple_west_dome", "temple_west", "temple_rear", "temple_east", "temple_east_corner" };
		const int k = (tick - since) / 12;
		const int phase = (tick - since) % 12;
		if (k >= 5) {
			Put(player, wallSide);
			NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, Table().back);
			next(10);
			break;
		}
		if (phase == 1) {
			const std::optional<Point> spot = FindClosestValidPosition([&player](Point tile) { return PosOkPlayer(player, tile); }, Around[k], 0, 3);
			if (!spot)
				return fail("no ground around the temple");
			Put(player, *spot);
			NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, *spot + (k == 2 ? Displacement { 3, 0 } : Displacement { 0, -3 }));
		}
		if (phase == 6) {
			LogInfo("AUTOTEST temple around ({},{}) mode={}", player.position.tile.x, player.position.tile.y, static_cast<int>(player._pmode));
			Shot(Names[k], tick);
		}
		break;
	}
	case 10:
		if (player.position.tile == Table().back && player._pmode == PM_STAND) {
			LogInfo("AUTOTEST temple walked after the reloads from ({},{}) to ({},{}) in {} ticks", wallSide.x, wallSide.y, Table().back.x, Table().back.y, tick - since);
			// A town level saved on the way down (not a saved game) with an item inside the walls.
			if (!DropAt(OldGroundA, player.position.tile + Displacement { 0, 2 }))
				return fail("no item to drop");
			StartNewLvl(player, WM_DIABNEXTLVL, 1);
			next(11);
		} else if (tick - since > 500) {
			return fail("the hero does not walk after the reloads");
		}
		break;
	case 11:
		if (leveltype != DTYPE_TOWN && tick - since >= 6) {
			for (int i = 0; i < numtrigs; i++) {
				if (trigs[i]._tmsg == WM_DIABPREVLVL) {
					Put(player, trigs[i].position);
					next(12);
					return;
				}
			}
			return fail("no stairs up on level 1");
		}
		break;
	case 12:
		if (leveltype == DTYPE_TOWN && tick - since >= 5) {
			if (!ItemMovedFrom(OldGroundA))
				return fail("the town level kept an item inside the walls");
			LogInfo("AUTOTEST PASS temple");
			diablo_quit(0);
		}
		break;
	default:
		break;
	}
}

} // namespace devilution
