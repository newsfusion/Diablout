/**
 * @file fallout_ammo_test.cpp
 *
 * Fallout 2 mod: autotest of the ammunition (FALLOUT_AUTOTEST_AMMO=1 with FALLOUT_AUTOTEST=1; fallout_ammo.hpp).
 * On a dungeon level: the 10mm pistol fires with the button held until its magazine is empty, reloads by itself in
 * the table's time, and goes on firing; a partial reload (pistol and a rifle of 2 rounds a shot), a weapon swap and a
 * walk during a reload (interrupted, no round made or lost), out of ammo (message, no shot, the auto melee hook with
 * and without the option), packs picked up to the capacity with the rest left lying, forced drops of a monster and a
 * chest, save and load mid-magazine and mid-reload, a save without the member (start reserve), a save and load with
 * the mod off (the member kept), and the display (normal, low, reloading, melee). In town (FALLOUT_START_LEVEL=0):
 * Slug sells both packs first in his list, a purchase goes into the reserve and leaves the pack in the list, a pack
 * that does not fit is refused. Logs AUTOTEST ammo ... and ends with AUTOTEST PASS ammo (or ammo town).
 */
#include "fallout_ammo.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "capture.h"
#include "cursor.h"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "fallout_mod.hpp"
#include "fallout_weapons.hpp"
#include "gamemenu.h"
#include "inv.h"
#include "items.h"
#include "levels/gendung.h"
#include "loadsave.h"
#include "menu.h"
#include "monster.h"
#include "msg.h"
#include "objects.h"
#include "options.h"
#include "pfile.h"
#include "player.h"
#include "qol/stash.h"
#include "qol/visual_store.h"
#include "spells.h"
#include "stores.h"
#include "tables/itemdat.h"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"
#include "utils/utf8.hpp"
#include "control/control.hpp"
#include "panels/ui_panels.hpp"

namespace devilution {

namespace {

int Failures = 0;
int Step = 0;
int Since = 0;

void Check(std::string_view what, bool ok)
{
	LogInfo("AUTOTEST ammo check {}: {}", what, ok ? "ok" : "FAIL");
	if (!ok)
		Failures++;
}

void Shot(const std::string &what, int tick, bool keepMessage = false)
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

int FirstOf(ItemType type)
{
	for (size_t i = 0; i < IDI_NUM_DEFAULT_ITEMS; i++) {
		if (AllItemsList[i].itype == type && AllItemsList[i].iMinStr <= 250)
			return static_cast<int>(i);
	}
	return 0;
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

Item &Gun()
{
	return MyPlayer->InvBody[INVLOC_HAND_LEFT];
}

void Hold(Item gun)
{
	Player &player = *MyPlayer;
	player.InvBody[INVLOC_HAND_LEFT] = gun;
	player.InvBody[INVLOC_HAND_RIGHT].clear();
	CalcPlrInv(player, true);
}

void Empty(Item &gun)
{
	gun._iCharges = FalloutMagazineSize(gun);
}

/** Rounds with the hero: the reserve and what the gun in hand and the spare set's gun hold. */
int RoundsHeld()
{
	const Player &player = *MyPlayer;
	int rounds = player.falloutAmmo;
	for (const Item *item : { &player.InvBody[INVLOC_HAND_LEFT], &player.InvBody[INVLOC_HAND_RIGHT], &player.falloutSpareHands[0], &player.falloutSpareHands[1] }) {
		if (FalloutIsGun(*item))
			rounds += FalloutMagazine(*item) * FalloutRoundsPerShot(*item);
	}
	return rounds;
}

void LogState(std::string_view what)
{
	const Player &player = *MyPlayer;
	const Item *gun = FalloutHandGun(player);
	LogInfo("AUTOTEST ammo {}: gun='{}' magazine={}/{} per_shot={} reserve={}/{} reloading={} ({}/{} ticks) mode={} set={}", what, gun != nullptr ? gun->_iIName : "-",
	    gun != nullptr ? FalloutMagazine(*gun) : 0, gun != nullptr ? FalloutMagazineSize(*gun) : 0, gun != nullptr ? FalloutRoundsPerShot(*gun) : 0, player.falloutAmmo,
	    FalloutAmmoCapacity(player), FalloutReloading(), FalloutReloadDone(), FalloutReloadTotal(), static_cast<int>(player._pmode), player.falloutWeaponSet + 1);
}

Displacement Aim { 1, 0 };

void FireHeld(Player &player, bool on)
{
	if (on) {
		pcursmonst = -1; // Whatever the real mouse rests on: RepeatPlayerAction shoots at the tile.
		sgbMouseDown = CLICK_LEFT;
		LastPlayerAction = PlayerActionType::Attack;
		cursPosition = player.position.tile + Aim * 3;
		NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, cursPosition);
	} else {
		sgbMouseDown = CLICK_NONE;
		LastPlayerAction = PlayerActionType::None;
	}
}

bool MessageSays(std::string_view text)
{
	for (const std::string &message : DiabloMsgTexts()) {
		if (message == text)
			return true;
	}
	return false;
}

/** Ammo packs lying on the level (of either size). */
int PacksOnGround()
{
	int packs = 0;
	for (uint8_t i = 0; i < ActiveItemCount; i++)
		packs += FalloutIsAmmoPack(Items[ActiveItems[i]]) ? 1 : 0;
	return packs;
}

/** The pack of this size nearest to the hero, or -1. */
int PackNear(int n)
{
	const int index = FalloutAmmoPackIndex(n);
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

constexpr uint32_t PistolSeed = 0x5EED0701;
constexpr uint32_t RifleSeed = 0x5EED0702;
constexpr uint32_t SwordSeed = 0x5EED0703;
int ReloadStart = 0;
int ShotsBefore = 0;
int Mark = 0;
Item Pistol;
Item Rifle;

int GroundSeed(uint32_t seed)
{
	for (uint8_t i = 0; i < ActiveItemCount; i++) {
		if (Items[ActiveItems[i]]._iSeed == seed)
			return ActiveItems[i];
	}
	return -1;
}

int GroundSeedCount(uint32_t seed)
{
	int n = 0;
	for (uint8_t i = 0; i < ActiveItemCount; i++)
		n += Items[ActiveItems[i]]._iSeed == seed ? 1 : 0;
	return n;
}

/** The hero's item with this seed: hands, backpack, belt; nullptr if none. */
Item *CarriedSeed(uint32_t seed)
{
	Player &player = *MyPlayer;
	for (Item &item : player.InvBody) {
		if (!item.isEmpty() && item._iSeed == seed)
			return &item;
	}
	for (int i = 0; i < player._pNumInv; i++) {
		if (player.InvList[i]._iSeed == seed)
			return &player.InvList[i];
	}
	return nullptr;
}

Item *StashSeed(uint32_t seed)
{
	for (Item &item : Stash.stashList) {
		if (!item.isEmpty() && item._iSeed == seed)
			return &item;
	}
	return nullptr;
}

int NearestOf(int index)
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

/** Charges (shots fired) of the item with this seed wherever it is, -1 when it is nowhere. */
int ChargesOf(uint32_t seed)
{
	if (const Item *item = CarriedSeed(seed))
		return item->_iCharges;
	const int ground = GroundSeed(seed);
	return ground >= 0 ? Items[ground]._iCharges : -1;
}

/**
 * FALLOUT_AUTOTEST_AMMO=prepare / modoff / restore (town, one profile, in this order, the middle with [Mods] fallout=0):
 * a 10mm pistol (Diablo's Short Bow row, there without the mod) with 7 of 12 shots and 77 rounds in reserve.
 */
void AutotestModOffRoundTrip(std::string_view mode, Player &player, int tick)
{
	constexpr uint32_t Seed = 0x5EED0720;
	if (mode == "prepare") {
		if (tick == 16) {
			Check("save slot 0", gSaveNumber == 0);
			player._pBaseStr = player._pStrength = 250;
			player._pBaseDex = player._pDexterity = 250;
			Item gun = Made(IndexOf("10mm Pistol"), Seed);
			gun._iCharges = 5;
			Hold(gun);
			player.falloutAmmo = 77;
			LogState("prepared");
			Check("prepared: 7 of 12, 77 in reserve", FalloutMagazine(Gun()) == 7 && player.falloutAmmo == 77);
			SaveGame();
			Finish("ammo prepare");
		}
		return;
	}
	if (tick == 16) {
		gSaveNumber = 0; // The prepared hero's slot.
		gamemenu_load_game(true);
		return;
	}
	if (tick != 24)
		return;
	const Item &hand = player.InvBody[INVLOC_HAND_LEFT];
	LogInfo("AUTOTEST ammo {} loaded: mod={} hand='{}' seed={:#x} charges={} member={}", mode, IsFalloutModActive(), hand.isEmpty() ? "-" : hand._iIName, hand._iSeed, hand._iCharges,
	    FalloutAutotestHasAmmoMember(gSaveNumber));
	Check(StrCat(mode, ": the pistol with its 5 shots fired"), !hand.isEmpty() && hand._iSeed == Seed && hand._iCharges == 5);
	Check(StrCat(mode, ": the member is there"), FalloutAutotestHasAmmoMember(gSaveNumber));
	if (mode == "modoff") {
		Check("mod off: ammunition off", !FalloutAmmoEnabled());
		SaveGame(); // Without the mod: the gun keeps its count in its record, the member stays as it is.
		Check("mod off: the member kept after saving", FalloutAutotestHasAmmoMember(gSaveNumber));
		Finish("ammo modoff");
	} else {
		LogState("mod on again");
		Check("mod on again: 7 of 12, 77 in reserve", FalloutMagazine(hand) == 7 && player.falloutAmmo == 77);
		Finish("ammo restore");
	}
}

/** Town: Slug's packs. */
void AutotestTown(Player &player, int tick)
{
	if (tick != 16)
		return;
	const int pinned = FalloutSmithPinnedItems();
	LogInfo("AUTOTEST ammo smith: pinned={} items={} first='{}' {} caps, second='{}' {} caps", pinned, SmithItems.size(), SmithItems.size() > 0 ? SmithItems[0]._iIName : "-",
	    SmithItems.size() > 0 ? SmithItems[0]._iIvalue : 0, SmithItems.size() > 1 ? SmithItems[1]._iIName : "-", SmithItems.size() > 1 ? SmithItems[1]._iIvalue : 0);
	Check("Slug sells both packs first", pinned == 5 && SmithItems.size() > 2 && SmithItems[0].IDidx == FalloutAmmoPackIndex(0) && SmithItems[1].IDidx == FalloutAmmoPackIndex(1));
	Check("prices 20 and 50 caps", SmithItems.size() > 1 && SmithItems[0]._iIvalue == 20 && SmithItems[1]._iIvalue == 50);
	// Caps to pay with.
	Item caps;
	MakeGoldStack(caps, 500);
	AutoPlaceItemInInventory(player, caps);
	player._pGold = CalculateGold(player);
	player.falloutAmmo = 300;
	const size_t items = SmithItems.size();
	const int gold = player._pGold;
	// Buy the small pack as a player does: the list, Enter on the first item, Yes.
	StartStore(TalkID::SmithBuy);
	CurrentTextLine = 5;
	StoreEnter();
	const bool confirm = ActiveStore == TalkID::Confirm;
	CurrentTextLine = 18;
	StoreEnter();
	LogInfo("AUTOTEST ammo bought small pack: confirm={} reserve={} caps {} -> {} items {} -> {} first='{}'", confirm, player.falloutAmmo, gold, player._pGold, items, SmithItems.size(),
	    SmithItems[0]._iIName);
	Check("small pack bought into the reserve", confirm && player.falloutAmmo == 340 && player._pGold == gold - 20);
	Check("the pack stays in Slug's list", SmithItems.size() == items && SmithItems[0].IDidx == FalloutAmmoPackIndex(0));
	int inInventory = 0;
	for (int i = 0; i < player._pNumInv; i++)
		inInventory += FalloutIsAmmoPack(player.InvList[i]) ? 1 : 0;
	Check("nothing in the inventory", inInventory == 0);
	// The large one (120) does not fit into 400 with 340.
	StartStore(TalkID::SmithBuy);
	CurrentTextLine = 9;
	StoreEnter();
	LogInfo("AUTOTEST ammo large pack with 340 of 400: store={} reserve={}", static_cast<int>(ActiveStore), player.falloutAmmo);
	Check("large pack refused, no room", ActiveStore == TalkID::NoRoom && player.falloutAmmo == 340);
	ActiveStore = TalkID::None;
	player.falloutAmmo = 0;
	StartStore(TalkID::SmithBuy);
	CurrentTextLine = 9;
	StoreEnter();
	CurrentTextLine = 18;
	StoreEnter();
	Check("large pack bought", player.falloutAmmo == 120 && player._pGold == gold - 70 && SmithItems.size() == items);
	StartStore(TalkID::SmithBuy);
	Shot("ammo_store", tick);
	ActiveStore = TalkID::None;
	Finish("ammo town");
}

} // namespace

bool FalloutAmmoAutotestActive()
{
	static const bool Active = std::getenv("FALLOUT_AUTOTEST_AMMO") != nullptr;
	return Active;
}

void FalloutAutotestAmmo(Player &player, int tick)
{
	static const std::string Mode = std::getenv("FALLOUT_AUTOTEST_AMMO") != nullptr ? std::getenv("FALLOUT_AUTOTEST_AMMO") : "";
	if (Mode == "prepare" || Mode == "modoff" || Mode == "restore") {
		AutotestModOffRoundTrip(Mode, player, tick);
		return;
	}
	if (leveltype == DTYPE_TOWN) {
		AutotestTown(player, tick);
		return;
	}
	Since++;
	if (tick > 3000) {
		Check("finished in time", false);
		Finish("ammo");
		return;
	}
	switch (Step) {
	case 0: {
		// The pistol in hand, a sword in the other set, a strong hero hard to kill.
		player._pBaseStr = player._pStrength = 250;
		player._pBaseDex = player._pDexterity = 250;
		player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(2000);
		Pistol = Made(IndexOf("10mm Pistol"), PistolSeed);
		Rifle = Made(IndexOf("Hunting Rifle"), RifleSeed);
		player.falloutSpareHands[0] = Made(IDI_WARRIOR, SwordSeed);
		player.falloutSpareHands[1].clear();
		player.falloutWeaponSet = 0;
		Hold(Pistol);
		player._pHitPoints = player._pMaxHP;
		player.falloutAmmo = FalloutAmmoStart();
		int best = -1;
		for (const Displacement d : { Displacement { 1, 0 }, Displacement { 0, 1 }, Displacement { -1, 0 }, Displacement { 0, -1 }, Displacement { 1, 1 }, Displacement { -1, -1 } }) {
			int free = 0;
			while (free < 4 && PosOkPlayer(player, player.position.tile + d * (free + 1)))
				free++;
			if (free > best) {
				best = free;
				Aim = d;
			}
		}
		LogState("start");
		Check("pistol found", Gun().IDidx == IndexOf("10mm Pistol") && FalloutIsGun(Gun()));
		Check("pistol: 12 shots, 1 round, 16 ticks", FalloutMagazineSize(Gun()) == 12 && FalloutRoundsPerShot(Gun()) == 1 && FalloutReloadTicks(Gun()) == 16);
		Check("rifle: 10 shots, 2 rounds, 24 ticks", FalloutMagazineSize(Rifle) == 10 && FalloutRoundsPerShot(Rifle) == 2 && FalloutReloadTicks(Rifle) == 24);
		Check("new gun full, start reserve 200", FalloutMagazine(Gun()) == 12 && player.falloutAmmo == 200 && FalloutAmmoCapacity(player) == 400);
		Next();
	} break;
	case 1: // The display as it starts, then fire with the button held until the magazine is empty.
		if (Since == 2)
			Shot("ammo_normal", tick);
		if (Since == 3)
			FireHeld(player, true);
		if (Since > 3 && FalloutReloading()) {
			ReloadStart = tick;
			LogState("magazine empty, reloading");
			Check("magazine empty, reserve untouched while reloading", FalloutMagazine(Gun()) == 0 && player.falloutAmmo == 200);
			Next();
		}
		if (Since > 400) {
			Check("magazine emptied by held fire", false);
			Next();
		}
		break;
	case 2:
		if (Since == 6) {
			Check("gun lowered while reloading", player._pmode == PM_STAND && player.currentSprite() == player.AnimInfo.currentSprite());
			Shot("ammo_reloading", tick);
		}
		if (!FalloutReloading()) {
			const int took = tick - ReloadStart;
			LogState("reloaded");
			LogInfo("AUTOTEST ammo reload took {} ticks (table {})", took, FalloutReloadTicks(Gun()));
			Check("reload took the table's time", took >= FalloutReloadTicks(Gun()) - 1 && took <= FalloutReloadTicks(Gun()) + 1);
			Check("full magazine, 12 rounds from the reserve", FalloutMagazine(Gun()) == 12 && player.falloutAmmo == 188);
			Next();
		}
		if (Since > 100) {
			Check("reload ended", false);
			Next();
		}
		break;
	case 3: // The held button goes on firing.
		if (FalloutMagazine(Gun()) < 12) {
			LogState("firing again");
			Check("held fire resumed after the reload", true);
			FireHeld(player, false);
			Next();
		}
		if (Since > 60) {
			Check("held fire resumed after the reload", false);
			FireHeld(player, false);
			Next();
		}
		break;
	case 4: // Partial reload: 5 rounds for the pistol, then 7 for the rifle (3 shots, 1 round left).
		if (Since == 10) {
			player.Stop();
			Empty(Gun());
			player.falloutAmmo = 5;
		}
		if (Since == 11)
			Check("reload starts by itself", FalloutReloading());
		if (Since == 30) {
			LogState("partial pistol");
			Check("partial: 5 shots, reserve 0", !FalloutReloading() && FalloutMagazine(Gun()) == 5 && player.falloutAmmo == 0);
			Shot("ammo_low", tick);
			Rifle._iCharges = 10;
			Hold(Rifle);
			player.falloutAmmo = 7;
		}
		if (Since == 31)
			Mark = FalloutReloadTotal();
		if (Since == 60) {
			LogState("partial rifle");
			Check("rifle partial: 3 shots for 6 rounds, 1 left", !FalloutReloading() && Mark == 24 && FalloutMagazine(Gun()) == 3 && player.falloutAmmo == 1);
			Hold(Pistol);
			player.falloutAmmo = 30;
			Empty(Gun());
			Next();
		}
		break;
	case 5: // A weapon swap during the reload interrupts it; nothing is made or lost; back to the gun, it reloads.
		if (Since == 4) {
			Mark = RoundsHeld();
			Check("reloading before the swap", FalloutReloading() && FalloutReloadDone() >= 2);
			const int interrupted = FalloutReloadsInterrupted();
			FalloutSwapWeaponSetsNow(player);
			FalloutAmmoTick();
			LogState("swapped to the sword mid-reload");
			Check("swap interrupts the reload", !FalloutReloading() && FalloutReloadsInterrupted() == interrupted + 1 && player.falloutWeaponSet == 1);
			Check("no round made or lost by the swap", RoundsHeld() == Mark && player.falloutAmmo == 30 && FalloutMagazine(player.falloutSpareHands[0]) == 0);
		}
		if (Since == 6)
			Shot("ammo_melee", tick);
		if (Since == 8) {
			FalloutSwapWeaponSetsNow(player);
			LogState("pistol back");
		}
		if (Since == 9)
			Check("reload starts again with the gun", FalloutReloading() && FalloutReloadDone() <= 1);
		if (Since == 30) {
			LogState("reloaded after the swap");
			Check("reloaded after the swap", FalloutMagazine(Gun()) == 12 && player.falloutAmmo == 18 && RoundsHeld() == Mark);
			Empty(Gun());
			player.falloutAmmo = 30;
			Next();
		}
		break;
	case 6: { // A walk during the reload interrupts it.
		if (Since == 4) {
			Mark = FalloutReloadsInterrupted();
			Check("reloading before the walk", FalloutReloading());
			NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, player.position.tile + Aim * 2);
		}
		if (Since > 4 && Since < 40 && player.isWalking() && Mark >= 0 && FalloutReloadsInterrupted() == Mark + 1) {
			LogState("walking");
			Check("walking interrupts the reload, nothing moved", !FalloutReloading() && player.falloutAmmo == 30 && FalloutMagazine(Gun()) == 0);
			Mark = -1;
		}
		if (Since == 70) {
			LogState("after the walk");
			Check("walk interrupted the reload", Mark == -1);
			Check("reloaded after the walk", !FalloutReloading() && FalloutMagazine(Gun()) == 12 && player.falloutAmmo == 18);
			Next();
		}
	} break;
	case 7: { // Out of ammo: no shot, a message, the auto melee hook.
		auto &option = GetOptions().Gameplay.falloutAutoMelee;
		if (Since == 0) {
			option.SetValue(false);
			Empty(Gun());
			player.falloutAmmo = 0;
			Mark = FalloutOutOfAmmoCount();
			ShotsBefore = Gun()._iCharges;
			FireHeld(player, true);
		}
		if (Since == 4) {
			LogState("out of ammo");
			LogInfo("AUTOTEST ammo out of ammo: events={} message='{}' mode={}", FalloutOutOfAmmoCount() - Mark, DiabloMsgTexts().empty() ? "" : DiabloMsgTexts().front(),
			    static_cast<int>(player._pmode));
			Check("out of ammo told once", FalloutOutOfAmmoCount() == Mark + 1 && MessageSays("Out of ammo."));
			Check("no shot fired", player._pmode != PM_RATTACK && Gun()._iCharges == ShotsBefore && !FalloutReloading());
			Check("auto melee off: the gun stays", player.falloutWeaponSet == 0);
			Shot("ammo_out", tick, true);
			FireHeld(player, false);
		}
		if (Since == 20) {
			option.SetValue(true);
			FireHeld(player, true);
		}
		if (Since == 24) {
			FireHeld(player, false);
			LogState("out of ammo, auto melee on");
			Check("auto melee on: the sword in hand", player.falloutWeaponSet == 1 && !player.UsesRangedWeapon());
			FalloutSwapWeaponSetsNow(player);
			option.SetValue(false);
			player.Stop();
			Next();
		}
	} break;
	case 8: { // Packs picked up: up to the capacity, the rest left lying; the rest picked up later.
		if (Since == 0) {
			Gun()._iCharges = 0; // Full: no reload takes from the reserve meanwhile.
			player.falloutAmmo = FalloutAmmoCapacity(player) - 5;
			FalloutSpawnItem(player.position.tile, static_cast<_item_indexes>(FalloutAmmoPackIndex(0)), false);
			FalloutSpawnItem(player.position.tile, static_cast<_item_indexes>(FalloutAmmoPackIndex(1)), false);
		}
		if (Since == 30) {
			const int small = PackNear(0);
			Check("small pack on the ground", small >= 0);
			if (small < 0) {
				Next();
				break;
			}
			const int before = PacksOnGround();
			AutoGetItem(player, &Items[small], small);
			LogInfo("AUTOTEST ammo picked up a small pack with 395 of 400: reserve={} packs on the ground {} -> {} rounds left in it={} inventory={}", player.falloutAmmo, before,
			    PacksOnGround(), FalloutPackRounds(Items[small]), player._pNumInv);
			Check("reserve filled to the capacity, 35 rounds left lying", player.falloutAmmo == 400 && PacksOnGround() == before && FalloutPackRounds(Items[small]) == 35);
			Check("reserve full told", MessageSays("Sorry, you cannot carry that much."));
			Shot("ammo_pack_left", tick, true);
			player.falloutAmmo = 300;
			AutoGetItem(player, &Items[small], small);
			LogInfo("AUTOTEST ammo picked up the rest: reserve={} packs on the ground {}", player.falloutAmmo, PacksOnGround());
			Check("rest picked up, pack gone", player.falloutAmmo == 335 && PacksOnGround() == before - 1);
			const int large = PackNear(1);
			if (large >= 0) {
				player.falloutAmmo = 50;
				InvGetItem(player, large); // With the inventory open: into the reserve, never into hand.
				Check("large pack through the inventory pickup", player.falloutAmmo == 170 && player.HoldItem.isEmpty() && PacksOnGround() == before - 2);
				NewCursor(CURSOR_HAND);
			}
			int inInventory = 0;
			for (int i = 0; i < player._pNumInv; i++)
				inInventory += FalloutIsAmmoPack(player.InvList[i]) ? 1 : 0;
			Check("no pack in the inventory", inInventory == 0);
			Next();
		}
	} break;
	case 9: { // Forced drops: a monster killed and a chest opened.
		if (Since == 0) {
			FalloutForceAmmoDrops(true);
			Mark = PacksOnGround();
			Monster *victim = nullptr;
			size_t type = 1;
			while (type < LevelMonsterTypeCount && (LevelMonsterTypes[type].placeFlags & PLACE_SCATTER) == 0)
				type++;
			for (int distance = 3; victim == nullptr && type < LevelMonsterTypeCount && distance < 9; distance++) {
				for (const Displacement d : { Displacement { distance, 0 }, Displacement { 0, distance }, Displacement { -distance, 0 }, Displacement { 0, -distance } }) {
					if (victim == nullptr && PosOkPlayer(player, player.position.tile + d))
						victim = AddMonster(player.position.tile + d, Direction::South, type, true);
				}
			}
			Check("a monster to kill", victim != nullptr);
			if (victim != nullptr)
				M_StartKill(*victim, player);
			const int afterMonster = PacksOnGround();
			LogInfo("AUTOTEST ammo forced monster drop: packs {} -> {}", Mark, afterMonster);
			Check("the monster dropped both packs", afterMonster == Mark + 2);
			Object *chest = nullptr;
			for (int distance = 2; chest == nullptr && distance < 9; distance++) {
				for (const Displacement d : { Displacement { -distance, 0 }, Displacement { 0, -distance }, Displacement { distance, distance } }) {
					const Point at = player.position.tile + d;
					if (chest == nullptr && PosOkPlayer(player, at) && dObject[at.x][at.y] == 0)
						chest = AddObject(OBJ_CHEST1, at);
				}
			}
			Check("a chest to open", chest != nullptr);
			if (chest != nullptr)
				OperateObject(player, *chest);
			LogInfo("AUTOTEST ammo forced chest drop: packs {} -> {}", afterMonster, PacksOnGround());
			Check("the chest held both packs", PacksOnGround() == afterMonster + 2);
			FalloutForceAmmoDrops(false);
		}
		if (Since == 40) {
			Shot("ammo_drops", tick);
			Next();
		}
	} break;
	case 10: // Saved mid-magazine, changed, loaded.
		if (Since == 0) {
			Hold(Pistol);
			Gun()._iCharges = 5;
			player.falloutAmmo = 40;
			SaveGame();
			Check("the save has the member", FalloutAutotestHasAmmoMember(gSaveNumber));
			Gun()._iCharges = 0;
			player.falloutAmmo = 0;
			gamemenu_load_game(true);
		}
		if (Since == 6) {
			LogState("loaded mid-magazine");
			Check("loaded: 7 in the magazine, 40 in reserve", FalloutMagazine(Gun()) == 7 && player.falloutAmmo == 40 && Gun()._iSeed == PistolSeed);
			Empty(Gun());
		}
		if (Since == 12) {
			Mark = FalloutReloadDone();
			LogState("saved mid-reload");
			Check("reloading when saved", FalloutReloading() && Mark > 0);
			SaveGame();
			gamemenu_load_game(true);
		}
		if (Since == 13) {
			LogState("loaded mid-reload");
			Check("the reload goes on after loading", FalloutReloading() && FalloutReloadDone() >= Mark && player.falloutAmmo == 40 && FalloutMagazine(Gun()) == 0);
			Shot("ammo_reloading_loaded", tick);
		}
		if (Since == 40) {
			LogState("reloaded after loading");
			Check("reloaded after loading", FalloutMagazine(Gun()) == 12 && player.falloutAmmo == 28);
			Next();
		}
		break;
	case 11: // A save from before: no member. Start reserve, magazines as they are (full in an old save).
		if (Since == 0) {
			Gun()._iCharges = 0;
			player.falloutAmmo = 99;
			SaveGame();
			FalloutAutotestRemoveSaveMember(gSaveNumber, "falloutAmmo");
			Check("member removed", !FalloutAutotestHasAmmoMember(gSaveNumber));
			gamemenu_load_game(true);
		}
		if (Since == 6) {
			LogState("old save");
			Check("old save: start reserve, full magazine", player.falloutAmmo == FalloutAmmoStart() && FalloutMagazine(Gun()) == 12 && !FalloutReloading());
			Next();
		}
		break;
	case 12: // Without the mod the member stays as it is.
		if (Since == 0) {
			player.falloutAmmo = 77;
			SaveGame();
			FalloutSimulateAmmoModOff(true);
			gamemenu_load_game(true);
		}
		if (Since == 6) {
			player.falloutAmmo = 3; // Whatever the hero has without the mod is not saved.
			Gun()._iCharges = 0;
			FireHeld(player, true);
		}
		if (Since == 30) {
			FireHeld(player, false);
			LogInfo("AUTOTEST ammo mod off: shots counted={} member={}", Gun()._iCharges, FalloutAutotestHasAmmoMember(gSaveNumber));
			Check("mod off: shots cost nothing", Gun()._iCharges == 0);
			player.Stop();
			SaveGame();
			Check("mod off: the member is kept", FalloutAutotestHasAmmoMember(gSaveNumber));
			FalloutSimulateAmmoModOff(false);
			gamemenu_load_game(true);
		}
		if (Since == 36) {
			LogState("mod on again");
			Check("mod on again: reserve 77 from the kept member", player.falloutAmmo == 77);
			Next();
		}
		break;
	case 13: { // Items dropped and picked up through the game's commands keep their magazines.
		constexpr uint32_t SyncSeed = 0x5EED0710;
		constexpr uint32_t PutSeed = 0x5EED0711;
		static int packsBefore = 0;
		if (Since == 0) {
			player.Stop();
			Hold(Pistol);
			Item cursorGun = Made(IndexOf("10mm Pistol"), SyncSeed);
			cursorGun._iCharges = 4;
			player.HoldItem = cursorGun;
			NewCursor(player.HoldItem);
			FalloutSpawnItem(player.position.tile, IDI_HEAL, false);
		}
		if (Since == 4) {
			// Picking up with an item on the cursor drops that one with CMD_SYNCPUTITEM (rebuilt from the message).
			const int potion = NearestOf(IDI_HEAL);
			Check("a potion to pick up", potion >= 0);
			if (potion >= 0)
				InvGetItem(player, potion);
		}
		if (Since == 12) {
			LogInfo("AUTOTEST ammo synced drop: gun on the ground={} charges={}", GroundSeed(SyncSeed) >= 0, ChargesOf(SyncSeed));
			Check("a gun dropped by CMD_SYNCPUTITEM keeps 8 of 12", GroundSeed(SyncSeed) >= 0 && ChargesOf(SyncSeed) == 4);
			player.HoldItem.clear();
			NewCursor(CURSOR_HAND);
			if (GroundSeed(SyncSeed) >= 0)
				NetSendCmdGItem(true, CMD_REQUESTAGITEM, player, static_cast<uint8_t>(GroundSeed(SyncSeed)));
		}
		if (Since == 24) {
			const Item *gun = CarriedSeed(SyncSeed);
			LogInfo("AUTOTEST ammo picked up by CMD_REQUESTAGITEM: carried={} charges={}", gun != nullptr, gun != nullptr ? gun->_iCharges : -1);
			Check("picked up by the command path, still 8 of 12", gun != nullptr && gun->_iCharges == 4 && GroundSeed(SyncSeed) < 0);
			// A real drop (CMD_PUTITEM from limbo) with a pack left lying (CMD_SPAWNITEM) sent before it lands.
			Item putGun = Made(IndexOf("10mm Pistol"), PutSeed);
			putGun._iCharges = 7;
			player.HoldItem = putGun;
			NewCursor(player.HoldItem);
			FalloutSpawnItem(player.position.tile, static_cast<_item_indexes>(FalloutAmmoPackIndex(0)), false);
		}
		if (Since == 30) {
			packsBefore = PacksOnGround();
			player.falloutAmmo = FalloutAmmoCapacity(player);
			IsStashOpen = true;
			CloseStash(); // Drops the cursor's gun: CMD_PUTITEM, the item waits in limbo.
			const int pack = PackNear(0);
			if (pack >= 0)
				AutoGetItem(player, &Items[pack], pack); // Reserve full: the pack stays, CMD_SPAWNITEM.
		}
		if (Since == 42) {
			LogInfo("AUTOTEST ammo put with a pack left lying meanwhile: gun copies={} charges={} packs {} -> {}", GroundSeedCount(PutSeed), ChargesOf(PutSeed), packsBefore, PacksOnGround());
			Check("CMD_PUTITEM puts the gun from limbo, not the pack", GroundSeedCount(PutSeed) == 1 && ChargesOf(PutSeed) == 7 && PacksOnGround() == packsBefore);
			Next();
		}
	} break;
	case 14: { // Stash, a save, the hero alone read from the save, a death that drops the gun.
		constexpr uint32_t StashGunSeed = 0x5EED0712;
		if (Since == 0) {
			Item stashGun = Made(IndexOf("10mm Pistol"), StashGunSeed);
			stashGun._iCharges = 3;
			Check("gun into the stash", AutoPlaceItemInStash(stashGun, true));
			Stash.dirty = true;
			Hold(Pistol);
			Gun()._iCharges = 6;
			player.falloutAmmo = 50;
			SaveGame();
			Gun()._iCharges = 0;
			player.falloutAmmo = 0;
			if (Item *inStash = StashSeed(StashGunSeed))
				inStash->_iCharges = 0;
			gamemenu_load_game(true);
		}
		if (Since == 6) {
			const Item *inStash = StashSeed(StashGunSeed);
			LogInfo("AUTOTEST ammo loaded: hand charges={} stash gun charges={} reserve={}", Gun()._iCharges, inStash != nullptr ? inStash->_iCharges : -1, player.falloutAmmo);
			Check("loaded: hand 6 of 12, stash gun 9 of 12, reserve 50", Gun()._iCharges == 6 && inStash != nullptr && inStash->_iCharges == 3 && player.falloutAmmo == 50);
		}
		if (Since == 8) {
			// The hero alone, as at the start of a game: the packed hero record (UnPackItem).
			const Point tile = player.position.tile;
			const uint8_t level = player.plrlevel;
			const bool setLevel = player.plrIsOnSetLevel;
			Gun()._iCharges = 0;
			player.falloutAmmo = 0;
			pfile_read_player_from_save(gSaveNumber, player);
			player.plractive = true; // UnPackPlayer resets the whole hero; a game start sets this again (multi.cpp).
			player.position.tile = player.position.future = player.position.old = tile;
			player.plrlevel = level;
			player.plrIsOnSetLevel = setLevel;
			ResetPlayerGFX(player);
			SetPlrAnims(player);
			CalcPlrInv(player, true);
			StartStand(player, player._pdir);
			LogInfo("AUTOTEST ammo hero read alone: hand '{}' charges={} reserve={} owns the level={}", Gun()._iIName, Gun()._iCharges, player.falloutAmmo, player.isLevelOwnedByLocalClient());
			Check("hero read alone: active, owns the level", player.plractive && player.isLevelOwnedByLocalClient());
			Check("hero read alone: 6 of 12, reserve 50", Gun()._iSeed == PistolSeed && Gun()._iCharges == 6 && player.falloutAmmo == 50);
		}
		if (Since == 12) {
			LogInfo("AUTOTEST ammo backpack before the death: {} items", player._pNumInv);
			for (int i = player._pNumInv - 1; i >= 0; i--)
				player.RemoveInvItem(i, false); // Room for the gun to come back into.
			Gun()._iCharges = 5;
			StartPlayerKill(player, DeathReason::MonsterOrTrap); // Drops the hands around the body.
			LogInfo("AUTOTEST ammo death: gun on the ground={} charges={}", GroundSeed(PistolSeed) >= 0, ChargesOf(PistolSeed));
			Check("the gun dropped at death keeps 7 of 12", GroundSeed(PistolSeed) >= 0 && ChargesOf(PistolSeed) == 5);
		}
		if (Since == 40) {
			ApplyResurrect(player);
			player._pBaseStr = player._pStrength = 250;
			player._pBaseDex = player._pDexterity = 250;
		}
		if (Since >= 44 && Since < 80 && Since % 6 == 2 && GroundSeed(PistolSeed) >= 0 && CarriedSeed(PistolSeed) == nullptr)
			NetSendCmdGItem(true, CMD_REQUESTAGITEM, player, static_cast<uint8_t>(GroundSeed(PistolSeed))); // As a click does.
		if (Since == 84) {
			Item *gun = CarriedSeed(PistolSeed);
			LogInfo("AUTOTEST ammo picked up after death: carried={} charges={}", gun != nullptr, gun != nullptr ? gun->_iCharges : -1);
			Check("picked up again, still 7 of 12", gun != nullptr && gun->_iCharges == 5);
			if (gun != nullptr) {
				const Item copy = *gun;
				gun->clear();
				for (int i = player._pNumInv - 1; i >= 0; i--) {
					if (player.InvList[i].isEmpty())
						player.RemoveInvItem(i, false);
				}
				Hold(copy);
			}
			Next();
		}
	} break;
	case 15: { // Unreadable members: kept, locked (no reload, no pickup), no rounds handed out, unlocked once missing.
		static int kind = 0;
		static uint32_t sum = 0;
		if (Since == 0) {
			player.Stop();
			Empty(Gun());
			player.falloutAmmo = 40;
			SaveGame();
			FalloutAutotestRewriteAmmo(gSaveNumber, kind);
			sum = FalloutAutotestAmmoChecksum(gSaveNumber);
			gamemenu_load_game(true);
		}
		if (Since == 6) {
			LogState(StrCat("unreadable kind ", kind));
			Check(StrCat("unreadable ", kind, ": locked, reserve 0"), FalloutAmmoUnreadable() && player.falloutAmmo == 0 && !FalloutReloading());
			FalloutSpawnItem(player.position.tile, static_cast<_item_indexes>(FalloutAmmoPackIndex(0)), false);
		}
		if (Since == 30) {
			const int pack = PackNear(0);
			if (pack >= 0)
				AutoGetItem(player, &Items[pack], pack);
			Check(StrCat("unreadable ", kind, ": no reload, the pack left lying"), FalloutMagazine(Gun()) == 0 && player.falloutAmmo == 0 && pack >= 0 && FalloutPackRounds(Items[pack]) == 40);
			FireHeld(player, true);
		}
		if (Since == 34) {
			FireHeld(player, false);
			Check(StrCat("unreadable ", kind, ": the empty gun says so"), MessageSays("The ammo of this save can't be read: no reloading") && FalloutMagazine(Gun()) == 0);
			if (kind == 0)
				Shot("ammo_unreadable", tick, true);
			player.Stop();
			SaveGame();
			Check(StrCat("unreadable ", kind, ": member kept byte for byte"), FalloutAutotestAmmoChecksum(gSaveNumber) == sum && sum != 0);
			gamemenu_load_game(true);
		}
		if (Since == 40) {
			Check(StrCat("unreadable ", kind, ": loaded again, still no rounds"), FalloutAmmoUnreadable() && player.falloutAmmo == 0);
			if (++kind < 4) {
				Since = -1;
				break;
			}
			FalloutAutotestRemoveSaveMember(gSaveNumber, "falloutAmmo");
			gamemenu_load_game(true);
		}
		if (Since == 46) {
			LogState("member removed");
			Check("member missing: unlocked, start reserve", !FalloutAmmoUnreadable() && player.falloutAmmo == FalloutAmmoStart());
			Next();
		}
	} break;
	case 16: { // A carried pack (old save, network): its rounds go into the reserve; the info box and the HUD.
		if (Since == 0) {
			player.falloutAmmo = FalloutAmmoCapacity(player) - 10;
			Item pack;
			GetItemAttrs(pack, static_cast<_item_indexes>(FalloutAmmoPackIndex(1)), 1);
			pack._iSeed = 0x5EED0730;
			Check("a pack put into the backpack", AutoPlaceItemInInventory(player, pack));
		}
		if (Since == 3) {
			int packs = 0;
			int left = 0;
			bool witchRefuses = false;
			for (int i = 0; i < player._pNumInv; i++) {
				if (FalloutIsAmmoPack(player.InvList[i])) {
					packs++;
					left += FalloutPackRounds(player.InvList[i]);
					witchRefuses = !WitchWillBuy(player.InvList[i]);
				}
			}
			LogInfo("AUTOTEST ammo carried pack: reserve={} packs={} rounds left={}", player.falloutAmmo, packs, left);
			Check("carried pack: 10 into the reserve, 110 left in it", player.falloutAmmo == FalloutAmmoCapacity(player) && packs == 1 && left == 110);
			Check("the witch does not buy the pack", witchRefuses);
			player.falloutAmmo = 0;
		}
		if (Since == 5) {
			int packs = 0;
			for (int i = 0; i < player._pNumInv; i++)
				packs += FalloutIsAmmoPack(player.InvList[i]) ? 1 : 0;
			Check("the rest taken, the pack gone", packs == 0 && player.falloutAmmo == 110);
			// A gun with two powers: the ammo sits on the damage line, the requirements stay in the five lines.
			Item &gun = Gun();
			gun._iMagical = ITEM_QUALITY_MAGIC;
			gun._iPrePower = IPL_TOHIT;
			gun._iPLToHit = 10;
			gun._iSufPower = IPL_DEX;
			gun._iPLDex = 5;
			gun._iIdentified = true;
			CopyUtf8(gun._iIName, "Sharp 10mm Pistol of Skill", sizeof(gun._iIName));
			gun._iCharges = 3;
			gun._iMinDex = 30; // A requirements line (the 10mm pistol has none of its own).
			InfoString = StringOrView {};
			PrintItemDetails(gun);
			const std::string info(InfoString.str());
			const size_t lines = std::count(info.begin(), info.end(), '\n') + 1;
			LogInfo("AUTOTEST ammo info box: {} lines '{}'", lines, info);
			Check("gun info: ammo on the damage line, requirements kept", info.find("Ammo: 9/12") != std::string::npos && info.find("Required:") != std::string::npos && lines <= 4);
			// The HUD with three durability warnings (helmet, armor, gun).
			player.InvBody[INVLOC_HEAD] = Made(FirstOf(ItemType::Helm), 0x5EED0731);
			player.InvBody[INVLOC_CHEST] = Made(FirstOf(ItemType::LightArmor), 0x5EED0732);
			for (Item *worn : { &player.InvBody[INVLOC_HEAD], &player.InvBody[INVLOC_CHEST], &gun })
				worn->_iDurability = 1;
			CalcPlrInv(player, true);
		}
		if (Since == 8)
			Shot("ammo_durability", tick);
		if (Since == 10) {
			// The info box of that gun under the mouse in the inventory.
			invflag = true;
			const Rectangle slot = InvRect[SLOTXY_HAND_LEFT];
			MousePosition = GetPanelPosition(UiPanels::Inventory, slot.position + Displacement { slot.size.width / 2, slot.size.height / 2 });
		}
		if (Since == 14) {
			LogInfo("AUTOTEST ammo hovered gun: '{}'", InfoString.str());
			Shot("ammo_info", tick);
			invflag = false;
			MousePosition = { 10, 10 };
			Next();
		}
	} break;
	case 17: { // A carried pack waits while the caps split dialog holds a backpack index.
		static int goldBefore = 0;
		const auto gridOk = [&player]() {
			std::vector<bool> anchored(player._pNumInv, false);
			for (const int8_t cell : player.InvGrid) {
				const int index = std::abs(cell) - 1;
				if (cell == 0)
					continue;
				if (index >= player._pNumInv)
					return false;
				if (cell > 0)
					anchored[index] = true;
			}
			return std::all_of(anchored.begin(), anchored.end(), [](bool a) { return a; });
		};
		const auto find = [&player](auto pred) {
			for (int i = 0; i < player._pNumInv; i++) {
				if (pred(player.InvList[i]))
					return i;
			}
			return -1;
		};
		const auto isGold = [](const Item &item) { return item._itype == ItemType::Gold; };
		const auto isPotion = [](const Item &item) { return item._iSeed == 0x5EED0741; };
		if (Since == 0) {
			for (int i = player._pNumInv - 1; i >= 0; i--)
				player.RemoveInvItem(i, false);
			player.falloutAmmo = FalloutAmmoCapacity(player); // Full: the pack stays carried for now.
			Item pack;
			GetItemAttrs(pack, static_cast<_item_indexes>(FalloutAmmoPackIndex(1)), 1);
			pack._iSeed = 0x5EED0740;
			Item caps;
			MakeGoldStack(caps, 500);
			Item potion = Made(IDI_HEAL, 0x5EED0741);
			const bool placed = AutoPlaceItemInInventory(player, pack) && AutoPlaceItemInInventory(player, caps) && AutoPlaceItemInInventory(player, potion);
			Check("split: pack, caps and a potion in the backpack", placed);
			player._pGold = CalculateGold(player);
			goldBefore = player._pGold;
			invflag = true;
			const int gold = find(isGold);
			if (!placed || gold < 0) {
				Next(); // Nothing to split: the failure is counted, the steps go on.
				break;
			}
			OpenGoldDrop(static_cast<int8_t>(INVITEM_INV_FIRST + gold), player.InvList[gold]._ivalue);
			player.falloutAmmo = 0; // The pack would fit now: it must wait for the dialog.
			LogInfo("AUTOTEST ammo split opened: pack at {}, caps at {}, potion at {}", find([](const Item &item) { return FalloutIsAmmoPack(item); }), gold, find(isPotion));
		}
		if (Since == 4) {
			const int pack = find([](const Item &item) { return FalloutIsAmmoPack(item); });
			Check("split open: the pack waits, nothing moved", pack == 0 && player.falloutAmmo == 0 && find(isGold) == 1 && find(isPotion) == 2 && gridOk());
			Shot("ammo_caps_split", tick);
			SDL_Event typed {};
			typed.type = SDL_TEXTINPUT;
			std::strcpy(typed.text.text, "100"); // As typed on the keyboard.
			HandleGoldDropTextInputEvent(typed);
			control_drop_gold(SDLK_RETURN);
			const int gold = find(isGold);
			LogInfo("AUTOTEST ammo split done: caps item {} value {} cursor {} potion at {} total {}", gold, gold >= 0 ? player.InvList[gold]._ivalue : -1, player.HoldItem._ivalue, find(isPotion),
			    player._pGold);
			Check("split: 100 caps on the cursor, 400 left, potion intact", gold == 1 && player.InvList[gold]._ivalue == 400 && player.HoldItem._itype == ItemType::Gold
			        && player.HoldItem._ivalue == 100 && find(isPotion) == 2 && gridOk());
		}
		if (Since == 8) {
			const int gold = find(isGold);
			LogInfo("AUTOTEST ammo after the split: reserve {} packs {} caps {} potion at {}", player.falloutAmmo, find([](const Item &item) { return FalloutIsAmmoPack(item); }),
			    gold >= 0 ? player.InvList[gold]._ivalue : -1, find(isPotion));
			Check("dialog closed: the pack taken, caps and potion intact", player.falloutAmmo == 120 && find([](const Item &item) { return FalloutIsAmmoPack(item); }) < 0 && gold >= 0
			        && player.InvList[gold]._ivalue == 400 && find(isPotion) >= 0 && gridOk());
			player.HoldItem.clear();
			NewCursor(CURSOR_HAND);
			player._pGold = CalculateGold(player);
			Check("caps: 400 left with the hero (100 were on the cursor)", player._pGold == goldBefore - 100);
			// The visual store clears ActiveStore but also lists backpack slots: the pack waits there too.
			Item pack;
			GetItemAttrs(pack, static_cast<_item_indexes>(FalloutAmmoPackIndex(1)), 1);
			pack._iSeed = 0x5EED0742;
			player.falloutAmmo = 0;
			IsVisualStoreOpen = true; // Only the flag: the vendors stand in town.
			Check("a pack before the visual store", AutoPlaceItemInInventory(player, pack));
		}
		if (Since == 12) {
			const int pack = find([](const Item &item) { return FalloutIsAmmoPack(item); });
			LogInfo("AUTOTEST ammo visual store open: pack at {} reserve {}", pack, player.falloutAmmo);
			Check("visual store open: the pack waits", pack >= 0 && player.falloutAmmo == 0 && gridOk());
			IsVisualStoreOpen = false;
		}
		if (Since == 15) {
			Check("visual store closed: the pack taken", find([](const Item &item) { return FalloutIsAmmoPack(item); }) < 0 && player.falloutAmmo == 120 && gridOk());
			invflag = false;
			Next();
		}
	} break;
	case 18: { // The item under the mouse follows when a pack before it is taken, before the cursor is looked at again.
		const auto find = [&player](uint32_t seed) {
			for (int i = 0; i < player._pNumInv; i++) {
				if (player.InvList[i]._iSeed == seed)
					return i;
			}
			return -1;
		};
		const auto gridOk = [&player]() {
			for (const int8_t cell : player.InvGrid) {
				if (cell != 0 && (std::abs(cell) - 1 >= player._pNumInv || player.InvList[std::abs(cell) - 1].isEmpty()))
					return false;
			}
			return true;
		};
		constexpr uint32_t PackSeed = 0x5EED0750;
		constexpr uint32_t HealSeed = 0x5EED0751;
		constexpr uint32_t ManaSeed = 0x5EED0752;
		if (Since == 0) {
			for (int i = player._pNumInv - 1; i >= 0; i--)
				player.RemoveInvItem(i, false);
			player.Stop();
			player.falloutAmmo = FalloutAmmoCapacity(player);
			Item pack;
			GetItemAttrs(pack, static_cast<_item_indexes>(FalloutAmmoPackIndex(0)), 1);
			pack._iSeed = PackSeed;
			const bool placed = AutoPlaceItemInInventory(player, pack) && AutoPlaceItemInInventory(player, Made(IDI_HEAL, HealSeed))
			    && AutoPlaceItemInInventory(player, Made(IDI_MANA, ManaSeed));
			Check("hover: pack, healing and rad potion in the backpack", placed && find(PackSeed) == 0 && find(HealSeed) == 1 && find(ManaSeed) == 2);
			if (!placed) {
				Next();
				break;
			}
			invflag = true;
			pcursinvitem = static_cast<int8_t>(INVITEM_INV_FIRST + 1); // The mouse on the healing potion.
			player.falloutAmmo = 0;
			FalloutAmmoTick(); // The pack goes into the reserve; the right click comes before the cursor refresh.
			const int8_t hovered = pcursinvitem;
			UseInvItem(hovered);
			LogInfo("AUTOTEST ammo hover after a pack: hovered {} items {} pack {} heal {} rad {} reserve {}", hovered, player._pNumInv, find(PackSeed), find(HealSeed), find(ManaSeed), player.falloutAmmo);
			Check("hover follows: the healing potion used, the rad potion kept", hovered == INVITEM_INV_FIRST + 0 && player._pNumInv == 1 && find(PackSeed) < 0 && find(HealSeed) < 0
			        && find(ManaSeed) == 0 && player.falloutAmmo == 40 && gridOk());
			// A hovered pack that is taken is no longer under the mouse.
			Item second;
			GetItemAttrs(second, static_cast<_item_indexes>(FalloutAmmoPackIndex(0)), 1);
			second._iSeed = PackSeed;
			player.falloutAmmo = FalloutAmmoCapacity(player);
			Check("a second pack in the backpack", AutoPlaceItemInInventory(player, second));
			pcursinvitem = static_cast<int8_t>(INVITEM_INV_FIRST + find(PackSeed));
			player.falloutAmmo = 0;
			FalloutAmmoTick();
			LogInfo("AUTOTEST ammo hovered pack taken: pcursinvitem {} items {}", pcursinvitem, player._pNumInv);
			Check("the taken pack leaves the mouse", pcursinvitem == -1 && find(PackSeed) < 0 && find(ManaSeed) == 0 && gridOk());
			invflag = false;
		}
		if (Since == 3)
			Next();
	} break;
	case 19:
		if (Since == 2) {
			Check("the save loads without a crash after everything", MyPlayer != nullptr);
			LogInfo("AUTOTEST ammo reloads completed={} interrupted={} out_of_ammo={}", FalloutReloadsCompleted(), FalloutReloadsInterrupted(), FalloutOutOfAmmoCount());
			Finish("ammo");
		}
		break;
	default:
		break;
	}
}

} // namespace devilution
