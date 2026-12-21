/**
 * @file fallout_ammo.hpp
 *
 * Fallout 2 mod: universal ammunition (plan 5.1, 5.2, 5.4, 5.6). One kind of rounds for every gun. Each gun has a
 * magazine (shots), a cost in rounds per shot and a reload pause (txtdata/fallout/ammo.tsv, tools/fallout/ammo.py);
 * the reserve of rounds belongs to the hero (Player::falloutAmmo, capacity by Player::falloutAmmoTier, rules in
 * txtdata/fallout/ammorules.tsv).
 *
 * The magazine lives in the gun's Item, so it travels with it (weapon swap, ground, stash, saves): Item::_iCharges
 * counts the shots fired since the magazine was last full (0 = full; old saves and new guns are full). Guns have
 * no charges in Diablo (_iMaxCharges 0, no spell), so no Diablo rule reads or refills them. Ammo packs count the
 * rounds taken out of them the same way. A shot costs one shot of the magazine when it is fired (DoRangeAttack); an
 * empty magazine reloads by itself after the gun's pause, rounds move from the reserve only when the reload ends
 * (partly when the reserve is short); walking, a weapon swap, death or another gun in hand interrupt it, nothing
 * moved. Empty magazine and too little in reserve: no shot, Fallout's "Out of ammo." and the gun's click, and the
 * weapon sets' auto melee hook (FalloutWeaponSetOutOfAmmo). Only the local hero's guns use ammunition.
 *
 * Saved in the archive member "falloutAmmo" (loadsave.cpp) beside "heroitems": reserve, capacity tier, a running
 * reload. Missing (a save from before): the start reserve, magazines full. Without the mod nothing reads or writes it.
 */
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "engine/point.hpp"
#include "engine/surface.hpp"

namespace devilution {

struct Item;
struct Player;
struct Monster;

/** @brief Whether ammunition counts: the mod is on (and the autotest's mod-off simulation is not). */
bool FalloutAmmoEnabled();

struct FalloutFireMode {
	int rate = 0; // Rounds per second while held, at 20 simulation ticks per second.
	int spread = 0; // Lateral offset at ten tiles.
	int pellets = 1;
	int damagePercent = 100;
	bool piercing = false;
	bool plasma = false;
	bool rocket = false;
	bool flame = false;
	bool burns = false;
};
Displacement FalloutSpreadOffset(Point origin, Point target, int side, int scale);
FalloutFireMode FalloutFireModeFor(const Player &player);
FalloutFireMode FalloutGunMode(const Item &item);
bool FalloutHoldingFire();

/** @brief A gun: a weapon of Diablo's bow class (all of them are guns with the mod). */
bool FalloutIsGun(const Item &item);

/** @brief An ammo pack (txtdata/fallout/ammo.tsv, kind pack). */
bool FalloutIsAmmoPack(const Item &item);

/** @brief The magazine of a gun in shots, its cost per shot in rounds, its reload pause in game ticks. */
int FalloutMagazineSize(const Item &gun);
int FalloutRoundsPerShot(const Item &gun);
int FalloutReloadTicks(const Item &gun);

/** @brief Shots left in a gun's magazine. */
int FalloutMagazine(const Item &gun);

/** @brief Rounds left in an ammo pack. */
int FalloutPackRounds(const Item &pack);

/** @brief The reserve capacity of the hero (tier 0: the base; plan 5.5's pouches raise the tier, phase 8). */
int FalloutAmmoCapacity(const Player &player);

/** @brief How many capacity tiers ammorules.tsv defines (a saved tier must be below it). */
int FalloutAmmoTiers();

/** @brief The start reserve (a new hero, a save from before). */
int FalloutAmmoStart();

/** @brief The local hero's gun in hand (the hand holding a bow-class weapon), or nullptr. */
Item *FalloutHandGun(Player &player);
const Item *FalloutHandGun(const Player &player);

/** @brief Whether the local hero reloads, and how far (ticks done, ticks in all). */
bool FalloutReloading();
int FalloutReloadDone();
int FalloutReloadTotal();

/** @brief StartRangeAttack: whether the shot is refused (empty magazine). Out of ammo also clicks and tells it. */
bool FalloutShotRefused(Player &player);

/** @brief DoRangeAttack, when the bullet leaves: takes the shot from the magazine. @return false when it was empty. */
bool FalloutTakeShot(Player &player);

/** @brief Once per game tick: starts, advances, completes or interrupts the local hero's reload. */
void FalloutAmmoTick();

enum class FalloutAmmoPickup : uint8_t {
	NotAmmo, ///< Not a pack (or not the local hero): Diablo's pickup.
	Taken,   ///< All of it went into the reserve: the item is gone.
	Left,    ///< Some or none fit: the rest stays where it lies.
};

/**
 * @brief InvGetItem and AutoGetItem: an ammo pack goes into the reserve, as much as fits; what is left stays on the
 * ground (with Fallout's message). Nothing goes into hand or inventory.
 */
FalloutAmmoPickup FalloutPickUpAmmo(Player &player, Item &item);

/** @brief Auto pickup (walking past): only a pack the reserve has room for. */
std::optional<bool> FalloutAutoPickupAmmo(const Item &item);

/** @brief StoreAutoPlace: a bought pack goes into the reserve, only if all of it fits. Empty for other items. */
std::optional<bool> FalloutStorePlaceAmmo(const Item &item, bool persist);

/** @brief How many items at the front of Slug's (the smith's) list are always stocked (0 without the mod). */
int FalloutSmithPinnedItems();
int FalloutSmithStockIndex(int n);

/** @brief Item index of ammo pack n (0 small, 1 large), or -1. */
int FalloutAmmoPackIndex(int n);

/** @brief A monster's loot (SpawnLoot): perhaps an ammo pack too. */
void FalloutAmmoLoot(const Monster &monster, bool sendmsg);

enum class FalloutAmmoSource : uint8_t {
	Container,  ///< A chest or sarcophagus opened.
	Barrel,     ///< A barrel broken (not an explosive one).
	WeaponRack, ///< A weapon rack.
};

/** @brief A container opened or broken: perhaps an ammo pack too (chances in ammorules.tsv). */
void FalloutAmmoInContainer(Point position, FalloutAmmoSource source, bool sendmsg);

/** @brief The item info line (PrintItemInfo): rounds in a pack. */
void FalloutAmmoItemInfo(const Item &item);

/** @brief Appended to a gun's damage line: "  Ammo: 7/12" ("x2" for 2 rounds a shot); empty for other items. */
std::string FalloutAmmoGunText(const Item &item);

/** @brief UnPackItem clamps the charges to Diablo's maximum (0): a gun or pack keeps its count. */
void FalloutUnpackAmmoCount(Item &item, int packedCharges);

/** @brief The local hero's running reload as saved: active, ticks done, the gun's seed and item index. */
struct FalloutReloadState {
	bool active = false;
	uint16_t elapsed = 0;
	uint32_t seed = 0;
	int16_t itemIndex = -1;
};
FalloutReloadState FalloutReloadToSave();
/** @brief After loading: resumes a saved reload if that gun is in hand and still empty; also forgets any other state. */
void FalloutReloadFromSave(Player &player, const FalloutReloadState &state);

/** @brief The test kit (FALLOUT_TEST_KIT): a full reserve. */
void FalloutAmmoFill(Player &player);

/** @brief Autotest: the ammunition acts as without the mod (no load, no save, no use), the rest of the mod stays. */
void FalloutSimulateAmmoModOff(bool off);

/** @brief Autotest: every loot roll drops both packs (true) or follows the table (false). */
void FalloutForceAmmoDrops(bool force);

/** @brief Autotest counters: out-of-ammo events, reloads completed, reloads interrupted. */
int FalloutOutOfAmmoCount();
int FalloutReloadsCompleted();
int FalloutReloadsInterrupted();

/** @brief The save's ammo member could not be read (with the mod): nothing goes into or out of the reserve. */
bool FalloutAmmoLocked();

/** @brief The reserve warns (yellow) at or below this many rounds. */
int FalloutAmmoLow();

/** @brief Fallout's "Ammo:" label. */
std::string_view FalloutAmmoLabel();

/** @brief Whether the local hero's reload in progress is for this gun. */
bool FalloutReloadingGun(const Item &gun);

/**
 * @brief Pouches and belts (plan 5.5, ammo.tsv kind pouch): the tier an item raises the reserve's capacity to, 0 for
 * other items. Never carried: picked up (FalloutPickUpAmmo), bought (FalloutStorePlaceAmmo) or found in the backpack a
 * better one raises Player::falloutAmmoTier and is gone; a worse one is refused ("You already carry more ammo than
 * that.") and stays where it lies.
 */
int FalloutPouchTier(const Item &item);

/** Resolve a legacy pouch before closing the stash, even between ticks. */
void FalloutShedHeldPouch(Player &player);
/** @brief Stores: a pouch the hero cannot put on (no better, or the ammo locked) tells why. @return Whether it did. */
bool FalloutPouchRefused(const Item &item);

/** @brief The reserve capacity of a tier (ammorules.tsv capacity). */
int FalloutAmmoCapacityAt(int tier);

/** @brief The name of the pouch of a tier ("Ammo" at the base tier). */
std::string FalloutPouchName(int tier);

/** @brief Item index of the pouch of a tier, or -1. */
int FalloutPouchIndex(int tier);

/** @brief SpawnSmith: Slug now and then offers the pouch one tier above the hero's: its item index and price. */
std::optional<std::pair<int, int>> FalloutSmithPouch(const Player &player);

/** @brief Autotest: Slug always offers the next pouch (true) or by chance (false); forced drops also drop pouches. */
void FalloutForcePouchOffer(bool force);

/** @brief Autotest: no free spot for a pouch to drop. */
void FalloutForceNoPouchSpot(bool force);

/** @brief FALLOUT_AUTOTEST_AMMO is set. */
bool FalloutAmmoAutotestActive();

/** @brief One tick of the ammunition autotest (from tick 16 of FALLOUT_AUTOTEST). */
void FalloutAutotestAmmo(Player &player, int tick);

} // namespace devilution
