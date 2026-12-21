#include "fallout_traps.hpp"
#include "fallout_balance.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "capture.h"
#include "engine/backbuffer_state.hpp"
#include "cursor.h"
#include "tables/spelldat.h"
#include "diablo.h"
#include "fallout_ammo.hpp"
#include "fallout_gear.hpp"
#include "fallout_mod.hpp"
#include "fallout_skills.hpp"
#include "fallout_weapons.hpp"
#include "gamemenu.h"
#include "inv.h"
#include "items.h"
#include "levels/dun_tile_data.hpp"
#include "levels/tile_properties.hpp"
#include "levels/trigs.h"
#include "loadsave.h"
#include "menu.h"
#include "missiles.h"
#include "minitext.h"
#include "monster.h"
#include "msg.h"
#include "objects.h"
#include "player.h"
#include "quests.h"
#include "spells.h"
#include "stores.h"
#include "tables/itemdat.h"
#include "utils/log.hpp"

namespace devilution {
BalanceCounters *Balance = nullptr;

bool FalloutBalanceActive()
{
	static const bool Enabled = FalloutAutotestActive() && std::getenv("FALLOUT_AUTOTEST_BALANCE") != nullptr;
	return Enabled && IsFalloutModActive();
}

bool FalloutBalanceFast()
{
	static const bool Fast = std::getenv("FALLOUT_BALANCE_VISIBLE") == nullptr;
	return Fast && FalloutBalanceActive();
}

namespace {
using namespace std::literals;
std::string_view Build;
constexpr int Limit = 18000;
constexpr Displacement Steps[] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } };
int Target = 80;
enum class Trip { None, Up, Down, Shaft };
struct Run {
	Trip trip = Trip::None;
	int visits = 0, retreats = 0, lastVisit = -1000, transit = -1;
	int returnKills = 0, returnTiles = 0, stalls = 0, advances = 0;
	int accidentalUp = 0;
	bool clearExit = false;
	int booksRead = 0, booksBought = 0, cardsBought = 0, shaftsUsed = 0;
	int travelDamage = 0, travelStims = 0;
	int aim = -1, burstStart = 0, fragBought = 0, gunBought = 0;
	int stimCost = 0, stimBought = 0, shortShops = 0;
	int leftGold = 0, leftGear = 0;
	std::set<std::pair<int, uint32_t>> seenLoot;
	int pulls = 0, chokes = 0, lureUntil = 0, lastLure = -200;
	int startHP = 0, startMeds = 0, startRads = 0;
	int travelTicks = 0, lastSwap = -100;
	int chaseStart = 0, chaseDamage = 0;
	int lastProgress = 0, bestExplored = 0;
	bool emergency = false;
	int dodges = 0, early = 0, hitStims = 0, escapeSwaps = 0, safeSteps = 0;
	int nextDodge = 0, nextStim = 0;
	int trips = 0, contact = 0, departure = 0;
	BalanceCounters counts;
	int floor = 0, deaths = 0, ticks = 0, elapsed = 0, kills = 0, dealt = 0, taken = 0;
	int health = 0, low = 9999, peak = 0, yellow = 0, orange = 0, red = 0;
	int empty = 0, caps = 0, books = 0;
	int stims = 0, radaway = 0, sold = 0, spent = 0, bought = 0;
	int tiles = 0, explored = 0, idle = 0, retreat = 0;
	bool dry = false, leaving = false;
	const char *reason = "combat";
	int evadeSteps = 0, shaftAttempts = 0, nextPlan = 0;
	bool sawEntrance = false, blocked = false;
	Point requestedShaft {};
	bool robotSeen = false, turretSeen = false;
	int shaft = 0, town = 0, noAccess = 0;
	int nextCast = 0, trap = 0;
	int startReserve = 0, startCaps = 0;
	int pursue = -1, since = 0;
	Point exit {}, last {};
	std::vector<Point> sideEntrances;
	int lastKill = 0;
	std::map<int, int> weapons;
	std::array<int, MaxMonsters> life {};
	using Drop = std::pair<int, uint32_t>;
	std::set<Drop> ignored;
	std::map<Drop, int> approaches;
};
Run R;

int Supplies(Player &p, item_misc_id type)
{
	int count = 0;
	for (const Item &item : InventoryAndBeltPlayerItemsRange { p })
		count += item._iMiscId == type;
	return count;
}

void Snapshot(Player &p)
{
	R.startReserve = p.falloutAmmo;
	R.startCaps = p._pGold;
	R.startHP = p._pHitPoints.whole();
	R.startMeds = Supplies(p, IMISC_HEAL) + Supplies(p, IMISC_FULLHEAL);
	R.startRads = FalloutRads(p);
}

int Key(Point p)
{
	return p.x * MAXDUNY + p.y;
}

void CountTiles();

void Report(Player &p, const char *result)
{
	if (currlevel == R.floor && R.tiles > 0)
		CountTiles();
	const auto &c = R.counts;
	std::string levels;
	for (auto [level, count] : R.weapons)
		levels += std::to_string(level) + ":" + std::to_string(count) + "|";
	auto name = [](const Item &i) {
		std::string s = i.isEmpty() ? "-" : i._iName;
		std::replace(s.begin(), s.end(), ' ', '_');
		return s;
	};
	std::string guns;
	for (const auto &[id, count] : c.gunShots) {
		std::string base(AllItemsList[id].iName);
		std::replace(base.begin(), base.end(), ' ', '_');
		guns += base + ":" + std::to_string(count) + "|";
	}
	LogInfo("AUTOTEST balance floor={} seed={} result={} ticks={} explored={} deaths={} kills={} dealt={} taken={} shots={} hits={} crits={} melee={} meleeHits={} rounds={} found={} packs={} reserve={} empty={} swaps={} capsFound={} sold={} spent={} bought={} caps={} bags={} books={} weapons={} maxRads={} yellow={} orange={} red={} radaway={} minHP={} stims={} placed={} triggered={} trapDamage={} robots={} shields={} grenades={} level={} str={} dex={} int={} weapon={} armor={} town={} noAccess={} capacity={} reason={} blast={} shock={} fire={} casts={} startReserve={} startCaps={} target={} startHP={} startMeds={} startRads={} retreats={} pulls={} chokes={} travel={} inTransit={} dodges={} early={} hitStims={} escapeSwaps={} safeSteps={} trips={} contact={} delay={} deathFloor={} stalls={} advances={} stimCost={} stimBought={} shortShops={} leftGold={} leftGear={} automatic={} projectiles={} energySpent={} fragBought={} gunBought={} gunShots={} booksRead={} booksBought={} cardsBought={} shaftsUsed={} travelDamage={} travelStims={} accidentalUp={} leg={}",
	    R.floor, DungeonSeeds[R.floor], result, R.elapsed, 100 * R.explored / std::max(1, R.tiles), R.deaths, R.kills, R.dealt, R.taken, c.shots, c.hits, c.crits, c.melee, c.meleeHits, c.rounds, c.found, c.packs, p.falloutAmmo, R.empty, c.swaps, R.caps, R.sold, R.spent, R.bought, p._pGold, c.bags, R.books, levels.empty() ? "-" : levels, R.peak, R.yellow, R.orange, R.red, R.radaway, R.low, R.stims, c.placed, c.triggered, c.trapDamage, c.robots, c.shieldHits, c.grenades, p.getCharacterLevel(), p._pBaseStr, p._pBaseDex, p._pBaseMag, name(p.InvBody[INVLOC_HAND_LEFT]), name(p.InvBody[INVLOC_CHEST]), R.visits, R.noAccess, FalloutAmmoCapacity(p), R.reason, c.trapKinds[0], c.trapKinds[1], c.trapKinds[2], c.casts, R.startReserve, R.startCaps, Target, R.startHP, R.startMeds, R.startRads, R.retreats, R.pulls, R.chokes, R.travelTicks, int(R.trip != Trip::None), R.dodges, R.early, R.hitStims, R.escapeSwaps, R.safeSteps, R.trips, R.contact, R.trip == Trip::None ? 0 : R.ticks - R.departure, p.hasNoLife() ? int(currlevel) : 0, R.stalls, R.advances, R.stimCost, R.stimBought, R.shortShops, R.leftGold, R.leftGear, c.automatic, c.projectiles, c.energySpent, R.fragBought, R.gunBought, guns.empty() ? "-" : guns, R.booksRead, R.booksBought, R.cardsBought, R.shaftsUsed, R.travelDamage, R.travelStims, R.accidentalUp,
	    R.trip == Trip::None ? "none" : R.town ? "return" : R.trip == Trip::Shaft ? "shaft" : "up");
}

void Observe(Player &p)
{
	++R.ticks;
	++R.elapsed;
	// Value only previously visible drops still on this floor, before any death drops.
	if (currlevel == R.floor && !setlevel && !p.hasNoLife()) {
		R.leftGold = R.leftGear = 0;
		for (int i = 0; i < ActiveItemCount; ++i) {
			const auto &item = Items[ActiveItems[i]];
			if (item.selectionRegion == SelectionRegion::None)
				continue;
			const auto key = std::make_pair(Key(item.position), item._iSeed);
			if (IsTileVisible(item.position))
				R.seenLoot.insert(key);
			if (!R.seenLoot.count(key))
				continue;
			if (item.isGold())
				R.leftGold += item._ivalue;
			else if (item.isWeapon() || item.isArmor())
				R.leftGear += std::max(1, (item._iIdentified ? item._iIvalue : item._ivalue) / 4);
		}
	}
	const int hp = std::max(0, p._pHitPoints.whole());
	const int lost = std::max(0, R.health - hp);
	R.taken += lost;
	if (R.trip != Trip::None)
		R.travelDamage += lost;
	R.health = hp;
	R.low = std::min(hp, R.low);
	int rad = FalloutRads(p);
	R.peak = std::max(rad, R.peak);
	R.yellow += rad >= 300 && rad < 600;
	R.orange += rad >= 600 && rad < 900;
	R.red += rad >= 900;
	R.empty += R.ticks > 1 && !R.dry && p.falloutAmmo == 0;
	R.dry = p.falloutAmmo == 0;
	for (size_t i = 0; i < ActiveMonsterCount; ++i) {
		auto id = ActiveMonsters[i];
		const Monster &m = Monsters[id];
		if (m.isPlayerMinion())
			continue;
		const int life = std::max(0, m.hitPoints.whole());
		R.dealt += std::max(0, R.life[id] - life);
		if (life == 0 && R.life[id] > 0) {
			++R.kills;
			R.lastKill = R.ticks - R.travelTicks;
		}
		R.life[id] = life;
	}
}

void Advance(Player &p)
{
	while (p._pStatPts > 0) {
		const int point = p._pStatPts--;
		if (point <= 2)
			ModifyPlrVit(p, 1);
		else if (Build == "int" && p._pBaseMag < 100)
			ModifyPlrMag(p, 1);
		else if (Build == "dex" && p._pBaseDex < 100)
			ModifyPlrDex(p, 1);
		else
			ModifyPlrStr(p, 1);
	}
}

const char *Scenario()
{
	return std::getenv("FALLOUT_BALANCE_SAMPLE");
}

bool GunTrial()
{
	return Scenario() != nullptr && std::string_view(Scenario()) != "standard" && std::string_view(Scenario()) != "route"
	    && std::string_view(Scenario()) != "supplies";
}

Item Fixture(std::string_view name)
{
	for (size_t i = 0; i < AllItemsList.size(); ++i) {
		if (AllItemsList[i].iName != name)
			continue;
		Item item;
		InitializeItem(item, static_cast<_item_indexes>(i));
		GenerateNewSeed(item);
		item._iIdentified = true;
		item._iStatFlag = true;
		return item;
	}
	LogError("AUTOTEST missing fixture {}", name);
	diablo_quit(2);
}

// Isolated encounters are explicitly separate from new-hero campaign data.
void Prepare(Player &p)
{
	const std::string_view sample = Scenario();
	for (int i = 0; i < 2 * currlevel; ++i) {
		p.addExperience(p.getNextExperienceThreshold() - p._pExperience);
		Advance(p);
	}
	auto learn = [&](SpellID id) {
		p._pMemSpells |= GetSpellBitmask(id);
		p._pSplLvl[static_cast<size_t>(id)] = 1;
	};
	if (!GunTrial())
		learn(FalloutFirstAid);
	if (Build == "int") {
		ModifyPlrMag(p, 100 - p._pBaseMag);
		for (auto id : { SpellID::ManaShield, SpellID::Golem, SpellID::LightningWall, SpellID::Immolation, SpellID::Warp, SpellID::BloodStar })
			learn(id);
		for (int i = 0; i < 3; ++i)
			AutoPlaceItemInInventory(p, Fixture("Frag Grenade"));
	} else if (Build == "dex") {
		learn(FalloutSmallGuns);
		if (!GunTrial())
			learn(SpellID::Jester);
		if (GunTrial()) {
			ModifyPlrDex(p, 70 - p._pBaseDex);
			ModifyPlrStr(p, 35 - p._pBaseStr);
			p.InvBody[INVLOC_HAND_LEFT] = Fixture(sample == "uzi" ? "Uzi" : sample == "tommy" ? "Tommy Gun" : sample == "shotgun" ? "Sawed-Off Shotgun" : "10mm Pistol");
		}
	}
	if (sample == "supplies") {
		for (const auto name : { "Robot Blueprint", "Turret Blueprint", "Frag Grenade" })
			AutoPlaceItemInInventory(p, Fixture(name));
	}
	p.falloutSpareHands[0] = Fixture(p._pBaseStr >= 55 ? "Sledgehammer" : "Combat Knife");
	if (Build == "str")
		std::swap(p.InvBody[INVLOC_HAND_LEFT], p.falloutSpareHands[0]);
	p.InvBody[INVLOC_CHEST] = Fixture(currlevel >= 5 ? "Metal Armor" : "Leather Armor");
	for (int i = 0; i < 4; ++i)
		AutoPlaceItemInInventory(p, Fixture("Stimpak"));
	AutoPlaceItemInInventory(p, Fixture("RadAway"));
	CalcPlrInv(p, true);
}

bool Use(Player &p, item_misc_id type)
{
	for (int i = 0; i < 8; ++i)
		if (!p.SpdList[i].isEmpty() && p.SpdList[i]._iMiscId == type)
			return UseInvItem(INVITEM_BELT_FIRST + i);
	for (int i = 0; i < p._pNumInv; ++i)
		if (p.InvList[i]._iMiscId == type)
			return UseInvItem(INVITEM_INV_FIRST + i);
	return false;
}

bool HasCard(Player &p)
{
	for (const Item &item : InventoryAndBeltPlayerItemsRange { p })
		if (item.isScrollOf(SpellID::TownPortal))
			return true;
	return false;
}

bool Cast(Player &p, SpellID id, Point target, bool scroll = false)
{
	if (!scroll && p.falloutEnergy < FalloutEnergyCost(id))
		return false;
	if (scroll ? !CanUseScroll(p, id) : (FalloutSkillLevel(p, id) <= 0 || !FalloutSkillReady(p, id, SpellType::Spell)))
		return false;
	// Send only validated requests. Count effects where the engine applies them.
	const auto type = scroll ? SpellType::Scroll : SpellType::Spell;
	if (R.ticks < R.nextCast || (!scroll && CheckSpell(p, id, type, false) != SpellCheckResult::Success))
		return false;
	if (IsWallSpell(id))
		NetSendCmdLocParam4(true, CMD_SPELLXYD, target, static_cast<int8_t>(id), static_cast<uint8_t>(type), static_cast<uint16_t>(GetDirection(p.position.tile, target)), 0);
	else
		NetSendCmdLocParam3(true, CMD_SPELLXY, target, static_cast<int8_t>(id), static_cast<uint8_t>(type), 0);
	// A target can move during the animation. Allow a normal attack after a fizzle.
	R.nextCast = R.ticks + (scroll && FalloutThrowable(id) ? 2 : FalloutEnergyCost(id) > 0 ? 6 : 24);
	return true;
}

void Walk(Point pos)
{
	NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, pos);
}

bool Trigger(Point pos)
{
	for (auto tile : R.sideEntrances)
		if (pos == tile)
			return true;
	for (int i = 0; i < numtrigs; ++i)
		if (pos == trigs[i].position)
			return true;
	return false;
}

// A long attack or pickup path chosen by the engine can cross a stair.
// Near triggers issue only adjacent steps, leaving stairs to Explore.
bool NearStair(Point here, int distance)
{
	for (auto tile : R.sideEntrances)
		if (here.WalkingDistance(tile) <= distance)
			return true;
	for (int i = 0; i < numtrigs; ++i)
		if (here.WalkingDistance(trigs[i].position) <= distance)
			return true;
	return false;
}

// Fire at one visible enemy, then fall back over known ground. Prefer a
// doorway or narrow corridor where the group cannot surround the hero.
int OpenSides(Point pos)
{
	int n = 0;
	for (auto step : Steps)
		n += IsTileWalkable(pos + step) && CanStep(pos, pos + step);
	return n;
}

bool FallBack(Player &p, Point target)
{
	const Point here = p.position.tile;
	Point best = here;
	int score = 0;
	for (auto step : Steps) {
		const Point next = here + step;
		if (Trigger(next) || !PosOkPlayer(p, next) || !CanStep(here, next)
		    || !IsTileVisible(next) || next.WalkingDistance(target) <= here.WalkingDistance(target))
			continue;
		int nearest = 7;
		for (size_t i = 0; i < ActiveMonsterCount; ++i) {
			const auto &m = Monsters[ActiveMonsters[i]];
			if (!m.hasNoLife() && !m.isPlayerMinion() && IsTileVisible(m.position.tile))
				nearest = std::min(nearest, int(next.WalkingDistance(m.position.tile)));
		}
		if (nearest <= 1)
			continue;
		const int value = 5 * nearest + 9 - OpenSides(next);
		if (value > score) {
			score = value;
			best = next;
		}
	}
	if (best == here)
		return false;
	R.chokes += OpenSides(best) <= 4;
	R.retreat = R.ticks + 18;
	Walk(best);
	return true;
}

bool SwitchWeapon()
{
	if (R.ticks - R.lastSwap < 16 || !FalloutRequestWeaponSwap())
		return false;
	R.lastSwap = R.ticks;
	return true;
}

// Rebuild the threat map from visible enemies only, once per decision.
// Generation tags avoid clearing the dungeon grid on every step.
struct DangerMap {
	struct Cell {
		unsigned generation;
		int risk;
	};
	Cell cells[MAXDUNX][MAXDUNY] {};
	unsigned generation = 0;
	int close = 0, adjacent = 0, exits = 0;

	int Risk(Point tile) const
	{
		if (!InDungeonBounds(tile))
			return 1000;
		const auto &cell = cells[tile.x][tile.y];
		return cell.generation == generation ? cell.risk : 0;
	}

	int Exits(Player &p, Point from) const
	{
		int count = 0;
		for (auto step : Steps) {
			const Point next = from + step;
			if (Risk(next) < 16 && !Trigger(next) && PosOkPlayer(p, next) && CanStep(from, next))
				++count;
		}
		return count;
	}

	void Scan(Player &p)
	{
		++generation;
		close = adjacent = exits = 0;
		const Point here = p.position.tile;
		for (size_t i = 0; i < ActiveMonsterCount; ++i) {
			auto &m = Monsters[ActiveMonsters[i]];
			const Point tile = m.position.tile;
			if (m.hasNoLife() || m.isPlayerMinion() || !m.isPossibleToHit() || CanTalkToMonst(m) || !IsTileVisible(tile))
				continue;
			const int distance = here.WalkingDistance(tile);
			adjacent += distance <= 1;
			close += distance <= 4 && LineClearMovingMissile(here, tile);
			for (int x = tile.x - 4; x <= tile.x + 4; ++x) {
				for (int y = tile.y - 4; y <= tile.y + 4; ++y) {
					const Point pos { x, y };
					if (!InDungeonBounds(pos))
						continue;
					auto &cell = cells[x][y];
					if (cell.generation != generation)
						cell = { generation, 0 };
					const int range = pos.WalkingDistance(tile);
					cell.risk += range <= 1 ? 16 : 5 - range;
				}
			}
		}
		exits = Exits(p, here);
	}

	bool Crowded() const
	{
		return adjacent >= 2 || (close >= 3 && (adjacent > 0 || exits <= 3)) || close >= 5;
	}
};
DangerMap Danger;

bool Known(Point pos)
{
	return HasAnyOf(dFlags[pos.x][pos.y], DungeonFlag::Explored);
}

// Break contact before the group closes the last gap. Leave time to
// attack between steps so the bot cannot kite forever in an open room.
bool AvoidGroup()
{
	// An enemy across a wall can keep the same two tiles contested.
	// Resume normal targeting if evasion has stopped all progress.
	return Danger.Crowded() && R.trip == Trip::None && !R.leaving
	    && R.ticks - R.travelTicks - std::max(R.lastKill, R.lastProgress) < 400;
}

bool Evade(Player &p)
{
	if (!AvoidGroup() || R.ticks < R.nextDodge)
		return false;
	const Point here = p.position.tile;
	Point best = here;
	int score = 4 * Danger.Risk(here) - Danger.exits;
	for (auto step : Steps) {
		const Point next = here + step;
		if (Trigger(next) || !Known(next) || !PosOkPlayer(p, next) || !CanStep(here, next))
			continue;
		const int ways = Danger.Exits(p, next);
		const int value = 4 * Danger.Risk(next) - ways + (ways == 0 ? 20 : 0);
		if (value < score && Danger.Risk(next) <= Danger.Risk(here)) {
			score = value;
			best = next;
		}
	}
	if (best == here)
		return false;
	R.nextDodge = R.ticks + 26;
	++R.dodges;
	Walk(best);
	return true;
}

bool EscapeSwap(Player &p)
{
	const Item *gun = FalloutHandGun(p);
	if (!gun || FalloutMagazine(*gun) > 0 || p.falloutAmmo >= FalloutRoundsPerShot(*gun))
		return false;
	const auto &other = p.falloutSpareHands[0];
	if (FalloutIsGun(other) && FalloutMagazine(other) == 0 && p.falloutAmmo < FalloutRoundsPerShot(other))
		return false;
	// Swapping to empty hands also permits melee. Don't fire a dry gun
	// while waiting for the normal swap cooldown.
	if (SwitchWeapon())
		++R.escapeSwaps;
	return true;
}

bool UseCombatSupply(Player &p, Point target, int nearby, bool machine)
{
	if (GunTrial())
		return false;
	const Point here = p.position.tile;
	if (R.ticks >= R.nextPlan && (CanUseScroll(p, SpellID::Golem)
	                                || (nearby >= 2 && CanUseScroll(p, SpellID::Guardian)))) {
		for (auto step : Steps) {
			const Point tile = here + step;
			if (!Known(tile) || Trigger(tile) || !CanStep(here, tile) || !PosOkPlayer(p, tile)
			    || TileContainsMissile(tile) || IsObjectAtPosition(tile) || FalloutTrapAt(tile))
				continue;
			const Monster *robot = FindGolemForPlayer(p);
			if ((!robot || robot->hasNoLife()) && Cast(p, SpellID::Golem, tile, true)) {
				LogInfo("AUTOTEST blueprint requested robot");
			} else if (nearby >= 2 && LineClearMovingMissile(tile, target) && Cast(p, SpellID::Guardian, tile, true)) {
				LogInfo("AUTOTEST blueprint requested turret");
			} else {
				continue;
			}
			R.nextPlan = R.ticks + 60;
			return true;
		}
	}
	if (machine && Cast(p, SpellID::Flash, target, true))
		return true;
	return nearby >= 2 && (Cast(p, SpellID::Fireball, target, true)
	    || Cast(p, SpellID::Elemental, target, true) || Cast(p, SpellID::Apocalypse, target, true)
	    || Cast(p, SpellID::Inferno, target, true));
}

bool Fight(Player &p)
{
	const Point here = p.position.tile;
	int dist = 99, enemy = -1, nearby = 0;
	for (size_t i = 0; i < ActiveMonsterCount; ++i) {
		int id = ActiveMonsters[i];
		auto &m = Monsters[id];
		Point tile = m.position.tile;
		if (m.hasNoLife() || m.isPlayerMinion() || !m.isPossibleToHit() || CanTalkToMonst(m) || !IsTileVisible(tile) || here.WalkingDistance(tile) > 6 || !LineClearMovingMissile(here, tile))
			continue;
		++nearby;
		if (here.WalkingDistance(tile) < dist) {
			dist = here.WalkingDistance(tile);
			enemy = id;
		}
	}
	if (enemy < 0) {
		R.pursue = -1;
		return false;
	}
	if (enemy != R.pursue) {
		R.pursue = enemy;
		R.since = R.ticks;
	}
	Point target = Monsters[enemy].position.tile;
	if (R.trip == Trip::None && R.ticks < R.lureUntil && OpenSides(here) > 4 && FallBack(p, target))
		return true;
	// Use learned defenses across builds, including found manuals.
	if (p.falloutShieldHp <= 0 && (Build == "int" || nearby >= 2 || dist <= 2)
	    && (Cast(p, SpellID::ManaShield, here) || (dist <= 2 && Cast(p, SpellID::Etherealize, here))))
		return true;
	if (UseCombatSupply(p, target, nearby, FalloutIsMachine(Monsters[enemy])))
		return true;
	if (Build == "int") {
		if (nearby >= 2 && Cast(p, SpellID::Fireball, target))
			return true;
		if (p.falloutEnergy < 6 && Cast(p, SpellID::Mana, here))
			return true;
		if (Cast(p, SpellID::Golem, here + GetDirection(here, target)))
			return true;
		const auto &traps = FalloutTraps();
		if (traps.size() < 6 && std::count_if(traps.begin(), traps.end(), [](const auto &t) { return t.remaining == 0; }) < 3) {
			constexpr SpellID Types[] = { SpellID::LightningWall, SpellID::Immolation, SpellID::Warp };
			Point best = here;
			int distance = 100;
			for (auto step : Steps) {
				const Point tile = here + step;
				if (IsTileVisible(tile) && IsTileWalkable(tile) && !IsTileOccupied(tile) && ItemSpaceOk(tile)
				    && !FalloutTrapAt(tile) && tile.WalkingDistance(target) < distance) {
					best = tile;
					distance = tile.WalkingDistance(target);
				}
			}
			if (best != here) {
				for (int i = 0; i < 3; ++i) {
					const int index = (R.trap + i) % 3;
					if (Cast(p, Types[index], best)) {
						R.trap = (index + 1) % 3;
						return true;
					}
				}
			}
		}
		if ((nearby >= 2 && (Cast(p, SpellID::ChainLightning, target) || Cast(p, SpellID::ChargedBolt, target)))
		    || Cast(p, SpellID::BloodStar, target) || Cast(p, SpellID::Firebolt, target)
		    || Cast(p, SpellID::Healing, target) || Cast(p, SpellID::HolyBolt, target)
		    || Cast(p, SpellID::Fireball, target))
			return true;
	}
	if (Build == "dex" && Cast(p, SpellID::Jester, target))
		return true;
	if (Build != "int" && ((nearby >= 2 && dist <= 2 && Cast(p, SpellID::Flash, here))
	                           || Cast(p, SpellID::Firebolt, target) || Cast(p, SpellID::BloodStar, target)
	                           || Cast(p, SpellID::Healing, target)))
		return true;
	const Item *gun = FalloutHandGun(p);
	if (gun && FalloutMagazine(*gun) == 0 && p.falloutAmmo < FalloutRoundsPerShot(*gun)) {
		const auto &other = p.falloutSpareHands[0];
		if (GunTrial() || (FalloutIsGun(other) && FalloutMagazine(other) == 0 && p.falloutAmmo < FalloutRoundsPerShot(other)))
			return false;
		return SwitchWeapon();
	}
	// Reduce the quadratic range penalty against an isolated target.
	if (gun && !GunTrial() && R.trip == Trip::None && nearby == 1 && dist >= 5
	    && R.health * 4 >= 3 * p._pMaxHP.whole() && !Danger.Crowded() && R.ticks - R.since < 30) {
		for (auto step : Steps) {
			const Point next = here + step;
			if (next.WalkingDistance(target) >= dist || Trigger(next) || !Known(next)
			    || !PosOkPlayer(p, next) || !CanStep(here, next) || Danger.Risk(next) >= 16
			    || !LineClearMovingMissile(next, target))
				continue;
			++R.advances;
			Walk(next);
			return true;
		}
	}
	if (R.trip == Trip::None && dist <= 2 && R.ticks >= R.retreat && (gun || nearby >= 3)
	    && OpenSides(here) > 4 && FallBack(p, target))
		return true;
	const auto &spare = p.falloutSpareHands[0];
	if (Build != "str" && !gun && dist >= 3 && FalloutIsGun(spare)
	    && (FalloutMagazine(spare) > 0 || p.falloutAmmo >= FalloutRoundsPerShot(spare))) {
		SwitchWeapon();
		return true;
	}
	if (gun) {
		if (nearby > 1 && dist >= 3 && R.ticks - R.lastLure >= 160 && R.trip == Trip::None) {
			++R.pulls;
			R.lastLure = R.ticks;
			R.lureUntil = R.ticks + 38;
		}
		if (FalloutFireModeFor(p).rate > 0) {
			R.aim = enemy;
			R.burstStart = R.ticks;
		}
		NetSendCmdParam1(true, CMD_RATTACKID, enemy);
	} else {
		if (dist > 1 && AvoidGroup()) {
			// Let pursuers approach instead of running past the last free exit.
			if (R.idle < 12)
				return true;
			return false;
		}
		if (dist > 1 && NearStair(here, dist)) {
			for (auto step : Steps) {
				const Point next = here + step;
				if (next.WalkingDistance(target) < dist && !Trigger(next) && PosOkPlayer(p, next) && CanStep(here, next)) {
					Walk(next);
					return true;
				}
			}
			return false;
		}
		NetSendCmdParam1(true, CMD_ATTACKID, enemy);
	}
	return true;
}
// On banner maps the down stair is sealed until the sign is returned.
// Route to each interaction in turn and let the normal quest handlers open it.
Point BannerGoal(Player &p)
{
	const Point here = p.position.tile;
	auto &quest = Quests[Q_LTBANNER];
	if (currlevel != 4 || !quest.IsAvailable() || quest._qvar1 >= 3)
		return {};
	Monster *npc = FindUniqueMonster(UniqueMonsterType::SnotSpill);
	if (!npc)
		return {};
	if (quest._qvar1 == 1 || HasInventoryOrBeltItemWithId(p, IDI_BANNER)) {
		Point tile = npc->position.tile;
		if (here.WalkingDistance(tile) <= 1) {
			TalktoMonster(p, *npc);
			LogInfo("AUTOTEST banner dialogue stage={}", quest._qvar1);
			return here;
		}
		return tile;
	}
	for (int i = 0; i < ActiveItemCount; ++i) {
		const int index = ActiveItems[i];
		Item &item = Items[index];
		if (item.IDidx != IDI_BANNER)
			continue;
		if (here.WalkingDistance(item.position) > 1)
			return item.position;
		if (!CanFitItemInInventory(p, item))
			ReorganizeInventory(p);
		if (!CanFitItemInInventory(p, item)) {
			// Leave ordinary loot, then replaceable supplies on the ground.
			// Never discard quest items or create additional inventory space.
			for (int pass = 0; pass < 2; ++pass) {
				for (int j = 0; j < p._pNumInv; ++j) {
					const auto &candidate = p.InvList[j];
					const bool supply = candidate._iMiscId == IMISC_HEAL || candidate._iMiscId == IMISC_FULLMANA
					    || candidate._iMiscId == IMISC_SCROLL || candidate._iMiscId == IMISC_BOOK;
					if (pass == 0 ? !(candidate.isWeapon() || candidate.isArmor()) : !supply)
						continue;
					if (auto tile = FindAdjacentPositionForItem(here, p._pdir)) {
						NetSendCmdPItem(true, CMD_PUTITEM, *tile, candidate);
						p.RemoveInvItem(j);
					}
					return here;
				}
			}
		}
		if (item.selectionRegion != SelectionRegion::None)
			AutoGetItem(p, &item, index);
		return here;
	}
	for (int i = 0; i < ActiveObjectCount; ++i) {
		Object &chest = Objects[ActiveObjects[i]];
		if (chest._otype != _object_id::OBJ_SIGNCHEST)
			continue;
		if (here.WalkingDistance(chest.position) > 1)
			return chest.position;
		if (R.idle == 150)
			LogInfo("AUTOTEST banner chest interact={} count={}", chest.canInteractWith(), p._pNumInv);
		if (chest.canInteractWith())
			OperateObject(p, chest);
		return here;
	}
	return {};
}

enum class Route { Safe, Known, Open, Blocked };

void Explore(Player &p, bool leave, Route route = Route::Open)
{
	Point here = p.position.tile;
	const bool blocked = route == Route::Blocked;
	const Point goal = leave && R.trip == Trip::None ? BannerGoal(p) : Point {};
	if (goal == here)
		return;
	const bool quest = goal != Point {};
	// Breadth-first search for the nearest unexplored walkable tile. The engine
	// validates each walk command, including moving actors and corner collisions.
	struct Node { Point pos, first; };
	static int seen[MAXDUNX][MAXDUNY];
	static int generation;
	++generation;
	std::vector<Node> queue { { here, here } };
	seen[here.x][here.y] = generation;
	for (size_t i = 0; i < queue.size(); ++i) {
		const auto [pos, first] = queue[i];
		if (i && (quest ? pos.WalkingDistance(goal) <= 1 : leave ? pos == R.exit : !HasAnyOf(dFlags[pos.x][pos.y], DungeonFlag::Explored))) {
			if (route == Route::Safe)
				++R.safeSteps;
			auto *door = FindObjectAtPosition(first);
			if (R.idle == 150)
				LogInfo("AUTOTEST route first={},{} ok={} object={} monster={} blocked={}", first.x, first.y, PosOkPlayer(p, first), door != nullptr, dMonster[first.x][first.y], blocked);
			if (auto *m = FindMonsterAtPosition(first); m && !m->isPlayerMinion() && m->isPossibleToHit())
				NetSendCmdParam1(true, FalloutHandGun(p) ? CMD_RATTACKID : CMD_ATTACKID, m - &Monsters[0]);
			else if (door && door->IsBarrel() && (!door->isExplosive() || R.clearExit) && !door->IsBroken())
				NetSendCmdLoc(MyPlayerId, true, CMD_OPOBJXY, first);
			else if (door && door->isDoor() && !IsTileWalkable(first))
				OperateObject(p, *door);
			else
				Walk(first);
			return;
		}
		for (int k = 0; k < 8; ++k) {
			Point next = pos + Steps[(k + R.deaths * 3) % 8];
			if (!InDungeonBounds(next) || seen[next.x][next.y] == generation || !CanStep(pos, next)
			    || (Trigger(next) && !(leave && next == R.exit)) || (!blocked && dMonster[next.x][next.y] != 0))
				continue;
			if ((route == Route::Safe || route == Route::Known) && next != R.exit
			    && (!Known(next) || (route == Route::Safe && Danger.Risk(next) >= 16)))
				continue;
			if (!IsTileWalkable(next, true) && !(blocked && IsObjectAtPosition(next) && ObjectAtPosition(next).IsBarrel() && (!ObjectAtPosition(next).isExplosive() || R.clearExit)))
				continue;
			seen[next.x][next.y] = generation;
			queue.push_back({ next, i == 0 ? next : first });
		}
	}
	if (R.idle == 150)
		LogInfo("AUTOTEST no route size={} blocked={} exit={},{} walkable={} trigger={}", queue.size(), blocked, R.exit.x, R.exit.y, IsTileWalkable(R.exit), Trigger(R.exit));
	if (!blocked) {
		const Route fallback = route == Route::Safe ? Route::Known : route == Route::Known ? Route::Open : Route::Blocked;
		Explore(p, leave, fallback);
		return;
	}
	if (leave && queue.size() > 1) {
		// Approach an obstructed stair to engage its guards and break nearby barrels.
		const auto nearest = std::min_element(queue.begin(), queue.end(), [](const Node &a, const Node &b) {
			return a.pos.WalkingDistance(R.exit) < b.pos.WalkingDistance(R.exit);
		});
		if (nearest != queue.begin() && PosOkPlayer(p, nearest->first)) {
			Walk(nearest->first);
			return;
		}
	}
	if (!leave) {
		if (R.idle > 90) {
			R.reason = "frontier";
			R.leaving = true;
		}
	}
	if (R.idle % 12 == 0) {
		for (auto d : Steps) {
			Point tile = here + d;
			if (auto *o = FindObjectAtPosition(tile); o && o->canInteractWith() && ((o->IsBarrel() && !o->isExplosive()) || o->isDoor())) {
				NetSendCmdLoc(MyPlayerId, true, CMD_OPOBJXY, tile);
				return;
			}
		}
	}
}

bool Loot(Player &p)
{
	static const int Radius = std::getenv("FALLOUT_BALANCE_COMPACT") ? 4 : 7;
	Point here = p.position.tile;
	for (int i = 0; i < ActiveItemCount; ++i) {
		int id = ActiveItems[i];
		Item &item = Items[id];
		Point pos = item.position;
		const Run::Drop drop { Key(pos), item._iSeed };
		if (FalloutIsAmmoPack(item) && p.falloutAmmo >= FalloutAmmoCapacity(p))
			continue;
		if (item.selectionRegion == SelectionRegion::None || R.ignored.count(drop) || !IsTileVisible(pos) || here.WalkingDistance(pos) > Radius || Trigger(pos))
			continue;
		if (here.WalkingDistance(pos) > 1) {
			if (NearStair(here, here.WalkingDistance(pos)) || R.idle > 4 || !PosOkPlayer(p, pos) || !LineClearMissile(here, pos))
				continue;
			if (++R.approaches[drop] > 6) {
				R.ignored.insert(drop);
				continue;
			}
			Walk(pos);
			return true;
		}
		const int gold = p._pGold;
		const bool book = item._iMiscId == IMISC_BOOK;
		const bool blueprint = item.isScrollOf(SpellID::Guardian) || item.isScrollOf(SpellID::Golem);
		const int level = item.isWeapon() ? AllItemsList[item.IDidx].iMinMLvl : -1;
		const bool pack = FalloutIsAmmoPack(item);
		const int ammo = p.falloutAmmo;
		AutoGetItem(p, &item, id);
		R.caps += p._pGold - gold;
		if (dItem[pos.x][pos.y] == 0) {
			if (blueprint)
				LogInfo("AUTOTEST blueprint picked up floor={}", R.floor);
			R.books += book;
			if (level >= 0)
				++R.weapons[level];
		} else if (!pack || ammo == p.falloutAmmo) {
			R.ignored.insert(drop);
		}
		return true;
	}
	for (int i = 0; i < ActiveObjectCount; ++i) {
		auto &o = Objects[ActiveObjects[i]];
		if (!o.canInteractWith() || !(o.IsChest() || o.IsBarrel()) || o.isExplosive() || here.WalkingDistance(o.position) > 1)
			continue;
		NetSendCmdLoc(MyPlayerId, true, CMD_OPOBJXY, o.position);
		return true;
	}
	return false;
}

int Quality(const Item &item)
{
	if (item.isEmpty())
		return -1;
	if (!item.isWeapon())
		return item._iAC + (item._iIdentified ? item._iAC * item._iPLAC / 100 : 0);
	int damage = item._iMinDam + item._iMaxDam;
	if (item._iIdentified)
		damage += damage * item._iPLDam / 100 + 2 * item._iPLDamMod + item._iPLToHit / 5;
	if (FalloutIsGun(item)) {
		// Estimate sustained output over a full magazine. Discount spread
		// and high ammunition cost, without treating one pellet as a shot.
		const auto mode = FalloutGunMode(item);
		const int magazine = std::max(1, FalloutMagazineSize(item));
		const int ticks = (mode.rate ? 7 + 20 * magazine / mode.rate : 16 * magazine) + FalloutReloadTicks(item);
		// A spread weapon rarely lands its entire fan on one enemy.
		const int expected = mode.pellets > 1 ? (mode.pellets + 1) / 2 : 1;
		const int output = damage * mode.damagePercent * expected;
		const int penalty = 100 + 10 * mode.spread + 15 * (FalloutRoundsPerShot(item) - 1);
		return static_cast<int>(int64_t(output) * magazine * 2000 / (ticks * penalty));
	}
	return damage;
}

bool Upgrade(Player &p)
{
	for (int i = 0; i < p._pNumInv; ++i) {
		const Item item = p.InvList[i];
		if (!p.CanUseItem(item))
			continue;
		if (item._iMiscId == IMISC_BOOK && !FalloutBookUseless(p, item)) {
			const auto spell = static_cast<size_t>(item._iSpell);
			const int prior = p._pSplLvl[spell];
			if (UseInvItem(INVITEM_INV_FIRST + i) && p._pSplLvl[spell] > prior) {
				++R.booksRead;
				return true;
			}
			continue;
		}
		auto slot = INVLOC_HAND_LEFT;
		if (item._iLoc == ILOC_ARMOR)
			slot = INVLOC_CHEST;
		else if (item._iLoc == ILOC_HELM)
			slot = INVLOC_HEAD;
		else if (Scenario() != nullptr || !item.isWeapon() || FalloutIsGun(item) != (FalloutHandGun(p) != nullptr))
			continue;
		auto &old = p.InvBody[slot];
		if (Quality(item) <= Quality(old))
			continue;
		if (slot == INVLOC_HAND_LEFT && !p.InvBody[INVLOC_HAND_RIGHT].isEmpty())
			continue;
		if (!old.isEmpty() && !CanFitItemInInventory(p, old))
			continue;
		if (!old.isEmpty()) {
			if (!AutoPlaceItemInInventory(p, old))
				continue;
			RemoveEquipment(p, slot, false);
		}
		if (AutoEquip(p, item, true, true)) {
			p.RemoveInvItem(i);
			CalcPlrInv(p, true);
			return true;
		}
		CalcPlrInv(p, true);
	}
	return false;
}

// Use the same confirmation flow as the saved-game store tests.
bool Confirm(int index)
{
	ScrollPos = index;
	CurrentTextLine = 5;
	StoreEnter();
	bool ok = ActiveStore == TalkID::Confirm;
	if (ok) {
		CurrentTextLine = 18;
		StoreEnter();
	}
	ActiveStore = TalkID::None;
	return ok;
}

void Trade(Player &p)
{
	StartStore(TalkID::Healer); // regular healing and decontamination
	ActiveStore = TalkID::None;
	for (int n = 0; n < 40; ++n) {
		if (!Upgrade(p))
			break;
	}
	int before = p._pGold;
	for (auto store : { TalkID::SmithSell, TalkID::WitchSell }) {
		for (int n = 0; n < 40; ++n) {
			StartStore(store);
			int index = -1;
			for (int i = 0; i < CurrentItemIndex; ++i) {
				auto &item = PlayerItems[i];
				if (item.isWeapon() && !p.falloutSpareHands[0].isEmpty()
				    && FalloutIsGun(item) == FalloutIsGun(p.falloutSpareHands[0]) && Quality(item) > Quality(p.falloutSpareHands[0]))
					continue;
				if (PlayerItemIndexes[i] >= 0 && (item.isWeapon() || item.isArmor() || (item._iMiscId == IMISC_BOOK && FalloutBookUseless(p, item)))) {
					index = i;
					break;
				}
			}
			if (index < 0 || !Confirm(index))
				break;
		}
		ActiveStore = TalkID::None;
	}
	R.sold += p._pGold - before;
	before = p._pGold;
	auto stock = [&](item_misc_id type, int goal) {
		const int money = p._pGold;
		const int initial = Supplies(p, type);
		int need = goal - initial;
		while (need-- > 0) {
			bool purchased = false;
			for (size_t i = 0; i < HealerItems.size(); ++i) {
				if (HealerItems[i]._iMiscId == type) {
					StartStore(TalkID::HealerBuy);
					purchased = Confirm(i);
					break;
				}
			}
			if (!purchased) {
				for (size_t i = 0; i < WitchItems.size(); ++i) {
					if (WitchItems[i]._iMiscId == type) {
						StartStore(TalkID::WitchBuy);
						purchased = Confirm(i);
						break;
					}
				}
			}
			if (!purchased)
				break;
		}
		if (type == IMISC_HEAL) {
			R.stimCost += money - p._pGold;
			R.stimBought += Supplies(p, type) - initial;
			R.shortShops += goal == 4 && Supplies(p, type) < goal;
		}
	};
	stock(IMISC_HEAL, 4);
	const int reserve = p.falloutAmmo;
	// Refill to half capacity using the actual pack size, price and free space.
	const int goal = FalloutAmmoCapacity(p) / 2;
	while (p.falloutAmmo < goal) {
		StartStore(TalkID::SmithBuy);
		int best = -1, cost = 0, useful = 0;
		for (int i = 0; i < FalloutSmithPinnedItems(); ++i) {
			const auto &item = SmithItems[i];
			if (!FalloutIsAmmoPack(item) || item._iIvalue > p._pGold)
				continue;
			const int rounds = FalloutPackRounds(item);
			if (rounds <= 0 || rounds + p.falloutAmmo > FalloutAmmoCapacity(p))
				continue;
			const int gain = std::min(rounds, goal - p.falloutAmmo);
			if (best < 0 || gain * cost > useful * item._iIvalue) {
				best = i;
				cost = item._iIvalue;
				useful = gain;
			}
		}
		const int prior = p.falloutAmmo;
		if (best < 0 || !Confirm(best) || p.falloutAmmo <= prior)
			break;
	}
	ActiveStore = TalkID::None;
	if (Build == "int" && FalloutThrowCount(p, SpellID::Fireball) < 3) {
		const int prior = FalloutThrowCount(p, SpellID::Fireball);
		StartStore(TalkID::SmithBuy);
		for (int i = 0; i < FalloutSmithPinnedItems(); ++i) {
			if (SmithItems[i].isScrollOf(SpellID::Fireball) && SmithItems[i]._iIvalue <= p._pGold) {
				Confirm(i);
				break;
			}
		}
		ActiveStore = TalkID::None;
		R.fragBought += FalloutThrowCount(p, SpellID::Fireball) - prior;
	}
	R.bought += p.falloutAmmo - reserve;
	for (int i = 0; i < 4; ++i) {
		StartStore(TalkID::SmithRepair);
		if (CurrentItemIndex == 0 || !Confirm(0))
			break;
	}
	ActiveStore = TalkID::None;
	stock(IMISC_HEAL, 8);
	// Buy one affordable, usable manual per visit. Never bypass stat
	// requirements or teach a skill directly during a campaign.
	StartStore(TalkID::WitchBuy);
	int manual = -1, priority = 0;
	for (int i = 0; i < int(WitchItems.size()); ++i) {
		const Item &book = WitchItems[i];
		if (book._iMiscId != IMISC_BOOK || book._iIvalue > p._pGold || !p.CanUseItem(book)
		    || FalloutBookUseless(p, book))
			continue;
		const auto id = book._iSpell;
		int score = 0;
		if (id == FalloutFirstAid || id == SpellID::TownPortal)
			score = 5;
		else if (id == SpellID::ManaShield || id == FalloutOutdoorsman || id == SpellID::Etherealize)
			score = 3;
		else if (Build == "int" && (id == SpellID::Golem || id == SpellID::Fireball
		             || id == SpellID::LightningWall || id == SpellID::Immolation || id == SpellID::Warp
		             || id == SpellID::ChargedBolt || id == SpellID::ChainLightning || id == SpellID::Mana))
			score = 4;
		else if (Build == "dex" && (id == FalloutSmallGuns || id == SpellID::Jester))
			score = 4;
		else if (id == SpellID::Firebolt || id == SpellID::BloodStar || id == SpellID::Healing)
			score = Build == "int" ? 4 : 2;
		if (FalloutSkillLevel(p, id) > 0)
			score /= 2;
		if (score > priority) {
			manual = i;
			priority = score;
		}
	}
	if (manual >= 0 && Confirm(manual)) {
		++R.booksBought;
		Upgrade(p);
	}
	ActiveStore = TalkID::None;
	if (FalloutSkillLevel(p, SpellID::TownPortal) == 0 && !HasCard(p)) {
		StartStore(TalkID::WitchBuy);
		for (int i = 0; i < int(WitchItems.size()); ++i) {
			if (WitchItems[i].isScrollOf(SpellID::TownPortal) && WitchItems[i]._iIvalue <= p._pGold) {
				if (Confirm(i) && HasCard(p))
					++R.cardsBought;
				break;
			}
		}
		ActiveStore = TalkID::None;
	}
	if (FalloutHandGun(p) && p.falloutAmmo >= FalloutAmmoLow()) {
		int best = -1;
		int score = Quality(*FalloutHandGun(p));
		StartStore(TalkID::SmithBuy);
		for (int i = 0; i < int(SmithItems.size()); ++i) {
			const auto &item = SmithItems[i];
			if (!item.isEmpty() && FalloutIsGun(item) && p.CanUseItem(item)
			    && item._iIvalue <= p._pGold && Quality(item) > score) {
				best = i;
				score = Quality(item);
			}
		}
		if (best >= 0 && Confirm(best)) {
			++R.gunBought;
			Upgrade(p);
		}
		ActiveStore = TalkID::None;
	}
	for (auto slot : { INVLOC_CHEST, INVLOC_HEAD }) {
		int best = -1;
		int score = Quality(p.InvBody[slot]);
		for (int i = 0; i < int(SmithItems.size()); ++i) {
			const auto &item = SmithItems[i];
			if (item._iLoc == (slot == INVLOC_CHEST ? ILOC_ARMOR : ILOC_HELM) && p.CanUseItem(item)
			    && item._iIvalue <= p._pGold && Quality(item) > score) {
				best = i;
				score = Quality(item);
			}
		}
		if (best >= 0) {
			StartStore(TalkID::SmithBuy);
			if (Confirm(best))
				Upgrade(p);
		}
	}
	stock(IMISC_FULLMANA, 1);
	stock(IMISC_HEAL, 16);
	stock(IMISC_FULLMANA, 2);
	for (size_t i = 0; i < SmithItems.size(); ++i) {
		if (FalloutPouchTier(SmithItems[i]) > p.falloutAmmoTier && SmithItems[i]._iIvalue <= p._pGold) {
			StartStore(TalkID::SmithBuy);
			Confirm(i);
			break;
		}
	}
	R.spent += before - p._pGold;
	++R.visits;
}

Point Stair(bool up)
{
	// A knockback or a moving melee target may take the hero through
	// a quest entrance. Leave via its real return trigger.
	if (setlevel) {
		for (int i = 0; i < numtrigs; ++i)
			if (trigs[i]._tmsg == WM_DIABRTNLVL)
				return trigs[i].position;
	}
	for (int i = 0; i < numtrigs; ++i)
		if (trigs[i]._tmsg == (up ? WM_DIABPREVLVL : WM_DIABNEXTLVL))
			return trigs[i].position;
	LogError("AUTOTEST balance missing stair floor={} up={}", currlevel, up);
	diablo_quit(2);
	return {};
}

// Prefer an adjacent portal. Follow the actual entrance if the engine moved it.
bool ApproachShaft(Player &p, Point goal)
{
	const Point here = p.position.tile;
	if (goal == here)
		return true;
	if (!PosOkPlayer(p, goal)) {
		const Monster *m = FindMonsterAtPosition(goal);
		if (m && !m->isPlayerMinion() && m->isPossibleToHit() && IsTileVisible(goal)
		    && (here.WalkingDistance(goal) == 1 || (FalloutHandGun(p) && LineClearMovingMissile(here, goal)))) {
			NetSendCmdParam1(true, FalloutHandGun(p) ? CMD_RATTACKID : CMD_ATTACKID, m - &Monsters[0]);
		}
		return false;
	}
	// Bounded search, only through explored tiles. Recheck occupancy every step.
	struct Node {
		Point tile, first;
	};
	std::vector<Node> queue { { here, here } };
	std::set<int> seen { Key(here) };
	for (size_t i = 0; i < queue.size(); ++i) {
		const Node node = queue[i];
		for (auto step : Steps) {
			const Point next = node.tile + step;
			if (next.WalkingDistance(here) > 7 || !InDungeonBounds(next) || !Known(next)
			    || Trigger(next) || !CanStep(node.tile, next) || !PosOkPlayer(p, next)
			    || !seen.insert(Key(next)).second)
				continue;
			const Point first = i == 0 ? next : node.first;
			if (next == goal) {
				Walk(first);
				return true;
			}
			queue.push_back({ next, first });
		}
	}
	return false;
}

bool Visit(Player &p)
{
	if (currlevel == 0) {
		if (++R.town == 20) {
			R.shaftsUsed += R.trip == Trip::Shaft;
			Trade(p);
			if (R.trip == Trip::Up)
				R.trip = Trip::Down;
		}
		if (R.town >= 20 && p._pmode == PM_STAND)
			Walk(R.trip == Trip::Shaft ? Point { 57, 40 } : Stair(false));
		if (R.town > 500) {
			Report(p, "return_failed");
			diablo_quit(2);
		}
		return true;
	}
	if (R.trip == Trip::None)
		return false;
	if (!setlevel && R.town && currlevel == R.floor) {
		R.emergency = false;
		R.town = R.shaft = 0;
		R.trip = Trip::None;
		R.exit = Stair(false);
		R.lastVisit = R.ticks;
		CountTiles();
		// Selling and restocking can free slots for previously missed items.
		R.ignored.clear();
		R.approaches.clear();
		R.returnKills = R.kills;
		R.returnTiles = R.explored;
		R.idle = 0;
		return false;
	}
	if (R.trip != Trip::Shaft) {
		if (p._pmode != PM_STAND || FalloutReloading())
			return true;
		if (R.health * 100 < (55 + 5 * R.deaths) * p._pMaxHP.whole()) {
			if (Use(p, IMISC_HEAL) || Use(p, IMISC_FULLHEAL)) {
				++R.stims;
				++R.travelStims;
				return true;
			}
			if (Cast(p, FalloutFirstAid, p.position.tile) || Cast(p, SpellID::BloodRitual, p.position.tile))
				return true;
		}
		if (EscapeSwap(p))
			return true;
		Danger.Scan(p);
		R.exit = Stair(R.trip == Trip::Up);
		if (R.travelTicks % 1000 < 10)
			LogInfo("AUTOTEST travel floor={} from={},{} to={},{} idle={}", currlevel, p.position.tile.x, p.position.tile.y, R.exit.x, R.exit.y, R.idle);
		if (R.last == p.position.tile)
			++R.idle;
		else
			R.idle = 0;
		R.last = p.position.tile;
		if (FalloutRads(p) >= 300 && Use(p, IMISC_FULLMANA))
			++R.radaway;
		// During an emergency, walk around enemies. Explore handles a
		// blocking enemy only when there is no unobstructed route.
		// Do not pursue a moving or unreachable target indefinitely.
		if (R.chaseDamage != R.dealt) {
			R.chaseStart = R.ticks;
			R.chaseDamage = R.dealt;
		}
		if (!(R.emergency && R.trip == Trip::Up) && R.ticks - R.chaseStart < 600 && R.idle < 30 && Fight(p))
			return true;
		// A changing danger map can send us back and forth indefinitely.
		// After the normal trip budget, use the shortest legal path.
		Explore(p, true, R.ticks - R.departure > Limit ? Route::Blocked : Route::Safe);
		return true;
	}
	const Point here = p.position.tile;
	const bool ready = p._pmode == PM_STAND && !FalloutReloading();
	if (ready && R.ticks >= R.nextStim && R.health * 100 < (55 + 5 * R.deaths) * p._pMaxHP.whole()
	    && (Use(p, IMISC_HEAL) || Use(p, IMISC_FULLHEAL))) {
		++R.stims;
		++R.travelStims;
		R.nextStim = R.ticks + 6;
		LogInfo("AUTOTEST shaft heal");
	}
	if (R.shaft == 1) {
		if (!ready)
			return true;
		Danger.Scan(p);
		Point src = here;
		int risk = 1000;
		for (auto step : Steps) {
			const Point next = here + step;
			if (!InDungeonBounds(next) || !Known(next) || NearStair(next, 1)
			    || !PosOkPlayer(p, next) || !CanStep(here, next) || IsObjectAtPosition(next)
			    || TileContainsMissile(next) || TileHasAny(next, TileProperties::BlockMissile))
				continue;
			const int score = 4 * Danger.Risk(next) - Danger.Exits(p, next);
			if (score < risk) {
				src = next;
				risk = score;
			}
		}
		if (Danger.adjacent && R.evadeSteps < 3 && R.ticks - R.departure < 40
		    && src != here && Danger.Risk(src) < Danger.Risk(here)) {
			++R.evadeSteps;
			Walk(src);
			LogInfo("AUTOTEST shaft evade");
			return true;
		}
		if (R.ticks < R.nextCast || p.falloutCooldowns[0] > 0)
			return true;
		// If surrounded, clear a space before giving up on the map.
		if (src == here && Danger.adjacent && R.ticks - R.departure < 40 && Fight(p))
			return true;
		if (src != here && (Cast(p, SpellID::TownPortal, src) || Cast(p, SpellID::TownPortal, src, true))) {
			R.requestedShaft = src;
			++R.shaftAttempts;
			++R.shaft;
			LogInfo("AUTOTEST shaft cast attempt={}", R.shaftAttempts);
			return true;
		}
		LogInfo("AUTOTEST shaft unavailable tile={}", src != here);
	} else {
		++R.shaft;
		for (Missile &m : Missiles) {
			if (m._mitype != MissileID::TownPortal || m._miDelFlag || m.sourcePlayer() != &p)
				continue;
			// A previous portal can remain visible during the casting animation.
			if (R.requestedShaft.WalkingDistance(m.position.tile) > 5)
				continue;
			if (!R.sawEntrance)
				LogInfo("AUTOTEST shaft open distance={}", here.WalkingDistance(m.position.tile));
			R.sawEntrance = true;
			if (ready && R.shaft <= 100 && !ApproachShaft(p, m.position.tile) && !R.blocked) {
				R.blocked = true;
				LogInfo("AUTOTEST shaft blocked");
			}
			break;
		}
		if (R.shaft <= 100 && (R.sawEntrance || R.shaft < 30 || !ready))
			return true;
		if (!R.sawEntrance && R.shaftAttempts < 2 && (HasCard(p) || FalloutSkillLevel(p, SpellID::TownPortal) > 0)) {
			R.shaft = 1;
			return true;
		}
		LogInfo("AUTOTEST shaft timeout appeared={} blocked={}", R.sawEntrance, R.blocked);
	}
	R.noAccess = 1;
	R.trip = Trip::Up;
	R.shaft = 0;
	return true;
}

// Emulate held mouse input only during the shooting animation. The engine
// owns windup, recoil, shot timing, magazine consumption and reloading.
void Aim(Player &p, const Monster *target)
{
	if (target != nullptr && p._pmode == PM_RATTACK && FalloutFireModeFor(p).rate > 0) {
		cursPosition = target->position.tile;
		pcursmonst = -1;
		sgbMouseDown = CLICK_LEFT;
		LastPlayerAction = PlayerActionType::Attack;
	} else if (sgbMouseDown == CLICK_LEFT) {
		sgbMouseDown = CLICK_NONE;
		LastPlayerAction = PlayerActionType::None;
	}
}

// Fixed range, one passive target, identical attributes, no other combatants.
void RangeTest(Player &p)
{
	static Monster *target = nullptr;
	static int lastShot = 0;
	const Point here = p.position.tile;
	if (!target) {
		size_t type = 1;
		while (type < LevelMonsterTypeCount && (LevelMonsterTypes[type].placeFlags & PLACE_SCATTER) == 0)
			++type;
		if (type == LevelMonsterTypeCount)
			diablo_quit(2);
		// Optional paired range check. Require both lanes clear so the two
		// profiles differ only in which direction the hero faces.
		const char *lane = std::getenv("FALLOUT_BALANCE_LANE");
		auto clearLane = [&](Displacement step) {
			Point tile = here;
			for (int i = 0; i < 3; ++i) {
				tile = tile + step;
				if (!PosOkPlayer(p, tile) || IsObjectAtPosition(tile))
					return false;
			}
			return LineClearMissile(here, tile);
		};
		for (auto step : Steps) {
			if (lane != nullptr) {
				if (step.deltaX < 0 || step.deltaY < 0 || !clearLane(step) || !clearLane(-step))
					continue;
				if (std::string_view(lane) == "negative")
					step = -step;
			}
			if (clearLane(step)) {
				const Point tile = here + step + step + step;
				target = AddMonster(tile, Direction::South, type, true);
				if (target) {
					LogInfo("AUTOTEST lane dx={} dy={}", tile.x - here.x, tile.y - here.y);
					break;
				}
			}
		}
		if (!target) {
			LogError("AUTOTEST no suitable range target or clear firing lane");
			diablo_quit(2);
		}
		target->maxHitPoints = target->hitPoints = Fixed26_6::fromInt(30000);
		target->armorClass = 0;
		target->ai = MonsterAIID::Lachdanan;
		target->talkMsg = TEXT_NONE;
		target->goal = MonsterGoal::Normal;
		for (size_t i = 0; i < ActiveMonsterCount; ++i) {
			auto &other = Monsters[ActiveMonsters[i]];
			if (&other != target && !other.isPlayerMinion() && !other.hasNoLife())
				other.mode = MonsterMode::Petrified;
		}
	}
	++R.elapsed;
	if (!FalloutHandGun(p) || R.elapsed > 3000 || p.hasNoLife())
		diablo_quit(2);
	Aim(p, R.counts.shots < 60 ? target : nullptr);
	if (R.counts.shots == 60) {
		if (!lastShot)
			lastShot = R.elapsed;
		if (R.elapsed >= lastShot + 20) {
			R.dealt = 30000 - target->hitPoints.whole();
			R.low = p._pHitPoints.whole();
			R.elapsed = lastShot;
			R.reason = "60shots";
			Report(p, "range");
			diablo_quit(0);
		}
	} else if (p._pmode == PM_STAND && !FalloutReloading()) {
		NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, target->position.tile);
	}
}

void CountTiles()
{
	R.explored = R.tiles = 0;
	for (int x = 1; x < MAXDUNX - 1; ++x)
		for (int y = 1; y < MAXDUNY - 1; ++y)
			if (IsTileWalkable({ x, y }, true)) {
				++R.tiles;
				R.explored += HasAnyOf(dFlags[x][y], DungeonFlag::Explored);
			}
}
} // namespace

void FalloutBalanceDamage(const Monster &monster, int raw, bool ranged)
{
	if (raw <= 0 || monster.isPlayerMinion())
		return;
	std::string name(monster.name());
	std::replace(name.begin(), name.end(), ' ', '_');
	LogInfo("AUTOTEST enemy actual={} name={} raw={} ranged={} travel={}", int(currlevel), name, raw, int(ranged), int(R.trip != Trip::None));
}

void FalloutBalanceTick()
{
	Player &p = *MyPlayer;
	static int wait = 12;
	if (wait > 0) {
		--wait;
		return;
	}
	if (p._pLvlChanging)
		return;
	if (Build.empty()) {
		if (const char *goal = std::getenv("FALLOUT_BALANCE_EXPLORE")) {
			const std::string_view value = goal;
			if (value != "40" && value != "60" && value != "80")
				diablo_quit(2);
			Target = std::atoi(goal);
		}
		Build = std::getenv("FALLOUT_AUTOTEST_BALANCE");
		if ((Build != "dex" && Build != "int" && Build != "str") || (Scenario() == nullptr && currlevel != 1) || currlevel < 1 || currlevel > 16)
			diablo_quit(2);
	}
	static bool manual = false;
	if (manual)
		return;
	if (R.floor == 0 && Scenario() != nullptr) {
		Prepare(p);
		if (Build == "int" && !FalloutBalanceFast() && std::getenv("FALLOUT_BALANCE_MANUAL") != nullptr) {
			manual = true;
			SaveGame();
			LogInfo("AUTOTEST manual INT={} floor={} player control", p._pMagic, currlevel);
			return;
		}
	}
	// Knockback onto a stair or a still-open shaft can start an unplanned
	// trip. Keep the original floor checkpoint and count the departure.
	if (Scenario() == nullptr && R.trip == Trip::None && R.floor > 0
	    && !setlevel && (currlevel == 0 || currlevel + 1 == R.floor)) {
		++R.accidentalUp;
		++R.trips;
		R.departure = R.ticks;
		R.emergency = true;
		R.contact = 0;
		R.trip = currlevel == 0 && R.floor > 1 ? Trip::Shaft : Trip::Up;
		LogInfo("AUTOTEST unplanned departure floor={} actual={}", R.floor, int(currlevel));
	}
	if (currlevel == 0 && Visit(p))
		return;
	const bool route = Scenario() != nullptr && std::string_view(Scenario()) == "route";
	if (currlevel != R.floor && R.trip == Trip::None) {
		if (R.floor != 0) {
			if (currlevel != R.floor + 1 || (Scenario() != nullptr && !route)) {
				LogError("AUTOTEST unexpected transition {} -> {} at tick {}", R.floor, currlevel, R.ticks);
				diablo_quit(2);
			}
			// A forced descent can bypass the normal on-floor exploration check.
			// Use the last recorded floor-8 coverage, never start a ninth sample.
			if (R.floor == 8) {
				const bool reached = R.tiles > 0 && 100 * R.explored >= Target * R.tiles;
				R.reason = "stairs";
				Report(p, reached ? "finish" : "limit");
				diablo_quit(0);
			}
			Report(p, "stairs");
			if (route)
				diablo_quit(0);
		}
		R = {};
		R.floor = currlevel;
		Snapshot(p);
		Balance = &R.counts;
		for (int i = 0; i < numtrigs; ++i)
			if (trigs[i]._tmsg == WM_DIABNEXTLVL)
				R.exit = trigs[i].position;
		// Isolated trial only. Place the plan on the ground before the checkpoint.
		if (std::getenv("FALLOUT_BALANCE_PLAN_DROP") != nullptr && (R.floor == 5 || R.floor == 6)) {
			const auto spell = R.floor == 5 ? SpellID::Guardian : SpellID::Golem;
			const size_t before = ActiveItemCount;
			for (size_t i = 0; i < AllItemsList.size(); ++i) {
				if (AllItemsList[i].iMiscId == IMISC_SCROLLT && AllItemsList[i].iSpell == spell) {
					FalloutSpawnItem(p.position.tile, static_cast<_item_indexes>(i), false);
					break;
				}
			}
			if (ActiveItemCount != before + 1 || !Items[ActiveItems[before]].isScrollOf(spell)) {
				LogError("AUTOTEST missing blueprint on floor {}", R.floor);
				diablo_quit(2);
			}
			LogInfo("AUTOTEST blueprint dropped floor={}", R.floor);
		}
		LogInfo("AUTOTEST begin floor={} exit={},{}", R.floor, R.exit.x, R.exit.y);
		SaveGame();
	}
	if (R.nextPlan > 0) {
		if (!R.robotSeen && FindGolemForPlayer(p) != nullptr) {
			R.robotSeen = true;
			LogInfo("AUTOTEST companion robot active");
		}
		if (!R.turretSeen && std::any_of(Missiles.begin(), Missiles.end(), [&p](Missile &m) {
			    return m._mitype == MissileID::Guardian && !m._miDelFlag && m.sourcePlayer() == &p;
		    })) {
			R.turretSeen = true;
			LogInfo("AUTOTEST companion turret active");
		}
	}
	if (GunTrial()) {
		RangeTest(p);
		return;
	}
	// Monster slots are reused between levels. Never credit unloaded monsters.
	if (R.transit != currlevel) {
		R.life.fill(0);
		R.transit = currlevel;
		// CheckQuests also changes levels, independently of the stair list.
		R.sideEntrances.clear();
		for (const auto &quest : Quests) {
			if (currlevel == quest._qlevel && quest._qslvl != 0 && quest._qactive != QUEST_NOTAVAIL)
				R.sideEntrances.push_back(quest.position);
		}
		R.chaseStart = R.ticks;
		R.pursue = -1;
		R.idle = 0;
	}
	Observe(p);
	if (R.aim >= 0) {
		const Monster &m = Monsters[R.aim];
		const Point tile = m.position.tile;
		if (R.ticks - R.burstStart >= 28 || p._pmode != PM_RATTACK || m.hasNoLife() || m.isInvalid
		    || !IsTileVisible(tile) || !m.isPossibleToHit() || p.position.tile.WalkingDistance(tile) > 6
		    || !LineClearMovingMissile(p.position.tile, tile) || R.health * 2 < p._pMaxHP.whole())
			R.aim = -1;
	}
	Aim(p, R.aim < 0 ? nullptr : &Monsters[R.aim]);
	if (p._pHitPoints.whole() <= 0) {
		if (++R.deaths >= 3) {
			Report(p, "dead");
			diablo_quit(0);
		}
		Report(p, "retry");
		const int deaths = R.deaths;
		const int floor = R.floor;

		R = {};
		R.floor = floor;
		R.deaths = deaths;
		gamemenu_load_game(true);
		R.exit = Stair(false);
		Snapshot(p);
		wait = 0;
		return;
	}
	// Belt items work during hit recovery. Keep movement and attacks
	// gated on standing, but do not wait for them before taking a stim.
	if (p._pmode == PM_GOTHIT && !route && R.ticks >= R.nextStim
	    && R.health * 100 < 60 * p._pMaxHP.whole()) {
		const int before = Supplies(p, IMISC_HEAL) + Supplies(p, IMISC_FULLHEAL);
		if (before > 0 && (Use(p, IMISC_HEAL) || Use(p, IMISC_FULLHEAL))
		    && Supplies(p, IMISC_HEAL) + Supplies(p, IMISC_FULLHEAL) < before) {
			++R.stims;
			++R.hitStims;
			R.travelStims += R.trip != Trip::None;
			R.nextStim = R.ticks + 6;
		}
	}
	// Count all travel separately from the exploration budget. The
	// watchdog applies to a single round trip, even on deeper floors.
	if (R.trip != Trip::None)
		++R.travelTicks;
	if (R.trip != Trip::None && R.ticks - R.departure > Limit + 6000) {
		Report(p, "travel_failed");
		diablo_quit(2);
	}
	if (Visit(p))
		return;
	if ((R.ticks == 80 || R.ticks == 800) && std::getenv("FALLOUT_BALANCE_CAPTURE") != nullptr) {
		RedrawEverything();
		DrawAndBlit();
		CaptureScreen();
	}
	qtextflag = false;
	if (route) {
		// Isolate navigation on a known quest map; never include this in balance data.
		p._pInvincible = true;
		R.leaving = true;
		R.reason = "route";
	}
	if (R.ticks % 100 == 1) {
		CountTiles();
		if (R.explored > R.bestExplored) {
			R.bestExplored = R.explored;
			R.lastProgress = R.ticks - R.travelTicks;
		}
	}
	if (R.ticks % 2000 == 1 || R.idle == 150)
		LogInfo("AUTOTEST progress t={} pos={},{} hp={} kills={} explored={}/{} mode={}", R.ticks, p.position.tile.x, p.position.tile.y, R.health, R.kills, R.explored, R.tiles, int(p._pmode));
	// Leave time for guarded exits and the banner quest after exploration ends.
	// A pair of explosive barrels can seal the sole corridor. Only after
	// exhausting ordinary routes, allow a healthy hero to break a blocking
	// barrel through the normal interaction, including any chain reaction.
	if (R.idle > 700 && R.leaving && !R.clearExit && R.health * 4 >= 3 * p._pMaxHP.whole()) {
		R.clearExit = true;
		R.idle = 0;
		LogInfo("AUTOTEST retry blocked exit floor={}", R.floor);
	}
	if (R.ticks - R.travelTicks > 2 * Limit || R.idle > 700) {
		Report(p, "stuck");
		diablo_quit(1);
	}
	if (p._pmode != PM_STAND || FalloutReloading())
		return;
	Advance(p);
	if (FalloutRads(p) >= 300 && Use(p, IMISC_FULLMANA))
		++R.radaway;
	const bool hurt = R.health * 100 < (50 + 5 * R.deaths) * p._pMaxHP.whole();
	if (hurt) {
		if (Use(p, IMISC_HEAL) || Use(p, IMISC_FULLHEAL)) {
			++R.stims;
			return;
		}
		if (Cast(p, FalloutFirstAid, p.position.tile) || Cast(p, SpellID::BloodRitual, p.position.tile))
			return;
	}
	if (R.last == p.position.tile)
		++R.idle;
	else
		R.idle = 0;
	R.last = p.position.tile;
	if (!route && R.idle < 8 && R.ticks % 3 == 0 && Upgrade(p))
		return;
	const bool reached = R.tiles > 0 && 100 * R.explored >= Target * R.tiles;
	const bool timeout = R.ticks - R.travelTicks > Limit;
	if (!R.leaving && (reached || timeout)) {
		R.reason = reached ? "explored" : "limit";
		R.leaving = true;
	}
	const bool leave = R.leaving;
	const int meds = Supplies(p, IMISC_HEAL) + Supplies(p, IMISC_FULLHEAL);
	const bool low = R.health * 4 < 3 * p._pMaxHP.whole() && (meds == 0 || (Scenario() == nullptr && meds <= 2 && p._pGold >= 100));
	Danger.Scan(p);
	const bool depleted = meds <= 1 || (p.falloutAmmo == 0 && meds <= 2);
	const bool early = Danger.Crowded() && depleted && R.ticks - R.lastVisit > 600
	    && (R.health * 10 < 9 * p._pMaxHP.whole() || (meds == 0 && p._pGold >= 100));
	// Optional paired experiment. Head back with a reserve while the route is clear.
	static const bool EarlySupply = std::getenv("FALLOUT_BALANCE_EARLY_SUPPLY") != nullptr;
	const bool restock = EarlySupply && Scenario() == nullptr && meds <= 2 && p._pGold >= 100
	    && R.ticks - R.lastVisit > 600 && Danger.adjacent == 0 && !leave;
	const bool urgent = restock || hurt || FalloutRads(p) >= 900 || (low && R.ticks - R.lastVisit > 600) || early;
	if (early && !route)
		++R.early;
	// A prepared single floor ends at the decision point, before any travel.
	if (!route && Scenario() != nullptr && (leave || urgent)) {
		if (urgent && !reached)
			R.reason = "retreat";
		Report(p, "sample");
		diablo_quit(0);
	}
	const int lastFloor = std::getenv("FALLOUT_BALANCE_FULL") != nullptr ? 16 : 8;
	if (!route && leave && R.floor == lastFloor) {
		Report(p, reached ? "finish" : "limit");
		diablo_quit(0);
	}
	if (Scenario() == nullptr && (urgent || (leave && R.visits == 0))) {
		// Do not reward kills or exploration on the supply route itself.
		if (R.visits > 0) {
			CountTiles();
			const bool progress = R.kills - R.returnKills >= 2
			    || 100 * (R.explored - R.returnTiles) >= std::max(1, R.tiles)
			    || (100 * R.returnTiles < Target * R.tiles && 100 * R.explored >= Target * R.tiles);
			R.stalls = progress ? 0 : R.stalls + 1;
		}
		if (R.stalls >= 2) {
			R.reason = "retreat";
			Report(p, "retreat");
			diablo_quit(0);
		}
		R.chaseStart = R.ticks;
		++R.trips;
		R.contact = Danger.adjacent;
		R.departure = R.ticks;
		R.emergency = urgent;
		R.retreats += urgent;
		const bool radio = FalloutSkillLevel(p, SpellID::TownPortal) > 0
		    && p.falloutCooldowns[static_cast<size_t>(SpellID::TownPortal)] == 0;
		const bool useCard = (urgent || R.floor % 4 == 0) && HasCard(p);
		R.trip = !setlevel && (radio || useCard) ? Trip::Shaft : Trip::Up;
		R.shaft = R.trip == Trip::Shaft ? 1 : 0;
		R.evadeSteps = R.shaftAttempts = 0;
		R.sawEntrance = R.blocked = false;
		LogInfo("AUTOTEST supply floor={} hp={} max={} meds={} adjacent={} map={} radio={} urgent={} restock={} shaft={}",
		    R.floor, R.health, p._pMaxHP.whole(), meds, R.contact, HasCard(p), radio, urgent, restock, R.shaft);
		return;
	}
	// Stop chasing targets if the exit approach has already used 12,000
	// extra ticks. Only fight enemies directly blocking the path.
	if (leave && R.ticks - R.travelTicks > Limit + 12000) {
		Explore(p, true, Route::Blocked);
		return;
	}
	if (!route && Evade(p))
		return;
	if ((R.idle < 36 || R.idle % 100 < 20) && Fight(p))
		return;
	if (!leave && R.idle < 15 && R.ticks - R.travelTicks - R.lastProgress < 1000 && Loot(p))
		return;
	Explore(p, leave);
}
} // namespace devilution
