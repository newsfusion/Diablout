/**
 * @file fallout_looks.hpp
 *
 * Fallout mod: the Warrior's body armor changes his look to Fallout 2's selected male or female hero in that armor (tools/fallout/looks.py).
 * Each look is a sprite set under its own letter where Diablo has its armor letter (plrgfx\warrior\w<look><weapon>\);
 * txtdata\fallout\armorlooks.tsv says which item picture (ICURS) wears which look. No armor, armor the hero cannot use and
 * armor not in the table: the jumpsuit, letter 'l'. The look follows equipment; falloutHeroModel independently preserves the hero model.
 */
#pragma once

#include <optional>

#include "engine/clx_sprite.hpp"
#include "engine/point.hpp"
#include "engine/size.hpp"
#include "sound_effect_enums.h"

namespace devilution {

struct Player;
SfxID FalloutHeroSound(const Player &player, SfxID original, bool randomize = false);

/**
 * @brief The armor letter of the player's sprite path. With the mod on, a Warrior's is the look of his body armor; everyone
 * else's and without the mod it is diabloChar (ArmourChar of _pgfxnum). With remember (LoadPlrGFX), notes the letter the
 * player's sprites are loaded with, for FalloutLookSpritesStale.
 */
char FalloutArmorChar(const Player &player, char diabloChar, bool remember = true);

/** Palette variant for armor pieces sharing a Fallout model. Zero keeps its original colors. */
uint8_t FalloutArmorTint(const Player &player);
void FalloutTintArmor(ClxSpriteSheet sheet, uint8_t tint);

/**
 * @brief Whether the player's sprites were loaded for another look than the armor worn now. Two armors of one Diablo class
 * (a leather jacket and leather armor are both light armor) leave _pgfxnum alone, so CalcPlrGraphics asks this too.
 */
bool FalloutLookSpritesStale(const Player &player);

/**
 * @brief Called as a player dies (StartPlayerKill): a death that drops the equipment shows the jumpsuit, though the armor is
 * worn until it drops a moment later; one that keeps it shows the armor. Only for the death animation's setup: FalloutDeathDressed ends it. @return Whether the loaded sprites must be reloaded.
 */
bool FalloutStripForDeath(const Player &player, bool dropsEquipment);

/** @brief Ends what FalloutStripForDeath began, once the death animation is loaded (StartPlayerKill, after NewPlrAnim). */
void FalloutDeathDressed(const Player &player);

/** @brief Forgets the look a player's sprites were loaded with (ResetPlayerGFX: a reused slot, a loaded game). */
void FalloutLooksForget(const Player &player);

/**
 * @brief Rows the player's frames are drawn lower than Diablo's (Player::getRenderingOffset). The Warrior's Fallout frames
 * keep more rows below the feet than Diablo's 8 (a sledge striking the floor reaches below them): txtdata\fallout\heroframes.tsv.
 */
int FalloutHeroFeetShift(const Player &player);

/**
 * @brief Where the party panel draws a Fallout hero's portrait frame inside its inner rectangle: the head under the top edge, the
 * upper body centered (Diablo's per-class offsets assume Diablo's 96 px frames; the Fallout looks differ in size). nullopt for others.
 */
std::optional<Point> FalloutHeroPortraitPos(const Player &player, ClxSprite sprite, Size inner);

/**
 * @brief FALLOUT_AUTOTEST_ARMOR=1 (with FALLOUT_AUTOTEST=1, a dungeon level): every look in turn with each weapon set,
 * attacks, a walk and a hit, a screenshot each; the files of every look; save and load keep the look. Logs AUTOTEST armor ...
 */
bool FalloutArmorAutotestActive();
void FalloutAutotestArmor(Player &player, int tick);

} // namespace devilution
