/**
 * @file fallout_menu.hpp
 *
 * Menus in Fallout's look, with the mod only: the front end (main menu, settings, hero creation and selection, load
 * dialog) and the in-game game menu draw their text in Fallout's fonts (`fonts\fallout\menu\<size>-00.clx`,
 * tools/fallout/menus.py) in Pip-Boy green inside a FalloutDialogText of style Menu, the selected entry bright instead
 * of between Diablo's pentagrams, with Fallout's button clicks. Also the level-up button (black plus on green) and Fallout's level-up sound. Without the mod all of this does nothing.
 */
#pragma once

#include <cstdint>
#include <string>

#include "engine/point.hpp"
#include "engine/rectangle.hpp"
#include "engine/render/text_render.hpp"
#include "engine/surface.hpp"

namespace devilution {

struct Player;

/**
 * @brief Paints the menu text colors into a front-end palette just loaded (logical_palette). The front end's palettes
 * come with each background and have no green; the slots taken (1-6, 8, 9) are unused by all of Diablo's menu art, so
 * this happens also without the mod (the mod can be switched on in Settings while a menu shows).
 */
void FalloutMenuPalette();

/**
 * @brief Color table of menu text (FalloutDialogColors with style Menu): entries green, the selected one (`highlight`)
 * bright, titles (Diablo's silver) pale green, disabled ones dark; in the slots of FalloutMenuPalette while a menu
 * palette is loaded, else (levels) in the automap's greens. The sheets' core ink (192) and worn edge (200) take a bright and a darker shade.
 */
const uint8_t *FalloutMenuColors(text_color color, bool highlight);

/** @brief While one exists, menu text is drawn black: the shadow under a disabled game menu entry. */
class FalloutMenuShadow {
public:
	FalloutMenuShadow();
	~FalloutMenuShadow();
	FalloutMenuShadow(const FalloutMenuShadow &) = delete;
	FalloutMenuShadow &operator=(const FalloutMenuShadow &) = delete;
};

enum class FalloutMenuSoundId : uint8_t {
	Select, // Confirming an entry: the main menu's click (MenuSelect, Fallout's in the mod), also in the game menu.
	Back,   // Leaving a menu: Fallout's button release.
	LevelUp,
};

/** @return The effects.tsv row of a menu sound, -1 without the mod (or without the row: then Diablo's click stays). */
int FalloutMenuSound(FalloutMenuSoundId id);

/** @brief Plays a menu sound. @return false when there is none: the caller plays Diablo's. */
bool FalloutPlayMenuSound(FalloutMenuSoundId id);

/** @brief Fallout's level-up fanfare when the local hero gains a level. */
void FalloutLevelUpSound(const Player &player);

/** @brief The menu colors and their slots, for the test log. */
std::string FalloutMenuColorsText();

/** Draw the green plus at Diablo's button position. Return false to use the original art. */
bool FalloutDrawLevelButton(const Surface &out, Point position, bool pressed);

/** @return true while FALLOUT_MENU_TEST=1 drives the menus (fallout_menu_test.cpp). */
bool FalloutMenuTestActive();

/** @brief One front-end frame of the menu test (end of UiPollAndRender): screenshots and key presses. */
void FalloutMenuTestFrame();

/** @brief One game tick of the menu test: game menu, saving, a level up. */
void FalloutMenuTestTick();

} // namespace devilution
