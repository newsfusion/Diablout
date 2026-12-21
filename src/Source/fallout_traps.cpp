/**
 * @file fallout_traps.cpp
 *
 * Phase 10: learned traps (Blast, Shock and Fire Trap on the spell ids LightningWall, Immolation
 * and Warp). The local hero arms up to three on visible, free floor; the first enemy within a
 * trap's radius sets it off. Numbers come from txtdata/fallout/traprules.tsv (skills.TRAP_RULES).
 * The list belongs to the current level: level files and the save member keep it (loadsave.cpp).
 */
#include "fallout_balance.hpp"
#include "fallout_traps.hpp"

#include <algorithm>
#include <array>
#include <string_view>

#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "diablo_msg.hpp"
#include "fallout_gear.hpp"
#include "items.h"
#include "levels/dun_tile_data.hpp"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"
#include "monster.h"
#include "player.h"
#include "utils/log.hpp"

namespace devilution {
namespace {

constexpr size_t MaxArmed = 3;
constexpr int BlastTicks = 12; // The blast and arc frames of fallout_trap_art.cpp.
constexpr int FireTicks = 60;  // Three seconds of burning floor.
constexpr int MaxLevel = 11;   // What the save format accepts (loadsave.cpp).

struct TrapRule {
	int base;
	int bonus;
	int radius;
	int interval;
	int slow;
};

// skills.TRAP_RULES, in case the table is missing.
std::array<TrapRule, 3> Rules { { { 15, 5, 2, 0, 0 }, { 12, 4, 1, 0, 40 }, { 3, 1, 1, 10, 0 } } };
bool RulesLoaded = false;

const TrapRule &RuleFor(int kind)
{
	if (!RulesLoaded) {
		RulesLoaded = true;
		constexpr std::string_view Filename = "txtdata\\fallout\\traprules.tsv";
		auto dataFile = DataFile::load(Filename);
		if (!dataFile) {
			LogError("Fallout traps: no {}, using built-in values (rerun tools/fallout/convert.py)", Filename);
		} else {
			dataFile->skipHeaderOrDie(Filename);
			size_t row = 0;
			for (DataFileRecord record : *dataFile) {
				if (row >= Rules.size())
					break;
				RecordReader reader { record, Filename };
				TrapRule &rule = Rules[row++];
				reader.readInt("base", rule.base);
				reader.readInt("bonus", rule.bonus);
				reader.readInt("radius", rule.radius);
				reader.readInt("interval", rule.interval);
				reader.readInt("slow", rule.slow);
			}
		}
	}
	return Rules[std::clamp(kind, 0, 2)];
}

std::vector<FalloutTrap> Traps;

bool Refuse(const Player &player, const char *reason)
{
	if (&player == MyPlayer)
		InitDiabloMsg(reason);
	return false;
}

/** Only enemies set traps off or take their damage: never the hero's robots, a monster that talks, or the dead. */
bool IsEnemy(const Monster &monster)
{
	return !monster.isPlayerMinion() && monster.isPossibleToHit() && !CanTalkToMonst(monster);
}

bool InReach(const FalloutTrap &trap, const Monster &monster)
{
	// Walls stop a blast as they stop a bullet.
	return trap.tile.WalkingDistance(monster.position.tile) <= RuleFor(trap.kind).radius
	    && LineClearMissile(trap.tile, monster.position.tile);
}

int Damage(const FalloutTrap &trap)
{
	const TrapRule &rule = RuleFor(trap.kind);
	return std::max(1, rule.base + rule.bonus * (trap.level - 1));
}

/** One pulse of a trap's effect on every enemy in reach. Only monsters are touched: the hero never. */
void Strike(const FalloutTrap &trap)
{
	if (MyPlayer == nullptr)
		return;
	const TrapRule &rule = RuleFor(trap.kind);
	const int damage = Damage(trap);
	for (size_t i = 0; i < ActiveMonsterCount; ++i) {
		Monster &monster = Monsters[ActiveMonsters[i]];
		if (!IsEnemy(monster) || !InReach(trap, monster))
			continue;
		if (!FalloutTrapHit(*MyPlayer, monster, trap, damage))
			continue;
		if (rule.slow > 0 && !monster.hasNoLife())
			monster.falloutSlowTicks = static_cast<uint8_t>(std::clamp(std::max<int>(monster.falloutSlowTicks, rule.slow + 4 * (trap.level - 1)), 0, 255));
	}
}

void SetOff(FalloutTrap &trap)
{
	constexpr std::string_view Sounds[] = { "frag", "pulse", "molotov" };
	if (Balance != nullptr)
		++Balance->triggered;
	trap.remaining = trap.kind == 2 ? FireTicks : BlastTicks;
	FalloutGearSound(Sounds[trap.kind], trap.tile);
	Strike(trap);
}

bool EnemyNear(const FalloutTrap &trap)
{
	for (size_t i = 0; i < ActiveMonsterCount; ++i) {
		const Monster &monster = Monsters[ActiveMonsters[i]];
		if (IsEnemy(monster) && InReach(trap, monster))
			return true;
	}
	return false;
}

} // namespace

void FalloutForgetTrapRules()
{
	Rules = { { { 15, 5, 2, 0, 0 }, { 12, 4, 1, 0, 40 }, { 3, 1, 1, 10, 0 } } };
	RulesLoaded = false;
}

std::vector<FalloutTrap> &FalloutTraps()
{
	return Traps;
}

const FalloutTrap *FalloutTrapAt(Point tile)
{
	const auto found = std::find_if(Traps.begin(), Traps.end(), [tile](const FalloutTrap &trap) { return trap.tile == tile; });
	return found != Traps.end() ? &*found : nullptr;
}

bool FalloutTrapSlowed(const Monster &monster)
{
	return monster.falloutSlowTicks != 0 && FalloutGearActive();
}

bool FalloutPlaceTrap(Player &player, SpellID id, Point tile, int level)
{
	if (!IsFalloutTrapSkill(id) || !FalloutGearActive() || &player != MyPlayer)
		return false;
	if (leveltype == DTYPE_TOWN)
		return Refuse(player, "You can't set a trap in town.");
	if (!InDungeonBounds(tile) || !IsTileVisible(tile) || !IsTileWalkable(tile) || IsTileOccupied(tile)
	    || !ItemSpaceOk(tile) || FalloutTrapAt(tile) != nullptr)
		return Refuse(player, "You can't set a trap there.");
	const size_t armed = std::count_if(Traps.begin(), Traps.end(), [](const FalloutTrap &trap) { return trap.remaining == 0; });
	if (armed >= MaxArmed || Traps.size() >= MaxArmed * 2)
		return Refuse(player, "You already have three traps armed.");
	const int kind = static_cast<int>(id) - static_cast<int>(SpellID::LightningWall);
	if (Balance != nullptr) {
		++Balance->placed;
		++Balance->trapKinds[kind];
	}
	Traps.push_back({ tile, kind, std::clamp(level, 1, MaxLevel), 0 });
	return true;
}

void FalloutTrapTick()
{
	if (Traps.empty() || leveltype == DTYPE_TOWN || !FalloutGearActive())
		return;
	for (FalloutTrap &trap : Traps) {
		if (trap.remaining == 0) {
			if (EnemyNear(trap))
				SetOff(trap);
			continue;
		}
		--trap.remaining;
		const int interval = RuleFor(trap.kind).interval;
		if (trap.kind == 2 && interval > 0 && trap.remaining > 0 && (FireTicks - trap.remaining) % interval == 0)
			Strike(trap);
		if (trap.remaining == 0)
			trap.remaining = -1; // Spent: removed below, so it never counts as armed again.
	}
	Traps.erase(std::remove_if(Traps.begin(), Traps.end(), [](const FalloutTrap &trap) { return trap.remaining < 0; }), Traps.end());
}

} // namespace devilution
