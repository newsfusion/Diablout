/**
 * @file fallout_hud_test.cpp
 *
 * Fallout 2 mod: autotest of the phase 8 panel (FALLOUT_AUTOTEST_HUD=1 with FALLOUT_AUTOTEST=1; fallout_hud.hpp).
 * On a dungeon level: the five states of the draft (full magazine and few rads; half and yellow rads; reloading,
 * orange rads and a forced skill cooldown; empty magazine and reserve, red rads; a sword in hand), each checked and
 * shot as hud_<state> (run it once at 1280x800 and once at 640x480 to get both sizes), a click on each of the six
 * left buttons and on the skill socket (each opens its panel; one pressed shot), pouches (a better one put on, a worse
 * one refused and left lying, one through the inventory pickup, a forced drop from a chest), the character screen with
 * Caps and Ammo and the pouch (hud_char), the hint over it, and a save and load keeping the tier. In town
 * (FALLOUT_START_LEVEL=0): Slug offers the next pouch, it is bought (tier up, sold out), hud_store. Logs AUTOTEST hud
 * ... and AUTOTEST PASS hud (or hud town).
 */
#include "fallout_hud.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>

#include "automap.h"
#include "capture.h"
#include "control/control.hpp"
#include "control/control_panel.hpp"
#include "cursor.h"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "engine/backbuffer_state.hpp"
#include "fallout_ammo.hpp"
#include "fallout_rads.hpp"
#include "gamemenu.h"
#include "gmenu.h"
#include "controls/control_mode.hpp"
#include "panels/quest_log.hpp"
#include "inv.h"
#include "items.h"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"
#include "monster.h"
#include "loadsave.h"
#include "minitext.h"
#include "panels/spell_list.hpp"
#include "player.h"
#include "qol/stash.h"
#include "qol/visual_store.h"
#include "stores.h"
#include "tables/itemdat.h"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"

namespace devilution {

bool FalloutHudAutotestActive();
void FalloutAutotestHud(Player &player, int tick);

namespace {

int Failures = 0;
int Step = 0;
int Since = 0;
int Mark = 0;

void Check(std::string_view what, bool ok)
{
	LogInfo("AUTOTEST hud check {}: {}", what, ok ? "ok" : "FAIL");
	if (!ok)
		Failures++;
}

void Shot(std::string_view what, int tick, bool keepMessage = false)
{
	if (!keepMessage)
		ClrDiabloMsg();
	LogInfo("AUTOTEST screenshot {} at tick {}", what, tick);
	CaptureScreen();
}

void Next()
{
	Step++;
	Since = -1;
}

void Finish(std::string_view test)
{
	FalloutForceSkillCooldown(0, 0);
	FalloutForcePouchOffer(false);
	FalloutForceAmmoDrops(false);
	if (Failures == 0)
		LogInfo("AUTOTEST PASS {}", test);
	else
		LogInfo("AUTOTEST FAIL {}: {} problems", test, Failures);
	diablo_quit(Failures == 0 ? 0 : 1);
}

int IndexOf(std::string_view name)
{
	for (size_t i = 0; i < AllItemsList.size(); i++) {
		if (AllItemsList[i].iName == name)
			return static_cast<int>(i);
	}
	return -1;
}

Item Made(int index, uint32_t seed)
{
	Item item;
	GetItemAttrs(item, static_cast<_item_indexes>(std::max(index, 0)), 1);
	item._iSeed = seed;
	item._iCreateInfo = 1;
	item._iIdentified = true;
	item._iStatFlag = true;
	return item;
}

void Hold(Player &player, const Item &item)
{
	player.InvBody[INVLOC_HAND_LEFT] = item;
	player.InvBody[INVLOC_HAND_RIGHT].clear();
	CalcPlrInv(player, true);
}

void SetRads(Player &player, int rads)
{
	FalloutAddRads(player, Fixed26_6::fromInt(rads) + player._pMana - player._pMaxMana);
}

bool MessageSays(std::string_view text)
{
	for (const std::string &message : DiabloMsgTexts()) {
		if (message == text)
			return true;
	}
	return false;
}

void CheckFullStashExit(Player &player, const Item &pouch)
{
	const int count = player._pNumInv;
	Item potion = Made(IDI_HEAL, 0x5eed0880);
	while (player._pNumInv < InventoryGridCells && AutoPlaceItemInInventory(player, potion)) {
	}
	Check("backpack full", !AutoPlaceItemInInventory(player, pouch, false));
	auto savedStash = std::move(Stash);
	Stash = {};
	Stash.stashList.push_back(pouch);
	Stash.GetCurrentGrid()[0][0] = 1;
	IsStashOpen = true;
	const auto active = ActiveItemCount;
	ActiveItemCount = MAXITEMS;
	CheckStashItem(GetStashSlotCoord({ 0, 0 }));
	Check("legacy pouch withdrawn", Stash.stashList.empty() && FalloutPouchTier(player.HoldItem) == 2);
	Stash.dirty = false;
	CloseStash(); // No intervening tick.
	const int price = std::max(pouch._ivalue / 4, 1);
	Check("full level and backpack: stash closes and credits once", !IsStashOpen && player.HoldItem.isEmpty()
	        && pcurs == CURSOR_HAND && Stash.dirty && Stash.gold == price && ActiveItemCount == MAXITEMS);
	Stash.gold = std::numeric_limits<int>::max();
	const auto carried = player._pGold;
	player._pGold = 1;
	Check("store combines full stash and carried caps", PlayerCanAfford(std::numeric_limits<int>::max()));
	player._pGold = carried;
	player.HoldItem = pouch;
	NewCursor(player.HoldItem);
	IsStashOpen = true;
	CloseStash();
	Check("caps overflow: no loss, no crash", !IsStashOpen && FalloutPouchTier(player.HoldItem) == 2 && Stash.gold == std::numeric_limits<int>::max());
	ActiveItemCount = active;
	player.HoldItem.clear();
	NewCursor(CURSOR_HAND);
	Stash = std::move(savedStash);
	while (player._pNumInv > count)
		player.RemoveInvItem(player._pNumInv - 1);
}

/** The nearest item of this index lying on the level, or -1. */
int Lying(int index)
{
	int best = -1;
	int bestDistance = 1000;
	for (uint8_t i = 0; i < ActiveItemCount; i++) {
		const Item &item = Items[ActiveItems[i]];
		const int distance = MyPlayer->position.tile.WalkingDistance(item.position);
		if (item.IDidx == index && distance < bestDistance) {
			best = ActiveItems[i];
			bestDistance = distance;
		}
	}
	return best;
}

int CarriedPouches(const Player &player)
{
	int count = FalloutPouchTier(player.HoldItem) > 0 ? 1 : 0;
	for (int i = 0; i < player._pNumInv; i++)
		count += FalloutPouchTier(player.InvList[i]) > 0 ? 1 : 0;
	for (const Item &item : player.SpdList)
		count += FalloutPouchTier(item) > 0 ? 1 : 0;
	return count;
}

int PouchesLying()
{
	int count = 0;
	for (uint8_t i = 0; i < ActiveItemCount; i++)
		count += FalloutPouchTier(Items[ActiveItems[i]]) > 0 ? 1 : 0;
	return count;
}

void CloseAll()
{
	CloseCharPanel();
	QuestLogIsOpen = false;
	invflag = false;
	SpellbookFlag = false;
	SpellSelectFlag = false;
	AutomapActive = false;
	gamemenu_off();
	RedrawEverything();
}

Item Pistol;
Item Sword;
constexpr uint32_t PistolSeed = 0x5eed0801;
constexpr uint32_t SwordSeed = 0x5eed0802;

/** One state of the draft: magazine shots fired (-1: the sword), reserve, rads. */
void Prepare(Player &player, int fired, int reserve, int rads)
{
	if (fired < 0) {
		Hold(player, Sword);
	} else {
		Hold(player, Pistol);
		player.InvBody[INVLOC_HAND_LEFT]._iCharges = fired;
	}
	player.falloutAmmo = reserve;
	SetRads(player, rads);
	RedrawEverything();
}

void LogState(std::string_view what, const Player &player)
{
	const Item *gun = FalloutHandGun(player);
	LogInfo("AUTOTEST hud state {}: magazine={} reserve={} reloading={} done={}/{} rads={} tier={} capacity={}", what, gun != nullptr ? FalloutMagazine(*gun) : -1, player.falloutAmmo,
	    FalloutReloading(), FalloutReloadDone(), FalloutReloadTotal(), FalloutRads(player), player.falloutAmmoTier, FalloutAmmoCapacity(player));
}

/** The six left buttons and the skill socket: a click (down and up) on each opens its panel. */
void ClickButtons(int tick)
{
	constexpr std::string_view Names[] = { "char", "quests", "map", "menu", "inv", "spells" };
	int left = 0;
	for (int id = 0; id < 6; id++) {
		Rectangle button = MainPanelButtonRect[id];
		SetPanelObjectPosition(UiPanels::Main, button);
		left += button.position.x < GetMainPanel().position.x + 100 ? 1 : 0;
		CloseAll();
		MousePosition = button.Center();
		CheckMainPanelButton();
		const bool pressed = MainPanelButtonDown;
		CheckMainPanelButtonUp();
		bool opened = false;
		switch (id) {
		case 0: opened = CharFlag; break;
		case 1: opened = QuestLogIsOpen; break;
		case 2: opened = AutomapActive; break;
		case 3: opened = gmenu_is_active(); break;
		case 4: opened = invflag; break;
		case 5: opened = SpellbookFlag; break;
		}
		LogInfo("AUTOTEST hud button {} at {},{} {}x{}: pressed={} opened={}", Names[id], button.position.x, button.position.y, button.size.width, button.size.height, pressed, opened);
		Check(StrCat("button ", Names[id], " opens its panel"), pressed && opened);
	}
	Check("all six buttons in the left column", left == 6);
	CloseAll();
	Rectangle socket = SpellButtonRect;
	SetPanelObjectPosition(UiPanels::Main, socket);
	MousePosition = socket.Center();
	CheckMainPanelButton();
	LogInfo("AUTOTEST hud skill socket: speed book open={}", SpellSelectFlag);
	Check("skill socket opens the skill choice", SpellSelectFlag);
	CloseAll();
	MousePosition = GetMainPanel().position + Displacement { 596, 30 }; // The Geiger dial.
	const bool dial = FalloutHudPanelInfo(MousePosition);
	LogInfo("AUTOTEST hud dial hint: '{}'", InfoString.str());
	Check("dial hint says the rads", dial && InfoString.str() == StrCat(FalloutRads(*MyPlayer), " rads"));
	InfoString = StringOrView {};
	MousePosition = { 0, 0 };
}

/** Town: Slug's pouch. */
void AutotestTown(Player &player, int tick)
{
	if (tick == 16) {
		Check("HUD active", FalloutHudActive());
		player.falloutAmmoTier = 0;
		Item caps;
		MakeGoldStack(caps, 1000);
		AutoPlaceItemInInventory(player, caps);
		player._pGold = CalculateGold(player);
		FalloutForcePouchOffer(true);
		SpawnSmith(16);
		FalloutForcePouchOffer(false);
		const int pouch = FalloutPouchIndex(1);
		int at = -1;
		for (size_t i = 0; i < SmithItems.size(); i++) {
			if (SmithItems[i].IDidx == pouch)
				at = static_cast<int>(i);
		}
		LogInfo("AUTOTEST hud smith: pouch at {} of {} '{}' {} caps", at, SmithItems.size(), at >= 0 ? SmithItems[at]._iIName : "-", at >= 0 ? SmithItems[at]._iIvalue : 0);
		Check("Slug offers the Small Ammo Pouch (sorted among his wares, after the packs)", at >= FalloutSmithPinnedItems());
		if (at < 0) {
			Finish("hud town");
			return;
		}
		const size_t items = SmithItems.size();
		const int gold = player._pGold;
		const int price = SmithItems[at]._iIvalue;
		StartStore(TalkID::SmithBuy);
		CurrentTextLine = 5 + 4 * at;
		StoreEnter();
		const bool confirm = ActiveStore == TalkID::Confirm;
		CurrentTextLine = 18;
		StoreEnter();
		LogInfo("AUTOTEST hud bought pouch: confirm={} tier={} capacity={} caps {} -> {} items {} -> {}", confirm, player.falloutAmmoTier, FalloutAmmoCapacity(player), gold, player._pGold, items,
		    SmithItems.size());
		Check("pouch bought: tier 1, 700 rounds, paid", confirm && player.falloutAmmoTier == 1 && FalloutAmmoCapacity(player) == 700 && player._pGold == gold - price);
		Check("the pouch is sold out", SmithItems.size() == items - 1);
		int carried = 0;
		for (int i = 0; i < player._pNumInv; i++)
			carried += FalloutPouchTier(player.InvList[i]) > 0 ? 1 : 0;
		Check("nothing in the inventory", carried == 0);
		ActiveStore = TalkID::None;
		// A pouch no better than the hero's: the classic and the visual store say why, nothing is paid.
		player.falloutAmmoTier = 2;
		FalloutForcePouchOffer(true);
		SpawnSmith(16); // Offers tier 3: put it back to tier 2 to be no better.
		FalloutForcePouchOffer(false);
		int offered = -1;
		for (size_t i = 0; i < SmithItems.size(); i++) {
			if (FalloutPouchTier(SmithItems[i]) > 0)
				offered = static_cast<int>(i);
		}
		Check("Slug offers the next pouch", offered >= 0 && SmithItems[offered].IDidx == FalloutPouchIndex(3));
		if (offered >= 0) {
			Item more;
			MakeGoldStack(more, 2000); // Enough for the dearer pouch: the refusal is the pouch's, not the price's.
			AutoPlaceItemInInventory(player, more);
			player._pGold = CalculateGold(player);
			player.falloutAmmoTier = 3;
			const int goldBefore = player._pGold;
			ClrDiabloMsg();
			StartStore(TalkID::SmithBuy);
			CurrentTextLine = 5 + 4 * offered;
			StoreEnter();
			LogInfo("AUTOTEST hud classic store, no better pouch: store={} tier={} caps {} -> {}", static_cast<int>(ActiveStore), player.falloutAmmoTier, goldBefore, player._pGold);
			Check("classic store: refused with the pouch's reason, not 'no room'", ActiveStore == TalkID::SmithBuy && player._pGold == goldBefore && MessageSays("You already carry more ammo than that."));
			ActiveStore = TalkID::None;
			ClrDiabloMsg();
			OpenVisualStore(VisualStoreVendor::Smith);
			bool found = false;
			for (int page = 0; page < 8 && !found; page++) {
				const Rectangle panel = GetLeftPanel();
				for (int y = panel.position.y; y < panel.position.y + panel.size.height && !found; y += 4) {
					for (int x = panel.position.x; x < panel.position.x + panel.size.width && !found; x += 4) {
						const int16_t index = CheckVisualStoreHLight({ x, y });
						const std::span<Item> items = GetVisualStoreItems();
						if (index >= 0 && index < static_cast<int16_t>(items.size()) && FalloutPouchTier(items[index]) > 0) {
							found = true;
							CheckVisualStoreItem({ x, y }, false, false);
						}
					}
				}
				if (!found)
					VisualStoreNextPage();
			}
			LogInfo("AUTOTEST hud visual store, no better pouch: found={} tier={} caps {} -> {}", found, player.falloutAmmoTier, goldBefore, player._pGold);
			Check("visual store: refused with the pouch's reason", found && player.falloutAmmoTier == 3 && player._pGold == goldBefore && MessageSays("You already carry more ammo than that."));
			Shot("hud_store_refused", tick, true);
			CloseVisualStore();
			player.falloutAmmoTier = 1;
		}
		RedrawEverything();
	}
	if (tick == 18) { // In town a worse pouch is dropped on free ground clear of the townsfolk.
		Item carried = Made(FalloutPouchIndex(1), 0x5eed0821);
		AutoPlaceItemInInventory(player, carried);
	}
	if (tick == 20) {
		int at = -1;
		for (uint8_t i = 0; i < ActiveItemCount; i++) {
			if (Items[ActiveItems[i]].IDidx == FalloutPouchIndex(1))
				at = ActiveItems[i];
		}
		const Point spot = at >= 0 ? Items[at].position : Point { 0, 0 };
		LogInfo("AUTOTEST hud town pouch dropped at {},{} (hero {},{})", spot.x, spot.y, player.position.tile.x, player.position.tile.y);
		Check("town: dropped near the hero on free ground, no townsman there", at >= 0 && spot != Point { 0, 0 } && spot.WalkingDistance(player.position.tile) <= 3
		        && dMonster[spot.x][spot.y] == 0 && dMonster[spot.x + 1][spot.y + 1] == 0 && !IsTileSolid(spot));
		Shot("hud_town", tick);
		OpenCharPanel();
		RedrawEverything();
	}
	if (tick == 24) {
		Shot("hud_store_char", tick);
		CloseAll();
		Finish("hud town");
	}
}

} // namespace

bool FalloutHudAutotestActive()
{
	static const bool Active = std::getenv("FALLOUT_AUTOTEST_HUD") != nullptr;
	return Active;
}

void FalloutAutotestHud(Player &player, int tick)
{
	if (leveltype == DTYPE_TOWN) {
		AutotestTown(player, tick);
		return;
	}
	Since++;
	if (tick > 2400) {
		Check("finished in time", false);
		Finish("hud");
		return;
	}
	switch (Step) {
	case 0: {
		player._pBaseStr = player._pStrength = 250;
		player._pBaseDex = player._pDexterity = 250;
		player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(2000);
		player._pInvincible = true;
		Pistol = Made(IndexOf("10mm Pistol"), PistolSeed);
		Sword = Made(IDI_WARRIOR, SwordSeed);
		player.falloutAmmoTier = 0;
		Check("HUD active", FalloutHudActive());
		Check("pistol found", Pistol.IDidx >= 0 && FalloutIsGun(Pistol));
		// The draft's first state: 12 of 12, 60 in reserve, 120 rads.
		Prepare(player, 0, 60, 120);
		Next();
	} break;
	case 1:
		if (Since == 4) {
			LogState("full", player);
			Check("full: 12, 60, green band", FalloutMagazine(*FalloutHandGun(player)) == 12 && player.falloutAmmo == 60 && FalloutRads(player) == 120);
			Shot("hud_full", 0);
			Prepare(player, 6, 60, 450);
			Next();
		}
		break;
	case 2:
		if (Since == 4) {
			LogState("half", player);
			Check("half: 6, yellow band", FalloutMagazine(*FalloutHandGun(player)) == 6 && FalloutRads(player) == 450);
			Shot("hud_half", 0);
			// Reloading: the magazine empty, 24 in reserve, orange rads, a cooldown on the skill.
			Prepare(player, 12, 24, 700);
			FalloutForceSkillCooldown(50, 100);
			Next();
		}
		break;
	case 3:
		if (FalloutReloading() && FalloutReloadDone() * 2 >= FalloutReloadTotal()) {
			LogState("reloading", player);
			Check("reloading, half way", FalloutReloadTotal() > 0);
			const std::optional<FalloutCooldown> cooldown = FalloutSkillCooldown(player);
			Check("forced cooldown 50 of 100 ticks", cooldown && cooldown->remaining == 50 && cooldown->total == 100);
			Shot("hud_reloading", 0);
			FalloutForceSkillCooldown(0, 0);
			Check("cooldown hook empty again (no skill has one before phase 9)", !FalloutSkillCooldown(player));
			Next();
		} else if (Since > 200) {
			Check("a reload started", false);
			Next();
		}
		break;
	case 4:
		if (Since == 0)
			Prepare(player, -1, 0, 950); // Another weapon in hand ends the reload.
		if (Since == 2)
			Prepare(player, 12, 0, 950);
		if (Since == 6) {
			LogState("empty", player);
			Check("empty: 0, 0, red band", FalloutMagazine(*FalloutHandGun(player)) == 0 && player.falloutAmmo == 0 && FalloutRads(player) == 950 && !FalloutReloading());
			Shot("hud_empty", 0);
			Prepare(player, -1, 60, 300);
			Next();
		}
		break;
	case 5:
		if (Since == 4) {
			LogState("melee", player);
			Check("melee: no gun", FalloutHandGun(player) == nullptr);
			Shot("hud_melee", 0);
			Prepare(player, 0, 60, 120);
			Next();
		}
		break;
	case 6: // INV held down for a shot, then a click on every button.
		if (Since == 2) {
			CloseAll();
			Rectangle button = MainPanelButtonRect[4];
			SetPanelObjectPosition(UiPanels::Main, button);
			MousePosition = button.Center();
			CheckMainPanelButton();
			RedrawEverything();
		}
		if (Since == 6) {
			Shot("hud_pressed", tick);
			CheckMainPanelButtonUp();
			Check("INV held and released opens the inventory", invflag);
			RedrawEverything();
		}
		if (Since == 10) {
			Shot("hud_inventory", tick);
			ClickButtons(tick);
			Next();
		}
		break;
	case 7: { // Pouches: a better one put on, a worse one refused, one through the inventory pickup.
		const int belt = FalloutPouchIndex(2);
		const int small = FalloutPouchIndex(1);
		const int large = FalloutPouchIndex(3);
		if (Since == 0) {
			Check("four pouches in the item table", small >= 0 && belt >= 0 && large >= 0 && FalloutPouchIndex(4) >= 0);
			FalloutSpawnItem(player.position.tile, static_cast<_item_indexes>(std::max(belt, 0)), false);
			FalloutSpawnItem(player.position.tile, static_cast<_item_indexes>(std::max(small, 0)), false);
			FalloutSpawnItem(player.position.tile, static_cast<_item_indexes>(std::max(large, 0)), false);
		}
		if (Since == 30) {
			const int beltItem = Lying(belt);
			const int smallItem = Lying(small);
			const int largeItem = Lying(large);
			Check("three pouches on the ground", beltItem >= 0 && smallItem >= 0 && largeItem >= 0);
			if (beltItem < 0 || smallItem < 0 || largeItem < 0) {
				Next();
				break;
			}
			const int before = PouchesLying();
			const std::optional<bool> autoBelt = FalloutAutoPickupAmmo(Items[beltItem]);
			AutoGetItem(player, &Items[beltItem], beltItem);
			LogInfo("AUTOTEST hud picked up the Ammo Belt: tier={} capacity={} pouches lying {} -> {} auto={}", player.falloutAmmoTier, FalloutAmmoCapacity(player), before, PouchesLying(),
			    autoBelt.value_or(false));
			Check("Ammo Belt put on: 1000 rounds, gone from the ground", player.falloutAmmoTier == 2 && FalloutAmmoCapacity(player) == 1000 && PouchesLying() == before - 1 && autoBelt.value_or(false));
			Check("told", MessageSays("Ammo Belt: 1000 rounds"));
			ClrDiabloMsg();
			const std::optional<bool> autoSmall = FalloutAutoPickupAmmo(Items[smallItem]);
			AutoGetItem(player, &Items[smallItem], smallItem);
			LogInfo("AUTOTEST hud worse pouch: tier={} pouches lying {} auto={}", player.falloutAmmoTier, PouchesLying(), autoSmall.value_or(true));
			Check("Small Ammo Pouch refused, left lying", player.falloutAmmoTier == 2 && PouchesLying() == before - 1 && Lying(small) >= 0 && !autoSmall.value_or(true));
			Check("refusal told", MessageSays("You already carry more ammo than that."));
			Shot("hud_pouch_refused", tick, true);
			InvGetItem(player, largeItem);
			LogInfo("AUTOTEST hud Large Ammo Pouch through the inventory pickup: tier={} hold={} pouches lying {}", player.falloutAmmoTier, player.HoldItem.isEmpty() ? "empty" : player.HoldItem._iIName,
			    PouchesLying());
			Check("Large Ammo Pouch put on: 1500 rounds, nothing in hand", player.falloutAmmoTier == 3 && FalloutAmmoCapacity(player) == 1500 && player.HoldItem.isEmpty());
			NewCursor(CURSOR_HAND);
			int carried = 0;
			for (int i = 0; i < player._pNumInv; i++)
				carried += FalloutPouchTier(player.InvList[i]) > 0 ? 1 : 0;
			Check("no pouch in the inventory", carried == 0);
			Next();
		}
	} break;
	case 8: // A forced drop from a chest: a pouch of the level's tier.
		if (Since == 0) {
			const int before = PouchesLying();
			FalloutForceAmmoDrops(true);
			FalloutAmmoInContainer(player.position.tile, FalloutAmmoSource::Container, false);
			FalloutForceAmmoDrops(false);
			LogInfo("AUTOTEST hud forced chest drop on level {}: pouches lying {} -> {}", currlevel, before, PouchesLying());
			Check("a chest drops a pouch", PouchesLying() == before + 1);
		}
		if (Since == 20) {
			Shot("hud_pouch_drop", tick);
			player.falloutAmmo = 36;
			OpenCharPanel();
			RedrawEverything();
			Next();
		}
		break;
	case 9: // The character screen: Caps and Ammo, the pouch, the hint.
		if (Since == 1) {
			player._pInvincible = false; // An invincible hero's cursor finds nothing (CheckPlayerState).
			ControlMode = ControlTypes::KeyboardAndMouse; // As with a mouse (no input yet: none, the gamepad's path clears the info box).
			if (const std::optional<FalloutCharAmmoLayout> layout = FalloutCharAmmo())
				MousePosition = GetPanelPosition(UiPanels::Character, layout->ammoField) + Displacement { layout->ammoLength / 2, 12 };
		}
		if (Since == 4) {
			const std::optional<FalloutCharAmmoLayout> layout = FalloutCharAmmo();
			Check("character screen has the ammo field", layout.has_value());
			bool warn = false;
			const std::string text = FalloutCharAmmoText(player, warn);
			LogInfo("AUTOTEST hud character ammo: '{}' warn={}", text, warn);
			Check("ammo field reads 36/1500", text == "36/1500" && !warn);
			if (layout) {
				const Point field = GetPanelPosition(UiPanels::Character, layout->ammoField) + Displacement { layout->ammoLength / 2, 12 };
				const std::string hint = FalloutCharAmmoHint(field);
				LogInfo("AUTOTEST hud character hint: '{}'", hint);
				Check("hint names the pouch", hint == "Large Ammo Pouch: 1500 rounds");
				LogInfo("AUTOTEST hud info box: '{}'", InfoString.str());
				Check("hint in the info box", InfoString.str() == hint);
			}
			Shot("hud_char", tick);
			player._pInvincible = true;
			MousePosition = { 0, 0 };
			CloseAll();
			Next();
		}
		break;
	case 10: { // Pouches are never carried: backpack, belt, cursor, stash, witch.
		const int small = FalloutPouchIndex(1);
		const int belt = FalloutPouchIndex(2);
		const int military = FalloutPouchIndex(4);
		if (Since == 0) {
			Mark = PouchesLying();
			ClrDiabloMsg();
			const Item worse = Made(small, 0x5eed0811);
			Check("the witch never buys a pouch", !WitchWillBuy(worse));
			Check("no pouch in the stash", !AutoPlaceItemInStash(worse, false));
			Check("a worse pouch is refused in a store with a reason", FalloutPouchRefused(worse) && MessageSays("You already carry more ammo than that."));
			ClrDiabloMsg();
			Item carried = worse;
			Check("a worse pouch put into the backpack (as an old save could)", AutoPlaceItemInInventory(player, carried));
			player.SpdList[0] = Made(military, 0x5eed0812); // Better, in the belt.
		}
		if (Since == 3) {
			int carried = 0;
			for (int i = 0; i < player._pNumInv; i++)
				carried += FalloutPouchTier(player.InvList[i]) > 0 ? 1 : 0;
			LogInfo("AUTOTEST hud carried pouches: tier={} in backpack={} belt='{}' lying {} -> {}", player.falloutAmmoTier, carried, player.SpdList[0].isEmpty() ? "" : player.SpdList[0]._iIName, Mark,
			    PouchesLying());
			Check("belt pouch put on: tier 4, 2000 rounds", player.falloutAmmoTier == 4 && FalloutAmmoCapacity(player) == 2000 && player.SpdList[0].isEmpty());
			Check("worse backpack pouch dropped at the hero's feet", carried == 0 && PouchesLying() == Mark + 1);
			Mark = PouchesLying();
			// This dungeon test opens the town-only stash directly.
			InitStash();
			// On the cursor (as taken out of a stash written by another build): dropped too, the stash open.
			IsStashOpen = true;
			player.HoldItem = Made(belt, 0x5eed0813);
			NewCursor(player.HoldItem);
		}
		if (Since == 6) {
			LogInfo("AUTOTEST hud pouch on the cursor: hold='{}' lying {} -> {}", player.HoldItem.isEmpty() ? "" : player.HoldItem._iIName, Mark, PouchesLying());
			Check("cursor pouch dropped, cursor empty", player.HoldItem.isEmpty() && pcurs == CURSOR_HAND && PouchesLying() == Mark + 1);
			IsStashOpen = false;
			Shot("hud_pouch_shed", tick, true);
			// No free spot: sell exactly once, including when a tick passes before closing.
			ClrDiabloMsg();
			FalloutForceNoPouchSpot(true);
			Mark = Stash.gold;
			player.HoldItem = Made(belt, 0x5eed0814);
			NewCursor(player.HoldItem);
		}
		if (Since == 9) {
			const Item pouch = Made(belt, 0x5eed0814);
			const int price = std::max(pouch._ivalue / 4, 1);
			Check("no spot: one sale and a message", player.HoldItem.isEmpty() && Stash.gold == Mark + price
			        && MessageSays(StrCat("Spare pouch sold: ", price, " caps in stash.")));
			FalloutForceNoPouchSpot(false);
			CheckFullStashExit(player, pouch);
		}
		if (Since == 12) {
			Mark = PouchesLying();
			// The caps split and a store hold backpack slots by number: a pouch waits while they are open.
			Item carried = Made(small, 0x5eed0815);
			AutoPlaceItemInInventory(player, carried);
			DropGoldFlag = true;
		}
		if (Since == 15) {
			Check("caps split open: the pouch waits in the backpack", CarriedPouches(player) == 1 && PouchesLying() == Mark);
			DropGoldFlag = false;
			ActiveStore = TalkID::Smith;
		}
		if (Since == 18) {
			Check("store open: the pouch waits in the backpack", CarriedPouches(player) == 1 && PouchesLying() == Mark);
			ActiveStore = TalkID::None;
		}
		if (Since == 21) {
			Check("both closed: dropped", CarriedPouches(player) == 0 && PouchesLying() == Mark + 1);
			// A pack and a pouch leave the backpack in one tick while the potion after them is under the mouse.
			player.falloutAmmo = 0;
			Item pack = Made(FalloutAmmoPackIndex(0), 0x5eed0816);
			Item pouch = Made(small, 0x5eed0817);
			Item potion = Made(IDI_HEAL, 0x5eed0818);
			ActiveStore = TalkID::Smith; // Hold both back until all three are in.
			const int before = player._pNumInv;
			AutoPlaceItemInInventory(player, pack);
			AutoPlaceItemInInventory(player, pouch);
			AutoPlaceItemInInventory(player, potion);
			const int potionAt = player._pNumInv - 1;
			Check("pack, pouch and potion in the backpack", player._pNumInv == before + 3 && player.InvList[potionAt].IDidx == IDI_HEAL);
			pcursinvitem = static_cast<int8_t>(INVITEM_INV_FIRST + potionAt);
			Mark = before;
			ActiveStore = TalkID::None;
			FalloutAmmoTick(); // Here, so the cursor refresh of the frame does not hide what the tick did to the hovered slot.
			const int hovered = pcursinvitem - INVITEM_INV_FIRST;
			LogInfo("AUTOTEST hud pack and pouch in one tick: items {} hovered {} '{}' reserve {}", player._pNumInv, hovered,
			    hovered >= 0 && hovered < player._pNumInv ? player.InvList[hovered]._iIName : "-", player.falloutAmmo);
			Check("pack and pouch gone in one tick, the mouse still on the potion", player._pNumInv == Mark + 1 && hovered >= 0 && hovered < player._pNumInv && player.InvList[hovered].IDidx == IDI_HEAL
			        && CarriedPouches(player) == 0 && player.falloutAmmo > 0);
			pcursinvitem = -1;
			Next();
		}
	} break;
	case 11: // Saved with tier 4, changed, loaded.
		if (Since == 0) {
			SaveGame();
			player.falloutAmmoTier = 0;
			gamemenu_load_game(true);
		}
		if (Since == 6) {
			LogState("loaded", player);
			Check("loaded: tier 4, 2000 rounds", MyPlayer->falloutAmmoTier == 4 && FalloutAmmoCapacity(*MyPlayer) == 2000);
			Finish("hud");
		}
		break;
	default:
		Finish("hud");
	}
}

} // namespace devilution
