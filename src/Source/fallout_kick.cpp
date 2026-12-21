#include "fallout_kick.hpp"

#include <array>
#include <unordered_map>

#include "engine/load_cl2.hpp"
#include "engine/random.hpp"
#include "fallout_looks.hpp"
#include "fallout_mod.hpp"
#include "monster.h"
#include "player.h"
#include "spells.h"
#include "utils/str_cat.hpp"

namespace devilution {
namespace {

constexpr int FallFrames = 10;
constexpr int ProneTicks = 12;
constexpr int RiseFrames = 12;
struct Knockdown {
	const OwnedClxSpriteSheet *art = nullptr;
	Direction facing {};
	Displacement start {};
	int tick = 0;
};

// Keep normal hit recovery underneath. A level load resumes normal recovery.
std::array<Knockdown, MaxMonsters> Down {};
std::unordered_map<std::string, OwnedClxSpriteSheet> Falls;

const OwnedClxSpriteSheet *FallArt(const Monster &monster)
{
	const std::string path = StrCat("monsters\\", monster.type().data().spritePath(), "_down");
	auto found = Falls.find(path);
	if (found == Falls.end()) {
		// The converter only emits these sheets for light opponents.
		if (!FindAsset((path + ".cl2").c_str()).ok())
			return nullptr;
		found = Falls.emplace(path, LoadCl2Sheet(path.c_str(), 192)).first;
	}
	return &found->second;
}

} // namespace

void FalloutInitKick(Player &player)
{
	if (!IsFalloutModActive() || player._pClass != HeroClass::Warrior || !IsValidSpell(FalloutKick))
		return;
	player._pAblSpells |= GetSpellBitmask(FalloutKick);
	if (player._pRSpell == SpellID::Invalid || player._pRSplType == SpellType::Invalid) {
		player._pRSpell = FalloutKick;
		player._pRSplType = SpellType::Skill;
	}
}

ClxSprite FalloutKickSprite(const Player &player)
{
	static OptionalOwnedClxSpriteSheet sheet;
	static char look;
	static uint8_t tint;
	const char next = FalloutArmorChar(player, 'l', false);
	const uint8_t color = FalloutArmorTint(player);
	if (!sheet || next != look || color != tint) {
		look = next;
		tint = color;
		sheet = LoadCl2Sheet(StrCat("plrgfx\\warrior\\kick", std::string(1, look)).c_str(), 160);
		FalloutTintArmor(*sheet, tint);
	}
	return (*sheet)[static_cast<size_t>(player._pdir)][player.AnimInfo.getFrameToUseForRendering()];
}

bool FalloutTryKick(Player &player, Point target)
{
	const Point src = player.position.tile;
	if (!IsFalloutModActive() || src.WalkingDistance(target) != 1)
		return false;
	Monster *victim = FindMonsterAtPosition(target);
	if (!victim || !victim->isPossibleToHit() || victim->isPlayerMinion() || victim->mode == MonsterMode::Petrified
	    || (victim->flags & MFLAG_HIDDEN) != 0 || victim->tryLiftGargoyle())
		return false;
	Monster &monster = *victim;
	const auto damage = Fixed26_6::fromRaw((2 + player._pStrength / 10) << 6);
	ApplyMonsterDamage(DamageType::Physical, monster, damage);
	if (monster.hasNoLife()) {
		M_StartKill(monster, player);
		return true;
	}
	M_StartHit(monster, player, damage.raw());
	if (monster.isUnique() || monster.maxHitPoints.whole() > 80 || GenerateRnd(100) >= 50)
		return true;
	const auto *art = FallArt(monster);
	if (!art || monster.position.old.WalkingDistance(src) != 1)
		return true;
	const Point before = monster.position.old;
	M_GetKnockback(monster, src);
	if (monster.position.old != before) {
		Down[monster.getId()] = { art, GetDirection(before, src), (Point(monster.position.tile) - before).worldToScreen() };
	}
	return true;
}

bool FalloutDownTick(const Monster &monster)
{
	auto &state = Down[monster.getId()];
	if (!state.art)
		return false;
	if (monster.mode != MonsterMode::HitRecovery || ++state.tick >= FallFrames + ProneTicks + RiseFrames) {
		state = {};
		return false;
	}
	return true;
}

ClxSprite FalloutMonsterSprite(const Monster &monster)
{
	const auto &state = Down[monster.getId()];
	if (!state.art || monster.mode != MonsterMode::HitRecovery)
		return monster.animInfo.currentSprite();
	const int frame = state.tick < FallFrames ? state.tick : std::max(FallFrames - 1, state.tick - ProneTicks);
	return (*state.art)[static_cast<size_t>(state.facing)][frame];
}

Displacement FalloutDownOffset(const Monster &monster)
{
	const auto &state = Down[monster.getId()];
	if (!state.art || monster.mode != MonsterMode::HitRecovery)
		return {};
	const int remaining = std::max(0, 5 - state.tick);
	return { state.start.deltaX * remaining / 5, 40 + state.start.deltaY * remaining / 5 };
}

void FalloutClearKnockdowns()
{
	Down.fill({});
	Falls.clear();
}
} // namespace devilution
