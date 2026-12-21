/** Phase 10 integration test. Run in an isolated profile on dungeon level 1 or in town. */
#include "fallout_traps.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

#include "capture.h"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "engine/backbuffer_state.hpp"
#include "fallout_skills.hpp"
#include "gamemenu.h"
#include "items.h"
#include "levels/dun_tile_data.hpp"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"
#include "loadsave.h"
#include "monster.h"
#include "msg.h"
#include "player.h"
#include "spells.h"
#include "utils/log.hpp"

namespace devilution {
namespace {

constexpr std::array TrapIds { SpellID::LightningWall, SpellID::Immolation, SpellID::Warp };
int Failures = 0;
std::vector<Point> Spots;
int FirstLevel;
int BeforeHp;
int FireHp;
int FireVictim;
int ShockVictim;

void Check(std::string_view what, bool ok)
{
	LogInfo("AUTOTEST traps {}: {}", what, ok ? "ok" : "FAIL");
	if (!ok)
		++Failures;
}

void Finish()
{
	LogInfo("AUTOTEST {} traps failures={}", Failures == 0 ? "PASS" : "FAIL", Failures);
	diablo_quit(Failures == 0 ? 0 : 1);
}

void Shot(std::string_view name)
{
	ClrDiabloMsg();
	RedrawEverything();
	LogInfo("AUTOTEST screenshot {}", name);
	CaptureScreen();
}

bool Cast(Player &player, int kind, Point dst)
{
	const SpellID id = TrapIds[kind];
	player.executedSpell.spellId = player._pRSpell = id;
	player.executedSpell.spellType = player._pRSplType = SpellType::Spell;
	return FalloutCastSkill(player, id, player.position.tile, dst);
}

void Rest(Player &player)
{
	player.falloutCooldowns.fill(0);
}

bool Free(const Player &player, Point tile)
{
	// Town tiles never carry the visible flag (no vision there); placement must be refused for being in town.
	return (leveltype == DTYPE_TOWN || IsTileVisible(tile)) && IsTileWalkable(tile) && PosOkPlayer(player, tile)
	    && ItemSpaceOk(tile) && !IsTileOccupied(tile) && dItem[tile.x][tile.y] == 0;
}

std::vector<Point> Neighbors(const Player &player, Point tile)
{
	std::vector<Point> result;
	for (const Displacement offset : { Displacement { 1, 0 }, Displacement { -1, 0 }, Displacement { 0, 1 }, Displacement { 0, -1 } }) {
		if (Free(player, tile + offset))
			result.push_back(tile + offset);
	}
	return result;
}

void FindSpots(const Player &player)
{
	for (int r = 1; r <= 7 && Spots.size() < 4; ++r) {
		for (int y = -r; y <= r && Spots.size() < 4; ++y) {
			for (int x = -r; x <= r && Spots.size() < 4; ++x) {
				const Point tile = player.position.tile + Displacement { x, y };
				if (tile == player.position.tile || !Free(player, tile) || Neighbors(player, tile).size() < 2)
					continue;
				if (std::any_of(Spots.begin(), Spots.end(), [tile](Point other) { return tile.WalkingDistance(other) < 4; }))
					continue;
				Spots.push_back(tile);
			}
		}
	}
}

bool Armed()
{
	if (FalloutTraps().size() != 3)
		return false;
	for (int kind = 0; kind < 3; ++kind) {
		const auto *trap = FalloutTrapAt(Spots[kind]);
		if (trap == nullptr || trap->kind != kind || trap->remaining != 0 || trap->level < 1)
			return false;
	}
	return true;
}

Monster *Target(Point tile)
{
	for (size_t i = 1; i < LevelMonsterTypeCount; ++i) {
		if ((LevelMonsterTypes[i].placeFlags & PLACE_SCATTER) == 0)
			continue;
		Monster *m = AddMonster(tile, Direction::South, i, true);
		if (m == nullptr)
			return nullptr;
		m->ai = MonsterAIID::Lachdanan;
		m->talkMsg = TEXT_NONE;
		m->goal = MonsterGoal::Normal;
		m->resistance = 0;
		m->maxHitPoints = m->hitPoints = Fixed26_6::fromInt(5000);
		m->minDamage = m->maxDamage = 0;
		return m;
	}
	return nullptr;
}

void Trigger(Player &player)
{
	std::array<Monster *, 4> victims {};
	for (int i = 0; i < 3; ++i) {
		const auto tiles = Neighbors(player, Spots[i]);
		if (tiles.size() < (i == 0 ? 2U : 1U)) {
			Check("space for test monsters", false);
			Finish();
			return;
		}
		victims[i] = Target(tiles[0]);
		if (i == 0)
			victims[3] = Target(tiles[1]);
	}
	if (std::find(victims.begin(), victims.end(), nullptr) != victims.end()) {
		Check("spawned targets", false);
		Finish();
		return;
	}
	BeforeHp = player._pHitPoints.raw();
	for (Monster *m : victims)
		m->flags |= MFLAG_GOLEM;
	FalloutTrapTick();
	Check("companions cannot trigger", Armed());
	for (Monster *m : victims)
		m->flags &= ~MFLAG_GOLEM;
	FalloutTrapTick();
	Check("blast hits both adjacent enemies", victims[0]->hitPoints < victims[0]->maxHitPoints && victims[3]->hitPoints < victims[3]->maxHitPoints);
	Check("shock damages and slows", victims[1]->hitPoints < victims[1]->maxHitPoints && FalloutTrapSlowed(*victims[1]));
	ShockVictim = static_cast<int>(victims[1]->getId());
	FireVictim = static_cast<int>(victims[2]->getId());
	FireHp = victims[2]->hitPoints.raw();
	Check("hero takes no damage", player._pHitPoints.raw() == BeforeHp);
}
} // namespace

void FalloutAutotestTraps(Player &player, int tick)
{
	if (tick == 16) {
		FirstLevel = currlevel;
		player._pMagic = 10;
		for (const SpellID id : TrapIds) {
			player._pMemSpells |= GetSpellBitmask(id);
			player._pSplLvl[static_cast<size_t>(id)] = 2;
			Check("manual exists", GetSpellBookLevel(id) >= 1 && FalloutAbilityTargeted(id));
		}
		FindSpots(player);
		if (leveltype == DTYPE_TOWN) {
			Check("town placement refused", !Spots.empty() && !Cast(player, 0, Spots.front()) && FalloutTraps().empty());
			Finish();
			return;
		}
		if (Spots.size() != 4) {
			Check("four test spots", false);
			Finish();
			return;
		}
		Check("occupied tile refused", !Cast(player, 0, player.position.tile));
		auto &flags = dFlags[Spots[0].x][Spots[0].y];
		const auto oldFlags = flags;
		flags &= ~DungeonFlag::Visible;
		Check("unseen tile refused", !Cast(player, 0, Spots[0]));
		flags = oldFlags;
		auto &item = dItem[Spots[0].x][Spots[0].y];
		item = 1;
		Check("item tile refused", !Cast(player, 0, Spots[0]));
		item = 0;
		const int ammo = player.falloutAmmo;
		const auto dose = player._pMana;
		Check("blast placed", Cast(player, 0, Spots[0]));
		Check("eight seconds shared", FalloutAbilityRest(player, TrapIds[1]).remaining == 160 && FalloutAbilityRest(player, TrapIds[2]).remaining == 160 && !Cast(player, 1, Spots[1]));
		Rest(player);
		Check("duplicate refused", !Cast(player, 1, Spots[0]));
		player._pMagic = 100;
		Check("shock placed", Cast(player, 1, Spots[1]));
		Check("INT improves traps, cooldown stays 8 s", FalloutAbilityRest(player, TrapIds[2]).remaining == 160 && FalloutTrapAt(Spots[1]) != nullptr && FalloutTrapAt(Spots[0]) != nullptr && FalloutTrapAt(Spots[1])->level > FalloutTrapAt(Spots[0])->level);
		Rest(player);
		Check("fire placed", Cast(player, 2, Spots[2]));
		Rest(player);
		Check("three total", !Cast(player, 0, Spots[3]) && Armed());
		Check("no ammo or rads", player.falloutAmmo == ammo && player._pMana == dose);
	}
	if (tick == 21) {
		Check("hero cannot trigger traps", Armed());
		Shot("traps_armed");
		SaveGame();
		FalloutTraps().clear();
		gamemenu_load_game(true);
	}
	if (tick == 29) {
		Check("armed traps restored", Armed());
		StartNewLvl(player, WM_DIABNEXTLVL, FirstLevel + 1);
	}
	if (tick == 40) {
		Check("new level empty", currlevel != FirstLevel && FalloutTraps().empty());
		StartNewLvl(player, WM_DIABPREVLVL, FirstLevel);
	}
	if (tick == 52) {
		Check("returned level remembers traps", currlevel == FirstLevel && Armed());
		// Restore visibility of the original test area after returning via different stairs.
		for (auto &column : dFlags)
			for (auto &flags : column)
				flags |= DungeonFlag::Visible | DungeonFlag::Lit;
		ViewPosition = Spots[0];
		Trigger(player);
	}
	if (tick == 55)
		Shot("traps_triggered");
	if (tick == 69) {
		Check("burning floor damages over time", Monsters[FireVictim].hitPoints.raw() < FireHp);
		ViewPosition = Spots[2];
		Shot("traps_burning");
		SaveGame();
		FalloutTraps().clear();
		gamemenu_load_game(true);
	}
	if (tick == 76) {
		const auto *fire = FalloutTrapAt(Spots[2]);
		Check("burning floor survives reload", fire != nullptr && fire->remaining > 0 && fire->remaining < 60);
	}
	if (tick == 140) {
		Check("effects expire", FalloutTraps().empty() && !FalloutTrapSlowed(Monsters[ShockVictim]));
		Check("hero survives all effects unharmed", player._pHitPoints.raw() == BeforeHp);
		Finish();
	}
}

} // namespace devilution
