/**
 * @file fallout_gear.hpp
 *
 * Fallout 2 mod: gear and skills in place of Diablo's spells (data: tools/fallout/gear.py).
 *
 * Scrolls are grenades, chems and devices (belt, hotkeys and stock work as for scrolls), spell books are Fallout's skill
 * books, staffs carry no spells. Spell ids stay Diablo's; what each stands for is listed in gear.py (SPELLS, SKILLS).
 * Effects that last (chems, Stealth Boy, motion sensor) belong to the local hero, count down once per game tick and end
 * with the level; they are not saved. With the mod off every function here leaves Diablo's rules alone.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/point.hpp"
#include "sound_effect_enums.h"
#include "tables/misdat.h"
#include "tables/spelldat.h"
#include "utils/fixed_point.hpp"

namespace devilution {

struct Item;
struct ItemData;
struct Monster;
struct Player;

/** The five skills, by the spell id that carries each (its level is the spell level in the save). */
constexpr SpellID FalloutFirstAid = SpellID::Lightning;
constexpr SpellID FalloutSmallGuns = SpellID::BoneSpirit;
constexpr SpellID FalloutRepair = SpellID::ItemRepair;
constexpr SpellID FalloutOutdoorsman = SpellID::TrapDisarm;
constexpr SpellID FalloutScience = SpellID::StaffRecharge;

/** @brief Whether gear and skills replace spells (the Fallout mod is on). */
bool FalloutGearActive();

/** @brief The level of a skill with the bonus of worn items, 0 when the hero has not learned it (Repair can always be used). */
int FalloutSkillLevel(const Player &player, SpellID skill);

/** @brief How far books and shrines raise a skill (Diablo's 15 without the mod). */
uint8_t FalloutMaxSkillLevel();
/** The highest level a skill reaches with gear bonuses (FalloutSkillLevel). */
int FalloutMaxSkillLevelWithGear();

/** @brief The skill that a book or shrine of one of Diablo's spells teaches; the id itself with the mod off. */
SpellID FalloutSkillFor(SpellID spell);

/** @brief The skill shown in this row of the Pip-Boy's page, SpellID::Invalid if none. */
SpellID FalloutSkillOnPage(size_t page, size_t entry);

/** @brief What the skill does at the hero's level, or where to learn it, for the Pip-Boy. */
std::string FalloutSkillText(const Player &player, SpellID skill);

/** @brief Whether the list of spells offers this entry: no passive skills, and Repair only once. */
bool FalloutListsSpell(SpellID spell, SpellType type);

/** @brief Whether a skill can be used now; otherwise tells the local hero why not. */
bool FalloutSkillReady(const Player &player, SpellID spell, SpellType type);

/** @brief Cursor graphic of the gear tables (FALLOUT_10 and up, the memory modules), or nothing. */
std::optional<uint8_t> FalloutCursorGraphic(std::string_view name);

/** @brief Inventory picture -> name of its drop animation, for items whose picture is the mod's. */
const std::vector<std::pair<uint8_t, std::string>> &FalloutGroundPictures();

/** @brief Drop animation -> the one whose sounds it makes, where the mod shows something else than Diablo's bottle or armor. */
const std::vector<std::pair<std::string, std::string>> &FalloutGroundSounds();

/** @brief Names a skill book after its skill and gives it its picture. */
void FalloutNameBook(Item &item);

/** @brief Brings an item from a save up to the tables: gear keeps its place in Diablo's item list but changed what it is. */
void FalloutRefreshItem(Item &item);

/** @brief One line on what a piece of gear does, empty for other items. */
bool FalloutThrowable(SpellID spell);
int FalloutThrowCount(const Player &player, SpellID spell);
struct FalloutAccessory {
	int vitality = 0;
	int armor = 0;
};
FalloutAccessory FalloutAccessoryBonus(const Item &item);
std::string FalloutAccessoryText(const Item &item);
Fixed26_6 FalloutArmoredHit(const Player &player, Fixed26_6 damage);

std::string FalloutGearText(const Item &item);

/** @brief Whether the book teaches nothing more; tells the local hero. */
bool FalloutBookUseless(const Player &player, const Item &item);

/** @brief Whether Adria (or Pepin) sells such an item, or nothing to leave it to Diablo's rules. */
std::optional<bool> FalloutVendorSells(const ItemData &item, bool healer);

/**
 * @brief Uses a chem, drink, device or skill (by the missile its spell "casts") on the hero himself.
 * @return false when it has no effect now; nothing is used up then, and the local hero is told why.
 */
bool FalloutUse(Player &player, MissileID kind, int abilityLevel = 1);

/** @brief The Murky Basin shares the sensor timer but has no battery or power switch. */
void FalloutBasinSight(Player &player);

struct FalloutBlast {
	int minDamage;
	int maxDamage;
	int radius; // Tiles around the one it lands on.
	MissileGraphicID graphic;
	std::string_view sound;
	bool machinesOnly;
};

/** @brief What a thrown missile does where it lands, nothing for other missiles. The Molotov cocktail's damage is that of its fire, per tick in 1/64 points. */
std::optional<FalloutBlast> FalloutBlastOf(MissileID missile, const Player &player);

/** @brief Whether the hero carries anything to identify (always without the mod); tells him if not. */
bool FalloutCanIdentify(Player &player);

/** @brief Damage range of a turret's shot and the ticks it stands. */
struct FalloutTurret {
	int minDamage;
	int maxDamage;
	int ticks;
};
FalloutTurret FalloutTurretOf(const Player &player);

/** @brief The golem level of the robot the hero switches on. */
uint8_t FalloutRobotLevel(const Player &player);

/** @brief Missiles of the hero that need no roll to hit: what stands in a blast or in fire is hurt. */
bool FalloutAlwaysHits(MissileID missile);

/** @brief Whether the monster is a machine (txtdata/fallout/robots.tsv): pulse grenades harm and stun only these. */
bool FalloutIsMachine(const Monster &monster);

/** @brief Plays one of the gear sounds (txtdata/fallout/gearsounds.tsv) at a place. */
void FalloutGearSound(std::string_view name, Point position);

/** @brief The Stealth Boy hides the hero: monsters that have not seen him do not notice him, the others lose him. */
bool FalloutHeroHidden(const Player &player);

/** @brief Attacking gives the hidden hero away. */
void FalloutReveal(const Player &player);

/** @brief Buffout and its aftermath, on top of items' bonuses. */
void FalloutBoostStats(const Player &player, int &strength, int &dexterity, int &vitality);

/** @brief Points on the chance to hit: the skill Small Guns (guns only), less the aftermath of chems. */
int FalloutAimBonus(const Player &player, bool gun);

/** @brief Attack frames skipped on Jet. */
int FalloutFasterFrames(const Player &player);
int FalloutWalkFramesSkipped(const Player &player);

/** @brief Radiation resistance from Rad-X and the skill Outdoorsman, in percent. */
int FalloutGearResist(const Player &player);

/** @brief Psycho halves the damage the hero takes. */
Fixed26_6 FalloutTakenDamage(Player &player, Fixed26_6 damage);

/** @brief Whether the end of a chem is being reckoned: the life it lent may go, but at least one point stays. */
bool FalloutSparesHero(const Player &player);

/** @brief Ends all lasting effects (a new level, a loaded game). */
void FalloutEndEffects();

/** @brief A shrine's gift: a Frag Grenade, into the belt, the inventory or onto the floor. */
void FalloutShrineGift(Player &player);

/** @brief Counts the lasting effects and cooldowns down, once per game tick. */
void FalloutGearTick();

} // namespace devilution
