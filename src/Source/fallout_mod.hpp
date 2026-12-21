/**
 * @file fallout_mod.hpp
 *
 * Engine side of the Fallout 2 mod: prerendered town tiles, flask dome, gold -> caps texts, start level
 * (FALLOUT_START_LEVEL, for tests; new games start in town as in Diablo), autotest.
 * The assets themselves come from userdata/mods/fallout (tools/fallout/convert.py).
 */
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "DiabloUI/diabloui.h"
#include "engine/point.hpp"
#include "engine/surface.hpp"
#include "fallout_interiors.hpp"
#include "interfac.h"
#include "player.h"
#include "sound_effect_enums.h"

namespace devilution {

struct Missile;
struct Monster;
struct Object;

/** @brief With FALLOUT_START_LEVEL=n in the environment, a new game starts on dungeon level n. */
void FalloutApplyStartLevel();

bool IsFalloutModActive();
void FalloutFloorDetails(const Surface &out, Point tile, Point screen, int light);
void FalloutDrawFurniture(const Surface &out, Point tile, Point screen, int light);

/** @brief The active mods changed (LuaReloadActiveMods): IsFalloutModActive looks again at once. */
void FalloutModsChanged();

// Older campaigns must regenerate the same levelType indices stored in their saves.
extern bool FalloutGangCampaign;
extern bool FalloutMineCampaign;
extern bool FalloutTempleCampaign;
extern bool FalloutClinicCampaign;
bool FalloutHasGangRoster();
bool FalloutIsTown();

/**
 * @brief Colors of the automap lines: Pip-Boy greens (dim for walls, bright for doors) with the mod on, else Diablo's.
 * Diablo's stable colors (128-255) have no green, so the mod takes two of them, 128 and 136 (the first step of the
 * light blue and red ramps: the light tables never darken a color onto the first step of its ramp, and the converter
 * keeps them out of all mod art, `convert.RESERVED`); FalloutAutomapPalette paints them green.
 */
uint8_t FalloutAutomapColor(bool bright, uint8_t diabloColor);

/** @brief With the mod on, makes the automap's two palette slots green in a level palette just loaded (LoadPaletteAndInitBlending). */
void FalloutAutomapPalette();

/** @brief The flask domes above the panel line are drawn 88 px wide (the mod's flasks have a steel ring), not Diablo's 62. */
bool FalloutFullFlaskDome();

/** @brief Draws the prerendered town ground or upright column of a tile. @return false when the tileset should draw it. */
bool FalloutDrawTownTile(const Surface &out, Point tilePosition, Point targetBufferPosition, bool ground);

/** @return true while the game is driven by the autotest (FALLOUT_AUTOTEST=1). */
bool FalloutAutotestActive();

/**
 * @brief Creates the hero of the autotest and fills in the save number. With FALLOUT_AUTOTEST_SAVES=old it creates none
 * and picks the existing save of slot FALLOUT_AUTOTEST_SAVES_SLOT (default 0) instead (fallout_saves_test.cpp).
 * @return Whether that save is to be loaded as the menu's "Load Game" does (else a new game starts).
 */
bool FalloutAutotestCreateHero(uint32_t &saveNumber);

/** @brief With FALLOUT_AUTOTEST_PROPS=n, also loads the object files of prop group n, so they can be shown on any level. */
void FalloutAutotestObjectFiles(uint16_t filesWidths[]);

/** @brief Runs one game tick of the autotest. */
void FalloutAutotestTick();
void FalloutStoryTestTick();

/**
 * @brief With FALLOUT_TEST_KIT=1 (play.sh --kit), a new hero (level 1, no experience) gets every Fallout gun, in the
 * inventory or on the ground beside him, and the strength and dexterity to use them, to try the guns by hand.
 */
void FalloutTestKitTick();

/**
 * @brief The letter of the hero's sprite files for a weapon graphic (WepChar). A Fallout gun in hand picks the set its
 * Fallout animation code asks for (pistol 'b', rifle 'r', big gun 'g'; txtdata/fallout/guns.tsv), all other weapons Diablo's.
 * Only the Warrior has these sets. With remember (LoadPlrGFX), notes the gun set the player's sprites are loaded with, for FalloutGunSpritesStale.
 */
char FalloutWeaponChar(const Player &player, PlayerWeaponGraphic graphic, bool remember = true);

/** @brief Number of Fallout guns appended to the item table (including models after the ammo pouches). */
int FalloutGunCount();

/** @brief Whether the player's sprites were loaded for another gun set than the one in hand now (same Diablo weapon graphic: all guns are bows). */
bool FalloutGunSpritesStale(const Player &player);

/** @brief Plays the shot of the Fallout gun in hand. @return false when there is none: the bow sound should play. */
bool FalloutPlayShot(const Player &player);

/**
 * @brief Keeps the gun up while the attack button is held: after the first shot has raised it, the hero shows the attack's
 * last frame (aimed) between shots and in place of the raise of the next shot, until the button is let go. Only the look
 * changes, not the timing of shots. Local Warrior with a Fallout gun set only (txtdata/fallout/gunsets.tsv).
 * @return The frame to draw instead of the player's own, or none.
 */
std::optional<ClxSprite> FalloutAimedSprite(const Player &player);

/** @brief Updates once per game tick whether the local hero's gun is up (FalloutAimedSprite). */
void FalloutGunAimTick();

/**
 * @brief The Fallout hero has no voice: with the mod on, a line the local hero says (by its sound, after Diablo picked
 * the class's sound for it) shows as a message in the middle of the screen, if txtdata/fallout/herolines.tsv lists
 * it (tools/fallout/voices.py; the sound file itself is Fallout's button click).
 */
void FalloutHeroLine(const Player &player, SfxID sfx);

/** @brief Notes the speaker of a delayed line (Player::Say with a delay keeps only the sound): only the local hero's shows. */
void FalloutHeroLineLater(const Player &player, SfxID sfx);

/** @brief Shows the delayed line noted by FalloutHeroLineLater, when its sound plays. */
void FalloutHeroLineDue(SfxID sfx);

/** @brief Short captions for encounters that use sound without a scrolling dialog. */
void FalloutBossLine(SfxID sfx);

/**
 * @brief Until called again with an empty text, the local hero's next line shows this message instead of its own
 * (a line Diablo says in many places, such as ICantDoThat, can then tell the actual reason).
 */
void FalloutHeroLineInstead(std::string_view text);

/** @brief Fallout's damage type of the gun in hand (txtdata/fallout/guns.tsv: normal, laser, plasma ...), empty for other weapons. */
std::string_view FalloutGunDamageType(const Player &player);

/** @brief Gives a player's bullet the tracer of the gun in hand (laser beam, plasma bolt); others keep the yellow one. */
void FalloutGunTracer(Missile &missile, const Player &player);

/** @brief Whether a click on this object shoots at it: an intact explosive barrel, two or more tiles away in a free line, and a gun in hand. */
bool FalloutAimsAtBarrel(const Player &player, const Object &object);

/** @brief Lets a hero's bullet set off an explosive barrel (Diablo's arrows fly through). @return true when the bullet ends there. */
bool FalloutShotHitsBarrel(Missile &missile, Point position);

/** @brief An exploding barrel harms monsters as much as the hero, more on deeper levels, and whoever set it off gets the experience. */
void FalloutBarrelBlast(const Player &player, Monster &monster, int &minDamage, int &maxDamage);

} // namespace devilution
