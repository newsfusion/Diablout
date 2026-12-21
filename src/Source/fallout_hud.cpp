/**
 * @file fallout_hud.cpp
 *
 * Fallout 2 mod, phase 8: drum magazine, reserve, Geiger dial, left button column, skill cooldown, the character
 * screen's ammo field (fallout_hud.hpp). Pieces and places: tools/fallout/hud.py.
 */
#include "fallout_hud.hpp"
#include "fallout_skills.hpp"
#include "fallout_gear.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <unordered_map>

#include "control/control.hpp"
#include "control/control_panel.hpp"
#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "engine/clx_sprite.hpp"
#include "engine/light_tables.hpp"
#include "engine/load_clx.hpp"
#include "engine/render/clx_render.hpp"
#include "engine/render/primitive_render.hpp"
#include "fallout_ammo.hpp"
#include "fallout_mod.hpp"
#include "fallout_rads.hpp"
#include "items.h"
#include "player.h"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"

namespace devilution {

namespace {

/** A row of hud.tsv: a place (panel coordinates) and the pieces drawn there. */
struct Place {
	Rectangle rect;
	int frame = -1;
	int count = 0;
};

struct Hud {
	bool loaded = false;
	std::unordered_map<std::string, Place> places;
	OptionalOwnedClxSpriteList pieces;
	OptionalOwnedClxSpriteList pouches;
};

Hud Data;
Rectangle DiabloButtons[8];
bool DiabloButtonsKept = false;
std::optional<FalloutCooldown> ForcedCooldown;

constexpr int Chambers = 12;
constexpr std::string_view Glyphs = "0123456789-?/";
// Glyph colors in hud.py GLYPH_COLORS order.
enum class Ink : uint8_t {
	Bright,
	Green,
	Yellow,
	Red,
	Outline,
};
constexpr uint8_t BarColor = 145;       // Yellow (hud.py, as the RELOAD lamp's digits).
constexpr int CooldownLight = 3;        // Light table that darkens the skill icon where the cooldown still runs.

const Place *Find(std::string_view key)
{
	const auto found = Data.places.find(std::string(key));
	return found != Data.places.end() ? &found->second : nullptr;
}

ClxSprite Piece(int frame)
{
	return (*Data.pieces)[frame];
}

/** The glyph sprite of a character in an ink, or nothing. */
std::optional<ClxSprite> Glyph(Ink ink, char ch)
{
	const Place *glyphs = Find("glyphs");
	const size_t at = Glyphs.find(ch);
	if (glyphs == nullptr || at == std::string_view::npos)
		return std::nullopt;
	const int frame = glyphs->frame + static_cast<int>(ink) * static_cast<int>(Glyphs.size()) + static_cast<int>(at);
	if (frame >= glyphs->frame + glyphs->count || frame >= static_cast<int>(Data.pieces->numSprites()))
		return std::nullopt;
	return Piece(frame);
}

/** Text in hud.clx's glyphs, centered on `center` x, its top at `top` (screen). */
void DrawGlyphs(const Surface &out, std::string_view text, Ink ink, int centerX, int top, bool outline = false)
{
	const Place *glyphs = Find("glyphs");
	if (glyphs == nullptr)
		return;
	const int gap = glyphs->rect.position.x; // hud.tsv: the font's gap in x (2x).
	int width = -gap;
	for (const char ch : text) {
		if (const std::optional<ClxSprite> glyph = Glyph(ink, ch))
			width += glyph->width() + gap;
	}
	int x = centerX - width / 2;
	for (const char ch : text) {
		const std::optional<ClxSprite> glyph = Glyph(ink, ch);
		if (!glyph)
			continue;
		if (outline) {
			if (const std::optional<ClxSprite> dark = Glyph(Ink::Outline, ch)) {
				for (const Displacement d : { Displacement { -1, 0 }, Displacement { 1, 0 }, Displacement { 0, -1 }, Displacement { 0, 1 }, Displacement { 1, 1 } })
					RenderClxSprite(out, *dark, Point { x, top } + d);
			}
		}
		RenderClxSprite(out, *glyph, { x, top });
		x += glyph->width() + gap;
	}
}

/** What the HUD shows of the local hero, in the units it is drawn in. */
struct State {
	bool gun = false;
	int magazine = 0;    // Shots left.
	int chambers = 0;    // Chambers full.
	int filling = 0;     // Chambers filling (reload).
	bool reloading = false;
	int barWidth = 0;
	int reserve = 0;
	bool locked = false;
	Ink hubInk = Ink::Bright;
	Ink reserveInk = Ink::Green;
	int dialStep = 0;
	int supply = -1;
	bool cell = false;
	int cooldownSeconds = 0;
	int cooldownStep = 0; // Sixtieths of the circle left.

	bool operator==(const State &) const = default;
};

State Current(const Player &player)
{
	State state;
	const Item *gun = FalloutHandGun(player);
	const int perShot = gun != nullptr ? FalloutRoundsPerShot(*gun) : 1;
	if (player._pRSplType == SpellType::Scroll && FalloutThrowable(player._pRSpell))
		state.supply = FalloutThrowCount(player, player._pRSpell);
	else if (FalloutLearnedChannel(player._pRSplType) && FalloutEnergyCost(player._pRSpell) > 0) {
		state.supply = player.falloutEnergy;
		state.cell = true;
	}
	state.reserve = player.falloutAmmo;
	state.locked = FalloutAmmoLocked();
	if (gun != nullptr) {
		state.gun = true;
		const int size = FalloutMagazineSize(*gun);
		const int perChamber = std::max(1, (size + Chambers - 1) / Chambers); // A chamber stands for this many shots.
		state.magazine = FalloutMagazine(*gun);
		state.chambers = std::min(Chambers, (state.magazine + perChamber - 1) / perChamber);
		if (FalloutReloadingGun(*gun) && FalloutReloadTotal() > 0) {
			state.reloading = true;
			const int done = std::min(FalloutReloadDone(), FalloutReloadTotal());
			const int shots = std::min(size, state.magazine + player.falloutAmmo / perShot); // What the magazine will hold.
			const int target = std::min(Chambers, (shots + perChamber - 1) / perChamber);
			state.filling = std::clamp(target * done / FalloutReloadTotal(), state.chambers, target);
			if (const Place *bar = Find("bar"))
				state.barWidth = bar->rect.size.width * done / FalloutReloadTotal();
		}
		if (state.magazine == 0)
			state.hubInk = (state.locked || player.falloutAmmo < perShot) ? Ink::Red : Ink::Yellow;
	}
	if (state.locked || player.falloutAmmo < perShot)
		state.reserveInk = Ink::Red;
	else if (player.falloutAmmo <= FalloutAmmoLow())
		state.reserveInk = Ink::Yellow;
	state.dialStep = std::clamp(FalloutRads(player), 0, FalloutMaxRads) / 10;
	if (const std::optional<FalloutCooldown> cooldown = FalloutSkillCooldown(player); cooldown && cooldown->total > 0 && cooldown->remaining > 0) {
		constexpr int TicksPerSecond = 20;
		state.cooldownSeconds = (cooldown->remaining + TicksPerSecond - 1) / TicksPerSecond;
		state.cooldownStep = std::clamp((cooldown->remaining * 60 + cooldown->total - 1) / cooldown->total, 1, 60);
	}
	return state;
}

State LastDrawn;
bool LastDrawnValid = false;

/** The drum (chambers and hub digits) on `out`, which is clipped to the part to draw (above or on the panel). */
void DrawDrum(const Surface &out, Point panel, const State &state)
{
	for (int i = 0; i < Chambers; i++) {
		const bool full = i < state.chambers;
		const bool filling = !full && i < state.filling;
		if (!full && !filling)
			continue;
		const Place *place = Find(StrCat(full ? "chamber" : "ghost", i));
		if (place == nullptr || place->frame < 0)
			continue;
		RenderClxSprite(out, Piece(place->frame), panel + Displacement { place->rect.position.x, place->rect.position.y });
	}
	if (const Place *hub = Find("hub")) {
		const std::string text = state.gun ? StrCat(state.magazine) : std::string("--");
		DrawGlyphs(out, text, state.hubInk, panel.x + hub->rect.position.x, panel.y + hub->rect.position.y);
	}
}

bool Usable()
{
	return Data.loaded && Data.pieces && IsFalloutModActive() && MyPlayer != nullptr;
}

} // namespace

void FalloutHudLoad(Rectangle (&buttons)[8])
{
	if (!DiabloButtonsKept) {
		std::copy(std::begin(buttons), std::end(buttons), std::begin(DiabloButtons));
		DiabloButtonsKept = true;
	}
	std::copy(std::begin(DiabloButtons), std::end(DiabloButtons), std::begin(buttons));
	Data = {};
	if (!IsFalloutModActive())
		return;
	constexpr std::string_view Filename = "txtdata\\fallout\\hud.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogError("Fallout HUD: no {}, the main panel keeps Diablo's layout", Filename);
		return;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string key;
		Place place;
		reader.readString("key", key);
		reader.readInt("x", place.rect.position.x);
		reader.readInt("y", place.rect.position.y);
		reader.readInt("w", place.rect.size.width);
		reader.readInt("h", place.rect.size.height);
		reader.readInt("frame", place.frame);
		reader.readInt("count", place.count);
		Data.places[key] = place;
	}
	Data.pieces = LoadOptionalClx("data\\fallout\\hud.clx");
	Data.pouches = LoadOptionalClx("data\\fallout\\pouches.clx");
	if (!Data.pieces || Find("dial") == nullptr || Find("glyphs") == nullptr) {
		LogError("Fallout HUD: data\\fallout\\hud.clx or its places missing, the main panel keeps Diablo's layout");
		Data = {};
		return;
	}
	int largest = 0;
	for (const auto &[key, place] : Data.places)
		largest = std::max(largest, place.frame + place.count);
	if (largest > static_cast<int>(Data.pieces->numSprites())) {
		LogError("Fallout HUD: hud.tsv names {} pieces, hud.clx has {}", largest, Data.pieces->numSprites());
		Data = {};
		return;
	}
	for (int id = 0; id < 6; id++) {
		if (const Place *button = Find(StrCat("button", id)))
			buttons[id] = button->rect;
	}
	Data.loaded = true;
	LastDrawnValid = false;
	LogVerbose("Fallout HUD: {} places, {} pieces", Data.places.size(), Data.pieces->numSprites());
}

void FalloutHudFree()
{
	Data = {};
}

bool FalloutHudActive()
{
	return Usable();
}

int FalloutButtonPressedOffset()
{
	return Usable() ? 1 : 0;
}

bool FalloutHudDrawAbovePanel(const Surface &out)
{
	if (!Usable())
		return false;
	const Place *drum = Find("drum");
	if (drum == nullptr)
		return true;
	const Point panel = GetMainPanel().position;
	// The ring's rows above the panel line from the panel picture (BottomBuffer rows 0-15), as the flask domes are drawn.
	const int rows = std::min(PanelPaddingHeight, -drum->rect.position.y);
	if (rows <= 0)
		return true;
	const Surface above = out.subregion(0, 0, out.w(), std::max(0, panel.y));
	const Rectangle source { { drum->rect.position.x, PanelPaddingHeight - rows }, { drum->rect.size.width, rows } };
	above.BlitFromSkipColorIndexZero(*BottomBuffer, MakeSdlRect(source), panel + Displacement { source.position.x, -rows });
	DrawDrum(above, panel, Current(*MyPlayer));
	return true;
}

bool FalloutHudDrawPanel(const Surface &out)
{
	if (!Usable())
		return false;
	const Player &player = *MyPlayer;
	const State state = Current(player);
	const Point panel = GetMainPanel().position;
	const Surface onPanel = out.subregion(0, panel.y, out.w(), out.h() - panel.y);
	const Point local { panel.x, 0 };
	// The still picture under everything that changes (the panel may not have been drawn this frame).
	for (const std::string_view key : { "drum", "reservebox", "geiger" }) {
		const Place *place = Find(key);
		if (place == nullptr)
			continue;
		Rectangle rect = place->rect;
		if (key == "reservebox") // The label's place (AMMO or RELOAD) too.
			rect = { { rect.position.x - 8, rect.position.y - 22 }, { rect.size.width + 16, rect.size.height + 24 } };
		const int top = std::max(0, rect.position.y);
		const int bottom = std::min(GetMainPanel().size.height, rect.position.y + rect.size.height);
		if (bottom <= top)
			continue;
		DrawPanelBox(out, MakeSdlRect(rect.position.x, top + PanelPaddingHeight, rect.size.width, bottom - top), panel + Displacement { rect.position.x, top });
	}
	DrawDrum(onPanel, local, state);
	if (state.reloading) {
		if (const Place *reload = Find("reload"); reload != nullptr && reload->frame >= 0)
			RenderClxSprite(onPanel, Piece(reload->frame), local + Displacement { reload->rect.position.x, reload->rect.position.y });
		if (const Place *bar = Find("bar"); bar != nullptr && state.barWidth > 0)
			FillRect(onPanel, local.x + bar->rect.position.x, bar->rect.position.y, state.barWidth, bar->rect.size.height, BarColor);
	}
	if (const Place *reserve = Find("reserve")) {
		const std::string text = state.locked ? std::string("??") : StrCat(state.reserve);
		DrawGlyphs(onPanel, text, state.reserveInk, local.x + reserve->rect.position.x, reserve->rect.position.y);
	}
	if (const Place *dial = Find("dial")) {
		const int frame = dial->frame + std::clamp(state.dialStep, 0, dial->count - 1);
		RenderClxSprite(onPanel, Piece(frame), local + Displacement { dial->rect.position.x, dial->rect.position.y });
	}
	return true;
}

void FalloutHudDrawCooldown(const Surface &out)
{
	if (!Usable())
		return;
	const State state = Current(*MyPlayer);
	Rectangle icon = SpellButtonRect;
	SetPanelObjectPosition(UiPanels::Main, icon);
	if (state.supply >= 0) {
		const int bottom = icon.position.y + icon.size.height;
		DrawGlyphs(out, StrCat(state.supply), Ink::Bright, icon.position.x + icon.size.width / 2, bottom - 18, true);
		if (state.cell && state.supply > 0)
			FillRect(out, icon.position.x, bottom - 3, std::max(1, icon.size.width * state.supply / 120), 3, BarColor);
	}
	if (state.cooldownStep <= 0)
		return;
	// The share still to run: a dark sector clockwise from the top.
	const float share = state.cooldownStep / 60.0F;
	const float cx = icon.position.x + icon.size.width / 2.0F;
	const float cy = icon.position.y + icon.size.height / 2.0F;
	const uint8_t *dark = LightTables[CooldownLight].data();
	for (int y = 0; y < icon.size.height; y++) {
		for (int x = 0; x < icon.size.width; x++) {
			const Point at = icon.position + Displacement { x, y };
			if (!out.InBounds(at))
				continue;
			const float dx = at.x + 0.5F - cx;
			const float dy = at.y + 0.5F - cy;
			float angle = std::atan2(dx, -dy); // 0 at the top, clockwise.
			if (angle < 0)
				angle += 2 * 3.14159265F;
			if (angle / (2 * 3.14159265F) < share)
				out[at] = dark[out[at]];
		}
	}
	DrawGlyphs(out, StrCat(state.cooldownSeconds), Ink::Bright, static_cast<int>(cx), static_cast<int>(cy) - 10, /*outline=*/true);
}

bool FalloutHudChanged()
{
	if (!Usable())
		return false;
	const State state = Current(*MyPlayer);
	if (LastDrawnValid && state == LastDrawn)
		return false;
	LastDrawn = state;
	LastDrawnValid = true;
	return true;
}

Rectangle FalloutHudBlitRect()
{
	if (!Usable())
		return {};
	return { GetMainPanel().position + Displacement { 456, 0 }, { GetMainPanel().size.width - 456, GetMainPanel().size.height } };
}

Rectangle FalloutHudButtonsBlitRect()
{
	if (!Usable())
		return {};
	return { GetMainPanel().position + Displacement { 7, 1 }, { 76, GetMainPanel().size.height - 1 } };
}

bool FalloutHudPanelInfo(Point mouse)
{
	if (!Usable())
		return false;
	const Player &player = *MyPlayer;
	const Point panel = GetMainPanel().position;
	const auto over = [&](std::string_view key) {
		const Place *place = Find(key);
		return place != nullptr && Rectangle { panel + Displacement { place->rect.position.x, place->rect.position.y }, place->rect.size }.contains(mouse);
	};
	if (over("geiger")) {
		InfoString = StrCat(FalloutRads(player), " rads");
		return true;
	}
	if (over("drum") || over("reservebox")) {
		const Item *gun = FalloutHandGun(player);
		InfoString = gun != nullptr ? StrCat(gun->getName(), ": ", FalloutMagazine(*gun), "/", FalloutMagazineSize(*gun)) : std::string("--");
		AddInfoBoxString(StrCat(FalloutAmmoLabel(), " ", FalloutAmmoLocked() ? std::string("??") : StrCat(player.falloutAmmo), "/", FalloutAmmoCapacity(player)));
		return true;
	}
	return false;
}

std::optional<FalloutCooldown> FalloutSkillCooldown(const Player &player)
{
	if (&player != MyPlayer || !IsFalloutModActive())
		return std::nullopt;
	if (ForcedCooldown && ForcedCooldown->total > 0)
		return ForcedCooldown;
	if (FalloutLearnedChannel(player._pRSplType)) {
		const auto rest = FalloutAbilityRest(player, player._pRSpell);
		if (rest.remaining > 0)
			return rest;
	}
	return std::nullopt;
}

void FalloutForceSkillCooldown(int remaining, int total)
{
	if (total <= 0)
		ForcedCooldown = std::nullopt;
	else
		ForcedCooldown = FalloutCooldown { remaining, total };
}

std::optional<FalloutCharAmmoLayout> FalloutCharAmmo()
{
	if (!Usable())
		return std::nullopt;
	const Place *caps = Find("capsfield");
	const Place *ammo = Find("ammofield");
	const Place *pouch = Find("pouch");
	const Place *capsLabel = Find("capslabel");
	const Place *ammoLabel = Find("ammolabel");
	if (caps == nullptr || ammo == nullptr || pouch == nullptr || capsLabel == nullptr || ammoLabel == nullptr)
		return std::nullopt;
	return FalloutCharAmmoLayout {
		caps->rect.position, caps->rect.size.width, capsLabel->rect.position, capsLabel->rect.size.width,
		ammo->rect.position, ammo->rect.size.width, ammoLabel->rect.position, ammoLabel->rect.size.width,
		pouch->rect.position
	};
}

std::string FalloutCharAmmoText(const Player &player, bool &warn)
{
	const bool locked = FalloutAmmoLocked();
	warn = locked || player.falloutAmmo <= 0;
	return StrCat(locked ? std::string("??") : StrCat(player.falloutAmmo), "/", FalloutAmmoCapacity(player));
}

void FalloutDrawPouch(const Surface &out, Point panel, const Player &player)
{
	const std::optional<FalloutCharAmmoLayout> layout = FalloutCharAmmo();
	if (!layout || !Data.pouches || player.falloutAmmoTier <= 0 || player.falloutAmmoTier > static_cast<int>(Data.pouches->numSprites()))
		return;
	const ClxSprite picture = (*Data.pouches)[player.falloutAmmoTier - 1];
	// Bottom aligned on the label's row (the pictures differ in height).
	RenderClxSprite(out, picture, panel + Displacement { layout->pouch.x, layout->pouch.y + 16 - picture.height() });
}

std::string FalloutCharAmmoHint(Point mouse)
{
	const std::optional<FalloutCharAmmoLayout> layout = FalloutCharAmmo();
	if (!layout || !CharFlag || MyPlayer == nullptr)
		return {};
	const Point panel = GetPanelPosition(UiPanels::Character, { 0, 0 });
	const Rectangle field { panel + Displacement { layout->ammoField.x, layout->ammoField.y }, { layout->ammoLength, 24 } };
	const Rectangle label { panel + Displacement { layout->pouch.x, layout->pouch.y - 4 }, { layout->ammoField.x + layout->ammoLength - layout->pouch.x, 22 } };
	if (!field.contains(mouse) && !label.contains(mouse))
		return {};
	const Player &player = *MyPlayer;
	return StrCat(FalloutPouchName(player.falloutAmmoTier), ": ", FalloutAmmoCapacity(player), " rounds");
}

} // namespace devilution
