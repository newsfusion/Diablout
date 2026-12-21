/**
 * @file loadsave.h
 *
 * Interface of save game functionality.
 */
#pragma once

#include <cstdint>
#include <expected>

#include "pfile.h"
#include "player.h"
#include "utils/attributes.h"

namespace devilution {

extern DVL_API_FOR_TEST bool gbIsHellfireSaveGame;
extern DVL_API_FOR_TEST uint8_t giNumberOfLevels;

void RemoveInvalidItem(Item &pItem);
_item_indexes RemapItemIdxFromDiablo(_item_indexes i);
_item_indexes RemapItemIdxToDiablo(_item_indexes i);
_item_indexes RemapItemIdxFromSpawn(_item_indexes i);
_item_indexes RemapItemIdxToSpawn(_item_indexes i);
bool IsHeaderValid(uint32_t magicNumber);
void LoadHotkeys();
/** Fallout mod: versioned skills, timers, shield, robot and hotkeys. */
void SaveFalloutSkills(SaveWriter &saveWriter, const Player &player);
void LoadFalloutSkills(Player &player, uint32_t saveNum);
void FalloutNewHeroSkills(uint32_t saveNum);
bool FalloutSkillsUnreadable();
void FalloutAutotestWriteSkills(SaveWriter &saveWriter);
void LoadHeroItems(Player &player);
void LoadHeroItems(Player &player, uint32_t saveNum);
/**
 * @brief Remove invalid inventory items from the inventory grid
 * @param player The player to remove invalid items from
 */
void RemoveEmptyInventory(Player &player);

/**
 * @brief Load game state
 * @param firstflag Can be set to false if we are simply reloading the current game
 */
std::expected<void, std::string> LoadGame(bool firstflag);
void SaveHotkeys(SaveWriter &saveWriter, const Player &player);
void SaveHeroItems(SaveWriter &saveWriter, Player &player);
/** Fallout hero model, versioned separately from the Warrior class and equipment. */
void FalloutNewHeroModel(uint32_t saveNum);
void SaveFalloutHeroModel(SaveWriter &saveWriter, const Player &player, uint32_t saveNum);
void LoadFalloutHeroModel(Player &player, uint32_t saveNum);

/** @brief Fallout mod: the weapon set not in hand and which set is, archive member "falloutWeapons" (fallout_weapons.hpp). */
void SaveFalloutWeaponSets(SaveWriter &saveWriter, const Player &player);
/**
 * @brief Fallout mod: reads "falloutWeapons" of a save slot; empties the spare set and forgets a waiting swap first,
 * reads nothing without the mod. A member it cannot read is left in the archive (SaveFalloutWeaponSets skips it).
 */
void LoadFalloutWeaponSets(Player &player, uint32_t saveNum);
/** @brief Fallout mod: a new hero in this slot (its old unreadable member is gone with the archive). */
void FalloutNewHeroWeaponSets(uint32_t saveNum);
/** @brief Fallout mod: whether the slot's "falloutWeapons" could not be read (then swapping is off for that hero). */
bool FalloutWeaponSetsUnreadable(uint32_t saveNum);
/** @brief Autotest: writes an unreadable "falloutWeapons" member: 0 version 9, 1 cut short, 2 not decodable, 3 an unknown item. */
void FalloutAutotestWriteWeaponSets(SaveWriter &saveWriter, int kind, const Player &player);
/** @brief Autotest: checksum and size of a slot's "falloutWeapons" member (size 0: none). */
uint32_t FalloutAutotestWeaponSetsChecksum(uint32_t saveNum, size_t &size);
/** @brief Fallout mod: the reserve of rounds, its capacity tier and a running reload, archive member "falloutAmmo" (fallout_ammo.hpp). */
void SaveFalloutAmmo(SaveWriter &saveWriter, const Player &player);
/**
 * @brief Fallout mod: reads "falloutAmmo" of a save slot (missing: the start reserve) and resumes a saved reload;
 * reads nothing without the mod. A member it cannot read is left in the archive (SaveFalloutAmmo skips it).
 */
void LoadFalloutAmmo(Player &player, uint32_t saveNum);
/** @brief Fallout mod: a new hero in this slot. */
void FalloutNewHeroAmmo(uint32_t saveNum);
/** @brief Fallout mod: the current save slot's "falloutAmmo" could not be read: the reserve is locked (no reload, no pickup). */
bool FalloutAmmoUnreadable();
/** @brief Autotest: writes a "falloutAmmo" this build must not read (0 later version, 1 cut short, 2 bad tier, 3 bad reload flag). */
void FalloutAutotestWriteAmmo(SaveWriter &saveWriter, int kind);
/** @brief Autotest: a checksum of the stored "falloutAmmo" bytes (0 when missing). */
uint32_t FalloutAutotestAmmoChecksum(uint32_t saveNum);
/** @brief Autotest: whether a slot's save has the member "falloutAmmo". */
bool FalloutAutotestHasAmmoMember(uint32_t saveNum);
void SaveGameData(SaveWriter &saveWriter);
void SaveGame();
void SaveLevel(SaveWriter &saveWriter);
std::expected<void, std::string> LoadLevel();
std::expected<void, std::string> ConvertLevels(SaveWriter &saveWriter);
void LoadStash();
void SaveStash(SaveWriter &stashWriter);

} // namespace devilution
