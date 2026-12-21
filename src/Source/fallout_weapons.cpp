#include "fallout_balance.hpp"
#include "fallout_weapons.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

#include "control/control.hpp"
#include "diablo_msg.hpp"
#include "effects.h"
#include "engine/clx_sprite.hpp"
#include "engine/load_clx.hpp"
#include "engine/rectangle.hpp"
#include "engine/render/clx_render.hpp"
#include "fallout_gear.hpp"
#include "fallout_mod.hpp"
#include "inv.h"
#include "loadsave.h"
#include "menu.h"
#include "monster.h"
#include "items.h"
#include "items/validation.h"
#include "msg.h"
#include "options.h"
#include "panels/ui_panels.hpp"
#include "player.h"
#include "qol/visual_store.h"
#include "stores.h"
#include "utils/format.hpp"
#include "utils/is_of.hpp"
#include "utils/language.h"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"

namespace devilution {

namespace {

constexpr std::array<inv_body_loc, 2> Hands { INVLOC_HAND_LEFT, INVLOC_HAND_RIGHT };

/** The two set screens over the inventory, in panel coordinates (tools/fallout/panels.py WEAPON_SETS). */
constexpr std::array<Rectangle, 2> SetScreens { {
	{ { 12, 45 }, { 68, 21 } },
	{ { 243, 45 }, { 68, 21 } },
} };

/** A swap the local hero asked for during an attack, a throw or a block: done when it ends. */
bool Pending = false;

/** Autotest: the weapon sets behave as if the mod were off (no load, no save, no swap). */
bool SimulatedModOff = false;

bool Dead(const Player &player)
{
	return player._pmode == PM_DEATH || player.hasNoLife();
}

/** Modes a swap waits for: the weapon is in use (Diablo decided at their start whether it is a shot or a blow). */
bool Busy(const Player &player)
{
	return IsAnyOf(player._pmode, PM_ATTACK, PM_RATTACK, PM_SPELL, PM_BLOCK);
}

/** Why a swap of the local hero is refused right now (nullptr: it is not). */
const char *Refusal(const Player &player)
{
	if (!FalloutWeaponSetsEnabled())
		return "mod off";
	if (Dead(player))
		return "dead";
	if (IsPlayerInStore() || IsVisualStoreOpen)
		return "store";
	if (FalloutWeaponSetsUnreadable(gSaveNumber))
		return "unreadable"; // The second set is in the save but not readable: a swap would put a weapon where no save keeps it.
	return nullptr;
}

/** Tells the player why the sets stay as they are, where the reason is not plain to see. */
void Explain(const char *refusal)
{
	if (refusal != nullptr && std::string_view(refusal) == "unreadable")
		InitDiabloMsg(_("Weapon set 2 of this save can't be read: no swap"));
}

const Item &SetItem(const Player &player, int set, int hand)
{
	return set == player.falloutWeaponSet ? player.InvBody[Hands[static_cast<size_t>(hand)]] : player.falloutSpareHands[hand];
}

/** Any melee weapon in the other set, usable or not (the cheap test before the trial). */
bool HoldsMeleeAtAll(const Player &player)
{
	for (const Item &item : player.falloutSpareHands) {
		if (!item.isEmpty() && item._iClass == ICLASS_WEAPON && item._itype != ItemType::Bow)
			return true;
	}
	return false;
}

bool IsMeleeAttack(action_id action)
{
	return IsAnyOf(action, ACTION_ATTACK, ACTION_ATTACKMON, ACTION_ATTACKPLR);
}

bool IsRangedAttack(action_id action)
{
	return IsAnyOf(action, ACTION_RATTACK, ACTION_RATTACKMON, ACTION_RATTACKPLR);
}

/** A queued "attack" on a monster the hero talks to (quest characters): Diablo sends it for guns too, it is dialogue. */
bool IsDialogue(const Player &player)
{
	return player.destAction == ACTION_ATTACKMON && player.destParam1 >= 0 && static_cast<size_t>(player.destParam1) < MaxMonsters
	    && CanTalkToMonst(Monsters[player.destParam1]);
}

/** Drops a queued attack (only attacks: pickups, doors, spells and dialogue stay). */
void DropQueuedAttack(Player &player)
{
	if ((IsMeleeAttack(player.destAction) || IsRangedAttack(player.destAction)) && !IsDialogue(player))
		player.destAction = ACTION_NONE;
}

/**
 * Whether the other set would hold a melee weapon the hero can use once it is in hand: CalcSelfItems' rule (item
 * bonuses only count while their item can be worn, repeated until nothing changes) worked out on the equipment as it
 * would be, without touching the hero (a trial swap through CalcPlrInv could heal him or clear his readied skill).
 */
bool SpareMeleeUsable(const Player &player)
{
	std::array<const Item *, NUM_INVLOC> worn {};
	std::array<bool, NUM_INVLOC> counts {};
	int strength = 0;
	int magic = 0;
	int dexterity = 0;
	int vitality = 0;
	FalloutBoostStats(player, strength, dexterity, vitality);
	for (size_t loc = 0; loc < worn.size(); loc++) {
		worn[loc] = &player.InvBody[loc];
		for (size_t i = 0; i < Hands.size(); i++) {
			if (loc == static_cast<size_t>(Hands[i]))
				worn[loc] = &player.falloutSpareHands[i];
		}
		counts[loc] = !worn[loc]->isEmpty();
		if (counts[loc] && worn[loc]->_iIdentified) {
			strength += worn[loc]->_iPLStr;
			magic += worn[loc]->_iPLMag;
			dexterity += worn[loc]->_iPLDex;
		}
	}
	bool changed;
	do {
		// The stats of this pass, fixed for the whole pass as CalcSelfItems does (removals count from the next one).
		const int currStr = std::max(0, strength + player._pBaseStr);
		const int currMag = std::max(0, magic + player._pBaseMag);
		const int currDex = std::max(0, dexterity + player._pBaseDex);
		changed = false;
		for (size_t loc = 0; loc < worn.size(); loc++) {
			const Item &item = *worn[loc];
			if (!counts[loc] || (IsItemValid(player, item) && currStr >= item._iMinStr && currMag >= item._iMinMag && currDex >= item._iMinDex))
				continue;
			changed = true;
			counts[loc] = false;
			if (worn[loc]->_iIdentified) {
				strength -= worn[loc]->_iPLStr;
				magic -= worn[loc]->_iPLMag;
				dexterity -= worn[loc]->_iPLDex;
			}
		}
	} while (changed);
	for (const inv_body_loc hand : Hands) {
		const Item &item = *worn[hand];
		if (counts[hand] && item._iClass == ICLASS_WEAPON && item._itype != ItemType::Bow)
			return true;
	}
	return false;
}

const OptionalOwnedClxSpriteList &Sprites()
{
	static OptionalOwnedClxSpriteList List;
	static bool Tried = false;
	if (!Tried) {
		Tried = true;
		List = LoadOptionalClx("data\\fallout\\weaponset.clx");
		if (List && List->numSprites() < 2)
			List = std::nullopt;
	}
	return List;
}

int ScreenAt(Point mouse)
{
	if (!invflag || !FalloutWeaponSetsEnabled() || IsInspectingPlayer())
		return -1;
	const Point panel = GetPanelPosition(UiPanels::Inventory);
	for (size_t i = 0; i < SetScreens.size(); i++) {
		const Point local = mouse - Displacement { panel.x, panel.y };
		if (SetScreens[i].contains(local) || (i != MyPlayer->falloutWeaponSet && InvRect[SLOTXY_HAND_LEFT + i].contains(local)))
			return static_cast<int>(i);
	}
	return -1;
}

} // namespace

void FalloutSwapWeaponSetsNow(Player &player)
{
	for (size_t i = 0; i < Hands.size(); i++)
		std::swap(player.InvBody[Hands[i]], player.falloutSpareHands[i]);
	player.falloutWeaponSet ^= 1;
	if (Balance != nullptr && &player == MyPlayer)
		++Balance->swaps;
	if (&player == MyPlayer) {
		// The other players see the hands change as if they were equipped one by one: empties first, so a two-handed
		// weapon arriving in one hand (CheckInvSwap clears the other) is not undone by the second message.
		for (const inv_body_loc hand : Hands) {
			if (player.InvBody[hand].isEmpty())
				NetSendCmdDelItem(false, hand);
		}
		for (const inv_body_loc hand : Hands) {
			if (!player.InvBody[hand].isEmpty())
				NetSendCmdChItem(false, hand, true);
		}
	}
	CalcPlrInv(player, true); // Stats, red unusable items, and the sprites at once (CalcPlrGraphics: weapon letter, gun set, look).
}

bool FalloutWeaponSetsEnabled()
{
	return !SimulatedModOff && IsFalloutModActive();
}

void FalloutSimulateWeaponSetsModOff(bool off)
{
	SimulatedModOff = off;
	Pending = false;
}

bool FalloutWeaponSwapPending()
{
	return Pending;
}

void FalloutForgetWeaponSwap()
{
	Pending = false;
}

void FalloutCheckQueuedAttack(Player &player)
{
	if (&player != MyPlayer || !FalloutWeaponSetsEnabled())
		return;
	const action_id action = player.destAction;
	if ((!IsMeleeAttack(action) && !IsRangedAttack(action)) || IsDialogue(player))
		return;
	// A swap waits: the attack would chain in front of it. Or the command was queued for the weapon before a swap:
	// a shot with a sword or a blow with a gun. Holding the button sends the right one again (RepeatPlayerAction).
	if (Pending || IsRangedAttack(action) != player.UsesRangedWeapon())
		player.destAction = ACTION_NONE;
}

bool FalloutDialogueWaits(const Player &player)
{
	return FalloutWeaponSetsEnabled() && IsDialogue(player);
}

bool FalloutOptionShown(std::string_view key)
{
	if (key == "Show mana values")
		return !IsFalloutModActive(); // The mod's Geiger dial and drum show their own numbers (phase 8 HUD).
	return IsFalloutModActive() || (key != "SwapWeapons" && key != "Fallout Auto Melee");
}

bool FalloutRequestWeaponSwap()
{
	if (MyPlayer == nullptr)
		return false;
	Player &player = *MyPlayer;
	if (const char *refusal = Refusal(player); refusal != nullptr) {
		Pending = false;
		Explain(refusal);
		return false;
	}
	if (Busy(player)) {
		Pending = !Pending; // Pressed twice during one attack: the sets stay as they are.
		if (Pending)
			DropQueuedAttack(player); // No queued attack follows this one before the swap.
		return Pending;
	}
	Pending = false;
	FalloutSwapWeaponSetsNow(player);
	// Fallout's sound of the item now in hand (the inventory sounds of the mod), none for bare hands.
	for (const inv_body_loc hand : Hands) {
		const Item &item = player.InvBody[hand];
		if (!item.isEmpty()) {
			PlaySFX(ItemInvSnds[ItemCAnimTbl[item._iCurs]]);
			break;
		}
	}
	return true;
}

void FalloutWeaponSetTick()
{
	if (!Pending || MyPlayer == nullptr)
		return;
	Player &player = *MyPlayer;
	if (Refusal(player) != nullptr) {
		Pending = false;
		return;
	}
	if (Busy(player)) {
		DropQueuedAttack(player); // A held button must not chain the next attack in front of the swap.
		return;
	}
	Pending = false;
	FalloutRequestWeaponSwap();
}

bool FalloutWeaponSetOutOfAmmo(Player &player)
{
	// Phase 7 calls this when a gun is empty and nothing is left to reload it with.
	if (&player != MyPlayer || !FalloutWeaponSetsEnabled() || !*GetOptions().Gameplay.falloutAutoMelee)
		return false;
	if (!HoldsMeleeAtAll(player) || !SpareMeleeUsable(player))
		return false;
	return FalloutRequestWeaponSwap();
}

void FalloutDrawWeaponSets(const Surface &out)
{
	if (!FalloutWeaponSetsEnabled() || IsInspectingPlayer() || MyPlayer == nullptr || !Sprites())
		return;
	const int set = MyPlayer->falloutWeaponSet & 1;
	RenderClxSprite(out, (*Sprites())[set], GetPanelPosition(UiPanels::Inventory, SetScreens[static_cast<size_t>(set)].position));
}

bool FalloutWeaponSetInfo(Point mouse)
{
	const int set = ScreenAt(mouse);
	if (set < 0)
		return false;
	const Player &player = *MyPlayer;
	InfoColor = UiFlags::ColorWhite;
	std::string title = set == player.falloutWeaponSet ? FormatRuntime(_("Slot {:d} (in hand)"), set + 1) : FormatRuntime(_("Slot {:d}"), set + 1);
	FloatingInfoString = std::string(title);
	InfoString = std::move(title);
	const Item &left = SetItem(player, set, 0);
	const Item &right = SetItem(player, set, 1);
	if (left.isEmpty() && right.isEmpty())
		AddInfoBoxString(_("Empty slot"));
	for (const Item *item : { &left, &right }) {
		if (!item->isEmpty())
			AddInfoBoxString(item->getName());
	}
	const std::string_view key = GetOptions().Keymapper.KeyNameForAction("SwapWeapons");
	if (!key.empty())
		AddInfoBoxString(FormatRuntime(_("Swap: {:s} or click"), key));
	return true;
}

bool FalloutWeaponSetHovered(Point mouse)
{
	return ScreenAt(mouse) >= 0;
}

bool FalloutSpareEditable()
{
	return !FalloutWeaponSetsUnreadable(gSaveNumber);
}

bool FalloutWeaponSetClick(Point mouse)
{
	const int set = ScreenAt(mouse);
	if (set < 0)
		return false;
	if (set != MyPlayer->falloutWeaponSet)
		FalloutRequestWeaponSwap();
	return true;
}

} // namespace devilution
