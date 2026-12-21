/**
 * @file fallout_hud.hpp
 *
 * Fallout 2 mod: the main panel's
 * right half. The right flask is gone: a drum magazine sits in its chrome ring (12 chambers, the shots left in the hub),
 * the reserve below it in a box labelled AMMO (RELOAD lit and a bar while reloading), Fallout's world map dial top right
 * as the Geiger counter (its band scale turns under a fixed notch), INV and SKILLS in the left column of six buttons. A
 * cooldown on the readied skill shows as a dark clockwise sector and the seconds left (phase 9 gives skills cooldowns,
 * FalloutSkillCooldown). Character screen: Caps and Ammo (reserve/capacity) side by side, the pouch's picture beside
 * Ammo, its name as the hint.
 *
 * Data from tools/fallout/hud.py: still parts in ctrlpan\panel8.cel, the changing pieces in data\fallout\hud.clx at the
 * places of txtdata\fallout\hud.tsv, pouch pictures in data\fallout\pouches.clx. All of it only with the mod on; without
 * the mod (or without those files) Diablo's panel and layout stay as they are.
 */
#pragma once

#include <optional>
#include <string>

#include "engine/rectangle.hpp"
#include "engine/surface.hpp"

namespace devilution {

struct Player;

/** @brief InitMainPanel, first: reads hud.tsv and the pieces with the mod, sets the main panel's button layout (the
 * mod's six buttons on the left, or Diablo's). */
void FalloutHudLoad(Rectangle (&buttons)[8]);
void FalloutHudFree();

/** @brief The phase 8 panel is in use (mod on, its files loaded). */
bool FalloutHudActive();

/** @brief Rows the pressed button sprite sits below its rectangle's top. */
int FalloutButtonPressedOffset();

/** @brief In place of DrawManaFlaskUpper (every frame, DrawView): the drum's rows above the panel line. @return false
 * without the HUD. */
bool FalloutHudDrawAbovePanel(const Surface &out);

/** @brief In place of DrawManaFlaskLower (DrawAndBlit, with the mana component): drum, reserve, Geiger dial. */
bool FalloutHudDrawPanel(const Surface &out);

/** @brief After DrawSpell: the readied skill's cooldown. */
void FalloutHudDrawCooldown(const Surface &out);

/** @brief Once per drawn frame: whether anything the HUD shows changed (the mana component is redrawn then). */
bool FalloutHudChanged();

/** @brief The part of the main panel the HUD draws (DoBlitScreen with the mana component); empty without the HUD. */
Rectangle FalloutHudBlitRect();
/** @brief The left button column (DoBlitScreen with the buttons); empty without the HUD. */
Rectangle FalloutHudButtonsBlitRect();

/** @brief CheckPanelInfo: the hint over the Geiger dial or the drum. @return true when the mouse is on one. */
bool FalloutHudPanelInfo(Point mouse);

/** @brief A skill's cooldown in game ticks: left and in all. */
struct FalloutCooldown {
	int remaining = 0;
	int total = 0;
};
/** @brief The cooldown of the hero's readied skill. Empty while ready or using gear. */
std::optional<FalloutCooldown> FalloutSkillCooldown(const Player &player);
/** @brief Autotest: a cooldown shown for the readied skill (total 0: none). */
void FalloutForceSkillCooldown(int remaining, int total);

/** @brief Character screen (charpanel.cpp): the caps field and the ammo field beside it, the Ammo label, the pouch. */
struct FalloutCharAmmoLayout {
	Point capsField;
	int capsLength;
	Point capsLabel; // Left of the centered label's room.
	int capsLabelLength;
	Point ammoField;
	int ammoLength;
	Point ammoLabel;
	int ammoLabelLength;
	Point pouch; // Top left of the pouch picture.
};
std::optional<FalloutCharAmmoLayout> FalloutCharAmmo();
/** @brief The ammo field's text ("36/160", "??/160" when the save's ammo is unreadable) and whether it warns (red). */
std::string FalloutCharAmmoText(const Player &player, bool &warn);
/** @brief The pouch picture beside Ammo (DrawChr), none at the base tier. */
void FalloutDrawPouch(const Surface &out, Point panel, const Player &player);
/** @brief The hint over the ammo field or the pouch ("Small Ammo Pouch: 160 rounds"), empty elsewhere. */
std::string FalloutCharAmmoHint(Point mouse);

} // namespace devilution
