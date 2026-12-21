/**
 * @file fallout_dialog.hpp
 *
 * Fallout's look for the dialog boxes (stores and townsfolk, quest text, messages, help, chat log, unique items):
 * Fallout's dialog font (`fonts\fallout\<size>-00.clx`, tools/fallout/fonts.py) in Pip-Boy green on black.
 * Each dialog draws (and measures, for word wrap and centering) its text inside a FalloutDialogText; without the mod
 * all of this does nothing.
 */
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "DiabloUI/ui_flags.hpp"
#include "engine/render/text_render.hpp"
#include "engine/rectangle.hpp"
#include "engine/surface.hpp"

namespace devilution {

/**
 * @brief How text inside a FalloutDialogText is colored. Dialog: green on black (Fallout's screens). Label: names on
 * the interface's metal (character panel) in Fallout's yellow headings color. Button: the lettering of the main panel's
 * buttons, pale khaki like Fallout's MAP/CHA/PIP. Menu: the front end and the game menu (fallout_menu.hpp), Fallout's
 * menu fonts (`fonts\fallout\menu\<size>-00.clx`) in green, the entry inside a FalloutMenuHighlight bright.
 */
enum class FalloutTextStyle : uint8_t {
	Dialog,
	Label,
	Button,
	Menu,
};

/** @brief While one exists (they nest, the innermost style counts), text is drawn and measured in Fallout's font. */
class FalloutDialogText {
public:
	explicit FalloutDialogText(FalloutTextStyle style = FalloutTextStyle::Dialog);
	~FalloutDialogText();
	FalloutDialogText(const FalloutDialogText &) = delete;
	FalloutDialogText &operator=(const FalloutDialogText &) = delete;

private:
	FalloutTextStyle previous_;
};

/** @brief `text` in capitals inside a FalloutDialogText (Fallout's button lettering), else unchanged. */
std::string FalloutCapitals(std::string_view text);

/** @return true inside a FalloutDialogText with the mod on. */
bool FalloutDialogTextActive();

/** @brief Whether Fallout's sheet `fonts\fallout\<size>-00.clx` lies over Diablo's for a Unicode row (Fallout's glyphs only cover row 0). */
bool FalloutDialogFont(uint16_t row);

/** @brief Inside a FalloutDialogFont: whether the menu sheets (`fonts\fallout\menu\`) are meant, style Menu. */
bool FalloutMenuFont();

/** @brief While one exists, menu text (style Menu) is the selected entry's: bright. */
class FalloutMenuHighlight {
public:
	explicit FalloutMenuHighlight(bool on = true);
	~FalloutMenuHighlight();
	FalloutMenuHighlight(const FalloutMenuHighlight &) = delete;
	FalloutMenuHighlight &operator=(const FalloutMenuHighlight &) = delete;

private:
	bool previous_;
};

/**
 * @brief The color table for dialog text of a Diablo color: plain text green (the automap's dim slot), headings and
 * unique items (white-gold, gold UI) bright green, magic blue, unusable red, the selected option yellow, as in Fallout.
 * All glyph pixels take the color (also those of Diablo's glyphs standing in for ones Fallout's font lacks).
 * @return nullptr outside dialogs.
 */
const uint8_t *FalloutDialogColors(text_color color);

/** @brief Fills a dialog's text area black instead of darkening it. @return false outside dialogs: draw Diablo's. */
bool FalloutDialogBack(const Surface &out, int x, int y, int width, int height);

/** @brief The selected store option: yellow, without Diablo's spinning pentagrams (FalloutDialogHidesSelector). */
UiFlags FalloutDialogSelected(UiFlags flags);
bool FalloutDialogHidesSelector();

/**
 * @brief The HP and MP counters under the flasks, Fallout's flip digits (`data\\fallout\\counter.clx`,
 * tools/fallout/panels.py COUNTERS): white, yellow at half, red at a quarter, as Fallout's HP counter.
 */
void FalloutDrawCounters(const Surface &out);

/** @brief Screen rectangle of a counter (0 life, 1 mana), to blit when the flask changes; empty without the mod. */
Rectangle FalloutCounterRect(int counter);

/** @brief Whether an item slot keeps its dark glass under an item of this quality (Fallout tints no slot; magic and
 * unique items keep Diablo's blue and gold). */
bool FalloutPlainSlot(int itemQuality);

/** @brief Line spacing of the scrolling quest text: Fallout's glyphs at 2x are smaller than Diablo's size 30 font. */
int FalloutQuestTextLineHeight(int diabloLineHeight);

} // namespace devilution
