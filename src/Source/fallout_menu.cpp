#include "fallout_menu.hpp"

#include <array>
#include <string>
#include <unordered_map>

#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "effects.h"
#include "engine/clx_sprite.hpp"
#include "engine/load_clx.hpp"
#include "engine/palette.h"
#include "engine/render/clx_render.hpp"
#include "engine/render/text_render.hpp"
#include "fallout_dialog.hpp"
#include "fallout_mod.hpp"
#include "game_mode.hpp"
#include "player.h"
#include "utils/str_cat.hpp"

namespace devilution {

namespace {

/** Menu text inks: the core of each glyph and its worn edge (tools/fallout/menus.py SOFT_INK). */
struct Ink {
	uint8_t core;
	uint8_t soft;
};

enum class MenuTone : uint8_t {
	Normal,    // Entries, buttons, values.
	Highlight, // The selected entry.
	Label,     // Titles and captions (Diablo's silver).
	Dark,      // Disabled entries.
	Red,
};

/** Front-end palette slots no Diablo menu art uses, and their colors (core, soft). */
struct FrontSlot {
	MenuTone tone;
	uint8_t core, soft;
	SDL_Color coreColor, softColor;
};
constexpr std::array<FrontSlot, 4> FrontSlots { {
	{ MenuTone::Normal, 1, 2, { 40, 200, 70, 255 }, { 20, 120, 40, 255 } },      // As the automap's dim green.
	{ MenuTone::Highlight, 3, 4, { 150, 255, 140, 255 }, { 70, 190, 80, 255 } }, // As the automap's bright green.
	{ MenuTone::Label, 5, 6, { 130, 175, 120, 255 }, { 65, 100, 60, 255 } },
	{ MenuTone::Dark, 8, 9, { 45, 135, 60, 255 }, { 25, 85, 35, 255 } },  // Descriptions and disabled entries: dim, still readable.
} };

/** In game the level palettes hold only the automap's two greens (FalloutAutomapPalette). */
constexpr uint8_t GameBright = PAL8_BLUE; // 150,255,140
constexpr uint8_t GameDim = PAL8_RED;     // 40,200,70
constexpr uint8_t GameOff = PAL16_GRAY + 5; // Disabled game menu entries: mid gray.
constexpr uint8_t MenuRed = 227; // Diablo's red in every palette (front end and levels).
constexpr uint8_t FontRampFirst = 192;
constexpr uint8_t FontRampSoft = 200; // tools/fallout/menus.py SOFT_INK.
constexpr uint8_t FontRampLast = 207;

/** Whether the palette in use is a menu palette FalloutMenuPalette painted (also a DiabloUI dialog in game), not a level's. */
bool FrontPaletteLoaded()
{
	for (const FrontSlot &slot : FrontSlots) {
		const SDL_Color &c = logical_palette[slot.core];
		if (c.r != slot.coreColor.r || c.g != slot.coreColor.g || c.b != slot.coreColor.b)
			return false;
	}
	return true;
}

Ink InkOf(MenuTone tone)
{
	if (tone == MenuTone::Red)
		return { MenuRed, MenuRed };
	if (FrontPaletteLoaded()) {
		for (const FrontSlot &slot : FrontSlots) {
			if (slot.tone == tone)
				return { slot.core, slot.soft };
		}
	}
	switch (tone) {
	case MenuTone::Highlight:
		return { GameBright, GameDim };
	case MenuTone::Dark:
		return { GameOff, 0 }; // Gray, the worn edge black, over a black shadow (FalloutMenuShadow): off, but legible.
	default:
		return { GameDim, GameDim };
	}
}

MenuTone ToneOf(text_color color, bool highlight)
{
	switch (color) {
	case ColorBlack:
	case ColorUiGoldDark:
	case ColorUiSilverDark:
		return MenuTone::Dark;
	case ColorRed:
	case ColorDialogRed:
	case ColorInGameDialogRed:
		return MenuTone::Red;
	default:
		break;
	}
	if (highlight)
		return MenuTone::Highlight;
	if (color == ColorUiSilver || color == ColorWhite || color == ColorDialogWhite)
		return MenuTone::Label;
	return MenuTone::Normal;
}

/** effects.tsv rows of txtdata\fallout\menusounds.tsv (tools/fallout/menus.py SOUNDS). */
const std::unordered_map<std::string, int> &SoundRows()
{
	static std::unordered_map<std::string, int> Rows;
	static bool Loaded = false;
	if (Loaded)
		return Rows;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\menusounds.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile)
		return Rows;
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string name;
		int effect = -1;
		reader.readString("name", name);
		reader.readInt("effect", effect);
		// Another effects.tsv may have won (see GunStyles in fallout_mod.cpp).
		if (effect > static_cast<int>(SfxID::LAST) && static_cast<size_t>(effect) < GetSfxCount())
			Rows[name] = effect;
	}
	return Rows;
}

} // namespace

void FalloutMenuPalette()
{
	// Always, also without the mod: no Diablo menu art uses these slots, and the mod may be switched on in Settings.
	for (const FrontSlot &slot : FrontSlots) {
		logical_palette[slot.core] = slot.coreColor;
		logical_palette[slot.soft] = slot.softColor;
	}
}

namespace {
int ShadowDepth = 0;
} // namespace

FalloutMenuShadow::FalloutMenuShadow()
{
	ShadowDepth++;
}

FalloutMenuShadow::~FalloutMenuShadow()
{
	ShadowDepth--;
}

const uint8_t *FalloutMenuColors(text_color color, bool highlight)
{
	const Ink ink = ShadowDepth > 0 ? Ink { 0, 0 } : InkOf(ToneOf(color, highlight));
	static std::unordered_map<uint16_t, std::array<uint8_t, 256>> Tables;
	auto [it, added] = Tables.try_emplace(static_cast<uint16_t>((ink.core << 8) | ink.soft));
	if (added) {
		for (int i = 0; i < 256; i++)
			it->second[i] = static_cast<uint8_t>(i);
		// Fallout's sheets use 192 (core) and 200 (soft); Diablo's glyphs standing in for missing ones the whole ramp.
		for (int i = FontRampFirst; i <= FontRampLast; i++)
			it->second[i] = i < FontRampSoft ? ink.core : ink.soft;
	}
	return it->second.data();
}

int FalloutMenuSound(FalloutMenuSoundId id)
{
	if (!IsFalloutModActive())
		return -1;
	if (id == FalloutMenuSoundId::Select)
		return static_cast<int>(SfxID::MenuSelect);
	const auto &rows = SoundRows();
	const auto it = rows.find(id == FalloutMenuSoundId::Back ? "back" : "levelup");
	return it == rows.end() ? -1 : it->second;
}

bool FalloutPlayMenuSound(FalloutMenuSoundId id)
{
	const int row = FalloutMenuSound(id);
	if (row < 0)
		return false;
	if (gbRunGame)
		PlaySFX(static_cast<SfxID>(row));
	else
		effects_play_sound(static_cast<SfxID>(row));
	return true;
}

void FalloutLevelUpSound(const Player &player)
{
	if (&player == MyPlayer)
		FalloutPlayMenuSound(FalloutMenuSoundId::LevelUp);
}

std::string FalloutMenuColorsText()
{
	if (!IsFalloutModActive())
		return "colors diablo";
	std::string text = "colors";
	constexpr std::array<const char *, 4> Names { "normal", "highlight", "label", "dark" };
	for (size_t i = 0; i < FrontSlots.size(); i++) {
		const FrontSlot &slot = FrontSlots[i];
		StrAppend(text, " ", Names[i], "=", static_cast<int>(slot.core), "/", static_cast<int>(slot.soft), ":", static_cast<int>(slot.coreColor.r), ",", static_cast<int>(slot.coreColor.g), ",", static_cast<int>(slot.coreColor.b));
	}
	StrAppend(text, " game=normal:", static_cast<int>(GameDim), " highlight:", static_cast<int>(GameBright), "/", static_cast<int>(GameDim), " dark:", static_cast<int>(GameOff), "/0 shadow");
	return text;
}

namespace {

/** The level-up button's two frames (normal, pressed), once the mod's file is there. */
const OptionalOwnedClxSpriteList &LevelButtonSprites()
{
	static OptionalOwnedClxSpriteList Sprites;
	static bool Tried = false;
	if (!Tried && IsFalloutModActive()) {
		Tried = true;
		Sprites = LoadOptionalClx("data\\fallout\\levelup.clx");
		if (Sprites && Sprites->numSprites() < 2)
			Sprites = std::nullopt;
	}
	return Sprites;
}

} // namespace

bool FalloutDrawLevelButton(const Surface &out, Point position, bool pressed)
{
	if (!IsFalloutModActive() || !LevelButtonSprites())
		return false;
	RenderClxSprite(out, (*LevelButtonSprites())[pressed ? 1 : 0], position);
	return true;
}

} // namespace devilution
