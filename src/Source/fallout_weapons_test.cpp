/**
 * @file fallout_weapons_test.cpp
 *
 * Fallout 2 mod: autotest of the two weapon sets (FALLOUT_AUTOTEST_SWAP=1 with FALLOUT_AUTOTEST=1, a dungeon level or
 * the town; fallout_weapons.hpp). Set 1 is the 10mm pistol (two-handed), set 2 a magic sword with worn durability and a
 * shield. The bound key swaps (stats, sprites, inventory screens), a swap during a shot waits for its end, refusals
 * (store, death), a double press, an item on the cursor and the belt stay, a hero too weak shows the sword red, the
 * auto melee hook, save and load with each set in hand, the mod-off simulation, a rebound key and the default bindings
 * (no other key or gamepad action on them). Logs AUTOTEST swap ... and ends with AUTOTEST PASS swap.
 */
#include "fallout_weapons.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#include "capture.h"
#include "controls/keymapper.hpp"
#include "cursor.h"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "fallout_ammo.hpp"
#include "fallout_combat.hpp"
#include "fallout_mod.hpp"
#include "fallout_looks.hpp"
#include "gamemenu.h"
#include "inv.h"
#include "items.h"
#include "levels/gendung.h"
#include "loadsave.h"
#include "menu.h"
#include "monster.h"
#include "missiles.h"
#include "minitext.h"
#include "msg.h"
#include "options.h"
#include "panels/ui_panels.hpp"
#include "pfile.h"
#include "control/control.hpp"
#include "player.h"
#include "qol/stash.h"
#include "stores.h"
#include "tables/itemdat.h"
#include "utils/log.hpp"
#include "utils/sdl_compat.h"

namespace devilution {

namespace {

int Failures = 0;
int Step = 0;
int Since = 0;

void Check(std::string_view what, bool ok)
{
	LogInfo("AUTOTEST swap check {}: {}", what, ok ? "ok" : "FAIL");
	if (!ok)
		Failures++;
}

void Shot(const std::string &what, int tick)
{
	ClrDiabloMsg();
	LogInfo("AUTOTEST screenshot {} at tick {}", what, tick);
	CaptureScreen();
}

void Next()
{
	Step++;
	Since = -1;
}

struct Kit {
	Item gun;
	Item sword;
	Item shield;
	Item potion;
};
Kit Gear;

/** The same item, magazine included (a gun's _iCharges count its shots fired, fallout_ammo.hpp; see GunFired). */
bool Same(const Item &a, const Item &b)
{
	return a.isEmpty() == b.isEmpty()
	    && (a.isEmpty()
	        || (a._iSeed == b._iSeed && a.IDidx == b.IDidx && a._iCreateInfo == b._iCreateInfo && std::string_view(a._iIName) == std::string_view(b._iIName)
	            && a._iMinDam == b._iMinDam && a._iMaxDam == b._iMaxDam && a._iAC == b._iAC && a._iDurability == b._iDurability && a._iMaxDur == b._iMaxDur
	            && a._iMagical == b._iMagical && a._iPrePower == b._iPrePower && a._iSufPower == b._iSufPower && a._iUid == b._iUid
	            && a._iCharges == b._iCharges && a._iPLToHit == b._iPLToHit && a._iPLDam == b._iPLDam && a._iIdentified == b._iIdentified));
}

/**
 * After shots: the gun's magazine went down by them (fallout_ammo.hpp), in whichever slot the gun now is; from here on
 * the expected gun has that magazine, so every later comparison checks it travels unchanged (swap, save, load).
 */
void GunFired(std::string_view what, const Item &gun)
{
	LogInfo("AUTOTEST swap {}: gun magazine {}/{} (shots fired {} -> {})", what, FalloutMagazine(gun), FalloutMagazineSize(gun), Gear.gun._iCharges, gun._iCharges);
	Check(std::string(what) + ": the shots came out of the gun's magazine", gun._iSeed == Gear.gun._iSeed && gun._iCharges > Gear.gun._iCharges
	        && FalloutMagazine(gun) == FalloutMagazineSize(gun) - gun._iCharges);
	Gear.gun._iCharges = gun._iCharges;
}

const char *Name(const Item &item)
{
	return item.isEmpty() ? "-" : item._iIName;
}

PlayerWeaponGraphic WeaponGraphic(const Player &player)
{
	return static_cast<PlayerWeaponGraphic>(player._pgfxnum & 0xF);
}

bool SpritesFresh(const Player &player)
{
	return !FalloutGunSpritesStale(player) && !FalloutLookSpritesStale(player) && player.AnimInfo.sprites.has_value();
}

/** Checks one state: which set is in hand and what each hand and spare slot holds. */
void Expect(std::string_view what, int set, const Item &left, const Item &right, const Item &spareLeft, const Item &spareRight)
{
	const Player &p = *MyPlayer;
	LogInfo("AUTOTEST swap {} set={} hands='{}'/'{}' spare='{}'/'{}' gfx={} ranged={} block={} dam={}-{} ac={} str={}/{} dex={}/{} sprites_fresh={} pending={}", what,
	    p.falloutWeaponSet + 1, Name(p.InvBody[INVLOC_HAND_LEFT]), Name(p.InvBody[INVLOC_HAND_RIGHT]), Name(p.falloutSpareHands[0]), Name(p.falloutSpareHands[1]),
	    static_cast<int>(WeaponGraphic(p)), p.UsesRangedWeapon(), p._pBlockFlag, p._pIMinDam, p._pIMaxDam, p.GetArmor(), p._pStrength, p._pBaseStr, p._pDexterity, p._pBaseDex, SpritesFresh(p),
	    FalloutWeaponSwapPending());
	Check(std::string(what) + " set", p.falloutWeaponSet == set);
	Check(std::string(what) + " hands", Same(p.InvBody[INVLOC_HAND_LEFT], left) && Same(p.InvBody[INVLOC_HAND_RIGHT], right));
	Check(std::string(what) + " spare", Same(p.falloutSpareHands[0], spareLeft) && Same(p.falloutSpareHands[1], spareRight));
	Check(std::string(what) + " sprites", SpritesFresh(p));
	const bool gunInHand = Same(p.InvBody[INVLOC_HAND_LEFT], Gear.gun);
	Check(std::string(what) + " weapon graphic", gunInHand ? WeaponGraphic(p) == PlayerWeaponGraphic::Bow && p.UsesRangedWeapon() && !p._pBlockFlag
	                                                       : WeaponGraphic(p) == PlayerWeaponGraphic::SwordShield && !p.UsesRangedWeapon() && p._pBlockFlag);
	Check(std::string(what) + " belt untouched", Same(p.SpdList[0], Gear.potion));
}

void ExpectSet1(std::string_view what)
{
	Expect(what, 0, Gear.gun, Item {}, Gear.sword, Gear.shield);
}

void ExpectSet2(std::string_view what)
{
	Expect(what, 1, Gear.sword, Gear.shield, Gear.gun, Item {});
}

void Press(SDL_Keycode key)
{
	KeymapperPress(key);
	KeymapperRelease(key);
}

KeymapperOptions::Action *SwapAction()
{
	for (OptionEntryBase *entry : GetOptions().Keymapper.GetEntries()) {
		if (entry->key == "SwapWeapons")
			return static_cast<KeymapperOptions::Action *>(entry);
	}
	return nullptr;
}

/** How many actions share the swap's default key and gamepad combination (each map must have only the swap on them). */
void CheckBindings()
{
	int keys = 0;
	for (OptionEntryBase *entry : GetOptions().Keymapper.GetEntries()) {
		if (GetOptions().Keymapper.KeyForAction(entry->key) == 'W') {
			keys++;
			LogInfo("AUTOTEST swap key W bound to {}", entry->key);
		}
	}
	int pads = 0;
	const ControllerButtonCombo swap = GetOptions().Padmapper.ButtonComboForAction("SwapWeapons");
	for (OptionEntryBase *entry : GetOptions().Padmapper.GetEntries()) {
		const ControllerButtonCombo combo = GetOptions().Padmapper.ButtonComboForAction(entry->key);
		if (combo.button == swap.button && combo.modifier == swap.modifier) {
			pads++;
			LogInfo("AUTOTEST swap pad combo bound to {}", entry->key);
		}
	}
	LogInfo("AUTOTEST swap bindings key='{}' pad='{}' actions_on_key={} actions_on_pad={}", GetOptions().Keymapper.KeyNameForAction("SwapWeapons"),
	    GetOptions().Padmapper.InputNameForAction("SwapWeapons"), keys, pads);
	Check("default key W", GetOptions().Keymapper.KeyForAction("SwapWeapons") == 'W' && keys == 1);
	Check("default pad Start+B", swap.modifier == ControllerButton_BUTTON_START && swap.button == ControllerButton_BUTTON_B && pads == 1);
}

int FirstSword()
{
	for (size_t i = 0; i < IDI_NUM_DEFAULT_ITEMS; i++) {
		const ItemData &data = AllItemsList[i];
		if (data.itype == ItemType::Sword && data.iClass == ICLASS_WEAPON && data.dropRate > 0 && data.iMinStr > 1)
			return static_cast<int>(i);
	}
	return IDI_WARRIOR;
}

int CountSeed(const Player &p, uint32_t seed)
{
	int n = 0;
	for (const Item &item : p.InvBody)
		n += !item.isEmpty() && item._iSeed == seed ? 1 : 0;
	for (int i = 0; i < p._pNumInv; i++)
		n += p.InvList[i]._iSeed == seed ? 1 : 0;
	for (const Item &item : p.falloutSpareHands)
		n += !item.isEmpty() && item._iSeed == seed ? 1 : 0;
	return n;
}

Displacement Aim;

} // namespace

bool FalloutSwapAutotestActive()
{
	static const bool Active = std::getenv("FALLOUT_AUTOTEST_SWAP") != nullptr;
	return Active;
}

namespace {

void Finish(std::string_view test)
{
	if (Failures == 0)
		LogInfo("AUTOTEST PASS {}", test);
	else
		LogInfo("AUTOTEST FAIL {}: {} problems", test, Failures);
	diablo_quit(Failures == 0 ? 0 : 1);
}

void LogItems(std::string_view what, const Player &p)
{
	LogInfo("AUTOTEST swap {} hands='{}'/'{}' spare='{}'/'{}' set={} inventory={} belt0='{}'", what, Name(p.InvBody[INVLOC_HAND_LEFT]), Name(p.InvBody[INVLOC_HAND_RIGHT]),
	    Name(p.falloutSpareHands[0]), Name(p.falloutSpareHands[1]), p.falloutWeaponSet + 1, p._pNumInv, Name(p.SpdList[0]));
	for (int i = 0; i < p._pNumInv; i++)
		LogInfo("AUTOTEST swap {} inventory {} '{}' idx={} seed={:#x}", what, i, Name(p.InvList[i]), static_cast<int>(p.InvList[i].IDidx), p.InvList[i]._iSeed);
}

void LogStash(std::string_view what)
{
	for (size_t i = 0; i < Stash.stashList.size(); i++) {
		const Item &item = Stash.stashList[i];
		LogInfo("AUTOTEST swap stash {} {} '{}' idx={} seed={:#x} empty={}", what, i, Name(item), static_cast<int>(item.IDidx), item._iSeed, item.isEmpty());
	}
}

const Item *FindSeed(const Player &p, uint32_t seed)
{
	for (int i = 0; i < p._pNumInv; i++) {
		if (p.InvList[i]._iSeed == seed)
			return &p.InvList[i];
	}
	return nullptr;
}

Item Made(_item_indexes index, uint32_t seed)
{
	Item item;
	GetItemAttrs(item, index, 1);
	item._iSeed = seed;
	item._iIdentified = true;
	item._iStatFlag = true;
	return item;
}

/**
 * FALLOUT_AUTOTEST_SWAP=bindings: the profile's ini binds W to another action and has no SwapWeapons entry; the swap
 * must not take W away (it stays unbound). With or without the mod.
 */
void AutotestBindings()
{
	const uint32_t swapKey = GetOptions().Keymapper.KeyForAction("SwapWeapons");
	const uint32_t sortKey = GetOptions().Keymapper.KeyForAction("SortInv");
	LogInfo("AUTOTEST swap bindings with W taken: mod={} SortInv='{}' SwapWeapons='{}' pad='{}'", IsFalloutModActive(), GetOptions().Keymapper.KeyNameForAction("SortInv"),
	    GetOptions().Keymapper.KeyNameForAction("SwapWeapons"), GetOptions().Padmapper.InputNameForAction("SwapWeapons"));
	Check("the user's W stays with SortInv", sortKey == 'W');
	Check("SwapWeapons left unbound", swapKey == SDLK_UNKNOWN);
	// The ini also binds Start+B to ChatLog, an action that loads after the swap: the user's binding wins there too.
	const std::string_view chatPad = GetOptions().Padmapper.InputNameForAction("ChatLog");
	const std::string_view swapPad = GetOptions().Padmapper.InputNameForAction("SwapWeapons");
	LogInfo("AUTOTEST swap pad bindings with Start+B taken: ChatLog='{}' SwapWeapons='{}'", chatPad, swapPad);
	Check("the user's Start+B stays with ChatLog, the swap unbound", !chatPad.empty() && swapPad.empty());
	Finish("swap bindings");
}

/**
 * FALLOUT_AUTOTEST_SWAP=prepare / modoff / restore, one profile, in this order, town: a save with an appended gun in
 * hand and one in the backpack before Diablo items, read and saved with the mod off, then read with the mod again.
 */
void AutotestModOffRoundTrip(std::string_view mode, int tick)
{
	Player &player = *MyPlayer;
	constexpr uint32_t GunSeed = 0x5EED0101;
	constexpr uint32_t PackedGunSeed = 0x5EED0102;
	constexpr uint32_t PotionSeed = 0x5EED0104;
	constexpr uint32_t BladeSeed = 0x5EED0105;
	constexpr uint32_t SpareSeed = 0x5EED0002;
	constexpr uint32_t ShieldSeed = 0x5EED0003;
	constexpr uint32_t StashPotionSeed = 0x5EED0111;
	constexpr uint32_t StashGunSeed = 0x5EED0112;
	constexpr uint32_t StashArmorSeed = 0x5EED0113;
	constexpr uint32_t StashBladeSeed = 0x5EED0114;
	if (mode == "prepare") {
		if (tick == 16) {
			Check("save slot 0", gSaveNumber == 0);
			player._pBaseStr = player._pStrength = 250;
			const auto firstGun = static_cast<_item_indexes>(IDI_NUM_DEFAULT_ITEMS);
			player.InvBody[INVLOC_HAND_LEFT] = Made(firstGun, GunSeed);
			player.InvBody[INVLOC_HAND_RIGHT].clear();
			for (Item &item : player.InvList)
				item.clear();
			std::memset(player.InvGrid, 0, sizeof(player.InvGrid));
			player._pNumInv = 0;
			Check("packed gun", AutoPlaceItemInInventory(player, Made(static_cast<_item_indexes>(IDI_NUM_DEFAULT_ITEMS + 1), PackedGunSeed)));
			Check("potion", AutoPlaceItemInInventory(player, Made(IDI_HEAL, PotionSeed)));
			Check("blade", AutoPlaceItemInInventory(player, Made(IDI_WARRIOR, BladeSeed)));
			player.SpdList[0] = Made(IDI_HEAL, 0x5EED0106);
			player.falloutSpareHands[0] = Made(IDI_WARRIOR, SpareSeed);
			player.falloutSpareHands[1] = Made(IDI_WARRSHLD, ShieldSeed);
			player.falloutWeaponSet = 1;
			CalcPlrInv(player, true);
			// The stash (its own file, all heroes): an appended gun and armor between Diablo items.
			Stash = {};
			Check("stash: potion", AutoPlaceItemInStash(Made(IDI_HEAL, StashPotionSeed), true));
			Check("stash: gun", AutoPlaceItemInStash(Made(static_cast<_item_indexes>(IDI_NUM_DEFAULT_ITEMS + 2), StashGunSeed), true));
			size_t armor = IDI_NUM_DEFAULT_ITEMS; // The appended armor (the ammo packs come after it).
			while (armor + 1 < AllItemsList.size() && AllItemsList[armor].iName != "Advanced Power Armor")
				armor++;
			Check("stash: armor", AutoPlaceItemInStash(Made(static_cast<_item_indexes>(armor), StashArmorSeed), true));
			Check("stash: blade", AutoPlaceItemInStash(Made(IDI_WARRIOR, StashBladeSeed), true));
			Stash.dirty = true;
			LogStash("prepared");
			LogItems("prepared", player);
			SaveGame();
			Finish("swap prepare");
		}
		return;
	}
	if (tick == 16) {
		gSaveNumber = 0; // The prepared hero's slot; this run's own hero is in another one.
		gamemenu_load_game(true);
		return;
	}
	if (mode == "modoff" && tick == 24) {
		Shot("swap_modoff_stash", tick); // The stash open with the mod off: drawn without any Fallout picture.
		return;
	}
	if (mode == "modoff" && tick == 26) {
		Finish("swap modoff");
		return;
	}
	if (tick != 22)
		return;
	Player &hero = *MyPlayer;
	{
		LogStash(mode == "modoff" ? "mod off loaded" : "mod on again loaded");
		size_t empty = 0;
		size_t badCells = 0;
		size_t usedCells = 0;
		for (const Item &item : Stash.stashList)
			empty += item.isEmpty() ? 1 : 0;
		for (const auto &[page, grid] : Stash.stashGrids) {
			for (const auto &row : grid) {
				for (const StashStruct::StashCell cell : row) {
					badCells += cell > Stash.stashList.size() ? 1 : 0;
					usedCells += cell != 0 ? 1 : 0;
				}
			}
		}
		const auto has = [](uint32_t seed) {
			for (const Item &item : Stash.stashList) {
				if (!item.isEmpty() && item._iSeed == seed)
					return true;
			}
			return false;
		};
		const size_t cellsWanted = [&]() {
			size_t cells = 0;
			for (const Item &item : Stash.stashList) {
				const Size size = GetInventorySize(item);
				cells += static_cast<size_t>(size.width * size.height);
			}
			return cells;
		}();
		LogInfo("AUTOTEST swap stash {}: items={} empty={} cells={} (items cover {}) bad_cells={} potion={} blade={} gun={} armor={}", mode, Stash.stashList.size(), empty, usedCells, cellsWanted,
		    badCells, has(StashPotionSeed), has(StashBladeSeed), has(StashGunSeed), has(StashArmorSeed));
		Check("stash: Diablo items intact", has(StashPotionSeed) && has(StashBladeSeed));
		Check("stash: no empty entry, no cell naming none, no cell of a removed item", empty == 0 && badCells == 0 && usedCells == cellsWanted);
		if (mode == "modoff") {
			Check("stash: the appended items are out of play", !has(StashGunSeed) && !has(StashArmorSeed) && Stash.stashList.size() == 2);
			Check("stash: not marked changed (the file keeps them)", !Stash.dirty);
		} else {
			Check("stash: the appended items are back (the file was not rewritten)", has(StashGunSeed) && has(StashArmorSeed) && Stash.stashList.size() == 4);
		}
	}
	LogItems(mode == "modoff" ? "mod off loaded" : "mod on again loaded", hero);
	const Item *potion = FindSeed(hero, PotionSeed);
	const Item *blade = FindSeed(hero, BladeSeed);
	int broken = 0;
	for (int i = 0; i < hero._pNumInv; i++)
		broken += hero.InvList[i].isEmpty() || hero.InvList[i].IDidx < 0 || static_cast<size_t>(hero.InvList[i].IDidx) >= AllItemsList.size() ? 1 : 0;
	Check("the Diablo items behind the gun are intact", potion != nullptr && potion->IDidx == IDI_HEAL && blade != nullptr && blade->IDidx == IDI_WARRIOR && broken == 0);
	Check("the belt is intact", hero.SpdList[0]._iSeed == 0x5EED0106 && hero.SpdList[0].IDidx == IDI_HEAL);
	Check("no empty entry left in the backpack", hero._pNumInv == 2);
	if (mode == "modoff") {
		const bool kept = FindSeed(hero, PackedGunSeed) != nullptr || (!hero.InvBody[INVLOC_HAND_LEFT].isEmpty() && hero.InvBody[INVLOC_HAND_LEFT]._iSeed == GunSeed);
		LogInfo("AUTOTEST swap mod off: appended guns kept={} (Diablo has no such rows), spare in memory='{}'", kept, Name(hero.falloutSpareHands[0]));
		Check("mod off: the appended guns are dropped, nothing else", !kept);
		Check("mod off: no spare set in play", hero.falloutSpareHands[0].isEmpty() && hero.falloutSpareHands[1].isEmpty());
		SaveGame(); // Without the mod: "falloutWeapons" must stay as it is, the stash file too (not changed).
		IsStashOpen = true;
		invflag = true;
	} else {
		Check("mod on again: the spare set is back", hero.falloutSpareHands[0]._iSeed == SpareSeed && hero.falloutSpareHands[1]._iSeed == ShieldSeed && hero.falloutWeaponSet == 1);
		Finish("swap restore");
	}
}

/**
 * FALLOUT_AUTOTEST_SWAP=unreadable: members of a later version, cut short, not decodable and with an unknown item, the
 * first also in save slot 40, are not read: the hero plays without his second set, a swap is refused with a message,
 * saving keeps the member byte for byte, and after a swap attempt, a save and a reload the weapon in hand is still there.
 */
void AutotestUnreadable(int tick)
{
	struct Round {
		int kind;
		uint32_t slot;
		const char *what;
	};
	static const Round Rounds[] = { { 0, 0, "version 9" }, { 1, 0, "cut short" }, { 2, 0, "not decodable" }, { 3, 0, "unknown item" }, { 0, 40, "version 9 in slot 40" } };
	static uint32_t handSeed = 0;
	static size_t memberSize = 0;
	static uint32_t memberSum = 0;
	constexpr int Steps = 16;
	const int round = (tick - 16) / Steps;
	const int step = (tick - 16) % Steps;
	if (round >= static_cast<int>(std::size(Rounds))) {
		Finish("swap unreadable");
		return;
	}
	const Round &r = Rounds[round];
	Player &hero = *MyPlayer;
	if (step == 0) {
		gSaveNumber = r.slot;
		if (hero.InvBody[INVLOC_HAND_LEFT].isEmpty())
			hero.InvBody[INVLOC_HAND_LEFT] = Made(IDI_WARRIOR, 0x5EED0301);
		hero.falloutSpareHands[0] = Made(IDI_WARRSHLD, 0x5EED0302);
		hero.falloutSpareHands[1].clear();
		CalcPlrInv(hero, true);
		handSeed = hero.InvBody[INVLOC_HAND_LEFT]._iSeed;
		SaveGame();
		FalloutAutotestRewriteSave(r.slot, r.kind);
		gamemenu_load_game(true);
		return;
	}
	if (step == 3) {
		memberSum = FalloutAutotestWeaponSetsChecksum(r.slot, memberSize);
		const bool unread = FalloutWeaponSetsUnreadable(r.slot);
		ClrDiabloMsg();
		const bool swapped = FalloutRequestWeaponSwap();
		const std::vector<std::string> messages = DiabloMsgTexts();
		const std::string message = messages.empty() ? std::string() : messages.front();
		LogInfo("AUTOTEST swap unreadable {}: slot={} unreadable={} spare='{}'/'{}' W swapped={} message='{}' hand='{}'", r.what, r.slot, unread, Name(hero.falloutSpareHands[0]),
		    Name(hero.falloutSpareHands[1]), swapped, message, Name(hero.InvBody[INVLOC_HAND_LEFT]));
		Check("noted unreadable", unread && gSaveNumber == r.slot);
		Check("no second set from an unreadable member", hero.falloutSpareHands[0].isEmpty() && hero.falloutSpareHands[1].isEmpty() && hero.falloutWeaponSet == 0);
		Check("W refused, with a message", !swapped && !message.empty() && hero.InvBody[INVLOC_HAND_LEFT]._iSeed == handSeed && !hero.InvBody[INVLOC_HAND_LEFT].isEmpty());
		SaveGame();
		size_t after = 0;
		const uint32_t sumAfter = FalloutAutotestWeaponSetsChecksum(r.slot, after);
		LogInfo("AUTOTEST swap unreadable {}: member {} bytes {:#x} -> {} bytes {:#x} after saving", r.what, memberSize, memberSum, after, sumAfter);
		Check("the member kept unchanged", memberSize > 0 && after == memberSize && sumAfter == memberSum);
		gamemenu_load_game(true);
		return;
	}
	if (step == 6) {
		LogInfo("AUTOTEST swap unreadable {}: after save and reload hand='{}' seed ok={}", r.what, Name(hero.InvBody[INVLOC_HAND_LEFT]), hero.InvBody[INVLOC_HAND_LEFT]._iSeed == handSeed);
		Check("the weapon in hand is still there", !hero.InvBody[INVLOC_HAND_LEFT].isEmpty() && hero.InvBody[INVLOC_HAND_LEFT]._iSeed == handSeed);
	}
}

} // namespace

void FalloutAutotestSwap(Player & /*player*/, int tick)
{
	static const std::string Mode = std::getenv("FALLOUT_AUTOTEST_SWAP");
	if (Mode == "bindings") {
		if (tick == 16)
			AutotestBindings();
		return;
	}
	if (Mode == "unreadable") {
		AutotestUnreadable(tick);
		return;
	}
	if (Mode == "prepare" || Mode == "modoff" || Mode == "restore") {
		AutotestModOffRoundTrip(Mode, tick);
		return;
	}
	Player &player = *MyPlayer; // The same hero after each load.
	Since++;
	memset(dLight, 0, sizeof(dLight));
	if (player._pmode != PM_DEATH && !player.hasNoLife())
		player._pHitPoints = player._pMaxHP;
	const bool town = leveltype == DTYPE_TOWN;
	switch (Step) {
	case 0: {
		for (size_t i = 0; i < ActiveMonsterCount; i++)
			Monsters[ActiveMonsters[i]].mode = MonsterMode::Petrified;
		player._pMaxHP = player._pHitPoints = player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(2000);
		player._pBaseStr = player._pStrength = 250;
		player._pBaseDex = player._pDexterity = 250;
		GetItemAttrs(Gear.gun, IDI_ROGUE, 1); // Diablo's Short Bow: the 10mm pistol, two-handed like every gun.
		Gear.gun._iSeed = 0x5EED0001;
		Gear.gun._iIdentified = true;
		SetupAllItems(player, Gear.sword, static_cast<_item_indexes>(FirstSword()), 0x5EED0002, 30, 15, true, false);
		Gear.sword._iIdentified = true;
		Gear.sword._iDurability = std::max(1, Gear.sword._iMaxDur / 3); // Worn: the durability must travel with it.
		GetItemAttrs(Gear.shield, IDI_WARRSHLD, 1);
		Gear.shield._iSeed = 0x5EED0003;
		Gear.shield._iIdentified = true;
		GetItemAttrs(Gear.potion, IDI_HEAL, 1);
		Gear.potion._iSeed = 0x5EED0004;
		for (Item *item : { &Gear.gun, &Gear.sword, &Gear.shield, &Gear.potion })
			item->_iStatFlag = true;
		player.SpdList[0] = Gear.potion;
		player.InvBody[INVLOC_HAND_LEFT] = Gear.gun;
		player.InvBody[INVLOC_HAND_RIGHT].clear();
		player.falloutWeaponSet = 0;
		CalcPlrInv(player, true);
		invflag = true;
		// Shields never drop in the Fallout mod; helm, amulet and ring slots work normally.
		const bool anyDroppableShield = std::any_of(AllItemsList.begin(), AllItemsList.end(), [](const ItemData &data) {
			return data.itype == ItemType::Shield && data.dropRate > 0;
		});
		Check("no droppable shields", !anyDroppableShield);
		auto findItem = [](std::string_view wanted) -> _item_indexes {
			for (size_t i = 0; i < AllItemsList.size(); ++i) {
				if (AllItemsList[i].iName == wanted)
					return static_cast<_item_indexes>(i);
			}
			return IDI_NONE;
		};
		const _item_indexes t51 = findItem("T-51b Power Helmet");
		const _item_indexes badge = findItem("Sheriff's Badge");
		const _item_indexes watch = findItem("Gold Watch");
		const _item_indexes fist = findItem("Power Fist");
		Check("new fallout gear present", t51 != IDI_NONE && badge != IDI_NONE && watch != IDI_NONE && fist != IDI_NONE);
		if (t51 != IDI_NONE && badge != IDI_NONE && watch != IDI_NONE) {
			player.HoldItem = Made(t51, 0x5EED0711);
			NewCursor(player.HoldItem);
			MousePosition = GetPanelPosition(UiPanels::Inventory, { 161, 31 });
			CheckInvItem();
			Check("helm equips in head slot", player.HoldItem.isEmpty() && player.InvBody[INVLOC_HEAD].IDidx == t51);
			player.HoldItem = Made(badge, 0x5EED0712);
			NewCursor(player.HoldItem);
			MousePosition = GetPanelPosition(UiPanels::Inventory, { 219, 46 });
			CheckInvItem();
			Check("badge equips in amulet slot", player.HoldItem.isEmpty() && player.InvBody[INVLOC_AMULET].IDidx == badge);
			player.HoldItem = Made(watch, 0x5EED0713);
			NewCursor(player.HoldItem);
			MousePosition = GetPanelPosition(UiPanels::Inventory, { 61, 191 });
			CheckInvItem();
			Check("watch equips in left ring slot", player.HoldItem.isEmpty() && player.InvBody[INVLOC_RING_LEFT].IDidx == watch);
			for (const inv_body_loc loc : { INVLOC_HEAD, INVLOC_AMULET, INVLOC_RING_LEFT })
				RemoveEquipment(player, loc, false);
			CalcPlrInv(player, true);
		}
		// Put another pistol in the right field, activate it, and lift each gun by position.
		player.falloutSpareHands[0].clear();
		player.falloutSpareHands[1].clear();
		player.HoldItem = Gear.shield;
		NewCursor(player.HoldItem);
		MousePosition = GetPanelPosition(UiPanels::Inventory, { 276, 118 });
		CheckInvItem();
		Check("shield cannot occupy the spare weapon slot", !player.HoldItem.isEmpty() && player.falloutSpareHands[0].isEmpty());
		player.HoldItem = Gear.gun;
		player.HoldItem._iCharges = 3;
		NewCursor(player.HoldItem);
		MousePosition = GetPanelPosition(UiPanels::Inventory, { 276, 118 });
		CheckInvItem();
		Check("right slot accepts a second gun", player.HoldItem.isEmpty() && player.falloutSpareHands[0]._iCharges == 3 && player.InvBody[INVLOC_HAND_RIGHT].isEmpty());
		CheckInvItem();
		Check("right slot activates", player.falloutWeaponSet == 1 && player.InvBody[INVLOC_HAND_LEFT]._iCharges == 3);
		CheckInvItem();
		Check("lift active right gun", !player.HoldItem.isEmpty() && player.HoldItem._iCharges == 3 && player.InvBody[INVLOC_HAND_LEFT].isEmpty());
		MousePosition = GetPanelPosition(UiPanels::Inventory, { 46, 118 });
		CheckInvItem();
		Check("replace inactive left gun", !player.HoldItem.isEmpty() && player.HoldItem._iCharges == 0 && player.falloutSpareHands[0]._iCharges == 3);
		CheckInvItem();
		player.HoldItem.clear();
		NewCursor(player.HoldItem);
		CheckInvItem();
		Check("left slot activates", player.falloutWeaponSet == 0 && player.InvBody[INVLOC_HAND_LEFT]._iSeed == Gear.gun._iSeed);
		MousePosition = { 10, 10 };
		player.falloutSpareHands[0] = Gear.sword;
		player.falloutSpareHands[1] = Gear.shield;
		LogInfo("AUTOTEST swap level={} gun='{}' sword='{}' seed={:#x} createinfo={:#x} dur={}/{} shield='{}' strength_needed={}", static_cast<int>(currlevel), Name(Gear.gun),
		    Name(Gear.sword), Gear.sword._iSeed, Gear.sword._iCreateInfo, Gear.sword._iDurability, Gear.sword._iMaxDur, Name(Gear.shield), static_cast<int>(Gear.sword._iMinStr));
		Check("sword is magic", Gear.sword._iMagical != ITEM_QUALITY_NORMAL);
		CheckBindings();
		// A free line for the shot (armor test pattern).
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
		Next();
	} break;
	case 1:
		if (Since == 3) {
			ExpectSet1("start");
			Shot("swap_set1", tick);
		}
		if (Since == 5) {
			const int before = player._pIMaxDam;
			Press(SDLK_W);
			ExpectSet2("pressed W");
			Check("damage changed with the weapon", player._pIMaxDam != before);
		}
		if (Since == 9) {
			// The mouse over the screen of set 1: the info box names it and the swap key.
			MousePosition = GetPanelPosition(UiPanels::Inventory, { 46, 118 });
			Shot("swap_set2", tick);
		}
		if (Since == 11) {
			LogInfo("AUTOTEST swap hover before: mouse=({},{}) pcursinvitem={} info='{}' hovered={}", MousePosition.x, MousePosition.y, pcursinvitem, InfoString.str(), FalloutWeaponSetHovered(MousePosition));
			const bool info = FalloutWeaponSetInfo(MousePosition);
			LogInfo("AUTOTEST swap hover info={} text='{}'", info, InfoString.str());
			Check("hover names set 1", info && InfoString.str().substr(0, 6) == "Slot 1");
			Shot("swap_hover", tick);
		}
		if (Since == 13) {
			Check("click on set 1", FalloutWeaponSetClick(MousePosition));
			ExpectSet1("clicked set 1");
			MousePosition = { 10, 10 };
			Next();
		}
		break;
	case 2: // A swap during a shot waits for its end; the held button does not chain the next shot in front of it.
		if (town) {
			LogInfo("AUTOTEST swap attack skipped in town (no attacks there)");
			FalloutSwapWeaponSetsNow(player);
			Next();
			break;
		}
		if (Since == 0) {
			sgbMouseDown = CLICK_LEFT;
			LastPlayerAction = PlayerActionType::Attack;
			cursPosition = player.position.tile + Aim * 3;
			NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + Aim * 3);
		}
		if (Since > 0 && player._pmode == PM_RATTACK && !FalloutWeaponSwapPending() && player.falloutWeaponSet == 0) {
			Check("swap request during the shot accepted", FalloutRequestWeaponSwap());
			LogInfo("AUTOTEST swap pressed during the shot at frame {}: pending={} set={}", player.AnimInfo.currentFrame, FalloutWeaponSwapPending(), player.falloutWeaponSet + 1);
			Check("not swapped during the shot", player.falloutWeaponSet == 0 && player.UsesRangedWeapon());
		}
		if (player.falloutWeaponSet == 1) {
			GunFired("the shot before the swap", player.falloutSpareHands[0]);
			LogInfo("AUTOTEST swap done after the shot, {} ticks after it began, mode={}", Since, static_cast<int>(player._pmode));
			Check("swap after the shot, not in it", player._pmode != PM_RATTACK);
			sgbMouseDown = CLICK_NONE;
			LastPlayerAction = PlayerActionType::None;
			ExpectSet2("after the shot");
			Shot("swap_after_attack", tick);
			Next();
		}
		if (Since > 120) {
			Check("the swap after the shot came", false);
			sgbMouseDown = CLICK_NONE;
			LastPlayerAction = PlayerActionType::None;
			Next();
		}
		break;
	case 3: // Refusals and a double press.
		if (Since == 4) {
			player.Stop();
			ActiveStore = TalkID::Smith;
			Check("refused in a store", !FalloutRequestWeaponSwap() && player.falloutWeaponSet == 1);
			ActiveStore = TalkID::None;
			const PLR_MODE mode = player._pmode;
			player._pmode = PM_DEATH;
			Check("refused when dead", !FalloutRequestWeaponSwap() && player.falloutWeaponSet == 1);
			player._pmode = PM_BLOCK;
			const bool first = FalloutRequestWeaponSwap();
			const bool waiting = FalloutWeaponSwapPending();
			FalloutRequestWeaponSwap();
			Check("blocking: waits, a second press takes it back", first && waiting && !FalloutWeaponSwapPending() && player.falloutWeaponSet == 1);
			player._pmode = mode;
			// An item on the cursor stays there (and the inventory open, the cursor's item is no set's).
			player.HoldItem = Gear.potion;
			player.HoldItem._iSeed = 0x5EED0005;
			NewCursor(player.HoldItem);
			Press(SDLK_W);
			Check("item on the cursor kept", player.HoldItem._iSeed == 0x5EED0005);
			ExpectSet1("with an item on the cursor");
			player.HoldItem.clear();
			NewCursor(CURSOR_HAND);
		}
		if (Since == 8) {
			// Too weak for the sword: it still swaps, in red, and counts for nothing.
			player._pBaseStr = 1;
			CalcPlrInv(player, true);
			Press(SDLK_W);
			const Item &sword = player.InvBody[INVLOC_HAND_LEFT];
			LogInfo("AUTOTEST swap too weak: '{}' usable={} dam={}-{}", Name(sword), sword._iStatFlag, player._pIMinDam, player._pIMaxDam);
			Check("unusable sword swapped in, red", Same(sword, Gear.sword) && !sword._iStatFlag && player.falloutWeaponSet == 1);
		}
		if (Since == 11)
			Shot("swap_unusable_red", tick);
		if (Since == 13) {
			player._pBaseStr = 250;
			CalcPlrInv(player, true);
			ExpectSet2("strong again");
			Next();
		}
		break;
	case 4: { // The phase 7 hook: only with the option, only to a melee weapon.
		FalloutSwapWeaponSetsNow(player); // Gun in hand.
		auto &option = GetOptions().Gameplay.falloutAutoMelee;
		const bool was = *option;
		option.SetValue(false);
		Check("auto melee off: no switch", !FalloutWeaponSetOutOfAmmo(player) && player.falloutWeaponSet == 0);
		option.SetValue(true);
		std::swap(player.falloutSpareHands[0], Gear.potion); // No melee weapon in the other set for a moment.
		Item keepShield = player.falloutSpareHands[1];
		player.falloutSpareHands[1].clear();
		const bool none = FalloutWeaponSetOutOfAmmo(player);
		std::swap(player.falloutSpareHands[0], Gear.potion);
		player.falloutSpareHands[1] = keepShield;
		Check("auto melee on, nothing to switch to", !none && player.falloutWeaponSet == 0);
		{
			// A gun that lends the strength the sword needs: once the gun is gone, the sword would be red.
			Item &gun = player.InvBody[INVLOC_HAND_LEFT];
			const Item &sword = player.falloutSpareHands[0];
			const int keepBase = player._pBaseStr;
			const int keepBonus = gun._iPLStr;
			gun._iPLStr = 100;
			player._pBaseStr = std::max(sword._iMinStr - 1, 1);
			CalcPlrInv(player, false);
			const bool usableNow = player.CanUseItem(sword);
			const bool weak = FalloutWeaponSetOutOfAmmo(player);
			LogInfo("AUTOTEST swap auto melee with the gun's strength: sword needs {} str, {} with the gun, usable as the gun's stats say={} switched={}", sword._iMinStr, player._pStrength, usableNow, weak);
			Check("auto melee: no switch to a sword the hero cannot wield without the gun", sword._iMinStr > 1 && usableNow && !weak && player.falloutWeaponSet == 0);
			gun._iPLStr = keepBonus;
			player._pBaseStr = keepBase;
			CalcPlrInv(player, true);
		}
		{
			// Cursed: 50 strength, a helmet of -5 strength that needs 50, a sword that needs 50. Diablo (CalcSelfItems)
			// judges each pass with the stats it began with: 45 fails both, so the sword is red; so must the check be.
			Item &sword = player.falloutSpareHands[0];
			Item &head = player.InvBody[INVLOC_HEAD];
			const Item keepHead = head;
			const Item keepSword = sword;
			const int keepBase = player._pBaseStr;
			size_t helm = 0;
			while (helm < AllItemsList.size() && AllItemsList[helm].itype != ItemType::Helm)
				helm++;
			head = Made(static_cast<_item_indexes>(helm), 0x5EED0401);
			head._iMinStr = 50;
			head._iPLStr = -5;
			head._iIdentified = true;
			sword._iMinStr = 50;
			sword._iPLStr = 0;
			player._pBaseStr = 50;
			CalcPlrInv(player, false);
			const bool predicted = FalloutWeaponSetOutOfAmmo(player); // Must say no (and so not swap).
			FalloutSwapWeaponSetsNow(player);
			const bool diablo = player.InvBody[INVLOC_HAND_LEFT]._iStatFlag;
			const bool helmOn = player.InvBody[INVLOC_HEAD]._iStatFlag;
			LogInfo("AUTOTEST swap auto melee cursed helmet: base str 50, helmet -5 needs 50, sword needs 50: check says {}, Diablo after a real swap: sword usable={} helmet usable={} str={}", predicted, diablo,
			    helmOn, player._pStrength);
			Check("auto melee: the same verdict as Diablo with a cursed helmet", !predicted && !diablo && !helmOn);
			FalloutSwapWeaponSetsNow(player);
			head = keepHead;
			sword = keepSword;
			player._pBaseStr = keepBase;
			CalcPlrInv(player, true);
		}
		const bool switched = FalloutWeaponSetOutOfAmmo(player);
		LogInfo("AUTOTEST swap auto melee option on: switched={}", switched);
		Check("auto melee on: switch to the sword", switched);
		ExpectSet2("auto melee");
		option.SetValue(was);
		Next();
	} break;
	case 5: // Saved with set 2 in hand, changed, loaded.
		if (Since == 0) {
			SaveGame();
			FalloutSwapWeaponSetsNow(player);
			gamemenu_load_game(true);
		}
		if (Since == 6) {
			invflag = true;
			ExpectSet2("loaded with set 2");
			Item again;
			const Item &loaded = player.InvBody[INVLOC_HAND_LEFT];
			RecreateItem(player, again, loaded.IDidx, loaded._iCreateInfo, loaded._iSeed, loaded._ivalue, loaded.dwBuff);
			LogInfo("AUTOTEST swap regenerated from the seed: '{}' {}-{} (loaded '{}' {}-{})", Name(again), again._iMinDam, again._iMaxDam, Name(loaded), loaded._iMinDam, loaded._iMaxDam);
			Check("the seed regenerates the sword", std::string_view(again._iIName) == std::string_view(loaded._iIName) && again._iMaxDam == loaded._iMaxDam);
			Shot("swap_loaded_set2", tick);
		}
		if (Since == 8) {
			FalloutSwapWeaponSetsNow(player);
			SaveGame();
			FalloutSwapWeaponSetsNow(player);
			gamemenu_load_game(true);
		}
		if (Since == 14) {
			ExpectSet1("loaded with set 1");
			Next();
		}
		break;
	case 6: // Without the mod the set waits in its member: not loaded, not written, not lost, not duplicated.
		if (Since == 0) {
			SaveGame();
			FalloutSimulateWeaponSetsModOff(true);
			gamemenu_load_game(true);
		}
		if (Since == 6) {
			Expect("mod off, loaded", 0, Gear.gun, Item {}, Item {}, Item {});
			const int copies = CountSeed(player, Gear.sword._iSeed);
			Press(SDLK_W);
			LogInfo("AUTOTEST swap mod off: sword copies with the hero={} set after W={}", copies, player.falloutWeaponSet + 1);
			Check("mod off: no sword anywhere, W does nothing", copies == 0 && player.falloutWeaponSet == 0 && Same(player.InvBody[INVLOC_HAND_LEFT], Gear.gun));
			SaveGame(); // Must not touch "falloutWeapons".
			FalloutSimulateWeaponSetsModOff(false);
			gamemenu_load_game(true);
		}
		if (Since == 12) {
			ExpectSet1("mod on again");
			Check("one sword after the round trip", CountSeed(player, Gear.sword._iSeed) == 1);
			Next();
		}
		break;
	case 7: { // A rebound key: W does nothing, the new key swaps.
		KeymapperOptions::Action *action = SwapAction();
		Check("swap action found", action != nullptr);
		if (action == nullptr) {
			Next();
			break;
		}
		action->SetValue('K');
		Press(SDLK_W);
		const bool oldKeyIdle = player.falloutWeaponSet == 0;
		Press(SDLK_K);
		LogInfo("AUTOTEST swap rebound to '{}': W idle={} K swapped={}", GetOptions().Keymapper.KeyNameForAction("SwapWeapons"), oldKeyIdle, player.falloutWeaponSet == 1);
		Check("rebound key", oldKeyIdle && player.falloutWeaponSet == 1);
		action->SetValue('W');
		Press(SDLK_W);
		ExpectSet1("W again");
		CheckBindings();
		Next();
	} break;
	case 8: { // Commands queued for the weapon before a swap: no shot with the sword, no blow with the gun.
		static bool wrong = false;
		if (town) {
			LogInfo("AUTOTEST swap queued attacks skipped in town");
			Next();
			break;
		}
		const bool gun = player.UsesRangedWeapon();
		if ((!gun && player._pmode == PM_RATTACK) || (gun && player._pmode == PM_ATTACK))
			wrong = true;
		if (Since == 0) {
			wrong = false;
			player.Stop();
			NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + Aim * 3);
			Press(SDLK_W);
			LogInfo("AUTOTEST swap shot queued, then W: set={} queued_action={}", player.falloutWeaponSet + 1, static_cast<int>(player.destAction));
		}
		if (Since == 20) {
			Check("no shot with the sword", !wrong && player.falloutWeaponSet == 1);
			player.Stop();
			NetSendCmdLoc(MyPlayerId, true, CMD_SATTACKXY, player.position.tile + Aim);
			Press(SDLK_W);
			LogInfo("AUTOTEST swap blow queued, then W: set={} queued_action={}", player.falloutWeaponSet + 1, static_cast<int>(player.destAction));
		}
		if (Since == 40) {
			LogInfo("AUTOTEST swap queued attacks with the other weapon: {}", wrong ? "an attack ran" : "dropped");
			Check("no blow with the gun", !wrong && player.falloutWeaponSet == 0);
			player.Stop();
			Next();
		}
	} break;
	case 9: { // A swap waits for the shot while commands keep coming in: none chains another shot in front of it.
		static bool requested = false;
		static int chained = 0;
		static int lastFrame = 0;
		static int swappedAt = -1;
		static bool wrong = false;
		if (town) {
			Next();
			break;
		}
		if (Since == 0) {
			requested = false;
			chained = 0;
			lastFrame = 0;
			swappedAt = -1;
			wrong = false;
			NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + Aim * 3);
		}
		if (!requested && player._pmode == PM_RATTACK) {
			requested = FalloutRequestWeaponSwap();
			lastFrame = player.AnimInfo.currentFrame;
		} else if (requested && swappedAt < 0) {
			if (player._pmode == PM_RATTACK && player.AnimInfo.currentFrame < lastFrame)
				chained++; // A new shot began while the swap waited.
			lastFrame = player.AnimInfo.currentFrame;
			if (player.falloutWeaponSet == 1)
				swappedAt = Since;
			else
				NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + Aim * 3); // Incoming every tick.
		} else if (swappedAt >= 0) {
			if (player._pmode == PM_RATTACK)
				wrong = true;
			if (Since == swappedAt + 15) {
				LogInfo("AUTOTEST swap waited with commands coming in: chained_shots={} shot_with_sword={} swapped after {} ticks", chained, wrong, swappedAt);
				Check("no shot chained in front of the waiting swap", chained == 0);
				Check("the queued shots dropped after the swap", !wrong);
				Next();
			}
		}
		if (Since > 150) {
			Check("the waiting swap came", false);
			Next();
		}
	} break;
	case 10: { // A swap waiting at a quick load is forgotten.
		static bool loaded = false;
		static int loadedAt = -1;
		if (town) {
			LogInfo("AUTOTEST swap quickload during a waiting swap skipped in town");
			Next();
			break;
		}
		if (Since == 0) {
			loaded = false;
			loadedAt = -1;
			FalloutSwapWeaponSetsNow(player); // Gun in hand, saved so.
			Gear.gun._iDurability = player.InvBody[INVLOC_HAND_LEFT]._iDurability; // Shots before may have worn it (a random chance).
			if (player.InvBody[INVLOC_HAND_LEFT]._iCharges != Gear.gun._iCharges)
				GunFired("the shots of the queued attacks", player.InvBody[INVLOC_HAND_LEFT]); // The save below must keep this magazine.
			SaveGame();
			NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + Aim * 3);
		}
		if (!loaded && player._pmode == PM_RATTACK) {
			const bool waits = FalloutRequestWeaponSwap() && FalloutWeaponSwapPending();
			LogInfo("AUTOTEST swap waiting at the quick load: {}", waits);
			Check("swap waits before the load", waits);
			loaded = true;
			loadedAt = Since;
			gamemenu_load_game(true);
			return;
		}
		if (loaded && Since == loadedAt + 3)
			LogInfo("AUTOTEST swap after the quick load: pending={} set={}", FalloutWeaponSwapPending(), player.falloutWeaponSet + 1);
		if (loaded && Since == loadedAt + 40) {
			ExpectSet1("40 ticks after the quick load");
			Next();
		}
		if (Since > 150) {
			Check("the shot before the quick load", false);
			Next();
		}
	} break;
	case 11: { // A bullet in flight keeps the gun's damage when the sword comes into the hands before it lands.
		static int gunMin = 0;
		static int gunMax = 0;
		if (town) {
			Next();
			break;
		}
		if (Since == 0) {
			player.Stop();
			NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + Aim * 8);
		}
		const Missile *bullet = nullptr;
		for (const Missile &missile : Missiles) {
			if (missile._mitype == MissileID::Arrow && missile._misource == MyPlayerId && missile._micaster == TARGET_MONSTERS)
				bullet = &missile;
		}
		if (bullet != nullptr && player.falloutWeaponSet == 0) {
			int min = 0;
			int max = 0;
			const bool noted = FalloutShotDamage(*bullet, min, max);
			gunMin = min;
			gunMax = max;
			FalloutSwapWeaponSetsNow(player);
			int afterMin = 0;
			int afterMax = 0;
			FalloutShotDamage(*bullet, afterMin, afterMax);
			LogInfo("AUTOTEST swap bullet in flight: noted={} gun damage {}-{} (hands {}-{} before), after the swap {}-{} with the sword's {}-{} in hand", noted, gunMin, gunMax, 5, 12, afterMin, afterMax,
			    player._pIMinDam, player._pIMaxDam);
			Check("the bullet noted the gun's damage", noted && gunMin >= 5 && gunMax >= gunMin);
			Check("the bullet keeps it after the swap", afterMin == gunMin && afterMax == gunMax && (player._pIMinDam != gunMin || player._pIMaxDam != gunMax));
		}
		if (player.falloutWeaponSet == 1 && player._pmode != PM_RATTACK) {
			FalloutSwapWeaponSetsNow(player);
			Next();
		}
		if (Since > 120) {
			Check("a bullet flew", false);
			Next();
		}
	} break;
	case 12: { // Armed with a gun, the hero still talks to a monster that talks (Diablo sends that as a melee attack on it).
		static Monster *talker = nullptr;
		static bool talked = false;
		static bool attacked = false;
		static int phase = 0;
		static int phaseStart = 0;
		if (town) {
			LogInfo("AUTOTEST swap dialogue skipped in town");
			Next();
			break;
		}
		if (Since == 0) {
			talker = nullptr;
			phase = 0;
			player.Stop();
			for (const Displacement d : { Displacement { 1, 0 }, Displacement { 0, 1 }, Displacement { -1, 0 }, Displacement { 0, -1 }, Displacement { 1, 1 }, Displacement { -1, -1 } }) {
				if (PosOkPlayer(player, player.position.tile + d)) {
					talker = AddMonster(player.position.tile + d, Direction::South, 1, true);
					break;
				}
			}
			if (talker == nullptr) {
				Check("room for a talking monster", false);
				Next();
				break;
			}
			talker->goal = MonsterGoal::Inquiring;
			talker->talkMsg = TEXT_GARBUD1;
			Check("gun in hand", player.UsesRangedWeapon());
		}
		if (talker == nullptr)
			break;
		talked = talked || talker->mode == MonsterMode::Talk || talker->goal == MonsterGoal::Talking || qtextflag; // MonsterTalk: text up.
		if (!talked && talker->mode != MonsterMode::Talk) {
			// A plain monster's AI forgets it talks and walks up to fight; a quest character's keeps still and talking.
			talker->goal = MonsterGoal::Inquiring;
			if (talker->mode != MonsterMode::Petrified) {
				M_StartStand(*talker, talker->direction);
				talker->mode = MonsterMode::Petrified; // No AI turn until the hero talks (TalktoMonster sets Talk).
			}
		}
		attacked = attacked || player._pmode == PM_ATTACK || talker->hitPoints < talker->maxHitPoints;
		const auto start = [&](int next) {
			phase = next;
			phaseStart = Since;
			talked = false;
			attacked = false;
			qtextflag = false;
			talker->mode = MonsterMode::Stand;
			talker->goal = MonsterGoal::Inquiring;
		};
		if (phase == 0 && Since == 2) {
			start(1);
			NetSendCmdParam1(true, CMD_ATTACKID, talker->getId()); // What a click on it sends with a gun (LeftMouseCmd).
		}
		if (phase == 1 && Since == phaseStart + 25) {
			LogInfo("AUTOTEST swap dialogue with a gun: talked={} attacked={} set={}", talked, attacked, player.falloutWeaponSet + 1);
			Check("a gun does not keep the hero from talking", talked && !attacked);
			start(2);
			player.Stop();
			const Displacement away = player.position.tile - talker->position.tile; // A shot that cannot hit the talker.
			NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + away * 3);
		}
		if (phase == 2 && player._pmode == PM_RATTACK) {
			const bool waits = FalloutRequestWeaponSwap() && FalloutWeaponSwapPending();
			NetSendCmdParam1(true, CMD_ATTACKID, talker->getId()); // A click on it while the swap waits for the shot.
			phase = 3;
			phaseStart = Since;
			talked = false;
			attacked = false;
			Check("swap waits for the shot", waits);
		}
		if (phase == 3 && Since == phaseStart + 40) {
			LogInfo("AUTOTEST swap dialogue during a waiting swap: talked={} blow={} set={} talker_life={}/{} mode={} goal={}", talked, attacked && player.falloutWeaponSet == 1, player.falloutWeaponSet + 1,
			    talker->hitPoints.whole(), talker->maxHitPoints.whole(), static_cast<int>(talker->mode), static_cast<int>(talker->goal));
			Check("the dialogue survives a waiting swap", talked && !attacked && player.falloutWeaponSet == 1);
			// Now the other way: a blow with the sword, W, a click on the talker while the blow is still on.
			start(4);
			player.Stop();
			const Displacement away = player.position.tile - talker->position.tile;
			NetSendCmdLoc(MyPlayerId, true, CMD_SATTACKXY, player.position.tile + away);
		}
		static int swings = 0;
		static bool wasAttacking = false;
		if (phase == 4 && player._pmode == PM_ATTACK && player.AnimInfo.currentFrame < player._pAFNum) {
			const bool waits = FalloutRequestWeaponSwap() && FalloutWeaponSwapPending();
			NetSendCmdParam1(true, CMD_ATTACKID, talker->getId()); // Before the blow's frame: the next action is decided then.
			Check("swap waits for the blow", waits);
			phase = 5;
			phaseStart = Since;
			talked = false;
			swings = 0;
			wasAttacking = true;
		}
		if (phase == 5) {
			static int lastFrame = 0;
			const bool attacking = player._pmode == PM_ATTACK;
			if (attacking && (!wasAttacking || player.AnimInfo.currentFrame < lastFrame))
				swings++; // A new blow began after the first one (also straight out of it).
			wasAttacking = attacking;
			lastFrame = attacking ? player.AnimInfo.currentFrame : 0;
		}
		if (phase == 5 && Since == phaseStart + 45) {
			LogInfo("AUTOTEST swap dialogue during a waiting swap after a blow: talked={} more_blows={} set={} pending={} talker_distance={} talker_mode={} goal={} hero_mode={} dest={}", talked, swings,
			    player.falloutWeaponSet + 1, FalloutWeaponSwapPending(), player.position.tile.WalkingDistance(talker->position.tile), static_cast<int>(talker->mode), static_cast<int>(talker->goal),
			    static_cast<int>(player._pmode), static_cast<int>(player.destAction));
			Check("the dialogue survives a waiting swap after a blow, no blow chained", talked && swings == 0 && player.falloutWeaponSet == 0 && player.UsesRangedWeapon());
			qtextflag = false;
			talker->goal = MonsterGoal::Normal;
			talker->talkMsg = TEXT_NONE;
			M_StartKill(*talker, player);
			Next();
		}
		if (Since > 300) {
			Check("the dialogue test ended", false);
			Next();
		}
	} break;
	default:
		invflag = false;
		Finish("swap");
		break;
	}
}

} // namespace devilution
