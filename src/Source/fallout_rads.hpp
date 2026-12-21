/**
 * @file fallout_rads.hpp
 *
 * Fallout 2 mod: there is no mana, the hero collects radiation instead (0 to 1000 rads, Fallout's scale).
 *
 * Diablo's mana fields carry it, so saves, network and panels keep working: _pMaxMana is always 1000 and _pMana is
 * what the hero can still take (1000 - rads). "No mana left" therefore means fully irradiated. Everything Diablo
 * counts in mana (spell costs, affixes, the mana shield) is worth RadsPerMana rads per point, less the hero's
 * radiation resistance. With the mod off all functions leave Diablo's rules alone (FalloutRadsActive is false).
 */
#pragma once

#include <string>

#include "engine/point.hpp"
#include "utils/fixed_point.hpp"

namespace devilution {

struct Item;
struct Monster;
struct Player;

constexpr int FalloutMaxRads = 1000;

/** @brief Whether radiation replaces mana (the Fallout mod is on). */
bool FalloutRadsActive();

/** @brief The hero's radiation, 0 to FalloutMaxRads. */
int FalloutRads(const Player &player);

/**
 * @brief Adds (or with a negative value removes) radiation as it is, without resistance. Tells the local hero when a
 * new stage of radiation sickness begins, with fromOutside also when the dose is large (the cost of spells he knows).
 */
void FalloutAddRads(Player &player, Fixed26_6 rads, bool fromOutside = false);

/** @brief Radiation resistance an item's mana bonus is worth, in percent. */
int FalloutResistFromMana(int mana);

/**
 * @brief Works out the hero's radiation resistance from his Magic and his items' mana, and sets up the mana fields
 * (a hero from before the mod's radiation, or a new one, starts clean). Called by CalcPlrLifeMana in place of Diablo's mana.
 * @return false with the mod off: Diablo's mana applies (a hero from the mod gets his own maximum back).
 */
bool FalloutCalcRads(Player &player, Fixed26_6 itemMana);

/**
 * @brief Radiation sickness, stage 3 (from 900 rads): a quarter of the maximum life is gone until the radiation drops.
 * _pMaxHP holds the reduced maximum, player.radLifeLoss the rest; the base values stay Diablo's. Runs whenever the
 * radiation or the maximum changes and once per tick, as Diablo's code writes life and mana fields directly.
 */
void FalloutLimitLife(Player &player);

/** @brief Radiation sickness, stage 2 (from 600 rads): points taken off the chance to hit with guns and blows. */
int FalloutAimPenalty(const Player &player);

/** @brief Radiation sickness, stage 1 (from 300 rads): what a healing item restores is less. */
Fixed26_6 FalloutHealing(const Player &player, Fixed26_6 life);

/** @brief Radiation resistance of an armor in percent (txtdata/fallout/armors.tsv). */
int FalloutArmorResist(const Item &item);

/** @brief The same for the line of the item's description, empty without resistance. */
std::string FalloutArmorText(const Item &item);

/** @brief What `mana` points of mana are worth in rads (restoring them takes that much radiation away). */
Fixed26_6 FalloutRadsFromMana(Fixed26_6 mana);

/** @brief The rads that using `mana` points of mana costs the hero, after resistance (spells, mana shield). */
Fixed26_6 FalloutRadsForMana(const Player &player, Fixed26_6 mana);

/** @brief The mana points the hero can still use before he is fully irradiated (the mana shield's reserve). */
Fixed26_6 FalloutManaLeft(const Player &player);

/** @brief Nuka-Cola (partial) and RadAway (full) in place of a mana potion. @return false with the mod off. */
bool FalloutDrinkAgainstRads(Player &player, bool full);

/** @brief Pepin washes the radiation off when he heals the hero. @return true if there was any. */
bool FalloutDecontaminate(Player &player);

/** @brief A melee hit on the local hero by a radioactive monster (txtdata/fallout/radiation.tsv). */
void FalloutMonsterHitRads(const Monster &monster, Player &player);

/** @brief An exploding barrel irradiates the local hero, less strongly two tiles away. Barrels of one tick (a chain) share a limit; the dose comes with the next FalloutRadsTick. */
void FalloutBarrelRads(Point barrel);

/** @brief Once per game tick: glowing monsters and contaminated gear nearby, and the loss of life while fully irradiated. */
void FalloutRadsTick();

} // namespace devilution
