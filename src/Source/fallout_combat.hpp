/**
 * @file fallout_combat.hpp
 *
 * Fallout 2 mod: critical hits of the hero's shots and Fallout's special death animations (plan 4.1, 4.2).
 *
 * Critical hits: each shot of the hero (a player's Arrow, FireArrow or LightningArrow: every bow is a gun; Hellfire's spectral
 * arrow is not a shot) rolls once when it is fired, 5 % plus one point per
 * 4 dexterity above 20, at most 30 % (decision K3). The result flies with the bullet (Missile::var7, saved with it; arrows use
 * no var, so an old save's bullets carry 0: no critical hit). Whether the bullet hits stays Diablo's roll; only a hit doubles the
 * damage. Melee keeps Diablo's own critical strike of the Warrior (level in percent, PlrHitMonst): one rule per attack, never two.
 * Both show Fallout's combat message in the panel's message window (the info box) for a moment.
 *
 * Special deaths: a monster killed by fire, a laser, plasma, electricity, an explosion or a lethal critical bullet plays the
 * Fallout death of its critter for that kind (txtdata/fallout/deaths.tsv, tools/fallout/monsters.py), with its sound; a critter
 * without one dies its regular death. The files have the frame count of the regular death, in a frame grown until Fallout's art
 * fits (wider, and rows below the feet that the engine draws lower: FalloutDeathShift), so the corpse is their last frame. Which corpse lies where is the mod's own map beside dCorpse, saved after the level data and in the "falloutDeaths"
 * member of a game save; saves without them show regular corpses.
 */
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "engine/clx_sprite.hpp"
#include "engine/point.hpp"

namespace devilution {

struct CMonster;
struct Missile;
struct Monster;
struct Player;
enum class MissileID : int8_t;
enum class DamageType : uint8_t;

enum class FalloutDeathKind : uint8_t {
	Regular,
	Critical, // A lethal critical hit of a bullet: big hole, riddled, chunks.
	Laser,
	Plasma,
	Fire,
	Electric,
	Explosion,
};
inline constexpr size_t FalloutDeathKindCount = 7;
std::string_view FalloutDeathKindName(FalloutDeathKind kind);

/** @brief Percent chance of a critical hit for the player's shots (0 without the mod). */
int FalloutCriticalChance(const Player &player);

/** @brief Rolls a critical hit by FalloutCriticalChance. */
bool FalloutRollCritical(const Player &player);

/** @brief When the hero fires (DoRangeAttack): rolls the shot's critical hit and notes the gun's damage type, both in the bullet. */
void FalloutArmShot(Missile &missile, const Player &player, int damagePercent);

/** @brief The hands' damage range a bullet took along when fired (FalloutArmShot); false for older bullets or the mod off. */
bool FalloutShotDamage(const Missile &missile, int &minDamage, int &maxDamage);

/**
 * @brief For MonsterMHit: adds the damage bonuses the bullet took along to the rolled damage, as Diablo adds the hands'
 * ones, and gives its triple demon damage; false (nothing changed) for a bullet without them or with the mod off.
 */
bool FalloutShotBonuses(const Missile *missile, int &dam, bool &tripleDemon);

/** @brief Whether a bullet carries a critical hit (FalloutArmShot). */
bool FalloutShotIsCritical(const Missile &missile);

/** @brief Fallout's message for a critical hit, shown in the info box for a while (the local hero's hits only). */
void FalloutReportCritical(const Monster &monster, int damage, bool killed);

/** @brief Scope of one hit in several parts (ProcessElementalArrow: bullet, then element): their critical messages add up. */
class FalloutOneHit {
public:
	FalloutOneHit();
	~FalloutOneHit();
	FalloutOneHit(const FalloutOneHit &) = delete;
	FalloutOneHit &operator=(const FalloutOneHit &) = delete;
};

/** @brief The combat message to show in the info box now, if any. */
std::optional<std::string_view> FalloutCombatMessage();

/** @brief The death a killing blow by this missile shows (missile null: not a missile). */
FalloutDeathKind FalloutKillKind(const Missile *missile, MissileID type, DamageType damageType, bool critical, const Player &player);

/** @brief Kills inside its scope show this kind of death (MonsterDeath asks FalloutPickDeath). */
class FalloutDeathCause {
public:
	explicit FalloutDeathCause(FalloutDeathKind kind);
	~FalloutDeathCause();
	FalloutDeathCause(const FalloutDeathCause &) = delete;
	FalloutDeathCause &operator=(const FalloutDeathCause &) = delete;

private:
	FalloutDeathKind previous_;
};

/**
 * @brief When a monster starts dying (MonsterDeath): picks its death by the current cause and loads its files.
 * @return true when it played the special death's own sound (then not the regular one).
 */
bool FalloutPickDeath(Monster &monster);

/** @brief After the death animation was set up: shows the picked special death instead. */
void FalloutDeathAnimation(Monster &monster);

/** @brief Rows a dying monster's special death is drawn lower (its frames grew below the feet), 0 otherwise (Monster::getRenderingOffset). */
int FalloutDeathShift(const Monster &monster);

/** @brief Whether a monster type has its own death of this kind (else it dies its regular death). */
bool FalloutHasDeath(const CMonster &type, FalloutDeathKind kind);

/** @brief The kind of death a monster is dying (Regular when none special). */
FalloutDeathKind FalloutMonsterDeathKind(const Monster &monster);

/** @brief Notes the corpse a monster just left (after AddCorpse at the end of its death). */
void FalloutCorpseAdded(const Monster &monster);

/** @brief A corpse was placed by other means (AddCorpse): it is a regular one. */
void FalloutCorpseCleared(Point tile);

/** @brief The kind of corpse on a tile (tests). */
FalloutDeathKind FalloutCorpseKind(Point tile);

struct FalloutCorpsePicture {
	ClxSprite sprite;
	int below; // Rows below the feet: drawn that much lower (its width centers it, as any sprite).
};

/** @brief The picture of a special corpse on a tile (dCorpse value bDead), none for a regular one. */
std::optional<FalloutCorpsePicture> FalloutCorpseSprite(Point tile, int8_t corpse);

/** @brief A new level is being set up (InitGlobals): no special corpse, no death, the files of the level before are freed. */
void FalloutClearDeaths();

/** @brief Forgets every special corpse and death (before a level's data is read: a level without them has none). */
void FalloutForgetDeaths();

/** @brief The mods changed (FalloutModsChanged): the death table is read again from the new mods on next use. */
void FalloutDeathsModsChanged();

/** @brief The death a trap (MonsterTrapHit) gives: the caller's cause, else its fire or lightning. */
FalloutDeathKind FalloutTrapKillKind(DamageType damageType);

/** @brief Special corpses and deaths of the current level, for saving. */
struct FalloutDeathRecords {
	struct Corpse {
		uint8_t x;
		uint8_t y;
		uint8_t kind;
		uint8_t type; // LevelMonsterTypes index of the dead monster, 0xFF: unknown (version 1), found by its corpse slot.
	};
	struct Dying {
		uint16_t monster;
		uint8_t kind;
	};
	std::vector<Corpse> corpses;
	std::vector<Dying> dying;
};
FalloutDeathRecords FalloutSavedDeaths();

/** @brief Restores saved special corpses and deaths; with animate, a monster still dying continues in its special death. */
void FalloutRestoreDeaths(const FalloutDeathRecords &records, bool animate);

} // namespace devilution
