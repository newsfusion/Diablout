/**
 * @file fallout_ammo.cpp
 *
 * Fallout 2 mod: universal ammunition (fallout_ammo.hpp). Data: txtdata/fallout/ammo.tsv and ammorules.tsv
 * (tools/fallout/ammo.py).
 */
#include "fallout_balance.hpp"
#include "fallout_ammo.hpp"
#include "fallout_gear.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "control/control.hpp"
#include "cursor.h"
#include "data/file.hpp"
#include "diablo_msg.hpp"
#include "effects.h"
#include "engine/path.h"
#include "engine/random.hpp"
#include "engine/render/primitive_render.hpp"
#include "engine/render/text_render.hpp"
#include "fallout_dialog.hpp"
#include "fallout_mod.hpp"
#include "fallout_weapons.hpp"
#include "inv.h"
#include "items.h"
#include "levels/gendung.h"
#include "loadsave.h"
#include "minitext.h"
#include "monster.h"
#include "msg.h"
#include "options.h"
#include "player.h"
#include "qol/stash.h"
#include "qol/visual_store.h"
#include "stores.h"
#include "tables/itemdat.h"
#include "tables/monstdat.h"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"

namespace devilution {

namespace {

constexpr int TicksPerSecond = 20; // One game tick is 50 ms at normal speed.

/** A gun's row of ammo.tsv. Without a row: the pistol's numbers. */
struct GunAmmo {
	int magazine = 12;
	int perShot = 1;
	int reloadTicks = 16;
	int reloadSfx = -1;
	int emptySfx = -1;
};

/** A pouch or belt of ammo.tsv (plan 5.5): its tier raises the reserve's capacity. */
struct Pouch {
	std::string name;
	int tier = 0;
};

struct AmmoTable {
	bool loaded = false;
	std::unordered_map<std::string, GunAmmo> guns;
	std::vector<std::pair<std::string, int>> packs; // name, rounds
	std::vector<Pouch> pouches;
	std::array<int, 4> pouchDrops { 3, 60, 12, 25 }; // Per mille: monster, unique, container, weapon rack.
	std::vector<int> pouchLevels { 1, 5, 9, 13 };    // First dungeon level of each tier's drops.
	int pouchShop = 40;
	std::vector<int> pouchPrices;
	std::string pouchWorse = "You already carry more ammo than that.";
	std::vector<int> capacity { 120 };
	int start = 60;
	int low = 30;
	std::array<int, 2> monster { 8, 2 };
	std::array<int, 2> unique { 35, 20 };
	std::array<int, 2> container { 20, 6 };
	std::array<int, 2> rack { 40, 25 };
	std::array<int, 2> barrel { 6, 1 };
	std::string outOfAmmo = "Out of ammo.";
	std::string reserveFull = "Sorry, you cannot carry that much.";
	std::string label = "Ammo:";
};

int SfxRow(const std::string &field)
{
	const int row = field.empty() ? -1 : std::atoi(field.c_str());
	// Past every SfxID and inside the loaded table (as the gun shots, fallout_mod.cpp GunStyles).
	return row > static_cast<int>(SfxID::LAST) && static_cast<size_t>(row) < GetSfxCount() ? row : -1;
}

std::vector<int> Numbers(const std::string &text)
{
	std::vector<int> out;
	size_t start = 0;
	while (start <= text.size()) {
		const size_t end = std::min(text.find(',', start), text.size());
		if (end > start)
			out.push_back(std::atoi(text.substr(start, end - start).c_str()));
		start = end + 1;
	}
	return out;
}

std::vector<std::vector<std::string>> ReadRows(std::string_view filename)
{
	std::vector<std::vector<std::string>> rows;
	auto dataFile = DataFile::load(filename);
	if (!dataFile) {
		LogError("Fallout ammo: no {}, the guns use the pistol's numbers", filename);
		return rows;
	}
	dataFile->skipHeaderOrDie(filename);
	for (DataFileRecord record : *dataFile) {
		std::vector<std::string> &fields = rows.emplace_back();
		for (DataFileField field : record)
			fields.emplace_back(field.value());
	}
	return rows;
}

AmmoTable &Table()
{
	static AmmoTable Data;
	if (Data.loaded || !IsFalloutModActive())
		return Data;
	Data = {};
	Data.loaded = true;
	for (std::vector<std::string> &fields : ReadRows("txtdata\\fallout\\ammo.tsv")) {
		fields.resize(std::max<size_t>(fields.size(), 10));
		if (fields[0] == "gun") {
			GunAmmo &gun = Data.guns[fields[1]];
			gun.magazine = std::max(1, std::atoi(fields[3].c_str()));
			gun.perShot = std::max(1, std::atoi(fields[4].c_str()));
			gun.reloadTicks = std::max(1, (std::atoi(fields[5].c_str()) * TicksPerSecond + 500) / 1000);
			gun.reloadSfx = SfxRow(fields[6]);
			gun.emptySfx = SfxRow(fields[7]);
		} else if (fields[0] == "pack") {
			Data.packs.emplace_back(fields[1], std::max(1, std::atoi(fields[8].c_str())));
		} else if (fields[0] == "pouch") {
			Data.pouches.push_back({ fields[1], std::max(1, std::atoi(fields[9].c_str())) });
		}
	}
	for (std::vector<std::string> &fields : ReadRows("txtdata\\fallout\\ammorules.tsv")) {
		fields.resize(std::max<size_t>(fields.size(), 2));
		const std::string &key = fields[0];
		const std::string &value = fields[1];
		const std::vector<int> numbers = Numbers(value);
		const auto pair = [&numbers](std::array<int, 2> &to) {
			for (size_t i = 0; i < to.size() && i < numbers.size(); i++)
				to[i] = std::clamp(numbers[i], 0, 100);
		};
		if (key == "capacity" && !numbers.empty())
			Data.capacity = numbers;
		else if (key == "start" && !numbers.empty())
			Data.start = std::max(0, numbers[0]);
		else if (key == "low" && !numbers.empty())
			Data.low = std::max(0, numbers[0]);
		else if (key == "monster")
			pair(Data.monster);
		else if (key == "unique")
			pair(Data.unique);
		else if (key == "container")
			pair(Data.container);
		else if (key == "rack")
			pair(Data.rack);
		else if (key == "barrel")
			pair(Data.barrel);
		else if (key == "outOfAmmo" && !value.empty())
			Data.outOfAmmo = value;
		else if (key == "reserveFull" && !value.empty())
			Data.reserveFull = value;
		else if (key == "ammoLabel" && !value.empty())
			Data.label = value;
		else if (key == "pouchMonster" && !numbers.empty())
			Data.pouchDrops[0] = std::clamp(numbers[0], 0, 1000);
		else if (key == "pouchUnique" && !numbers.empty())
			Data.pouchDrops[1] = std::clamp(numbers[0], 0, 1000);
		else if (key == "pouchContainer" && !numbers.empty())
			Data.pouchDrops[2] = std::clamp(numbers[0], 0, 1000);
		else if (key == "pouchRack" && !numbers.empty())
			Data.pouchDrops[3] = std::clamp(numbers[0], 0, 1000);
		else if (key == "pouchLevels" && !numbers.empty())
			Data.pouchLevels = numbers;
		else if (key == "pouchShop" && !numbers.empty())
			Data.pouchShop = std::clamp(numbers[0], 0, 100);
		else if (key == "pouchPrices")
			Data.pouchPrices = numbers;
		else if (key == "pouchWorse" && !value.empty())
			Data.pouchWorse = value;
	}
	// A pouch's tier must name a capacity.
	std::erase_if(Data.pouches, [](const Pouch &pouch) { return pouch.tier >= static_cast<int>(Data.capacity.size()); });
	LogVerbose("Fallout ammo: {} guns, {} packs, {} pouches, capacity {}, start {}", Data.guns.size(), Data.packs.size(), Data.pouches.size(), Data.capacity.front(), Data.start);
	return Data;
}

bool SimulatedModOff = false;
constexpr std::string_view UnreadableMessage = "The ammo of this save can't be read: no reloading";

/** The save's "falloutAmmo" could not be read: no rounds go into or out of the reserve (loadsave.cpp). */
bool Locked()
{
	return FalloutAmmoUnreadable();
}
bool ForceDrops = false;
bool ForcePouchOffer = false;

const GunAmmo &AmmoOf(const Item &gun)
{
	static const GunAmmo Pistol;
	if (gun.IDidx < 0 || static_cast<size_t>(gun.IDidx) >= AllItemsList.size())
		return Pistol;
	const AmmoTable &table = Table();
	const auto found = table.guns.find(AllItemsList[gun.IDidx].iName);
	return found != table.guns.end() ? found->second : Pistol;
}

int PackSize(const Item &item)
{
	if (item.isEmpty() || item.IDidx < 0 || static_cast<size_t>(item.IDidx) >= AllItemsList.size())
		return 0;
	for (const auto &[name, rounds] : Table().packs) {
		if (AllItemsList[item.IDidx].iName == name)
			return rounds;
	}
	return 0;
}

/** The pouch row of an item, or nullptr. */
const Pouch *PouchOf(const Item &item)
{
	if (item.isEmpty() || item.IDidx < 0 || static_cast<size_t>(item.IDidx) >= AllItemsList.size())
		return nullptr;
	for (const Pouch &pouch : Table().pouches) {
		if (AllItemsList[item.IDidx].iName == pouch.name)
			return &pouch;
	}
	return nullptr;
}

/** The local hero's reload. */
struct Reload {
	bool active = false;
	int elapsed = 0;
	int total = 0;
	uint32_t seed = 0;
	int itemIndex = -1;
	uint16_t createInfo = 0;
};
Reload Current;
int OutOfAmmoCooldown = 0;
bool OutOfAmmoSwapDue = false;
int OutOfAmmoEvents = 0;
int ReloadsCompleted = 0;
int ReloadsInterrupted = 0;

bool IsReloadedGun(const Item &gun)
{
	return gun._iSeed == Current.seed && gun.IDidx == Current.itemIndex && gun._iCreateInfo == Current.createInfo;
}

int Capacity(const Player &player)
{
	const std::vector<int> &tiers = Table().capacity;
	return tiers[std::min<size_t>(player.falloutAmmoTier, tiers.size() - 1)];
}

void Interrupt(std::string_view why)
{
	if (!Current.active)
		return;
	LogVerbose("Fallout ammo: reload interrupted after {} of {} ticks ({})", Current.elapsed, Current.total, why);
	Current = {};
	ReloadsInterrupted++;
}

void StartReload(const Player &player, const Item &gun)
{
	const GunAmmo &ammo = AmmoOf(gun);
	Current.active = true;
	Current.elapsed = 0;
	Current.total = ammo.reloadTicks;
	Current.seed = gun._iSeed;
	Current.itemIndex = gun.IDidx;
	Current.createInfo = gun._iCreateInfo;
	if (ammo.reloadSfx >= 0)
		PlaySfxLoc(static_cast<SfxID>(ammo.reloadSfx), player.position.tile);
}

void CompleteReload(Player &player, Item &gun)
{
	const GunAmmo &ammo = AmmoOf(gun);
	const int missing = ammo.magazine - FalloutMagazine(gun);
	const int loaded = std::clamp(player.falloutAmmo / ammo.perShot, 0, missing);
	gun._iCharges = ammo.magazine - FalloutMagazine(gun) - loaded; // Shots still missing.
	player.falloutAmmo -= loaded * ammo.perShot;
	LogVerbose("Fallout ammo: reloaded {} shots for {} rounds, magazine {}/{}, reserve {}", loaded, loaded * ammo.perShot, FalloutMagazine(gun), ammo.magazine, player.falloutAmmo);
	Current = {};
	ReloadsCompleted++;
}

bool CanReloadNow(const Player &player, const Item &gun)
{
	return player._pmode != PM_DEATH && !player.hasNoLife() && !player.isWalking() && player.CanUseItem(gun);
}

/**
 * A pack in the backpack or belt (a save from another build, the network, the stash): its rounds go into the reserve
 * as far as they fit; an emptied pack is gone, the rest of one stays where it is.
 */
void ConvertCarriedPacks(Player &player)
{
	const auto take = [&player](Item &pack) {
		const int room = std::max(0, Capacity(player) - player.falloutAmmo);
		const int taken = std::min(room, FalloutPackRounds(pack));
		player.falloutAmmo += taken;
		pack._iCharges = std::clamp(pack._iCharges, 0, PackSize(pack)) + taken;
		if (taken > 0)
			LogVerbose("Fallout ammo: {} rounds of a carried pack into the reserve, {} left in it, reserve {}", taken, FalloutPackRounds(pack), player.falloutAmmo);
		return FalloutPackRounds(pack) == 0;
	};
	// The item under the mouse is kept by slot number until the next cursor refresh, and input of the next frame comes
	// before that refresh: follow the shift, or forget a removed pack.
	const bool local = &player == MyPlayer;
	for (int i = player._pNumInv - 1; i >= 0; i--) {
		if (FalloutIsAmmoPack(player.InvList[i]) && take(player.InvList[i])) {
			player.RemoveInvItem(i, false);
			if (local && pcursinvitem >= INVITEM_INV_FIRST && pcursinvitem <= INVITEM_INV_LAST) {
				const int hovered = pcursinvitem - INVITEM_INV_FIRST;
				if (hovered == i)
					pcursinvitem = -1;
				else if (hovered > i)
					pcursinvitem--;
			}
		}
	}
	for (int i = 0; i < MaxBeltItems; i++) {
		if (FalloutIsAmmoPack(player.SpdList[i]) && take(player.SpdList[i])) {
			player.RemoveSpdBarItem(i);
			if (local && pcursinvitem == INVITEM_BELT_FIRST + i)
				pcursinvitem = -1;
		}
	}
}

bool ForceNoPouchSpot = false;

/** Equip upgrades, drop spare pouches or credit their sale price to the stash if the floor is full.
 * Keep the item for another tick if neither placement nor a safe credit is possible. */
bool ShedPouch(Player &player, const Item &pouch)
{
	const int tier = FalloutPouchTier(pouch);
	if (!Locked() && tier > player.falloutAmmoTier) {
		player.falloutAmmoTier = static_cast<uint8_t>(tier);
		if (&player == MyPlayer)
			InitDiabloMsg(StrCat(FalloutPouchName(tier), ": ", Capacity(player), " rounds"), 2000);
		LogVerbose("Fallout ammo: a carried {} put on, capacity {}", pouch._iIName, Capacity(player));
		return true;
	}
	// A free floor tile near the hero, as a drop by hand would find (CanPut: in town also clear of the townsfolk).
	const std::optional<Point> spot = ForceNoPouchSpot || ActiveItemCount >= MAXITEMS
	    ? std::nullopt
	    : FindClosestValidPosition([](Point position) { return ItemSpaceOk(position) && CanPut(position); }, player.position.tile, 0, 50);
	if (!spot) {
		// Never sell a potential upgrade from a locked save. The stash can take caps even with a full backpack.
		const int value = pouch._iMagical != ITEM_QUALITY_NORMAL && pouch._iIdentified ? pouch._iIvalue : pouch._ivalue;
		const int caps = std::max(value / 4, 1);
		if (Locked() || &player != MyPlayer || Stash.gold > std::numeric_limits<int>::max() - caps)
			return false;
		Stash.gold += caps;
		Stash.dirty = true;
		InitDiabloMsg(StrCat("Spare pouch sold: ", caps, " caps in stash."), 2000);
		return true;
	}
	Item dropped = pouch;
	PlaceItemInWorld(std::move(dropped), *spot);
	if (&player == MyPlayer)
		InitDiabloMsg(Locked() ? UnreadableMessage : std::string_view(Table().pouchWorse), 2000);
	LogVerbose("Fallout ammo: a carried {} (tier {}, hero {}) dropped at {},{}", pouch._iIName, tier, player.falloutAmmoTier, spot->x, spot->y);
	return true;
}

/** Pouches out of the backpack, the belt and off the cursor (ShedPouch). */
void ShedCarriedPouches(Player &player)
{
	const bool local = &player == MyPlayer;
	FalloutShedHeldPouch(player);
	// Stores and the caps split hold backpack slots by number while they are open (as for packs); a pouch waits there.
	if (IsPlayerInStore() || IsVisualStoreOpen || DropGoldFlag || IsWithdrawGoldOpen)
		return;
	for (int i = player._pNumInv - 1; i >= 0; i--) {
		if (FalloutPouchTier(player.InvList[i]) > 0 && ShedPouch(player, player.InvList[i])) {
			player.RemoveInvItem(i, false);
			if (local && pcursinvitem >= INVITEM_INV_FIRST && pcursinvitem <= INVITEM_INV_LAST) {
				const int hovered = pcursinvitem - INVITEM_INV_FIRST;
				if (hovered == i)
					pcursinvitem = -1;
				else if (hovered > i)
					pcursinvitem--;
			}
		}
	}
	for (int i = 0; i < MaxBeltItems; i++) {
		if (FalloutPouchTier(player.SpdList[i]) > 0 && ShedPouch(player, player.SpdList[i])) {
			player.RemoveSpdBarItem(i);
			if (local && pcursinvitem == INVITEM_BELT_FIRST + i)
				pcursinvitem = -1;
		}
	}
}

void SpawnPack(Point position, int n, bool sendmsg)
{
	const int index = FalloutAmmoPackIndex(n);
	if (index >= 0)
		FalloutSpawnItem(position, static_cast<_item_indexes>(index), sendmsg);
}

void RollPacks(Point position, const std::array<int, 2> &chances, bool sendmsg)
{
	for (int n = 0; n < 2; n++) {
		if (ForceDrops || GenerateRnd(100) < chances[n])
			SpawnPack(position, n, sendmsg);
	}
}

/** A pouch for the loot of this dungeon level: the deepest tier whose first level is reached, one less in a third of
 * the drops; 0 when none is reached. */
int PouchTierAt(int level)
{
	const AmmoTable &table = Table();
	int tier = 0;
	for (size_t i = 0; i < table.pouchLevels.size() && i < table.pouches.size(); i++) {
		if (level >= table.pouchLevels[i])
			tier = static_cast<int>(i) + 1;
	}
	if (tier > 1 && GenerateRnd(3) == 0)
		tier--;
	return tier;
}

void RollPouch(Point position, int perMille, bool sendmsg)
{
	if (!ForceDrops && GenerateRnd(1000) >= perMille)
		return;
	const int tier = PouchTierAt(currlevel);
	const int index = FalloutPouchIndex(tier);
	if (index >= 0)
		FalloutSpawnItem(position, static_cast<_item_indexes>(index), sendmsg);
}

} // namespace

bool FalloutAmmoEnabled()
{
	return IsFalloutModActive() && !SimulatedModOff;
}

bool FalloutIsGun(const Item &item)
{
	return !item.isEmpty() && item._iClass == ICLASS_WEAPON && item._itype == ItemType::Bow;
}

bool FalloutIsAmmoPack(const Item &item)
{
	return FalloutAmmoEnabled() && PackSize(item) > 0;
}

int FalloutMagazineSize(const Item &gun)
{
	return AmmoOf(gun).magazine;
}

int FalloutRoundsPerShot(const Item &gun)
{
	return AmmoOf(gun).perShot;
}

int FalloutReloadTicks(const Item &gun)
{
	return AmmoOf(gun).reloadTicks;
}

int FalloutMagazine(const Item &gun)
{
	const int magazine = AmmoOf(gun).magazine;
	return magazine - std::clamp(gun._iCharges, 0, magazine);
}

int FalloutPackRounds(const Item &pack)
{
	const int size = PackSize(pack);
	return size - std::clamp(pack._iCharges, 0, size);
}

int FalloutAmmoCapacity(const Player &player)
{
	return Capacity(player);
}

int FalloutAmmoTiers()
{
	return static_cast<int>(Table().capacity.size());
}

int FalloutAmmoStart()
{
	return Table().start;
}

Item *FalloutHandGun(Player &player)
{
	for (const inv_body_loc hand : { INVLOC_HAND_LEFT, INVLOC_HAND_RIGHT }) {
		if (FalloutIsGun(player.InvBody[hand]))
			return &player.InvBody[hand];
	}
	return nullptr;
}

const Item *FalloutHandGun(const Player &player)
{
	return FalloutHandGun(const_cast<Player &>(player));
}

bool FalloutReloading()
{
	return Current.active;
}

int FalloutReloadDone()
{
	return Current.elapsed;
}

int FalloutReloadTotal()
{
	return Current.total;
}

Displacement FalloutSpreadOffset(Point origin, Point target, int side, int scale)
{
	// Subtract signed points. A negative step between uint8_t tiles would wrap to 255.
	const Displacement aim = target - origin;
	const int reach = std::max(1, 10 / std::max({ 1, std::abs(aim.deltaX), std::abs(aim.deltaY) }));
	return {
		(reach - 1) * aim.deltaX - aim.deltaY * reach * side / scale,
		(reach - 1) * aim.deltaY + aim.deltaX * reach * side / scale
	};
}

FalloutFireMode FalloutFireModeFor(const Player &player)
{
	if (&player != MyPlayer || !FalloutAmmoEnabled())
		return {};
	const Item *gun = FalloutHandGun(player);
	return gun == nullptr ? FalloutFireMode {} : FalloutGunMode(*gun);
}

FalloutFireMode FalloutGunMode(const Item &item)
{
	if (item.IDidx < 0 || static_cast<size_t>(item.IDidx) >= AllItemsList.size())
		return {};
	const std::string_view name = AllItemsList[item.IDidx].iName;
	if (name == "Uzi")
		return { 8, 2, 1, 45 };
	if (name == "Tommy Gun")
		return { 10, 3, 1, 40 };
	if (name == "Assault Rifle")
		return { 7, 1, 1, 60 };
	if (name == "Bozar")
		return { 8, 1, 1, 45, true };
	if (name == "Minigun")
		return { 15, 3, 1, 35 };
	if (name == "Avenger Minigun")
		return { 18, 2, 1, 35 };
	if (name == "Vindicator Minigun")
		return { 20, 2, 1, 40 };
	if (name == "Gatling Laser")
		return { 15, 1, 1, 35, true };
	if (name == "Sawed-Off Shotgun")
		return { 0, 5, 8, 27 };
	if (name == "Combat Shotgun")
		return { 3, 3, 8, 25 };
	if (name == "Plasma Rifle")
		return { .plasma = true };
	if (name == "Rocket Launcher")
		return { .rocket = true };
	if (name == "Flamer" || name == "Improved Flamer")
		return { .rate = 5, .spread = 4, .pellets = 3, .flame = true, .burns = name == "Improved Flamer" };
	return {};
}

bool FalloutShotRefused(Player &player)
{
	if (!FalloutAmmoEnabled() || &player != MyPlayer)
		return false;
	Item *gun = FalloutHandGun(player);
	if (gun == nullptr || FalloutMagazine(*gun) > 0)
		return false;
	const GunAmmo &ammo = AmmoOf(*gun);
	if (Locked()) {
		if (OutOfAmmoCooldown == 0) {
			OutOfAmmoCooldown = TicksPerSecond;
			if (ammo.emptySfx >= 0)
				PlaySfxLoc(static_cast<SfxID>(ammo.emptySfx), player.position.tile);
			InitDiabloMsg(UnreadableMessage, 2000);
		}
		return true;
	}
	if (!Current.active && player.falloutAmmo < ammo.perShot && OutOfAmmoCooldown == 0) {
		// Out of ammo: Fallout's click and message, and perhaps the other weapon set (after this tick's commands).
		OutOfAmmoCooldown = TicksPerSecond / 2;
		OutOfAmmoEvents++;
		if (ammo.emptySfx >= 0)
			PlaySfxLoc(static_cast<SfxID>(ammo.emptySfx), player.position.tile);
		InitDiabloMsg(Table().outOfAmmo, 2000);
		OutOfAmmoSwapDue = true;
		LogVerbose("Fallout ammo: out of ammo ({} rounds in reserve, {} a shot)", player.falloutAmmo, ammo.perShot);
	}
	return true;
}

bool FalloutTakeShot(Player &player)
{
	if (!FalloutAmmoEnabled() || &player != MyPlayer)
		return true;
	Item *gun = FalloutHandGun(player);
	if (gun == nullptr)
		return true;
	if (FalloutMagazine(*gun) <= 0)
		return false;
	if (Balance != nullptr) {
		++Balance->shots;
		const auto mode = FalloutGunMode(*gun);
		Balance->automatic += mode.rate > 0;
		Balance->projectiles += mode.pellets;
		++Balance->gunShots[gun->IDidx];
		Balance->rounds += FalloutRoundsPerShot(*gun);
	}
	gun->_iCharges = AmmoOf(*gun).magazine - FalloutMagazine(*gun) + 1;
	return true;
}

void FalloutAmmoTick()
{
	if (!FalloutAmmoEnabled() || MyPlayer == nullptr) {
		Current = {};
		OutOfAmmoSwapDue = false;
		return;
	}
	Player &player = *MyPlayer;
	if (OutOfAmmoCooldown > 0)
		OutOfAmmoCooldown--;
	if (OutOfAmmoSwapDue) {
		OutOfAmmoSwapDue = false;
		FalloutWeaponSetOutOfAmmo(player); // Auto Melee Switch: only with the option and a weapon to switch to.
	}
	if (player._pmode != PM_DEATH && !player.hasNoLife())
		ShedCarriedPouches(player); // Also with the save's ammo locked: a pouch never stays with the hero (once he lives).
	static bool lockTold = false;
	if (Locked()) {
		// An unreadable save: tell it once, reload nothing, take no pack in.
		Current = {};
		if (!lockTold && player._pmode != PM_DEATH) {
			InitDiabloMsg(UnreadableMessage, 4000);
			LogVerbose("Fallout ammo: the save's ammo member is unreadable: no reloading, no pickup");
		}
		lockTold = true;
		return;
	}
	lockTold = false;
	// Stores and the caps split hold backpack slots by number while they are open; removing an emptied pack would shift
	// them onto another item. The pack waits until they close.
	if (!IsPlayerInStore() && !IsVisualStoreOpen && !DropGoldFlag && !IsWithdrawGoldOpen)
		ConvertCarriedPacks(player);
	Item *gun = FalloutHandGun(player);
	if (Current.active) {
		if (gun == nullptr || !IsReloadedGun(*gun)) {
			Interrupt("the gun left the hand");
		} else if (!CanReloadNow(player, *gun)) {
			Interrupt(player.isWalking() ? "walking" : "dead or unusable");
		} else if (++Current.elapsed >= Current.total) {
			CompleteReload(player, *gun);
		}
		return;
	}
	if (gun != nullptr && FalloutMagazine(*gun) == 0 && player.falloutAmmo >= AmmoOf(*gun).perShot && CanReloadNow(player, *gun))
		StartReload(player, *gun);
}

FalloutAmmoPickup FalloutPickUpAmmo(Player &player, Item &item)
{
	if (const int tier = FalloutPouchTier(item); tier > 0 && &player == MyPlayer) {
		// A pouch: put on when it is better, the old one is thrown away (no stacking, no slot); a worse one stays.
		if (Locked()) {
			InitDiabloMsg(UnreadableMessage, 2000);
			return FalloutAmmoPickup::Left;
		}
		if (tier <= player.falloutAmmoTier) {
			InitDiabloMsg(Table().pouchWorse, 2000);
			LogVerbose("Fallout ammo: {} refused, tier {} is not above {}", item._iIName, tier, player.falloutAmmoTier);
			return FalloutAmmoPickup::Left;
		}
		player.falloutAmmoTier = static_cast<uint8_t>(tier);
		if (Balance != nullptr)
			++Balance->bags;
		PlaySFX(FalloutItemDropSound(item));
		InitDiabloMsg(StrCat(FalloutPouchName(tier), ": ", Capacity(player), " rounds"), 2000);
		LogVerbose("Fallout ammo: {} put on, tier {}, capacity {}", item._iIName, tier, Capacity(player));
		return FalloutAmmoPickup::Taken;
	}
	if (!FalloutIsAmmoPack(item) || &player != MyPlayer)
		return FalloutAmmoPickup::NotAmmo;
	if (Locked()) {
		InitDiabloMsg(UnreadableMessage, 2000);
		return FalloutAmmoPickup::Left;
	}
	const int room = std::max(0, Capacity(player) - player.falloutAmmo);
	const int left = FalloutPackRounds(item);
	const int taken = std::min(room, left);
	if (taken > 0) {
		player.falloutAmmo += taken;
		if (Balance != nullptr) {
			Balance->found += taken;
			++Balance->packs;
		}
		item._iCharges = std::clamp(item._iCharges, 0, PackSize(item)) + taken;
		PlaySFX(FalloutItemDropSound(item)); // Fallout's ammo sound (the ring's drop type).
	}
	LogVerbose("Fallout ammo: picked up {} of {} rounds, reserve {}/{}", taken, left, player.falloutAmmo, Capacity(player));
	if (taken == left)
		return FalloutAmmoPickup::Taken;
	InitDiabloMsg(Table().reserveFull, 2000);
	return FalloutAmmoPickup::Left;
}

std::optional<bool> FalloutAutoPickupAmmo(const Item &item)
{
	if (const int tier = FalloutPouchTier(item); tier > 0 && MyPlayer != nullptr)
		return !Locked() && tier > MyPlayer->falloutAmmoTier; // Only a better pouch.
	if (!FalloutIsAmmoPack(item) || MyPlayer == nullptr)
		return std::nullopt;
	return !Locked() && MyPlayer->falloutAmmo < Capacity(*MyPlayer);
}

std::optional<bool> FalloutStorePlaceAmmo(const Item &item, bool persist)
{
	if (const int tier = FalloutPouchTier(item); tier > 0 && MyPlayer != nullptr) {
		Player &player = *MyPlayer;
		if (Locked() || tier <= player.falloutAmmoTier)
			return false;
		if (persist) {
			player.falloutAmmoTier = static_cast<uint8_t>(tier);
			LogVerbose("Fallout ammo: bought {}, capacity {}", item._iIName, Capacity(player));
		}
		return true;
	}
	if (!FalloutIsAmmoPack(item) || MyPlayer == nullptr)
		return std::nullopt;
	Player &player = *MyPlayer;
	const int rounds = FalloutPackRounds(item);
	if (Locked() || player.falloutAmmo + rounds > Capacity(player))
		return false;
	if (persist) {
		player.falloutAmmo += rounds;
		LogVerbose("Fallout ammo: bought {} rounds, reserve {}/{}", rounds, player.falloutAmmo, Capacity(player));
	}
	return true;
}

int FalloutSmithPinnedItems()
{
	if (!FalloutAmmoEnabled())
		return 0;
	int pinned = 0;
	while (pinned < 5 && FalloutSmithStockIndex(pinned) >= 0)
		pinned++;
	return pinned;
}

int FalloutSmithStockIndex(int n)
{
	if (n >= 2 && n <= 4) {
		constexpr std::string_view Stock[] = { "Uzi", "Frag Grenade", "Molotov Cocktail" };
		for (size_t i = 0; i < AllItemsList.size(); ++i) {
			if (AllItemsList[i].iName == Stock[n - 2])
				return static_cast<int>(i);
		}
		return -1;
	}
	return FalloutAmmoPackIndex(n);
}

int FalloutAmmoPackIndex(int n)
{
	const AmmoTable &table = Table();
	if (n < 0 || static_cast<size_t>(n) >= table.packs.size())
		return -1;
	for (size_t i = IDI_NUM_DEFAULT_ITEMS; i < AllItemsList.size(); i++) {
		if (AllItemsList[i].iName == table.packs[n].first)
			return static_cast<int>(i);
	}
	return -1;
}

void FalloutAmmoLoot(const Monster &monster, bool sendmsg)
{
	if (!FalloutAmmoEnabled() || leveltype == DTYPE_TOWN || (monster.data().treasure & T_NODROP) != 0)
		return;
	RollPacks(monster.position.tile, monster.isUnique() ? Table().unique : Table().monster, sendmsg);
	RollPouch(monster.position.tile, Table().pouchDrops[monster.isUnique() ? 1 : 0], sendmsg);
}

void FalloutAmmoInContainer(Point position, FalloutAmmoSource source, bool sendmsg)
{
	if (!FalloutAmmoEnabled() || leveltype == DTYPE_TOWN)
		return;
	const AmmoTable &table = Table();
	RollPacks(position, source == FalloutAmmoSource::WeaponRack ? table.rack : source == FalloutAmmoSource::Barrel ? table.barrel : table.container, sendmsg);
	if (source != FalloutAmmoSource::Barrel)
		RollPouch(position, table.pouchDrops[source == FalloutAmmoSource::WeaponRack ? 3 : 2], sendmsg);
}

void FalloutAmmoItemInfo(const Item &item)
{
	if (!FalloutAmmoEnabled())
		return;
	if (FalloutIsAmmoPack(item))
		AddInfoBoxString(StrCat(Table().label, " ", FalloutPackRounds(item)), *GetOptions().Gameplay.floatingInfoBox);
	if (const int tier = FalloutPouchTier(item); tier > 0)
		AddInfoBoxString(StrCat(FalloutAmmoCapacityAt(tier), " rounds"), *GetOptions().Gameplay.floatingInfoBox);
}

std::string FalloutAmmoGunText(const Item &item)
{
	// On the damage line, so a gun with two powers keeps its requirements line in the five lines of the info box.
	if (!FalloutAmmoEnabled() || !FalloutIsGun(item))
		return {};
	std::string text = StrCat("  ", Table().label, " ", FalloutMagazine(item), "/", FalloutMagazineSize(item));
	if (FalloutRoundsPerShot(item) > 1)
		StrAppend(text, "x", FalloutRoundsPerShot(item));
	return text;
}

void FalloutUnpackAmmoCount(Item &item, int packedCharges)
{
	if (FalloutAmmoEnabled() && (FalloutIsGun(item) || FalloutIsAmmoPack(item) || (item.isScroll() && FalloutThrowable(item._iSpell))) && item._iMaxCharges == 0)
		item._iCharges = std::max(0, packedCharges);
}

FalloutReloadState FalloutReloadToSave()
{
	FalloutReloadState state;
	if (!Current.active)
		return state;
	state.active = true;
	state.elapsed = static_cast<uint16_t>(std::clamp(Current.elapsed, 0, 0xFFFF));
	state.seed = Current.seed;
	state.itemIndex = static_cast<int16_t>(Current.itemIndex);
	return state;
}

void FalloutReloadFromSave(Player &player, const FalloutReloadState &state)
{
	if (&player != MyPlayer)
		return; // Another hero read (the hero list, another player): the local reload goes on.
	Current = {};
	OutOfAmmoCooldown = 0;
	OutOfAmmoSwapDue = false;
	if (!state.active)
		return;
	const Item *gun = FalloutHandGun(player);
	if (gun == nullptr || gun->_iSeed != state.seed || gun->IDidx != state.itemIndex || FalloutMagazine(*gun) != 0)
		return; // Not the gun it was, or no longer empty: an ordinary reload starts if it is due.
	Current.active = true;
	Current.total = FalloutReloadTicks(*gun);
	Current.elapsed = std::min<int>(state.elapsed, Current.total - 1);
	Current.seed = gun->_iSeed;
	Current.itemIndex = gun->IDidx;
	Current.createInfo = gun->_iCreateInfo;
}

void FalloutAmmoFill(Player &player)
{
	if (FalloutAmmoEnabled())
		player.falloutAmmo = Capacity(player);
}

void FalloutSimulateAmmoModOff(bool off)
{
	SimulatedModOff = off;
}

void FalloutForceAmmoDrops(bool force)
{
	ForceDrops = force;
}

int FalloutOutOfAmmoCount()
{
	return OutOfAmmoEvents;
}

int FalloutReloadsCompleted()
{
	return ReloadsCompleted;
}

int FalloutReloadsInterrupted()
{
	return ReloadsInterrupted;
}

void FalloutShedHeldPouch(Player &player)
{
	if (FalloutPouchTier(player.HoldItem) == 0 || player._pmode == PM_DEATH || player.hasNoLife())
		return;
	if (ShedPouch(player, player.HoldItem)) {
		player.HoldItem.clear();
		if (&player == MyPlayer)
			NewCursor(CURSOR_HAND);
	}
}

bool FalloutPouchRefused(const Item &item)
{
	const int tier = FalloutPouchTier(item);
	if (tier <= 0 || MyPlayer == nullptr)
		return false;
	if (Locked())
		InitDiabloMsg(UnreadableMessage, 2000);
	else if (tier <= MyPlayer->falloutAmmoTier)
		InitDiabloMsg(Table().pouchWorse, 2000);
	else
		return false;
	return true;
}

bool FalloutAmmoLocked()
{
	return FalloutAmmoEnabled() && Locked();
}

int FalloutAmmoLow()
{
	return Table().low;
}

std::string_view FalloutAmmoLabel()
{
	return Table().label;
}

bool FalloutReloadingGun(const Item &gun)
{
	return Current.active && IsReloadedGun(gun);
}

int FalloutPouchTier(const Item &item)
{
	if (!FalloutAmmoEnabled())
		return 0;
	const Pouch *pouch = PouchOf(item);
	return pouch != nullptr ? pouch->tier : 0;
}

int FalloutAmmoCapacityAt(int tier)
{
	const std::vector<int> &tiers = Table().capacity;
	return tiers[std::clamp<size_t>(tier, 0, tiers.size() - 1)];
}

std::string FalloutPouchName(int tier)
{
	for (const Pouch &pouch : Table().pouches) {
		if (pouch.tier == tier)
			return pouch.name;
	}
	return "Ammo";
}

int FalloutPouchIndex(int tier)
{
	for (const Pouch &pouch : Table().pouches) {
		if (pouch.tier != tier)
			continue;
		for (size_t i = IDI_NUM_DEFAULT_ITEMS; i < AllItemsList.size(); i++) {
			if (AllItemsList[i].iName == pouch.name)
				return static_cast<int>(i);
		}
	}
	return -1;
}

std::optional<std::pair<int, int>> FalloutSmithPouch(const Player &player)
{
	if (!FalloutAmmoEnabled())
		return std::nullopt;
	const AmmoTable &table = Table();
	const int tier = player.falloutAmmoTier + 1;
	const int index = FalloutPouchIndex(tier);
	if (index < 0)
		return std::nullopt;
	if (!ForcePouchOffer && GenerateRnd(100) >= table.pouchShop)
		return std::nullopt;
	const int price = static_cast<size_t>(tier - 1) < table.pouchPrices.size() ? table.pouchPrices[tier - 1] : AllItemsList[index].iValue;
	return std::pair { index, price };
}

void FalloutForceNoPouchSpot(bool force)
{
	ForceNoPouchSpot = force;
}

void FalloutForcePouchOffer(bool force)
{
	ForcePouchOffer = force;
}

} // namespace devilution
