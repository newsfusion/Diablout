/**
 * @file fallout_rads.cpp
 *
 * Fallout 2 mod: radiation in place of mana (see fallout_rads.hpp). Numbers and messages of the radioactive monsters and
 * barrels come from txtdata/fallout/radiation.tsv and radmessages.tsv (tools/fallout/rads.py).
 */
#include "fallout_rads.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "effects.h"
#include "engine/backbuffer_state.hpp"
#include "fallout_interiors.hpp"
#include "items.h"
#include "levels/gendung.h"
#include "monster.h"
#include "player.h"
#include "utils/is_of.hpp"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"

namespace devilution {

namespace {

constexpr int RadsPerMana = 5;
constexpr int NukaColaRads = 150;
constexpr int RadAwayRads = 500;
constexpr int MagicWithoutResist = 10; // The Warrior's Magic at the start.
constexpr int MagicPerResist = 3;      // Points of Magic per percent.
constexpr int ManaPerResist = 2;       // Points of an item's mana bonus per percent.
constexpr int MaxResist = 75;
constexpr int MinResist = -50; // Cursed gear.
constexpr int TicksPerSecond = 20;
constexpr int SecondsToDie = 40; // From full life, once fully irradiated.
constexpr int ReminderSeconds = 15;
constexpr int GearRadsPerSecond = 2;
constexpr int LargeDose = 100;
constexpr uint32_t LargeDoseMessageMs = 15000; // Not again within this time.
// Radiation sickness, the levels of Fallout's own messages.
constexpr int WeakHealingRads = 300;
constexpr int WeakHealingPercent = 75;
constexpr int BadAimRads = 600;
constexpr int BadAimPoints = 20;
constexpr int LessLifeRads = 900;
constexpr int LessLifePart = 4; // One of this many parts of the maximum is gone.
constexpr int MaxBarrelRads = 300;             // From all barrels of one chain reaction.

// Keys of radmessages.tsv that are no radiation level.
constexpr int MessageLargeDose = 0;
constexpr int MessageDeath = FalloutMaxRads + 1;

struct RadSource {
	int hit = 0;     // Rads per melee hit; for a barrel: standing next to it.
	int aura = 0;    // Rads per second within range; for a barrel: standing within range, once.
	int range = 0;   // Tiles.
	int effect = -1; // The Geiger counter's row in the mod's effects.tsv.
};

int PendingBarrelRads = 0;
int PendingBarrelEffect = -1;

constexpr std::string_view BarrelSource = "barrel";

const std::unordered_map<std::string, RadSource> &RadSources()
{
	static std::unordered_map<std::string, RadSource> Sources;
	static bool Loaded = false;
	if (Loaded)
		return Sources;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\radiation.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogError("Fallout radiation: no {}, nothing is radioactive (rerun tools/fallout/convert.py)", Filename);
		return Sources;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string name;
		RadSource source;
		reader.readString("source", name);
		reader.readInt("hit", source.hit);
		reader.readInt("aura", source.aura);
		reader.readInt("range", source.range);
		reader.readInt("effect", source.effect);
		// Another effects.tsv may have won (see GunStyles): then there is no Geiger counter.
		if (source.effect <= static_cast<int>(SfxID::LAST) || static_cast<size_t>(source.effect) >= GetSfxCount())
			source.effect = -1;
		Sources[name] = source;
	}
	return Sources;
}

const RadSource *FindSource(std::string_view name)
{
	const auto &sources = RadSources();
	const auto found = sources.find(std::string(name));
	return found != sources.end() ? &found->second : nullptr;
}

/** Radiation level (or one of the keys above) -> message. */
const std::vector<std::pair<int, std::string>> &RadMessages()
{
	static std::vector<std::pair<int, std::string>> Messages;
	static bool Loaded = false;
	if (Loaded)
		return Messages;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\radmessages.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile)
		return Messages;
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		auto &[key, text] = Messages.emplace_back();
		reader.readInt("rads", key);
		reader.readString("text", text);
	}
	return Messages;
}

/** Name of a base armor -> radiation resistance in percent. */
const std::unordered_map<std::string, int> &ArmorResists()
{
	static std::unordered_map<std::string, int> Resists;
	static bool Loaded = false;
	if (Loaded)
		return Resists;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\armors.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogError("Fallout radiation: no {}, no armor protects (rerun tools/fallout/convert.py)", Filename);
		return Resists;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string name;
		int resist = 0;
		reader.readString("armor", name);
		reader.readInt("resist", resist);
		Resists[name] = resist;
	}
	return Resists;
}

int WornArmorResist(const Player &player)
{
	const Item &armor = player.InvBody[INVLOC_CHEST];
	return !armor.isEmpty() && armor._iStatFlag ? FalloutArmorResist(armor) : 0;
}

void ShowMessage(int key)
{
	for (const auto &[level, text] : RadMessages()) {
		if (level == key)
			InitDiabloMsg(text);
	}
}

/** Sets the radiation. The mana fields always hold the same: items change the resistance, not the maximum. */
void SetRads(Player &player, Fixed26_6 rads)
{
	const Fixed26_6 max = Fixed26_6::fromInt(FalloutMaxRads);
	player._pMaxMana = max;
	player._pMaxManaBase = max;
	player._pMana = std::clamp(max - rads, Fixed26_6::fromInt(0), max);
	player._pManaBase = player._pMana;
	FalloutLimitLife(player);
	if (&player == MyPlayer)
		RedrawComponent(PanelDrawComponent::Mana);
}

Fixed26_6 AfterResist(const Player &player, Fixed26_6 rads)
{
	return Fixed26_6::fromRaw(rads.raw() * (100 - player.radResist) / 100);
}

/** A dose from outside: stronger on higher difficulties, weakened by the resistance, with the Geiger counter's clicks. */
void Irradiate(Player &player, int rads, int effect)
{
	if (rads <= 0 || player.hasNoLife())
		return;
	FalloutAddRads(player, AfterResist(player, Fixed26_6::fromInt(rads)) * (2 + static_cast<int>(sgGameInitInfo.nDifficulty)) / 2, true);
	if (effect >= 0 && !effect_is_playing(static_cast<SfxID>(effect)))
		PlaySFX(static_cast<SfxID>(effect));
}

/** Only the nearest source counts. A broad river or pile of drums gives one dose. */
void IrradiateNearWaste(Player &player)
{
	if (leveltype != DTYPE_CAVES || setlevel || currlevel < 9 || currlevel > 12)
		return;
	const int distance = FalloutWasteDistance(player.position.tile);
	if (distance > 2)
		return;
	const int dose = (currlevel - 8) * (distance == 2 ? 2 : 4);
	const RadSource *source = FindSource(BarrelSource);
	Irradiate(player, dose, source != nullptr ? source->effect : -1);
}

/** Rads per second from the strongest glowing monster in range that no wall shields (a pack does not add up: it would kill in seconds). */
int AuraRads(const Player &player, int &effect)
{
	int strongest = 0;
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		const Monster &monster = Monsters[ActiveMonsters[i]];
		if (monster.hasNoLife() || monster.mode == MonsterMode::Death)
			continue;
		const int distance = monster.position.tile.WalkingDistance(player.position.tile);
		constexpr int FarthestAura = 5; // Saves the lookup for the rest of the level.
		if (distance > FarthestAura)
			continue;
		const RadSource *source = FindSource(monster.data().spritePath());
		if (source == nullptr || source->aura <= 0 || distance > source->range)
			continue;
		if (!LineClearMissile(monster.position.tile, player.position.tile))
			continue;
		if (source->aura > strongest) {
			strongest = source->aura;
			effect = source->effect;
		}
	}
	return strongest;
}

} // namespace

int FalloutRads(const Player &player)
{
	return std::clamp(FalloutMaxRads - player._pMana.whole(), 0, FalloutMaxRads);
}

void FalloutAddRads(Player &player, Fixed26_6 rads, bool fromOutside)
{
	const int before = FalloutRads(player);
	SetRads(player, Fixed26_6::fromInt(FalloutMaxRads) - player._pMana + rads);
	if (&player != MyPlayer || player.hasNoLife())
		return;
	const int after = FalloutRads(player);
	int key = fromOutside && rads >= LargeDose ? MessageLargeDose : -1;
	for (const auto &[level, text] : RadMessages()) {
		if (level > before && level <= after)
			key = std::max(key, level);
	}
	if (key == MessageLargeDose) {
		static uint32_t ShownAt = 0;
		const uint32_t now = SDL_GetTicks();
		if (ShownAt != 0 && now - ShownAt < LargeDoseMessageMs)
			return;
		ShownAt = now;
	}
	if (key >= 0)
		ShowMessage(key);
}

int FalloutResistFromMana(int mana)
{
	return (mana + (mana > 0 ? 1 : mana < 0 ? -1 : 0)) / ManaPerResist; // Rounded up: no bonus is worth 0%.
}

bool FalloutCalcRads(Player &player, Fixed26_6 itemMana)
{
	if (!FalloutRadsActive()) {
		// No Diablo hero has exactly the mod's maximum: do not leave him a thousand mana.
		if (player._pMaxManaBase == FalloutMaxRads) {
			player._pMaxManaBase = player.calculateBaseMana();
			player._pManaBase = player._pMaxManaBase;
		}
		return false;
	}
	player.radResist = std::clamp((player._pMagic - MagicWithoutResist) / MagicPerResist + FalloutResistFromMana(itemMana.whole()) + WornArmorResist(player) + FalloutGearResist(player), MinResist, MaxResist);
	// Diablo's "user loses all mana" gear (of corruption) is contaminated instead; it does not keep the hero from casting.
	player.radGear = HasAnyOf(player._pIFlags, ItemSpecialEffect::NoMana);
	player._pIFlags &= ~ItemSpecialEffect::NoMana;
	const Fixed26_6 max = Fixed26_6::fromInt(FalloutMaxRads);
	const bool hasRads = player._pMaxManaBase == max;
	SetRads(player, hasRads ? max - player._pManaBase : Fixed26_6::fromInt(0));
	return true;
}

void FalloutLimitLife(Player &player)
{
	if (!FalloutRadsActive())
		return;
	const Fixed26_6 whole = player._pMaxHP + player.radLifeLoss;
	const Fixed26_6 loss = FalloutRads(player) >= LessLifeRads ? whole / LessLifePart : Fixed26_6::fromInt(0);
	if (loss == 0 && player.radLifeLoss == 0)
		return;
	if (loss != player.radLifeLoss && &player == MyPlayer)
		RedrawComponent(PanelDrawComponent::Health);
	player.radLifeLoss = loss;
	player._pMaxHP = whole - loss;
	if (player.hasNoLife())
		return;
	// Life and base life must go down together, or the next CalcPlrInv would give back what damage took. Also when the
	// maximum comes back: a healing item may just have filled the base life past the reduced maximum.
	player._pHitPoints = std::min(player._pHitPoints, player._pMaxHP);
	player._pHPBase = player._pHitPoints - (whole - player._pMaxHPBase);
}

int FalloutAimPenalty(const Player &player)
{
	return FalloutRadsActive() && FalloutRads(player) >= BadAimRads ? BadAimPoints : 0;
}

Fixed26_6 FalloutHealing(const Player &player, Fixed26_6 life)
{
	if (!FalloutRadsActive() || FalloutRads(player) < WeakHealingRads)
		return life;
	return Fixed26_6::fromRaw(life.raw() * WeakHealingPercent / 100);
}

int FalloutArmorResist(const Item &item)
{
	if (!FalloutRadsActive() || item._iClass != ICLASS_ARMOR || item.IDidx < 0 || static_cast<size_t>(item.IDidx) >= AllItemsList.size())
		return 0;
	const auto &resists = ArmorResists();
	const auto found = resists.find(AllItemsList[item.IDidx].iName);
	return found != resists.end() ? found->second : 0;
}

std::string FalloutArmorText(const Item &item)
{
	const int resist = FalloutArmorResist(item);
	return resist != 0 ? StrCat("  Rad: ", resist, "%") : std::string {};
}

Fixed26_6 FalloutRadsFromMana(Fixed26_6 mana)
{
	return mana * RadsPerMana;
}

Fixed26_6 FalloutRadsForMana(const Player &player, Fixed26_6 mana)
{
	return AfterResist(player, FalloutRadsFromMana(mana));
}

Fixed26_6 FalloutManaLeft(const Player &player)
{
	return Fixed26_6::fromRaw(player._pMana.raw() / RadsPerMana * 100 / (100 - player.radResist));
}

bool FalloutDrinkAgainstRads(Player &player, bool full)
{
	if (!FalloutRadsActive())
		return false;
	FalloutAddRads(player, Fixed26_6::fromInt(full ? -RadAwayRads : -NukaColaRads));
	return true;
}

bool FalloutDecontaminate(Player &player)
{
	if (!FalloutRadsActive() || player._pMana == player._pMaxMana)
		return false;
	SetRads(player, Fixed26_6::fromInt(0));
	return true;
}

void FalloutMonsterHitRads(const Monster &monster, Player &player)
{
	if (&player != MyPlayer || !FalloutRadsActive())
		return;
	if (const RadSource *source = FindSource(monster.data().spritePath()); source != nullptr)
		Irradiate(player, source->hit, source->effect);
}

void FalloutBarrelRads(Point barrel)
{
	if (MyPlayer == nullptr || !FalloutRadsActive() || !MyPlayer->isOnActiveLevel())
		return;
	const RadSource *source = FindSource(BarrelSource);
	if (source == nullptr)
		return;
	const Player &player = *MyPlayer;
	const int distance = barrel.WalkingDistance(player.position.tile);
	int dose = 0;
	if (distance <= 1)
		dose = source->hit;
	else if (distance <= source->range && LineClearMissile(barrel, player.position.tile))
		dose = source->aura;
	PendingBarrelRads = std::min(PendingBarrelRads + dose, MaxBarrelRads);
	PendingBarrelEffect = source->effect;
}

void FalloutRadsTick()
{
	const int barrelRads = std::exchange(PendingBarrelRads, 0);
	if (MyPlayer == nullptr || !FalloutRadsActive())
		return;
	Player &player = *MyPlayer;
	if (!player.plractive || player.hasNoLife() || player._pInvincible || player._pLvlChanging || IsAnyOf(player._pmode, PM_DEATH, PM_NEWLVL, PM_QUIT))
		return;

	FalloutLimitLife(player);
	Irradiate(player, barrelRads, PendingBarrelEffect);

	static int Tick = 0;
	Tick++;
	if (Tick % TicksPerSecond == 0) {
		if (leveltype != DTYPE_TOWN) {
			int effect = -1;
			const int aura = AuraRads(player, effect);
			Irradiate(player, aura, effect);
			IrradiateNearWaste(player);
		}
		if (player.radGear)
			Irradiate(player, GearRadsPerSecond, -1);
	}

	if (!player.hasNoMana())
		return;
	// Fully irradiated: life runs out until RadAway, Nuka-Cola or Pepin. In town it stops at the last point, nobody dies there.
	if (Tick % (ReminderSeconds * TicksPerSecond) == 0)
		ShowMessage(FalloutMaxRads);
	const Fixed26_6 loss = Fixed26_6::fromRaw(std::max(player._pMaxHP.raw() / (SecondsToDie * TicksPerSecond), 1));
	if (leveltype == DTYPE_TOWN && player._pHitPoints <= Fixed26_6::fromInt(1) + loss)
		return;
	// Not through ApplyPlrDamage: no shield, armor or damage number takes part in it.
	player._pHitPoints -= loss;
	player._pHPBase -= loss;
	RedrawComponent(PanelDrawComponent::Health);
	if (player.hasNoLife()) {
		SyncPlrKill(player, DeathReason::MonsterOrTrap);
		ClrDiabloMsg();
		ShowMessage(MessageDeath);
	}
}

} // namespace devilution
