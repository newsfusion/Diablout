/**
 * @file fallout_stress_test.cpp
 *
 * Fallout 2 mod: engine limits under load (plan 9.3, phase 11a), FALLOUT_AUTOTEST_SAVES=stress with FALLOUT_AUTOTEST=1 on a
 * dungeon level. Measures 40 calm ticks, then fills the level with monsters up to MaxMonsters around the hero, arms the
 * three traps, and for 200 ticks throws frag grenades and fires bullets into the crowd (monsters refilled while it lasts),
 * saves and loads in the middle of it. Logs wall and CPU time per tick, peaks of monsters, missiles, lights, items and
 * traps (AUTOTEST stress ...), and AUTOTEST PASS stress unless something refused to work or the game stalled.
 */
#include <algorithm>
#include <chrono>
#include <ctime>
#include <vector>

#include "diablo.h"
#include "fallout_traps.hpp"
#include "gamemenu.h"
#include "items.h"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"
#include "lighting.h"
#include "loadsave.h"
#include "missiles.h"
#include "monster.h"
#include "player.h"
#include "utils/log.hpp"

namespace devilution {

void FalloutAutotestStress(Player &player, int tick);

namespace {

struct Window {
	double wallSum = 0;
	double wallMax = 0;
	double cpuSum = 0;
	int ticks = 0;
};

using Clock = std::chrono::steady_clock;

Window Calm;
Window Heavy;
Clock::time_point LastWall;
std::clock_t LastCpu = 0;
bool HaveLast = false;
size_t PeakMonsters = 0;
size_t PeakMissiles = 0;
int PeakLights = 0;
int PeakItems = 0;
size_t PeakTraps = 0;
int TrapsArmed = 0;
int Spawned = 0;
int Thrown = 0;
int Problems = 0;
uint32_t Rng = 12345;

int Roll(int n)
{
	Rng = Rng * 1103515245 + 12345;
	return static_cast<int>((Rng >> 16) % static_cast<uint32_t>(n));
}

/** Fills free floor around the hero with monsters of the level's types, up to the engine's limit. */
int FillMonsters(const Player &player, size_t upTo)
{
	if (LevelMonsterTypeCount < 2)
		return 0;
	int added = 0;
	for (int radius = 3; radius <= 14 && ActiveMonsterCount < upTo; radius++) {
		for (int dx = -radius; dx <= radius && ActiveMonsterCount < upTo; dx++) {
			for (int dy = -radius; dy <= radius && ActiveMonsterCount < upTo; dy++) {
				if (std::max(std::abs(dx), std::abs(dy)) != radius)
					continue;
				const Point tile = player.position.tile + Displacement { dx, dy };
				if (!InDungeonBounds(tile) || !IsTileWalkable(tile) || IsTileOccupied(tile))
					continue;
				const size_t type = 1 + static_cast<size_t>(Roll(static_cast<int>(LevelMonsterTypeCount) - 1)); // Type 0 is the robot sentry (golem).
				if (AddMonster(tile, Direction::South, type, true) != nullptr)
					added++;
			}
		}
	}
	return added;
}

void Measure(Window &window)
{
	const Clock::time_point now = Clock::now();
	const std::clock_t cpu = std::clock();
	if (HaveLast) {
		const double wall = std::chrono::duration<double, std::milli>(now - LastWall).count();
		window.wallSum += wall;
		window.wallMax = std::max(window.wallMax, wall);
		window.cpuSum += 1000.0 * static_cast<double>(cpu - LastCpu) / CLOCKS_PER_SEC;
		window.ticks++;
	}
	LastWall = now;
	LastCpu = cpu;
	HaveLast = true;
}

void Peaks()
{
	PeakMonsters = std::max(PeakMonsters, ActiveMonsterCount);
	PeakMissiles = std::max(PeakMissiles, Missiles.size());
	PeakLights = std::max(PeakLights, ActiveLightCount);
	PeakItems = std::max<int>(PeakItems, ActiveItemCount);
	PeakTraps = std::max(PeakTraps, FalloutTraps().size());
}

} // namespace

void FalloutAutotestStress(Player &player, int tick)
{
	player._pMaxHP = player._pHitPoints = player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(2000); // Watches, never dies.
	if (tick == 16) {
		LogInfo("AUTOTEST stress level={} types={} monsters={} missiles={} lights={} items={}", currlevel, LevelMonsterTypeCount, ActiveMonsterCount, Missiles.size(),
		    ActiveLightCount, ActiveItemCount);
		if (leveltype == DTYPE_TOWN) {
			LogInfo("AUTOTEST FAIL stress: needs a dungeon level (FALLOUT_START_LEVEL)");
			diablo_quit(1);
			return;
		}
	}
	if (tick >= 16 && tick < 57) {
		Measure(Calm);
		return;
	}
	if (tick == 57) {
		HaveLast = false;
		Spawned += FillMonsters(player, MaxMonsters);
		LogInfo("AUTOTEST stress filled: +{} monsters, now {} of {}", Spawned, ActiveMonsterCount, MaxMonsters);
		return;
	}
	if (tick == 58) {
		const SpellID kinds[] = { SpellID::LightningWall, SpellID::Immolation, SpellID::Warp };
		int k = 0;
		for (int d = 2; d <= 6 && k < 3; d++) {
			for (const Displacement step : { Displacement { d, 0 }, Displacement { 0, d }, Displacement { -d, 0 }, Displacement { 0, -d } }) {
				if (k < 3 && FalloutPlaceTrap(player, kinds[k], player.position.tile + step, 5))
					k++;
			}
		}
		TrapsArmed = k;
		const bool fourth = FalloutPlaceTrap(player, SpellID::LightningWall, player.position.tile + Displacement { 1, 1 }, 5);
		LogInfo("AUTOTEST stress traps armed {} of 3, a fourth refused: {}", TrapsArmed, !fourth);
		if (fourth)
			Problems++;
		return;
	}
	if (tick > 58 && tick <= 258) {
		Measure(Heavy);
		Peaks();
		if (tick % 2 == 0) {
			for (int i = 0; i < 6 && ActiveMonsterCount > 0; i++) {
				const Monster &target = Monsters[ActiveMonsters[Roll(static_cast<int>(ActiveMonsterCount))]];
				const Point dst = target.position.tile;
				const Direction dir = GetDirection(player.position.tile, dst);
				if (AddMissile(player.position.tile, dst, dir, MissileID::Fireball, TARGET_MONSTERS, player, 20, 5) != nullptr)
					Thrown++;
				if (AddMissile(player.position.tile, dst, dir, MissileID::Arrow, TARGET_MONSTERS, player, 10, 0) != nullptr)
					Thrown++;
			}
		}
		if (tick % 20 == 0 && tick <= 200 && ActiveMonsterCount < MaxMonsters - 40)
			Spawned += FillMonsters(player, MaxMonsters);
		if (tick % 40 == 0)
			LogInfo("AUTOTEST stress tick {}: monsters={} missiles={} lights={} items={} traps={}", tick, ActiveMonsterCount, Missiles.size(), ActiveLightCount, ActiveItemCount,
			    FalloutTraps().size());
		if (tick == 160) {
			LogInfo("AUTOTEST stress saving with {} monsters and {} missiles", ActiveMonsterCount, Missiles.size());
			SaveGame();
			gamemenu_load_game(true);
			HaveLast = false;
		}
		if (tick == 166)
			LogInfo("AUTOTEST stress loaded: monsters={} missiles={} traps={}", ActiveMonsterCount, Missiles.size(), FalloutTraps().size());
		return;
	}
	if (tick == 260) {
		const double calmWall = Calm.ticks > 0 ? Calm.wallSum / Calm.ticks : 0;
		const double calmCpu = Calm.ticks > 0 ? Calm.cpuSum / Calm.ticks : 0;
		const double heavyWall = Heavy.ticks > 0 ? Heavy.wallSum / Heavy.ticks : 0;
		const double heavyCpu = Heavy.ticks > 0 ? Heavy.cpuSum / Heavy.ticks : 0;
		LogInfo("AUTOTEST stress calm: {} ticks, wall {:.1f} ms/tick (max {:.1f}), cpu {:.1f} ms/tick", Calm.ticks, calmWall, Calm.wallMax, calmCpu);
		LogInfo("AUTOTEST stress heavy: {} ticks, wall {:.1f} ms/tick (max {:.1f}), cpu {:.1f} ms/tick", Heavy.ticks, heavyWall, Heavy.wallMax, heavyCpu);
		LogInfo("AUTOTEST stress peaks: monsters {} of {}, missiles {}, lights {} of {}, items {} of {}, traps {}; spawned {}, thrown {}", PeakMonsters, MaxMonsters, PeakMissiles,
		    PeakLights, MAXLIGHTS, PeakItems, MAXITEMS, PeakTraps, Spawned, Thrown);
		if (PeakMonsters < MaxMonsters / 2 || TrapsArmed < 3 || Thrown == 0)
			Problems++;
		// 20 ticks a second: a tick may take 50 ms of wall time.
		if (heavyWall > 75)
			Problems++;
		LogInfo(Problems == 0 ? "AUTOTEST PASS stress" : "AUTOTEST FAIL stress: {} problems", Problems);
		diablo_quit(Problems == 0 ? 0 : 1);
	}
}

} // namespace devilution
