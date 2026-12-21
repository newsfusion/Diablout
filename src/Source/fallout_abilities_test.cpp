/** FALLOUT_AUTOTEST_SKILLS=effects on a dungeon floor. Test all learned actions added in phase 9. */
#include "fallout_skills.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "capture.h"
#include "cursor.h"
#include "controls/control_mode.hpp"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "fallout_gear.hpp"
#include "gamemenu.h"
#include "inv.h"
#include "items.h"
#include "levels/dun_tile_data.hpp"
#include "levels/gendung.h"
#include "missiles.h"
#include "monster.h"
#include "player.h"
#include "spells.h"
#include "utils/log.hpp"

namespace devilution {
namespace {

// Stasis guarantees the first shot hits. Placement, companion and movement tests follow the projectile tests.
constexpr std::array Effects {
	SpellID::StoneCurse, SpellID::HolyBolt, SpellID::Firebolt, SpellID::Healing, SpellID::Flash,
	SpellID::Fireball, SpellID::Nova, SpellID::DoomSerpents, SpellID::Elemental, SpellID::Jester,
	SpellID::BloodStar, SpellID::ChainLightning, SpellID::ChargedBolt, SpellID::Inferno, SpellID::Apocalypse,
	SpellID::Identify, SpellID::Telekinesis, SpellID::Magi, SpellID::BloodRitual, SpellID::Mana,
	SpellID::Infravision, SpellID::Invisibility, SpellID::Rage, SpellID::ManaShield, SpellID::Etherealize,
	SpellID::FlameWave, SpellID::FireWall, SpellID::Guardian, SpellID::Golem, SpellID::HealOther,
	SpellID::Resurrect, SpellID::TownPortal, SpellID::Phasing, SpellID::Teleport
};
static_assert(Effects.size() == 34);
constexpr int Interval = 20;
int Failures = 0;
Monster *Target = nullptr;
Point Origin;
Point Before;
int PreviousHp;
int PreviousStrength;
int PreviousTargetHp;
int PreviousRobotHp;

void Check(std::string_view what, bool ok)
{
	if (!ok)
		++Failures;
	LogInfo("AUTOTEST effects check {}: {}", what, ok ? "ok" : "FAIL");
}

Monster *PlaceTarget(Player &player)
{
	size_t type = 0;
	for (size_t i = 1; i < LevelMonsterTypeCount; ++i) {
		if ((LevelMonsterTypes[i].placeFlags & PLACE_SCATTER) == 0)
			continue;
		type = i;
		if (LevelMonsterTypes[i].data().monsterClass != MonsterClass::Undead)
			break;
	}
	if (type == 0)
		return nullptr;
	for (size_t i = 0; i < ActiveMonsterCount; ++i) {
		Monster &m = Monsters[ActiveMonsters[i]];
		if (m.type().type != MT_GOLEM && m.mode != MonsterMode::Death)
			m.mode = MonsterMode::Petrified;
	}
	for (int dy = -3; dy <= 3; ++dy) {
		for (int dx = -3; dx <= 3; ++dx) {
			const Point tile = Origin + Displacement { dx, dy };
			if (Origin.WalkingDistance(tile) != 3 || !IsTileVisible(tile) || !PosOkPlayer(player, tile)
			    || !LineClearMissile(Origin, tile))
				continue;
			Monster *m = AddMonster(tile, Direction::South, type, true);
			if (m == nullptr)
				return nullptr;
			m->ai = MonsterAIID::Lachdanan;
			m->talkMsg = TEXT_NONE;
			m->goal = MonsterGoal::Normal;
			m->maxHitPoints = m->hitPoints = Fixed26_6::fromInt(30000);
			m->minDamage = m->maxDamage = 0;
			m->armorClass = 0;
			LogInfo("AUTOTEST effects target '{}' at {},{} undead={}", m->data().name, tile.x, tile.y, m->data().monsterClass == MonsterClass::Undead);
			return m;
		}
	}
	return nullptr;
}

void Begin(Player &player, SpellID id)
{
	ClrDiabloMsg();
	NewCursor(CURSOR_HAND);
	invflag = false;
	player.falloutEnergy = 120;
	player.falloutCooldowns.fill(0);
	player.falloutHealingCooldown = 0;
	player.executedSpell.spellType = SpellType::Spell;
	player.executedSpell.spellId = id;
	player._pRSplType = SpellType::Spell;
	player._pRSpell = id;
	const size_t index = static_cast<size_t>(id);
	player._pSplLvl[index] = 3;
	player._pMemSpells |= GetSpellBitmask(id);
	player._pMagic = 100;
	Before = player.position.tile;
	PreviousTargetHp = Target->hitPoints.raw();
	PreviousStrength = player._pStrength;
	if (id == SpellID::Identify) {
		Item item;
		GetItemAttrs(item, IDI_WARRIOR, 1);
		item._iMagical = ITEM_QUALITY_MAGIC;
		item._iIdentified = false;
		Check("unidentified item", AutoPlaceItemInInventory(player, item));
	}
	if (id == SpellID::BloodRitual) {
		player._pHitPoints = player._pMaxHP / 2;
		player._pHPBase = player._pMaxHPBase - (player._pMaxHP - player._pHitPoints);
	}
	if (id == SpellID::Mana)
		player.falloutCooldowns[1] = 400;
	if (id == SpellID::HealOther) {
		Monster *robot = FindGolemForPlayer(player);
		if (robot != nullptr) {
			robot->hitPoints = robot->maxHitPoints / 2;
			PreviousRobotHp = robot->hitPoints.raw();
		}
	}
	PreviousHp = player._pHitPoints.raw();
	const int ammo = player.falloutAmmo;
	const auto dose = player._pMana;
	const Point dst = id == SpellID::Teleport ? Origin : Point { Target->position.tile };
	player._pdir = GetDirection(Before, dst);
	const size_t count = Missiles.size();
	const bool fired = FalloutCastSkill(player, id, Before, dst);
	LogInfo("AUTOTEST effects {} '{}' fired={} cooldown={} missiles={} -> {}", index, FalloutAbilityName(id), fired, player.falloutCooldowns[index], count, Missiles.size());
	if (const int cost = FalloutEnergyCost(id); cost > 0)
		Check(FalloutAbilityName(id), fired && player.falloutEnergy == 120 - cost && player.falloutCooldowns[index] == 0);
	else
		Check(FalloutAbilityName(id), fired && player.falloutCooldowns[index] > 0 && player.falloutCooldowns[0] > 0);
	Check("no ammo or radiation cost", player.falloutAmmo == ammo && player._pMana == dose);
	switch (id) {
	case SpellID::Identify:
		Check("identify cursor", pcurs == CURSOR_IDENTIFY);
		break;
	case SpellID::Telekinesis:
		Check("remote access cursor", pcurs == CURSOR_TELEKINESIS);
		break;
	case SpellID::Magi:
		Check("disarm cursor", pcurs == CURSOR_DISARM);
		break;
	case SpellID::BloodRitual:
		Check("medical heal", player._pHitPoints.raw() > PreviousHp && player.falloutHealingCooldown > 0);
		break;
	case SpellID::Mana:
		Check("recharge speeds up recovery", player.falloutCooldowns[1] < 400);
		break;
	case SpellID::Infravision:
		Check("thermal vision", player._pInfraFlag);
		break;
	case SpellID::Invisibility:
		Check("stealth", FalloutHeroHidden(player));
		break;
	case SpellID::FlameWave:
		Check("offensive skill reveals hero", !FalloutHeroHidden(player) && Missiles.size() > count);
		break;
	case SpellID::Rage:
		Check("combat boost", player._pStrength > PreviousStrength);
		break;
	case SpellID::ManaShield:
	case SpellID::Etherealize: {
		const int points = player.falloutShieldHp;
		ApplyPlrDamage(DamageType::Physical, player, Fixed26_6::fromInt(3));
		Check("barrier absorbs hit", points >= 3 && player.falloutShieldHp == points - 3 && player._pHitPoints.raw() == PreviousHp);
	} break;
	case SpellID::Golem:
	case SpellID::Resurrect:
		Check("companion active", FindGolemForPlayer(player) != nullptr && player.falloutRobotDeployed);
		break;
	case SpellID::Jester: {
		// Rolled damage, level 3 plus INT 100's four ranks: 8 + 3 * 7 + 90 / 6 = 44 up to 60, never a share of the target's life.
		const auto shot = std::find_if(Missiles.rbegin(), Missiles.rend(), [](const Missile &m) { return m._mitype == MissileID::BoneSpirit; });
		Check("homing shot rolls 44-60", shot != Missiles.rend() && shot->_midam >= 44 && shot->_midam <= 60);
	} break;
	case SpellID::HealOther: {
		Monster *robot = FindGolemForPlayer(player);
		Check("repaired companion", robot != nullptr && robot->hitPoints.raw() > PreviousRobotHp);
	} break;
	default:
		Check("projectile created", Missiles.size() > count);
		break;
	}
}

} // namespace

void FalloutAutotestAbilityEffects(Player &player, int tick)
{
	if (tick == 16) {
		ControlMode = ControlTypes::KeyboardAndMouse;
		Origin = player.position.tile;
		player._pBaseMag = 100;
		CalcPlrInv(player, true);
		Target = PlaceTarget(player);
		if (Target == nullptr) {
			LogInfo("AUTOTEST FAIL effects: no target");
			diablo_quit(1);
			return;
		}
	}
	const size_t index = (tick - 16) / Interval;
	if (index >= Effects.size()) {
		if (Failures == 0)
			LogInfo("AUTOTEST PASS effects (34 abilities)");
		else
			LogInfo("AUTOTEST FAIL effects: {} failures", Failures);
		diablo_quit(Failures == 0 ? 0 : 1);
		return;
	}
	const SpellID id = Effects[index];
	const int since = (tick - 16) % Interval;
	if (since == 0)
		Begin(player, id);
	if (since == 3) {
		ClrDiabloMsg();
		LogInfo("AUTOTEST screenshot ability_{} at tick {}", static_cast<int>(id), tick);
		CaptureScreen();
	}
	if (since == 15) {
		if (id == SpellID::StoneCurse)
			Check("stasis", Target->mode == MonsterMode::Petrified);
		if (id == SpellID::HolyBolt)
			Check("radiation pulse damages target", Target->hitPoints.raw() < PreviousTargetHp);
		if (id == SpellID::HealOther) {
			// Robot Reboot must not replace a robot that still runs.
			player.falloutCooldowns.fill(0);
			player.falloutHealingCooldown = 0;
			player.executedSpell.spellId = player._pRSpell = SpellID::Resurrect;
			player._pSplLvl[static_cast<size_t>(SpellID::Resurrect)] = 3;
			player._pMemSpells |= GetSpellBitmask(SpellID::Resurrect);
			Check("reboot refused while the robot runs", FindGolemForPlayer(player) != nullptr && !FalloutCastSkill(player, SpellID::Resurrect, player.position.tile, Target->position.tile));
			if (Monster *robot = FindGolemForPlayer(player))
				KillGolem(*robot);
		}
		if (id == SpellID::Phasing || id == SpellID::Teleport)
			Check("moved", player.position.tile != Before);
		if (id == SpellID::TownPortal)
			Check("open shaft", std::any_of(Missiles.begin(), Missiles.end(), [](const Missile &m) { return m._mitype == MissileID::TownPortal && !m._miDelFlag; }));
	}
}

} // namespace devilution
