/**
 * @file fallout_weapons.hpp
 *
 * Fallout 2 mod: two weapon sets (main and off hand each) and the quick swap between them (plan 4.3).
 *
 * The set in hand lives in Diablo's own InvBody[INVLOC_HAND_LEFT/RIGHT], so all of Diablo's rules (two-handed weapons,
 * shields, strength, durability, CalcPlrInv, the hero's sprites) apply to it unchanged. The other set waits whole in
 * Player::falloutSpareHands (complete Item records: seed, creation info, durability, charges, every field a later
 * phase may give a weapon, e.g. its magazine), Player::falloutWeaponSet says which of the two is in hand. A swap
 * exchanges the two pairs, never copies an item. The spare set is saved in its own archive member "falloutWeapons"
 * (loadsave.cpp) beside "heroitems", only while the mod is active: without the mod nothing reads or writes it, so the
 * spare set waits there untouched until the mod is on again (vanilla readers ignore the member).
 */
#pragma once

#include <string_view>

#include "engine/point.hpp"
#include "engine/surface.hpp"

namespace devilution {

struct Player;

/** @brief Whether the weapon sets work: the mod is active (and the mod-off simulation of the autotest is not). */
bool FalloutWeaponSetsEnabled();
bool FalloutSpareEditable();

/**
 * @brief The local hero asks to swap (key, gamepad, click on the inventory's set screens).
 * Refused while dead, in a store or without the mod; during an attack, a throw or a block the swap waits for its end
 * (FalloutWeaponSetTick). Returns whether it swapped or will.
 */
bool FalloutRequestWeaponSwap();

/** @brief Once per game tick: a swap that waited for an attack to end. */
void FalloutWeaponSetTick();

/**
 * @brief Hook for phase 7 (ammunition): the local hero's gun ran dry and the reserve is empty. With the option
 * "Auto Melee Switch" on and a melee weapon in the other set, swaps to it. Returns whether it swapped.
 */
bool FalloutWeaponSetOutOfAmmo(Player &player);

/** @brief The set screens over the inventory (DrawInv), the set in hand lit. */
void FalloutDrawWeaponSets(const Surface &out);

/** @brief Info box text when the mouse is over a set screen (CheckInvHLight). Returns whether it is. */
bool FalloutWeaponSetInfo(Point mouse);

/** @brief Whether the mouse is over a set screen (DrawInfoBox keeps the text then). */
bool FalloutWeaponSetHovered(Point mouse);

/** @brief A click on a set screen swaps (CheckInvItem). Returns whether the click was there. */
bool FalloutWeaponSetClick(Point mouse);

/** @brief Exchanges the hands and the spare set at once, without the checks or the sound of a request. */
void FalloutSwapWeaponSetsNow(Player &player);

/** @brief Whether a swap waits for the end of an attack (FalloutRequestWeaponSwap). */
bool FalloutWeaponSwapPending();

/** @brief Forgets a swap waiting for an attack's end (a game is loaded, a hero read). */
void FalloutForgetWeaponSwap();

/**
 * @brief Before a queued action runs (CheckNewPath): drops a queued attack of the local hero that no longer fits, a
 * shot while a sword is in hand or a blow with a gun (queued before a swap), and any attack while a swap waits.
 */
void FalloutCheckQueuedAttack(Player &player);

/**
 * @brief With the mod: whether the hero's queued action is talking to a monster (a click on a quest character). In the
 * middle of a blow (CheckNewPath) it then waits for him to stand instead of becoming the next blow.
 */
bool FalloutDialogueWaits(const Player &player);

/** @brief Whether the settings show this option or key binding (the mod's own only with the mod on). */
bool FalloutOptionShown(std::string_view key);

/** @brief Autotest: the weapon sets act as without the mod (no load, no save, no swap), the rest of the mod stays. */
void FalloutSimulateWeaponSetsModOff(bool off);

/** @brief FALLOUT_AUTOTEST_SWAP is set. */
bool FalloutSwapAutotestActive();

/** @brief One tick of the weapon set autotest (from tick 16 of FALLOUT_AUTOTEST). */
void FalloutAutotestSwap(Player &player, int tick);

} // namespace devilution
