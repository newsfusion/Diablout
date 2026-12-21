/**
 * @file fallout_combat_test.cpp
 *
 * Fallout 2 mod: autotests of critical hits (FALLOUT_AUTOTEST_CRITS=1) and special deaths (FALLOUT_AUTOTEST_DEATHS=1), both with
 * FALLOUT_AUTOTEST=1 on a dungeon level (fallout_combat.hpp). They log AUTOTEST lines and end with AUTOTEST PASS crits / deaths.
 */
#include "fallout_combat_test.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "capture.h"
#include "dead.h"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "engine/backbuffer_state.hpp"
#include "fallout_combat.hpp"
#include "fallout_gear.hpp"
#include "fallout_kick.hpp"
#include "fallout_ammo.hpp"
#include "fallout_mod.hpp"
#include "gamemenu.h"
#include "inv.h"
#include "items.h"
#include "levels/dun_tile_data.hpp"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"
#include "loadsave.h"
#include "missiles.h"
#include "monster.h"
#include "msg.h"
#include "objects.h"
#include "player.h"
#include "utils/log.hpp"

namespace devilution {

namespace {

void Shot(const std::string &what, int tick)
{
	ClrDiabloMsg(); // The level's quest message would hide the middle of the screen.
	LogInfo("AUTOTEST screenshot {} at tick {}", what, tick);
	CaptureScreen();
}

void FullLight()
{
	memset(dLight, 0, sizeof(dLight));
	for (auto &column : dFlags) {
		for (auto &tile : column)
			tile |= DungeonFlag::Lit | DungeonFlag::Visible;
	}
	TransList.fill(false);
}

int Failures = 0;

void Check(std::string_view what, bool ok)
{
	if (!ok) {
		Failures++;
		LogInfo("AUTOTEST FAIL {}: {}", what, "check failed");
	}
}

void Finish(std::string_view test)
{
	if (Failures == 0)
		LogInfo("AUTOTEST PASS {}", test);
	else
		LogInfo("AUTOTEST FAIL {}: {} problems", test, Failures);
	diablo_quit(Failures == 0 ? 0 : 1);
}

/** Free tiles near a point, nearest first: walkable, no monster, player, item or corpse. */
std::vector<Point> FreeTiles(const Player &player, Point center, int count, int radius = 6)
{
	std::vector<Point> tiles;
	for (int r = 1; r <= radius && static_cast<int>(tiles.size()) < count; r++) {
		for (int dx = -r; dx <= r && static_cast<int>(tiles.size()) < count; dx++) {
			for (int dy = -r; dy <= r && static_cast<int>(tiles.size()) < count; dy++) {
				if (std::max(std::abs(dx), std::abs(dy)) != r)
					continue;
				const Point tile = center + Displacement { dx, dy };
				if (!InDungeonBounds(tile) || !PosOkPlayer(player, tile) || dMonster[tile.x][tile.y] != 0 || dItem[tile.x][tile.y] != 0 || dCorpse[tile.x][tile.y] != 0)
					continue;
				// Keep a tile between the victims, so each corpse can be seen.
				const bool crowded = std::any_of(tiles.begin(), tiles.end(), [&](Point other) { return other.WalkingDistance(tile) < 2; });
				if (!crowded)
					tiles.push_back(tile);
			}
		}
	}
	return tiles;
}

size_t ScatterType()
{
	for (size_t type = 1; type < LevelMonsterTypeCount; type++) {
		if ((LevelMonsterTypes[type].placeFlags & PLACE_SCATTER) != 0 && LevelMonsterTypes[type].type != MT_GOLEM)
			return type;
	}
	return 0;
}

void FreezeOthers(const std::vector<int> &keep)
{
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		Monster &monster = Monsters[ActiveMonsters[i]];
		if (std::find(keep.begin(), keep.end(), static_cast<int>(ActiveMonsters[i])) == keep.end() && monster.type().type != MT_GOLEM && monster.mode != MonsterMode::Death)
			monster.mode = MonsterMode::Petrified;
	}
}

void RemoveItemsNear(Point center, int radius)
{
	for (int i = ActiveItemCount - 1; i >= 0; i--) {
		const Item &item = Items[ActiveItems[i]];
		if (item.position.WalkingDistance(center) <= radius) {
			dItem[item.position.x][item.position.y] = 0;
			DeleteItem(i);
		}
	}
}

bool IsSpecialSprite(const Monster &monster)
{
	const AnimStruct &regular = monster.type().getAnimData(MonsterGraphic::Death);
	const OptionalClxSpriteList list = regular.spritesForDirection(monster.direction);
	return monster.animInfo.sprites && list && (*monster.animInfo.sprites)[0].pixelData() != (*list)[0].pixelData();
}

// ---------------------------------------------------------------- critical hits

struct InFlight {
	bool critical;
	int hpBefore;
	int gunType;
};

void AutotestCrits(Player &player, int tick)
{
	static int stage = 0;
	static int since = 0;
	static int targetId = -1;
	static std::map<const Missile *, InFlight> flying;
	static int consecutive = 0;
	static int shots = 0, criticalShots = 0, criticalHits = 0, criticalMisses = 0, normalHits = 0, normalMisses = 0, wrong = 0;
	static bool messageChecked = false;
	static int savedCritical = -1;
	static int savedGun = -1;
	static int killTick = -1;
	constexpr int Damage = 10;

	const auto next = [&]() { stage++; since = -1; };
	const auto heroShots = [&]() {
		std::vector<Missile *> found;
		for (Missile &missile : Missiles) {
			if (missile._micaster == TARGET_MONSTERS && missile._mitype == MissileID::Arrow && missile._misource == static_cast<int>(player.getId()) && !missile._miDelFlag)
				found.push_back(&missile);
		}
		return found;
	};
	const auto fixDamage = [&]() {
		// Every hit does exactly 10 points (a critical one 20): no bonus of strength, items or class.
		player._pIMinDam = player._pIMaxDam = Damage;
		player._pIBonusDam = 0;
		player._pIBonusDamMod = 0;
		player._pDamageMod = 0;
		player._pHitPoints = player._pMaxHP;
	};

	switch (stage) {
	case 0: { // The chance against the formula, and rolled many times.
		const int dexterity = player._pDexterity;
		for (const int dex : { 0, 20, 23, 24, 27, 28, 40, 60, 80, 100, 119, 120, 121, 250 }) {
			player._pDexterity = dex;
			const int expected = std::min(5 + std::max(dex - 20, 0) / 4, 30);
			const int chance = FalloutCriticalChance(player);
			constexpr int Rolls = 20000;
			int hits = 0;
			for (int i = 0; i < Rolls; i++)
				hits += FalloutRollCritical(player) ? 1 : 0;
			const double observed = 100.0 * hits / Rolls;
			const bool ok = chance == expected && std::abs(observed - expected) < 1.0;
			LogInfo("AUTOTEST crits dex={} chance={} expected={} observed={:.2f} ok={}", dex, chance, expected, observed, ok);
			Check("crit chance", ok);
		}
		player._pDexterity = dexterity;
		next();
	} break;
	case 1: { // A pistol, a target that takes many shots and cannot hurt the hero.
		if (since == 0) {
			Item gun;
			GetItemAttrs(gun, IDI_ROGUE, 1);
			gun._iStatFlag = true;
			gun._iMaxDur = gun._iDurability = DUR_INDESTRUCTIBLE;
			player._pBaseStr = player._pStrength = 250;
			player._pBaseDex = 250;
			player.InvBody[INVLOC_HAND_LEFT] = gun;
			player.InvBody[INVLOC_HAND_RIGHT].clear();
			CalcPlrInv(player, true);
			player._pDexterity = 120; // 30 %: the most a hero can have.
			fixDamage();
			const size_t type = ScatterType();
			const std::vector<Point> spots = FreeTiles(player, player.position.tile, 12, 7);
			Monster *target = nullptr;
			for (const Point spot : spots) {
				if (spot.WalkingDistance(player.position.tile) >= 3 && LineClearMissile(player.position.tile, spot)) {
					target = AddMonster(spot, Direction::South, type, true);
					break;
				}
			}
			if (type == 0 || target == nullptr) {
				LogInfo("AUTOTEST FAIL crits: no target");
				diablo_quit(1);
				return;
			}
			targetId = static_cast<int>(target->getId());
			target->maxHitPoints = target->hitPoints = Fixed26_6::fromInt(30000);
			target->armorClass = 0;
			target->minDamage = target->maxDamage = 0;
			// It stands where it is and can still be missed (a petrified monster is always hit): Lachdanan's quiet stand.
			target->ai = MonsterAIID::Lachdanan;
			target->talkMsg = TEXT_NONE;
			target->goal = MonsterGoal::Normal;
			FreezeOthers({ targetId });
			LogInfo("AUTOTEST crits target '{}' at ({},{}) chance={}", target->name(), target->position.tile.x, target->position.tile.y, FalloutCriticalChance(player));
		}
		if (since == 2)
			next();
	} break;
	case 2: { // Shots one at a time: a critical bullet does 20 or nothing, another 10 or nothing.
		Monster &target = Monsters[targetId];
		fixDamage();
		FullLight();
		ViewPosition = player.position.tile;
		for (Missile *missile : heroShots()) {
			if (flying.find(missile) == flying.end()) {
				flying[missile] = { missile->var7 == 1, target.hitPoints.whole(), missile->var6 };
				shots++;
				criticalShots += missile->var7 == 1 ? 1 : 0;
			}
		}
		// A bullet that missed flies on to the next wall: past the target it counts as done.
		for (Missile *missile : heroShots()) {
			if (missile->position.tile.WalkingDistance(player.position.tile) > target.position.tile.WalkingDistance(player.position.tile) + 2)
				missile->_miDelFlag = true;
		}
		for (auto it = flying.begin(); it != flying.end();) {
			const std::vector<Missile *> now = heroShots();
			if (std::find(now.begin(), now.end(), it->first) != now.end()) {
				++it;
				continue;
			}
			const int taken = it->second.hpBefore - target.hitPoints.whole();
			const bool critical = it->second.critical;
			// The monster heals a point now and then while the bullet flies.
			const int expected = critical ? 2 * Damage : Damage;
			if (taken >= -1 && taken <= 0)
				(critical ? criticalMisses : normalMisses)++;
			else if (taken >= expected - 1 && taken <= expected)
				(critical ? criticalHits : normalHits)++;
			else
				wrong++;
			LogInfo("AUTOTEST crits shot critical={} gun_type={} damage={}", critical, it->second.gunType, taken);
			static bool lastWasCriticalHit = false;
			if (critical && taken > 0 && lastWasCriticalHit)
				consecutive++;
			lastWasCriticalHit = critical && taken > 0;
			if (critical && taken > 0) {
				// Every critical hit's own message, also a second one right after another on the same monster: 20, never added up.
				const std::optional<std::string_view> message = FalloutCombatMessage();
				const std::string expected = std::string(target.name()) + " was critically hit for 20 hit points.";
				LogInfo("AUTOTEST crits message '{}'{}", message.value_or("(none)"), messageChecked ? " (again)" : "");
				Check("crit message", message && *message == expected);
			}
			if (critical && taken > 0 && !messageChecked) {
				messageChecked = true;
				pcursmonst = targetId; // The message stands over the monster in the sights.
				RedrawEverything();
			}
			it = flying.erase(it);
		}
		static int messageShotAt = -1;
		if (messageChecked && messageShotAt < 0)
			messageShotAt = tick + 2;
		if (tick == messageShotAt)
			Shot("crit_message", tick);
		// Every third shot meets armor it rarely gets through, so misses happen as well as hits.
		if (flying.empty())
			target.armorClass = shots % 3 == 2 ? 250 : 0;
		if (flying.empty() && player._pmode == PM_STAND && since % 4 == 0)
			NetSendCmdParam1(true, CMD_RATTACKID, static_cast<uint16_t>(targetId));
		if (since % 300 == 299)
			LogInfo("AUTOTEST crits waiting: hero ({},{}) mode={} target ({},{}) mode={} life={} flying={} in_flight={} shots={}", player.position.tile.x, player.position.tile.y, static_cast<int>(player._pmode),
			    target.position.tile.x, target.position.tile.y, static_cast<int>(target.mode), target.hitPoints.whole(), flying.size(), heroShots().size(), shots);
		if (shots >= 45 && flying.empty()) {
			LogInfo("AUTOTEST crits shots={} critical={} critical_hits={} critical_misses={} normal_hits={} normal_misses={} wrong={}", shots, criticalShots, criticalHits, criticalMisses, normalHits, normalMisses, wrong);
			LogInfo("AUTOTEST crits critical hits right after another on the same monster: {}, each with its own message of 20", consecutive);
			Check("crit damage only on hits, doubled", wrong == 0 && criticalHits > 0 && normalHits > 0 && criticalMisses + normalMisses > 0);
			Check("crit rate of real shots near 30 %", criticalShots * 100 >= shots * 12 && criticalShots * 100 <= shots * 50);
			Check("the message was shown", messageChecked);
			next();
		}
		if (since > 5000) {
			Check("shots stalled", false);
			Finish("crits");
		}
	} break;
	case 3: { // A critical bullet in flight is saved and loaded with its critical hit.
		Monster &target = Monsters[targetId];
		fixDamage();
		target.armorClass = 0;
		if (since == 0)
			flying.clear();
		for (Missile *missile : heroShots()) {
			if (missile->var7 == 1 && savedCritical < 0) {
				savedCritical = 0;
				for (Missile *other : heroShots())
					savedCritical += other->var7 == 1 ? 1 : 0;
				savedGun = missile->var6;
				LogInfo("AUTOTEST crits saving with {} critical bullets in flight, gun type {}", savedCritical, savedGun);
				SaveGame();
				gamemenu_load_game(true);
				next();
				return;
			}
		}
		if (player._pmode == PM_STAND && heroShots().empty() && since % 4 == 0)
			NetSendCmdParam1(true, CMD_RATTACKID, static_cast<uint16_t>(targetId));
		if (since > 2000) {
			Check("no critical bullet to save", false);
			Finish("crits");
		}
	} break;
	case 4: { // Just loaded.
		int critical = 0;
		int gun = -1;
		for (Missile *missile : heroShots()) {
			critical += missile->var7 == 1 ? 1 : 0;
			if (missile->var7 == 1)
				gun = missile->var6;
		}
		LogInfo("AUTOTEST crits after loading: {} critical bullets in flight (saved {}), gun type {} (saved {})", critical, savedCritical, gun, savedGun);
		Check("critical bullet survives save and load", critical == savedCritical && critical > 0 && gun == savedGun);
		Shot("crit_reloaded", tick);
		targetId = -1;
		next();
	} break;
	case 5: { // A lethal critical hit: the target's special death (a big hole, if its critter has one).
		if (targetId < 0) {
			// The loaded game has its own monster list: find the target again (the one with the huge life).
			for (size_t i = 0; i < ActiveMonsterCount; i++) {
				if (Monsters[ActiveMonsters[i]].maxHitPoints.whole() == 30000)
					targetId = static_cast<int>(ActiveMonsters[i]);
			}
			if (targetId < 0) {
				Check("target gone after loading", false);
				Finish("crits");
				return;
			}
			FreezeOthers({ targetId });
			Monsters[targetId].ai = MonsterAIID::Lachdanan;
			Monsters[targetId].talkMsg = TEXT_NONE;
			Monsters[targetId].goal = MonsterGoal::Normal;
			Monsters[targetId].armorClass = 0;
			Monsters[targetId].hitPoints = Fixed26_6::fromInt(15); // A plain hit (10) leaves it standing, a critical one (20) kills.
		}
		Monster &target = Monsters[targetId];
		fixDamage();
		FullLight();
		ViewPosition = target.position.tile;
		if (target.mode == MonsterMode::Death && killTick < 0) {
			killTick = tick;
			const FalloutDeathKind kind = FalloutMonsterDeathKind(target);
			const bool has = FalloutHasDeath(target.type(), FalloutDeathKind::Critical);
			const std::optional<std::string_view> message = FalloutCombatMessage();
			LogInfo("AUTOTEST crits kill '{}' death={} has_critical_death={} special_sprite={} message='{}'", target.name(), FalloutDeathKindName(kind), has, IsSpecialSprite(target), message.value_or("(none)"));
			Check("lethal critical hit shows the critical death", kind == (has ? FalloutDeathKind::Critical : FalloutDeathKind::Regular) && IsSpecialSprite(target) == has);
			Check("kill message", message && message->find("and was killed.") != std::string_view::npos);
			pcursmonst = -1;
			RedrawEverything();
		}
		if (killTick < 0) {
			if (target.hitPoints.whole() < 15 && target.hitPoints.whole() > 0)
				target.hitPoints = Fixed26_6::fromInt(15); // A plain hit landed: again.
			if (player._pmode == PM_STAND && heroShots().empty() && since % 4 == 0)
				NetSendCmdParam1(true, CMD_RATTACKID, static_cast<uint16_t>(targetId));
		}
		if (killTick >= 0 && tick == killTick + 4)
			Shot("crit_kill", tick);
		if (killTick >= 0 && tick == killTick + 60) {
			Shot("crit_corpse", tick);
			Finish("crits");
		}
		if (since > 3000) {
			Check("no lethal critical hit", false);
			Finish("crits");
		}
	} break;
	default:
		break;
	}
	since++;
}

// ---------------------------------------------------------------- special deaths

// ---------------------------------------------------------------- the real causes of death

/** One way the hero kills (not injected: the game routes the cause, FalloutKillKind / FalloutTrapKillKind / the barrel). */
struct Route {
	const char *name;
	FalloutDeathKind kind;
	enum class How : uint8_t { Gun, Missile, Trap, Barrel } how;
	const char *gun = nullptr;          // How::Gun: the gun's name.
	MissileID missile = MissileID::Null; // How::Missile / How::Trap: what flies.
};

const Route Routes[] = {
	{ "laser pistol", FalloutDeathKind::Laser, Route::How::Gun, "Laser Pistol" },
	{ "plasma pistol", FalloutDeathKind::Plasma, Route::How::Gun, "Plasma Pistol" },
	{ "frag grenade", FalloutDeathKind::Explosion, Route::How::Missile, nullptr, MissileID::ChainBall },
	{ "plasma grenade", FalloutDeathKind::Plasma, Route::How::Missile, nullptr, MissileID::BloodHit },
	{ "pulse grenade", FalloutDeathKind::Electric, Route::How::Missile, nullptr, MissileID::BoneHit },
	{ "holy hand grenade", FalloutDeathKind::Explosion, Route::How::Missile, nullptr, MissileID::MetalHit },
	{ "molotov", FalloutDeathKind::Fire, Route::How::Missile, nullptr, MissileID::FireOnly },
	{ "nova (shrine)", FalloutDeathKind::Electric, Route::How::Missile, nullptr, MissileID::Nova },
	{ "fire trap", FalloutDeathKind::Fire, Route::How::Trap, nullptr, MissileID::Firebolt },
	{ "lightning trap", FalloutDeathKind::Electric, Route::How::Trap, nullptr, MissileID::LightningControl },
	{ "exploding barrel", FalloutDeathKind::Explosion, Route::How::Barrel },
};

/** Runs Routes in turn; returns true once all are done. */
bool AutotestRoutes(Player &player, int tick)
{
	static size_t route = 0;
	static int since = 0;
	static int victimId = -1;
	static Point spot;
	if (route >= std::size(Routes))
		return true;
	const Route &way = Routes[route];
	const auto done = [&]() { route++; since = 0; victimId = -1; };

	if (since == 0) {
		FreezeOthers({});
		RemoveItemsNear(player.position.tile, 12);
		for (Missile &missile : Missiles)
			missile._miDelFlag = true; // The molotov's fire still burns: it must not kill the next victim.
	}
	if (since == 1) {
		// A type with this death if the level has one, else any (its fallback is checked); one that neither resists nor is immune to
		// the route's element where there is one (a lightning trap's few points are lost on a resistant monster).
		const MissileID hurts = way.how == Route::How::Barrel ? MissileID::Firebolt : way.missile;
		const DamageType element = hurts != MissileID::Null ? GetMissileData(hurts).damageType() : DamageType::Physical;
		const auto shrugs = [&](size_t t) {
			const uint8_t r = LevelMonsterTypes[t].data().resistance;
			return (element == DamageType::Fire && (r & (RESIST_FIRE | IMMUNE_FIRE)) != 0)
			    || (element == DamageType::Lightning && (r & (RESIST_LIGHTNING | IMMUNE_LIGHTNING)) != 0);
		};
		const auto score = [&](size_t t) { return (shrugs(t) ? 0 : 2) + (FalloutHasDeath(LevelMonsterTypes[t], way.kind) ? 1 : 0); };
		size_t type = 0;
		for (size_t t = 1; t < LevelMonsterTypeCount; t++) {
			if (LevelMonsterTypes[t].type == MT_GOLEM)
				continue;
			if (type == 0 || score(t) > score(type))
				type = t;
		}
		if (way.missile == MissileID::BoneHit) { // Pulse grenades harm only machines: the type of one on this level, or skipped.
			type = 0;
			for (size_t i = 0; i < ActiveMonsterCount && type == 0; i++) {
				const Monster &monster = Monsters[ActiveMonsters[i]];
				if (FalloutIsMachine(monster) && monster.type().type != MT_GOLEM && !monster.isUnique())
					type = monster.levelType;
			}
			if (type == 0) {
				LogInfo("AUTOTEST deaths route '{}' skipped: no machine on this level", way.name);
				done();
				return false;
			}
		}
		std::vector<Point> spots = FreeTiles(player, player.position.tile, 40, 8);
		std::erase_if(spots, [&](Point tile) { return tile.WalkingDistance(player.position.tile) < 3 || !LineClearMissile(player.position.tile, tile); });
		Monster *victim = type == 0 || spots.empty() ? nullptr : AddMonster(spots.front(), Direction::South, type, true);
		if (victim == nullptr) {
			LogInfo("AUTOTEST deaths route '{}': no victim", way.name);
			Check("a victim for the route", false);
			done();
			return false;
		}
		victimId = static_cast<int>(victim->getId());
		spot = victim->position.tile;
		victim->ai = MonsterAIID::Lachdanan; // Stands still and can be missed.
		victim->talkMsg = TEXT_NONE;
		victim->goal = MonsterGoal::Normal;
		victim->armorClass = 0;
		victim->minDamage = victim->maxDamage = 0;
		victim->hitPoints = victim->maxHitPoints = Fixed26_6::fromInt(2);
		if (way.how == Route::How::Gun) {
			for (size_t i = 0; i < AllItemsList.size(); i++) {
				if (AllItemsList[i].iName != std::string_view(way.gun))
					continue;
				Item gun;
				GetItemAttrs(gun, static_cast<_item_indexes>(i), 1);
				gun._iStatFlag = true;
				gun._iMaxDur = gun._iDurability = DUR_INDESTRUCTIBLE;
				player._pBaseStr = player._pStrength = 250;
				player._pBaseDex = 250;
				player.InvBody[INVLOC_HAND_LEFT] = gun;
				player.InvBody[INVLOC_HAND_RIGHT].clear();
				CalcPlrInv(player, true);
			}
		}
		ViewPosition = spot;
	}
	if (since == 0) {
		since++;
		return false;
	}
	Monster &victim = Monsters[victimId];
	if (victim.mode != MonsterMode::Death && victim.hitPoints.whole() > 0 && since % 40 == 2) {
		const Direction dir = GetDirection(player.position.tile, spot);
		switch (way.how) {
		case Route::How::Gun:
			if (player._pmode == PM_STAND)
				NetSendCmdParam1(true, CMD_RATTACKID, static_cast<uint16_t>(victimId));
			break;
		case Route::How::Missile:
			AddMissile(player.position.tile, spot, dir, way.missile, TARGET_MONSTERS, player.getId(), 0, player.getCharacterLevel());
			break;
		case Route::How::Trap: { // As a wall trap shoots: from a free tile with a clear line.
			std::optional<Point> from;
			for (int distance = 2; distance <= 4 && !from; distance++) {
				for (const Direction d : { Direction::North, Direction::East, Direction::West, Direction::South, Direction::NorthEast, Direction::NorthWest, Direction::SouthEast, Direction::SouthWest }) {
					const Point tile = spot + Displacement(d) * distance;
					if (InDungeonBounds(tile) && !IsTileSolid(tile) && tile != player.position.tile && LineClearMissile(tile, spot)) {
						from = tile;
						break;
					}
				}
			}
			if (from) {
				// A lightning trap's spark does its few points unshifted (Diablo's ProcessLightningControl): 2/64 of a hit point on
				// level 1. The victim is left just over one hit point so the trap can kill it (life under one point is death).
				victim.hitPoints = Fixed26_6::fromRaw(65);
				// Source -1 makes it a trap (Missile::IsTrap, MonsterTrapHit); TARGET_BOTH so it does not stop at the first player check.
				AddMissile(*from, spot, GetDirection(*from, spot), way.missile, TARGET_BOTH, -1, 0, 0);
				LogVerbose("AUTOTEST deaths route '{}': from {},{} to {},{} life {} resists={}", way.name, from->x, from->y, spot.x, spot.y, victim.hitPoints.whole(),
				    victim.isResistant(way.missile, GetMissileData(way.missile).damageType()));
			}
			else
				LogInfo("AUTOTEST deaths route '{}': no tile to shoot from", way.name);
		} break;
		case Route::How::Barrel: { // A drum beside the victim, set off by the hero.
			Object *barrel = nullptr;
			for (const Direction d : { Direction::North, Direction::East, Direction::West, Direction::South, Direction::NorthEast, Direction::NorthWest, Direction::SouthEast, Direction::SouthWest }) {
				const Point tile = spot + Displacement(d);
				if (InDungeonBounds(tile) && !IsTileSolid(tile) && dObject[tile.x][tile.y] == 0 && dMonster[tile.x][tile.y] == 0 && tile != player.position.tile) {
					barrel = AddObject(OBJ_BARRELEX, tile);
					break;
				}
			}
			LogInfo("AUTOTEST deaths route '{}': drum {}", way.name, barrel != nullptr ? "set off" : "has no room");
			if (barrel != nullptr)
				BreakObject(player, *barrel);
		} break;
		}
	}
	if (victim.mode == MonsterMode::Death && since > 1) {
		const FalloutDeathKind expected = FalloutHasDeath(victim.type(), way.kind) ? way.kind : FalloutDeathKind::Regular;
		const FalloutDeathKind shown = FalloutMonsterDeathKind(victim);
		LogInfo("AUTOTEST deaths route '{}' killed '{}': {} (wanted {}, {})", way.name, victim.name(), FalloutDeathKindName(shown), FalloutDeathKindName(way.kind),
		    expected == way.kind ? "its own" : "regular as fallback");
		Check("death kind by its real cause", shown == expected && IsSpecialSprite(victim) == (expected != FalloutDeathKind::Regular));
		Shot(std::string("deaths_route_") + std::to_string(route), tick);
		done();
		return false;
	}
	if (since > 600) {
		// Diablo's immunities stay (robots do not burn); the barrel's blast is a fire bolt (objects.cpp BreakBarrel).
		const MissileID hurts = way.how == Route::How::Barrel ? MissileID::Firebolt : way.missile;
		const bool resists = way.how == Route::How::Trap && hurts != MissileID::Null && victim.isResistant(hurts, GetMissileData(hurts).damageType());
		const bool immune = hurts != MissileID::Null && victim.isImmune(hurts, GetMissileData(hurts).damageType());
		LogInfo("AUTOTEST deaths route '{}': '{}' still alive{}", way.name, victim.name(),
		    immune ? " (immune to it, as in Diablo)" : resists ? " (resists it: a trap's few points come to nothing, every type of the level resists)" : "");
		Check("killed by the route", immune || resists);
		victim.hitPoints = Fixed26_6::fromInt(0);
		M_StartKill(victim, player);
		done();
		return false;
	}
	since++;
	return false;
}

struct Victim {
	int monster;
	Point tile;
	FalloutDeathKind kind;
	FalloutDeathKind expected;
};

void AutotestDeaths(Player &player, int tick)
{
	static int stage = 0;
	static int since = 0;
	static size_t type = 1;
	static std::vector<Victim> victims;
	static std::vector<Victim> corpses; // Every special corpse so far, for the checks after loading.
	static int specials = 0, fallbacks = 0;
	static int dyingId = -1;
	static FalloutDeathKind dyingKind = FalloutDeathKind::Regular;
	static int startLevel = -1;
	const auto next = [&]() { stage++; since = -1; };

	player._pHitPoints = player._pMaxHP;
	FullLight();

	switch (stage) {
	case 0: // One type after another: a victim of each kind of death in a row.
		if (since == 0) {
			while (type < LevelMonsterTypeCount && LevelMonsterTypes[type].type == MT_GOLEM)
				type++;
			if (type >= LevelMonsterTypeCount) {
				LogInfo("AUTOTEST deaths specials={} fallbacks={}", specials, fallbacks);
				stage = 1;
				since = 0;
				return;
			}
			FreezeOthers({});
			const CMonster &monsterType = LevelMonsterTypes[type];
			const std::vector<Point> spots = FreeTiles(player, player.position.tile, static_cast<int>(FalloutDeathKindCount), 12);
			victims.clear();
			Point sum { 0, 0 };
			for (size_t k = 0; k < spots.size(); k++) {
				Monster *monster = AddMonster(spots[k], Direction::South, type, true);
				if (monster == nullptr)
					continue;
				const auto kind = static_cast<FalloutDeathKind>(k);
				const FalloutDeathKind expected = FalloutHasDeath(monsterType, kind) ? kind : FalloutDeathKind::Regular;
				victims.push_back({ static_cast<int>(monster->getId()), spots[k], kind, expected });
				sum += Displacement { spots[k].x, spots[k].y };
			}
			if (victims.size() < FalloutDeathKindCount)
				LogInfo("AUTOTEST deaths type '{}': only {} free tiles", monsterType.data().name, victims.size());
			for (Victim &victim : victims) {
				Monster &monster = Monsters[victim.monster];
				const FalloutDeathCause cause(victim.kind);
				M_StartKill(monster, player);
				const FalloutDeathKind shown = FalloutMonsterDeathKind(monster);
				const bool special = IsSpecialSprite(monster);
				LogInfo("AUTOTEST deaths '{}' ({}) by {}: shows {} special_sprite={}", monsterType.data().name, monsterType.data().spritePath(), FalloutDeathKindName(victim.kind), FalloutDeathKindName(shown), special);
				Check("death kind", shown == victim.expected && special == (victim.expected != FalloutDeathKind::Regular));
				if (victim.kind != FalloutDeathKind::Regular)
					(victim.expected == victim.kind ? specials : fallbacks)++;
			}
			if (!victims.empty())
				ViewPosition = Point { sum.x / static_cast<int>(victims.size()), sum.y / static_cast<int>(victims.size()) };
			RedrawEverything();
		}
		if (since == 1 && !victims.empty())
			RemoveItemsNear(ViewPosition, 14); // Their loot would cover the corpses.
		if (since == 5)
			Shot("deaths_" + std::to_string(type) + "_dying", tick);
		if (since == 70) {
			int lying = 0;
			for (const Victim &victim : victims) {
				const bool corpse = dCorpse[victim.tile.x][victim.tile.y] != 0;
				const FalloutDeathKind kind = FalloutCorpseKind(victim.tile);
				const bool drawn = FalloutCorpseSprite(victim.tile, dCorpse[victim.tile.x][victim.tile.y]).has_value();
				lying += corpse ? 1 : 0;
				Check("corpse of the death", corpse && kind == victim.expected && drawn == (victim.expected != FalloutDeathKind::Regular));
				if (victim.expected != FalloutDeathKind::Regular)
					corpses.push_back(victim);
			}
			LogInfo("AUTOTEST deaths '{}' corpses {} of {}", LevelMonsterTypes[type].data().name, lying, victims.size());
			RemoveItemsNear(ViewPosition, 14);
			RedrawEverything();
		}
		if (since == 72) {
			Shot("deaths_" + std::to_string(type) + "_corpses", tick);
			type++;
			since = -1;
		}
		break;
	case 1: // A death half way and the corpses saved, then loaded.
		if (since == 0) {
			FreezeOthers({});
			dyingId = -1;
			for (size_t t = 1; t < LevelMonsterTypeCount && dyingId < 0; t++) {
				for (const FalloutDeathKind kind : { FalloutDeathKind::Explosion, FalloutDeathKind::Laser, FalloutDeathKind::Critical, FalloutDeathKind::Fire }) {
					if (LevelMonsterTypes[t].type == MT_GOLEM || !FalloutHasDeath(LevelMonsterTypes[t], kind))
						continue;
					const std::vector<Point> spots = FreeTiles(player, player.position.tile, 1, 12);
					Monster *monster = spots.empty() ? nullptr : AddMonster(spots[0], Direction::South, t, true);
					if (monster == nullptr)
						break;
					dyingId = static_cast<int>(monster->getId());
					dyingKind = kind;
					const FalloutDeathCause cause(kind);
					M_StartKill(*monster, player);
					ViewPosition = monster->position.tile;
					break;
				}
			}
			LogInfo("AUTOTEST deaths dying monster {} kind {}", dyingId, FalloutDeathKindName(dyingKind));
			if (dyingId < 0) {
				Check("a monster with a special death to save half way", false);
				Finish("deaths");
				return;
			}
		}
		if (since == 3) {
			RemoveItemsNear(ViewPosition, 3);
			LogInfo("AUTOTEST deaths saving: {} special corpses, monster {} dying at frame {}", corpses.size(), dyingId, Monsters[dyingId].animInfo.currentFrame);
			SaveGame();
			gamemenu_load_game(true);
			next();
		}
		break;
	case 2: // Just loaded.
		if (since == 1) {
			int kept = 0;
			for (const Victim &victim : corpses)
				kept += dCorpse[victim.tile.x][victim.tile.y] != 0 && FalloutCorpseKind(victim.tile) == victim.expected ? 1 : 0;
			const Monster &dying = Monsters[dyingId];
			const bool stillDying = dying.mode == MonsterMode::Death;
			const bool special = stillDying && FalloutMonsterDeathKind(dying) == dyingKind && IsSpecialSprite(dying);
			LogInfo("AUTOTEST deaths after loading: corpses {} of {}, dying monster mode={} kind={} special_sprite={} frame={}", kept, corpses.size(), static_cast<int>(dying.mode),
			    FalloutDeathKindName(FalloutMonsterDeathKind(dying)), IsSpecialSprite(dying), dying.animInfo.currentFrame);
			Check("special corpses survive save and load", kept == static_cast<int>(corpses.size()) && !corpses.empty());
			Check("a special death survives save and load half way", special);
			if (!corpses.empty())
				ViewPosition = corpses.front().tile;
			RedrawEverything();
		}
		if (since == 3)
			Shot("deaths_reloaded", tick);
		if (since == 60) {
			const Monster &dying = Monsters[dyingId];
			const Point tile = dying.position.tile;
			const bool corpse = dCorpse[tile.x][tile.y] != 0 && FalloutCorpseKind(tile) == dyingKind;
			LogInfo("AUTOTEST deaths the reloaded death ended in its corpse: {}", corpse);
			Check("the reloaded death leaves its special corpse", corpse);
			ViewPosition = tile;
			RedrawEverything();
		}
		if (since == 62) {
			Shot("deaths_reloaded_corpse", tick);
			// Down a level and back: the level's own save (SaveLevel/LoadLevel) keeps the corpses too.
			startLevel = currlevel;
			StartNewLvl(player, WM_DIABNEXTLVL, currlevel + 1);
			next();
		}
		break;
	case 3:
		if (currlevel != startLevel && since > 5 && since < 1000) {
			StartNewLvl(player, WM_DIABPREVLVL, startLevel);
			next();
		}
		if (since > 1200) {
			Check("went down a level", false);
			Finish("deaths");
		}
		break;
	case 4:
		if (currlevel == startLevel && since == 10) {
			int kept = 0;
			for (const Victim &victim : corpses)
				kept += dCorpse[victim.tile.x][victim.tile.y] != 0 && FalloutCorpseKind(victim.tile) == victim.expected ? 1 : 0;
			LogInfo("AUTOTEST deaths after the level was left and entered again: corpses {} of {}", kept, corpses.size());
			Check("special corpses survive leaving the level", kept == static_cast<int>(corpses.size()));
			if (!corpses.empty())
				ViewPosition = corpses.front().tile;
			RedrawEverything();
		}
		if (currlevel == startLevel && since == 12) {
			Shot("deaths_level_again", tick);
			next();
		}
		if (since > 1200) {
			Check("came back up", false);
			Finish("deaths");
		}
		break;
	case 5:
		if (AutotestRoutes(player, tick))
			Finish("deaths");
		break;
	default:
		break;
	}
	since++;
}

} // namespace

bool FalloutCombatAutotestActive()
{
	static const bool Active = std::getenv("FALLOUT_AUTOTEST_KICK") != nullptr || std::getenv("FALLOUT_AUTOTEST_CRITS") != nullptr || std::getenv("FALLOUT_AUTOTEST_DEATHS") != nullptr;
	return Active;
}

static void TestKick(Player &player, int tick)
{
	static Monster *target;
	static Point start;
	static int knocked;
	static int magazine;
	const Point src = player.position.tile;
	FullLight();
	if (tick == 16) {
		Check("Kick readied", player._pRSpell == FalloutKick && player._pRSplType == SpellType::Skill);
		for (size_t i = 0; i < AllItemsList.size(); ++i) {
			if (AllItemsList[i].iCurs == ICURS_LEATHER_ARMOR) {
				GetItemAttrs(player.InvBody[INVLOC_CHEST], static_cast<_item_indexes>(i), 1);
				CalcPlrInv(player, true);
				break;
			}
		}
		size_t type = ScatterType();
		for (size_t i = 0; i < LevelMonsterTypeCount; ++i) {
			if (LevelMonsterTypes[i].type == MT_NZOMBIE)
				type = i;
		}
		for (const Displacement delta : { Displacement { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } }) {
			start = src + delta;
			if (PosOkPlayer(player, start) && PosOkPlayer(player, start + delta)) {
				target = AddMonster(start, GetDirection(start, src), type, true);
				if (target)
					break;
			}
		}
		if (!target) {
			Check("kick target", false);
			Finish("kick");
			return;
		}
		target->ai = MonsterAIID::Lachdanan;
		target->talkMsg = TEXT_NONE;
		target->goal = MonsterGoal::Normal;
		FreezeOthers({ static_cast<int>(target->getId()) });
		target->maxHitPoints = target->hitPoints = Fixed26_6::fromInt(500);
		for (int i = 0; i < 10; ++i)
			Check("heavy stays put", FalloutTryKick(player, start) && target->position.tile == start);
		target->maxHitPoints = target->hitPoints = Fixed26_6::fromInt(75);
		LogInfo("AUTOTEST kick target {}", target->name());
	}
	if (!knocked && (tick - 16) % 70 == 0)
		NetSendCmdParam4(true, CMD_SPELLID, target->getId(), static_cast<int8_t>(FalloutKick), static_cast<uint8_t>(SpellType::Skill), 0);
	if (tick == 24)
		Shot("kick", tick);
	if (!knocked && target->position.tile != start) {
		knocked = tick;
		Check("kick cost", player.falloutCooldowns[static_cast<size_t>(FalloutKick)] > 0);
		Check("one tile", target->position.tile.WalkingDistance(src) == 2);
		Check("out of reach", !FalloutTryKick(player, target->position.tile));
	}
	if (knocked && tick == knocked + 14) {
		Check("prone and targetable", target->isPossibleToHit() && FalloutMonsterSprite(*target).width() == 192);
		Shot("kick_down", tick);
		if (const Item *gun = FalloutHandGun(player)) {
			magazine = FalloutMagazine(*gun);
			NetSendCmdParam1(true, CMD_RATTACKID, static_cast<uint16_t>(target->getId()));
		}

	}
	if (knocked && tick == knocked + 29) {
		const Item *gun = FalloutHandGun(player);
		Check("shot before recovery", gun && FalloutMagazine(*gun) == magazine - 1);
		Shot("kick_rising", tick);
	}
	if (knocked && tick == knocked + 46) {
		Check("stood up", target->mode != MonsterMode::HitRecovery);
		Finish("kick");
	} else if (tick >= 720) {
		Check("knocked down", false);
		Finish("kick");
	}
}

void FalloutAutotestCombat(Player &player, int tick)
{
	if (leveltype == DTYPE_TOWN) {
		LogInfo("AUTOTEST FAIL combat tests need a dungeon level (FALLOUT_START_LEVEL)");
		diablo_quit(1);
		return;
	}
	static const bool Crits = std::getenv("FALLOUT_AUTOTEST_CRITS") != nullptr;
	if (std::getenv("FALLOUT_AUTOTEST_KICK") != nullptr)
		TestKick(player, tick);
	else if (Crits)
		AutotestCrits(player, tick);
	else
		AutotestDeaths(player, tick);
}

} // namespace devilution
