#include "fallout_abilities.hpp"

#include <algorithm>

#include "cursor.h"
#include "diablo_msg.hpp"
#include "engine/backbuffer_state.hpp"
#include "engine/random.hpp"
#include "fallout_gear.hpp"
#include "fallout_rads.hpp"
#include "fallout_skills.hpp"
#include "levels/dun_tile_data.hpp"
#include "levels/gendung.h"
#include "missiles.h"
#include "monster.h"
#include "player.h"

namespace devilution {
namespace {

constexpr int TicksPerSecond = 20;

bool Refuse(const char *reason)
{
	InitDiabloMsg(reason);
	return false;
}

bool EmergencyStim(Player &player, int level)
{
	if (player._pHitPoints >= player._pMaxHP)
		return Refuse("You are not hurt.");
	const auto dose = player._pMaxHP * (25 + 4 * level) / 100;
	const auto gain = std::min(FalloutHealing(player, dose), player._pMaxHP - player._pHitPoints);
	player._pHitPoints += gain;
	player._pHPBase += gain;
	player.UpdateHitPointPercentage();
	RedrawComponent(PanelDrawComponent::Health);
	return true;
}

bool RepairRobot(Player &player, int level)
{
	Monster *robot = FindGolemForPlayer(player);
	if (robot == nullptr || robot->hasNoLife())
		return Refuse("No active robot.");
	if (robot->hitPoints >= robot->maxHitPoints)
		return Refuse("Your robot is undamaged.");
	const auto gain = robot->maxHitPoints * (25 + 5 * level) / 100;
	robot->hitPoints = std::min(robot->maxHitPoints, robot->hitPoints + gain);
	FalloutGearSound("power", robot->position.tile);
	InitDiabloMsg("Robot repaired.");
	return true;
}

// Miniature drones take separate targets. Use the tracking projectile's flight and collision
// code so obstacles block them and a save can preserve each one's progress independently.
bool LaunchDrones(Player &player, Point src, int level)
{
	int launched = 0;
	for (size_t i = 0; i < ActiveMonsterCount; ++i) {
		const Monster &enemy = Monsters[ActiveMonsters[i]];
		const Point target = enemy.position.tile;
		if (enemy.isPlayerMinion() || !enemy.isPossibleToHit() || CanTalkToMonst(enemy)
		    || src.WalkingDistance(target) > 8 || !IsTileVisible(target) || !LineClearMissile(src, target))
			continue;
		Missile *drone = AddMissile(src, target, GetDirection(src, target), MissileID::Elemental, TARGET_MONSTERS, player, 0, level, nullptr, SfxID::None);
		if (drone == nullptr)
			break;
		drone->_midam = std::max(1, drone->_midam / 2);
		if (++launched >= 2 + level / 3)
			break;
	}
	if (launched == 0)
		return Refuse("No targets in range.");
	FalloutGearSound("turret", src);
	return true;
}

} // namespace

bool FalloutApplyAbility(Player &player, SpellID id, Point src, Point dst, int level)
{
	if (!FalloutGearActive() || &player != MyPlayer || !InDungeonBounds(src) || !InDungeonBounds(dst))
		return false;
	const Direction direction = src == dst ? player._pdir : GetDirection(src, dst);
	const auto launch = [&](MissileID type) {
		return AddMissile(src, dst, direction, type, TARGET_MONSTERS, player, 0, level, nullptr, SfxID::None);
	};

	switch (id) {
	case SpellID::Firebolt:
		return launch(MissileID::Firebolt) != nullptr;
	case SpellID::Healing: // Lightning's original slot holds the legacy First Aid skill.
		return launch(MissileID::LightningControl) != nullptr;
	case SpellID::Flash:
		if (launch(MissileID::FlashBottom) == nullptr)
			return false;
		launch(MissileID::FlashTop);
		return true;
	case SpellID::Identify:
		return launch(MissileID::Identify) != nullptr;
	case SpellID::FireWall:
		return launch(MissileID::FireWallControl) != nullptr;
	case SpellID::TownPortal:
		return launch(MissileID::TownPortal) != nullptr;
	case SpellID::StoneCurse:
		return launch(MissileID::StoneCurse) != nullptr;
	case SpellID::Infravision:
		return FalloutUse(player, MissileID::Infravision, level);
	case SpellID::Phasing: {
		const Missile *warp = launch(MissileID::Phasing);
		return warp != nullptr && !warp->_miDelFlag;
	}
	case SpellID::ManaShield:
	case SpellID::Etherealize: {
		// The long-running force field and the short emergency barrier share one pool.
		const bool emergency = id == SpellID::Etherealize;
		const int points = emergency ? 60 + 12 * level : 20 + 6 * level;
		const int ticks = (emergency ? 3 : 15) * TicksPerSecond;
		if (player.falloutShieldHp >= points && player.falloutShieldTicks >= ticks)
			return Refuse("Shield already active.");
		player.falloutShieldHp = points;
		player.falloutShieldTicks = ticks;
		FalloutGearSound("power", src);
		InitDiabloMsg("Shield online.");
		return true;
	}
	case SpellID::Fireball:
	case SpellID::Nova: {
		// Reuse the plasma and EMP bursts directly, without a thrown item or flight delay.
		if (!LineClearMissile(src, dst) || src.WalkingDistance(dst) > 10)
			return Refuse("Target out of reach.");
		Missile *blast = launch(id == SpellID::Nova ? MissileID::BoneHit : MissileID::BloodHit);
		if (blast == nullptr)
			return false;
		blast->var4 = blast->var3;
		blast->var6 = level;
		return true;
	}
	case SpellID::Guardian: {
		Missile *turret = launch(MissileID::Guardian);
		if (turret == nullptr)
			return false;
		// Consumable turrets share the spell slot, so only learned casts set this bonus.
		turret->var6 = level - 1;
		return true;
	}
	case SpellID::ChainLightning:
		return launch(MissileID::ChainLightning) != nullptr;
	case SpellID::FlameWave:
		return launch(MissileID::FlameWaveControl) != nullptr;
	case SpellID::DoomSerpents:
		return LaunchDrones(player, src, level);
	case SpellID::BloodRitual:
		return EmergencyStim(player, level);
	case SpellID::Invisibility:
		return FalloutUse(player, MissileID::Etherealize, level);
	case SpellID::Inferno:
		return launch(MissileID::InfernoControl) != nullptr;
	case SpellID::Resurrect:
		if (!player.falloutRobotDeployed)
			return Refuse("Deploy a robot first.");
		// Only a lost robot is rebuilt: a living one is no free repair (Robot Service does that).
		if (const Monster *robot = FindGolemForPlayer(player); robot != nullptr && !robot->hasNoLife() && robot->mode != MonsterMode::Death)
			return Refuse("Your robot is still running.");
		[[fallthrough]];
	case SpellID::Golem:
		return leveltype != DTYPE_TOWN && launch(MissileID::Golem) != nullptr;
	case SpellID::Rage:
		return FalloutUse(player, MissileID::Rage, level);
	case SpellID::Teleport:
		return launch(MissileID::Teleport) != nullptr;
	case SpellID::Apocalypse:
		return launch(MissileID::Apocalypse) != nullptr;
	case SpellID::Elemental:
		return launch(MissileID::Elemental) != nullptr;
	case SpellID::ChargedBolt:
		if (launch(MissileID::ChargedBolt) == nullptr)
			return false;
		for (int i = 0; i < 3 + level / 2; ++i)
			launch(MissileID::ChargedBolt);
		return true;
	case SpellID::HolyBolt:
		return launch(MissileID::HolyBolt) != nullptr;
	case SpellID::Telekinesis:
		NewCursor(CURSOR_TELEKINESIS);
		return true;
	case SpellID::HealOther:
		return RepairRobot(player, level);
	case SpellID::BloodStar:
		return launch(MissileID::BloodStar) != nullptr;
	case SpellID::Mana:
		FalloutReduceCooldowns(player, (2 + level) * TicksPerSecond);
		FalloutGearSound("power", src);
		InitDiabloMsg("Energy cells recharged.");
		return true;
	case SpellID::Magi:
		return launch(MissileID::TrapDisarm) != nullptr;
	case SpellID::Jester: {
		// Rolled like Energy Bolt and Plasma Blast: 8 + 3 per level + (INT - 10) / 6, up to 16 more (level 5, INT 100: 38-54).
		Missile *shot = launch(MissileID::BoneSpirit);
		if (shot == nullptr)
			return false;
		const int least = 8 + 3 * level + std::clamp(player._pMagic - 10, 0, 90) / 6;
		shot->_midam = RandomIntBetween(least, least + 16);
		return true;
	}
	default:
		return false;
	}
}

} // namespace devilution
