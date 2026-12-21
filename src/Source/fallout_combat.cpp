/**
 * @file fallout_combat.cpp
 *
 * Fallout 2 mod: critical hits and special deaths (see fallout_combat.hpp).
 */
#include "fallout_kick.hpp"
#include "fallout_combat.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <unordered_map>

#include <SDL.h>

#include "data/file.hpp"
#include "data/iterators.hpp"
#include "engine/load_cl2.hpp"
#include "engine/random.hpp"
#include "engine/sound.h"
#include "engine/sound_position.hpp"
#include "dead.h"
#include "fallout_gear.hpp"
#include "fallout_mod.hpp"
#include "headless_mode.hpp"
#include "levels/dun_tile_data.hpp"
#include "levels/gendung.h"
#include "missiles.h"
#include "monster.h"
#include "msg.h"
#include "options.h"
#include "player.h"
#include "tables/misdat.h"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"

namespace devilution {

namespace {

constexpr int CriticalBase = 5;          // Percent.
constexpr int CriticalDexterityStart = 20; // The Warrior's start value (K3).
constexpr int CriticalDexterityStep = 4;   // One point per 4 dexterity above it.
constexpr int CriticalMaximum = 30;
constexpr uint32_t MessageMs = 3000;

// Missile::var6/var7 of a player's arrow (no arrow uses them, see AddArrow/ProcessArrow/AddElementalArrow).
// var6: low byte = damage type + 1, high byte = elemental arrow physical damage percent (0 = full).
// Ordinary arrows store that percentage in var2. Elemental arrows need var1/var2 for light coordinates.
// var7: 1 = critical hit.
// var3: the hands' damage range when fired, minimum + maximum * 65536; var4: the hero's damage bonus in percent; var5:
// bit 0 = these are noted (0: a bullet of an older save, damage from the hands at impact as in Diablo), bit 1 = triple
// damage to demons, the rest (var5 >> 2) the damage added after the percentage (item bonus plus the class's share of
// the strength bonus). MonsterMHit rolls and adds them as Diablo does. So a bullet in flight keeps the gun's damage
// when the hero swaps weapon sets (W) before it lands; hit chance, knockback and the element still come from the hands.
constexpr std::string_view DamageTypes[] = { "normal", "laser", "fire", "plasma", "electrical", "emp", "explosion" };

std::string Message;
uint32_t MessageSince = 0;

FalloutDeathKind CurrentCause = FalloutDeathKind::Regular;

bool IsShot(const Missile &missile)
{
	return missile._micaster == TARGET_MONSTERS && IsAnyOf(missile._mitype, MissileID::Arrow, MissileID::FireArrow, MissileID::LightningArrow);
}

struct DeathArt {
	std::string file; // Without extension: monsters\<asset>_<code>.
	int frames = 0;
	uint16_t width = 0; // Frame width, grown past the regular death's so the art fits (monsters.py build_grown).
	int below = 0;      // Rows added below the feet: the frames are drawn that much lower.
	std::optional<OwnedClxSpriteListOrSheet> sprites;
	bool spritesTried = false;
	std::unique_ptr<TSnd> sound;
	bool soundTried = false;
};

struct DeathTable {
	std::vector<DeathArt> arts;
	std::unordered_map<std::string, std::array<int, FalloutDeathKindCount>> byAsset; // Index into arts per kind, -1: none.
};

std::unique_ptr<DeathTable> LoadedTable; // Read on first use with the mod on; dropped when the mods change.

DeathTable &Deaths()
{
	if (LoadedTable)
		return *LoadedTable;
	LoadedTable = std::make_unique<DeathTable>();
	DeathTable &Table = *LoadedTable;
	constexpr std::string_view Filename = "txtdata\\fallout\\deaths.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogInfo("Fallout deaths: no {}, every monster dies its regular death", Filename);
		return Table;
	}
	dataFile->skipHeaderOrDie(Filename);
	std::unordered_map<std::string, int> byFile;
	for (DataFileRecord record : *dataFile) {
		std::vector<std::string> fields;
		for (DataFileField field : record)
			fields.emplace_back(field.value());
		if (fields.size() < 6)
			continue;
		size_t kind = 0;
		while (kind < FalloutDeathKindCount && FalloutDeathKindName(static_cast<FalloutDeathKind>(kind)) != fields[1])
			kind++;
		if (kind == 0 || kind >= FalloutDeathKindCount) {
			LogError("Fallout deaths: unknown kind '{}'", fields[1]);
			continue;
		}
		if (std::atoi(fields[4].c_str()) >= 253) {
			// The outline of a monster under the mouse (clx_render.cpp) holds rows narrower than 253 pixels only.
			LogError("Fallout deaths: {} {} is {} pixels wide, too wide to outline", fields[0], fields[2], fields[4]);
			continue;
		}
		const std::string file = StrCat("monsters\\", fields[0], "_", fields[2]);
		auto [found, added] = byFile.try_emplace(file, static_cast<int>(Table.arts.size()));
		if (added) {
			DeathArt &art = Table.arts.emplace_back();
			art.file = file;
			art.frames = std::atoi(fields[3].c_str());
			art.width = static_cast<uint16_t>(std::clamp(std::atoi(fields[4].c_str()), 1, 1024));
			art.below = std::clamp(std::atoi(fields[5].c_str()), 0, 256);
		}
		auto [entry, fresh] = Table.byAsset.try_emplace(fields[0]);
		if (fresh)
			entry->second.fill(-1);
		entry->second[kind] = found->second;
	}
	LogInfo("Fallout deaths: {} files for {} monster assets", Table.arts.size(), Table.byAsset.size());
	return Table;
}

DeathArt *ArtFor(const CMonster &type, FalloutDeathKind kind)
{
	if (kind == FalloutDeathKind::Regular || !IsFalloutModActive())
		return nullptr;
	DeathTable &table = Deaths();
	const auto found = table.byAsset.find(type.data().spritePath());
	if (found == table.byAsset.end())
		return nullptr;
	const int index = found->second[static_cast<size_t>(kind)];
	return index >= 0 ? &table.arts[index] : nullptr;
}

/** The art's sprites, loaded on first use; none when missing or not fitting the regular death (frame count). */
std::optional<ClxSpriteListOrSheet> SpritesOf(DeathArt &art, const CMonster &type)
{
	if (HeadlessMode)
		return std::nullopt;
	const AnimStruct &regular = type.getAnimData(MonsterGraphic::Death);
	if (!art.spritesTried) {
		art.spritesTried = true;
		auto loaded = LoadCl2ListOrSheetWithStatus(art.file.c_str(), PointerOrValue<uint16_t> { art.width });
		if (!loaded) {
			LogError("Fallout deaths: {}: {}", art.file, loaded.error());
			return std::nullopt;
		}
		art.sprites.emplace(std::move(*loaded));
	}
	if (!art.sprites)
		return std::nullopt;
	const ClxSpriteListOrSheet sprites { *art.sprites };
	const ClxSpriteList first = sprites.isSheet() ? sprites.sheet()[0] : sprites.list();
	if (first.numSprites() != static_cast<uint32_t>(regular.frames))
		return std::nullopt; // Another frame count than the regular death: the corpse frame would not fit.
	return sprites;
}

ClxSpriteList ForDirection(ClxSpriteListOrSheet sprites, Direction direction)
{
	return sprites.isSheet() ? sprites.sheet()[static_cast<size_t>(direction)] : sprites.list();
}

TSnd *SoundOf(DeathArt &art)
{
	if (!art.soundTried) {
		art.soundTried = true;
		if (gbSndInited) {
			auto loaded = SoundFileLoadWithStatus(StrCat(art.file, ".wav").c_str());
			if (loaded)
				art.sound = std::move(*loaded);
			else
				LogError("Fallout deaths: {}.wav: {}", art.file, loaded.error());
		}
	}
	return art.sound.get();
}

std::array<FalloutDeathKind, MaxMonsters> MonsterKinds {};
std::array<int, MaxMonsters> MonsterShifts {}; // DeathArt::below of the special death a monster plays.
std::array<std::array<FalloutDeathKind, MAXDUNY>, MAXDUNX> CorpseKinds {};
// LevelMonsterTypes index of the monster a special corpse came from (NoType: unknown, found by its corpse slot). A unique's corpse
// slot names a monster slot that a later monster may reuse with another type: the type is kept here from the death.
constexpr uint8_t NoType = 0xFF;
std::array<std::array<uint8_t, MAXDUNY>, MAXDUNX> CorpseTypes {};

// A fire or lightning arrow hits twice in one ProcessElementalArrow (the bullet, then its element): inside a FalloutOneHit scope the
// critical messages of one monster add up.
int OneHitDepth = 0;
size_t OneHitMonster = MaxMonsters;
int OneHitDamage = 0;

/** The monster type a corpse slot belongs to (InitCorpses: one per type, then one per unique monster). */
const CMonster *CorpseType(Point tile, int8_t corpse)
{
	if (InDungeonBounds(tile) && CorpseTypes[tile.x][tile.y] < LevelMonsterTypeCount)
		return &LevelMonsterTypes[CorpseTypes[tile.x][tile.y]];
	const int slot = (corpse & 0x1F) - 1;
	if (slot < 0 || slot >= static_cast<int>(MaxCorpses))
		return nullptr;
	if (Corpses[slot].translationPaletteIndex != 0)
		return &Monsters[Corpses[slot].translationPaletteIndex - 1].type();
	for (size_t i = 0; i < LevelMonsterTypeCount; i++) {
		if (LevelMonsterTypes[i].corpseId == slot + 1)
			return &LevelMonsterTypes[i];
	}
	return nullptr;
}

} // namespace

std::string_view FalloutDeathKindName(FalloutDeathKind kind)
{
	constexpr std::string_view Names[FalloutDeathKindCount] = { "regular", "critical", "laser", "plasma", "fire", "electric", "explosion" };
	const size_t index = static_cast<size_t>(kind);
	return index < FalloutDeathKindCount ? Names[index] : "?";
}

int FalloutCriticalChance(const Player &player)
{
	if (!IsFalloutModActive())
		return 0;
	const int above = std::max(player._pDexterity - CriticalDexterityStart, 0);
	return std::min(CriticalBase + above / CriticalDexterityStep, CriticalMaximum);
}

bool FalloutRollCritical(const Player &player)
{
	const int chance = FalloutCriticalChance(player);
	return chance > 0 && GenerateRnd(100) < chance;
}

void FalloutArmShot(Missile &missile, const Player &player, int damagePercent)
{
	if (!IsFalloutModActive() || !IsShot(missile))
		return;
	const std::string_view damage = FalloutGunDamageType(player);
	int type = 0; // Diablo's own bows are plain guns.
	for (size_t i = 0; i < std::size(DamageTypes); i++) {
		if (DamageTypes[i] == damage)
			type = static_cast<int>(i);
	}
	missile.var6 = type + 1;
	if (damagePercent > 0 && damagePercent < 100) {
		if (missile._mitype == MissileID::Arrow)
			missile.var2 = damagePercent;
		else
			missile.var6 |= damagePercent << 8;
	}
	missile.var7 = FalloutRollCritical(player) ? 1 : 0;
	const int added = player._pIBonusDamMod + (player._pClass == HeroClass::Rogue ? player._pDamageMod : player._pDamageMod / 2);
	missile.var3 = std::clamp(player._pIMinDam, 0, 0xFFFF) | (std::clamp(player._pIMaxDam, 0, 0x7FFF) << 16);
	missile.var4 = player._pIBonusDam;
	missile.var5 = added * 4 + 1 + (HasAnyOf(player._pIFlags, ItemSpecialEffect::TripleDemonDamage) ? 2 : 0);
}

namespace {

bool Noted(const Missile &missile)
{
	return IsFalloutModActive() && IsShot(missile) && (missile.var5 & 1) != 0;
}

} // namespace

bool FalloutShotDamage(const Missile &missile, int &minDamage, int &maxDamage)
{
	if (!Noted(missile))
		return false;
	minDamage = missile.var3 & 0xFFFF;
	maxDamage = (missile.var3 >> 16) & 0x7FFF;
	return true;
}

bool FalloutShotBonuses(const Missile *missile, int &dam, bool &tripleDemon)
{
	if (missile == nullptr || !Noted(*missile))
		return false;
	dam = (missile->var5 >> 2) + dam * missile->var4 / 100 + dam; // Diablo's order and rounding (MonsterMHit).
	const int percent = missile->_mitype == MissileID::Arrow ? missile->var2 : missile->var6 >> 8;
	if (percent > 0 && percent < 100)
		dam = std::max(1, dam * percent / 100);
	tripleDemon = (missile->var5 & 2) != 0;
	return true;
}

bool FalloutShotIsCritical(const Missile &missile)
{
	return IsFalloutModActive() && IsShot(missile) && missile.var7 == 1;
}

FalloutOneHit::FalloutOneHit()
{
	if (OneHitDepth++ == 0)
		OneHitMonster = MaxMonsters;
}

FalloutOneHit::~FalloutOneHit()
{
	if (--OneHitDepth == 0)
		OneHitMonster = MaxMonsters;
}

void FalloutReportCritical(const Monster &monster, int damage, bool killed)
{
	if (!IsFalloutModActive())
		return;
	if (OneHitDepth > 0) {
		if (OneHitMonster == monster.getId())
			damage += OneHitDamage; // The element of the same bullet: one hit, one message.
		OneHitMonster = monster.getId();
		OneHitDamage = damage;
	}
	// Fallout 2's text/english/game/combat.msg: 620 "%s was critically hit for %d hit points", 624 (1 hit point), 628 (no damage),
	// joined by 108 " and " to 307 "was killed".
	std::string text = damage <= 0 ? StrCat(monster.name(), " was critically hit for no damage")
	    : damage == 1             ? StrCat(monster.name(), " was critically hit for 1 hit point")
	                              : StrCat(monster.name(), " was critically hit for ", damage, " hit points");
	if (killed)
		text += " and was killed";
	Message = text + ".";
	MessageSince = SDL_GetTicks();
	LogVerbose("Fallout combat: {}", Message);
}

std::optional<std::string_view> FalloutCombatMessage()
{
	if (Message.empty() || !IsFalloutModActive())
		return std::nullopt;
	if (SDL_GetTicks() - MessageSince >= MessageMs) {
		Message.clear();
		return std::nullopt;
	}
	return std::string_view(Message);
}

FalloutDeathKind FalloutKillKind(const Missile *missile, MissileID type, DamageType damageType, bool critical, const Player &player)
{
	if (missile != nullptr && IsShot(*missile)) {
		if (damageType == DamageType::Fire)
			return FalloutDeathKind::Fire; // Diablo's fire and lightning arrows (item effects): the bullet burns or shocks.
		if (damageType == DamageType::Lightning)
			return FalloutDeathKind::Electric;
		const int type = missile->var6 & 0xFF;
		const std::string_view gun = type > 0 && type <= static_cast<int>(std::size(DamageTypes)) ? DamageTypes[type - 1] : "normal";
		if (gun == "laser")
			return FalloutDeathKind::Laser;
		if (gun == "plasma")
			return FalloutDeathKind::Plasma;
		if (gun == "fire")
			return FalloutDeathKind::Fire;
		if (gun == "electrical" || gun == "emp")
			return FalloutDeathKind::Electric;
		if (gun == "explosion")
			return FalloutDeathKind::Explosion;
		return critical ? FalloutDeathKind::Critical : FalloutDeathKind::Regular;
	}
	// Grenades (fallout_gear.cpp: by the sound of their blast), then fire and electricity of anything else.
	if (const std::optional<FalloutBlast> blast = FalloutBlastOf(type, player)) {
		if (IsAnyOf(blast->sound, "frag", "holy"))
			return FalloutDeathKind::Explosion;
		if (blast->sound == "plasma")
			return FalloutDeathKind::Plasma;
		if (blast->sound == "pulse")
			return FalloutDeathKind::Electric;
	}
	if (damageType == DamageType::Fire)
		return FalloutDeathKind::Fire;
	if (damageType == DamageType::Lightning)
		return FalloutDeathKind::Electric;
	return FalloutDeathKind::Regular;
}

FalloutDeathKind FalloutTrapKillKind(DamageType damageType)
{
	if (CurrentCause != FalloutDeathKind::Regular)
		return CurrentCause; // Set by the caller (an exploding barrel).
	if (damageType == DamageType::Fire)
		return FalloutDeathKind::Fire;
	if (damageType == DamageType::Lightning)
		return FalloutDeathKind::Electric;
	return FalloutDeathKind::Regular;
}

FalloutDeathCause::FalloutDeathCause(FalloutDeathKind kind)
    : previous_(CurrentCause)
{
	CurrentCause = kind;
}

FalloutDeathCause::~FalloutDeathCause()
{
	CurrentCause = previous_;
}

bool FalloutPickDeath(Monster &monster)
{
	const size_t id = monster.getId();
	if (id >= MonsterKinds.size())
		return false;
	MonsterKinds[id] = FalloutDeathKind::Regular;
	MonsterShifts[id] = 0;
	if (!IsFalloutModActive() || CurrentCause == FalloutDeathKind::Regular || monster.mode == MonsterMode::Petrified || IsAnyOf(monster.type().type, MT_DIABLO, MT_GOLEM))
		return false;
	DeathArt *art = ArtFor(monster.type(), CurrentCause);
	if (art == nullptr || !SpritesOf(*art, monster.type()))
		return false;
	MonsterKinds[id] = CurrentCause;
	TSnd *sound = SoundOf(*art);
	if (sound == nullptr)
		return false;
	// As PlayEffect does for the regular death sound.
	if (MyPlayer->pLvlLoad == 0 && gbSoundOn && gbBufferMsgs == 0 && !sound->isPlaying()) {
		int volume = 0;
		int pan = 0;
		if (CalculateSoundPosition(monster.position.tile, &volume, &pan))
			snd_play_snd(sound, volume, pan, *GetOptions().Audio.soundVolume);
	}
	return true;
}

void FalloutDeathAnimation(Monster &monster)
{
	const FalloutDeathKind kind = FalloutMonsterDeathKind(monster);
	DeathArt *art = ArtFor(monster.type(), kind);
	if (art == nullptr)
		return;
	if (const std::optional<ClxSpriteListOrSheet> sprites = SpritesOf(*art, monster.type())) {
		monster.animInfo.sprites = ForDirection(*sprites, monster.direction);
		MonsterShifts[monster.getId()] = art->below;
	}
}

int FalloutDeathShift(const Monster &monster)
{
	const size_t id = monster.getId();
	return monster.mode == MonsterMode::Death && id < MonsterShifts.size() ? MonsterShifts[id] : 0;
}

bool FalloutHasDeath(const CMonster &type, FalloutDeathKind kind)
{
	DeathArt *art = ArtFor(type, kind);
	return art != nullptr && SpritesOf(*art, type).has_value();
}

FalloutDeathKind FalloutMonsterDeathKind(const Monster &monster)
{
	const size_t id = monster.getId();
	return id < MonsterKinds.size() ? MonsterKinds[id] : FalloutDeathKind::Regular;
}

void FalloutCorpseAdded(const Monster &monster)
{
	const Point tile = monster.position.tile;
	if (InDungeonBounds(tile)) {
		CorpseKinds[tile.x][tile.y] = FalloutMonsterDeathKind(monster);
		CorpseTypes[tile.x][tile.y] = monster.levelType;
	}
}

void FalloutCorpseCleared(Point tile)
{
	if (InDungeonBounds(tile)) {
		CorpseKinds[tile.x][tile.y] = FalloutDeathKind::Regular;
		CorpseTypes[tile.x][tile.y] = NoType;
	}
}

FalloutDeathKind FalloutCorpseKind(Point tile)
{
	return InDungeonBounds(tile) ? CorpseKinds[tile.x][tile.y] : FalloutDeathKind::Regular;
}

std::optional<FalloutCorpsePicture> FalloutCorpseSprite(Point tile, int8_t corpse)
{
	const FalloutDeathKind kind = FalloutCorpseKind(tile);
	if (kind == FalloutDeathKind::Regular || !IsFalloutModActive())
		return std::nullopt;
	const CMonster *type = CorpseType(tile, corpse);
	if (type == nullptr)
		return std::nullopt;
	DeathArt *art = ArtFor(*type, kind);
	if (art == nullptr)
		return std::nullopt;
	const std::optional<ClxSpriteListOrSheet> sprites = SpritesOf(*art, *type);
	if (!sprites)
		return std::nullopt;
	const ClxSpriteList list = ForDirection(*sprites, static_cast<Direction>((corpse >> 5) & 7));
	return FalloutCorpsePicture { list[list.numSprites() - 1], art->below };
}

void FalloutForgetDeaths()
{
	FalloutClearKnockdowns();
	MonsterKinds.fill(FalloutDeathKind::Regular);
	MonsterShifts.fill(0);
	for (auto &column : CorpseKinds)
		column.fill(FalloutDeathKind::Regular);
	for (auto &column : CorpseTypes)
		column.fill(NoType);
}

void FalloutClearDeaths()
{
	FalloutForgetDeaths();
	if (!LoadedTable)
		return; // Never read (the mod is off or nobody died yet): nothing to free.
	// The level before's files: only loaded again where this level needs them.
	for (DeathArt &art : LoadedTable->arts) {
		art.sprites = std::nullopt;
		art.spritesTried = false;
	}
}

void FalloutDeathsModsChanged()
{
	// Read again from the new mods on next use; the sounds go too (no death plays in the menus where mods change).
	LoadedTable = nullptr;
}

FalloutDeathRecords FalloutSavedDeaths()
{
	FalloutDeathRecords records;
	for (int x = 0; x < MAXDUNX; x++) {
		for (int y = 0; y < MAXDUNY; y++) {
			if (CorpseKinds[x][y] != FalloutDeathKind::Regular && dCorpse[x][y] != 0)
				records.corpses.push_back({ static_cast<uint8_t>(x), static_cast<uint8_t>(y), static_cast<uint8_t>(CorpseKinds[x][y]), CorpseTypes[x][y] });
		}
	}
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		const Monster &monster = Monsters[ActiveMonsters[i]];
		if (monster.mode == MonsterMode::Death && FalloutMonsterDeathKind(monster) != FalloutDeathKind::Regular)
			records.dying.push_back({ static_cast<uint16_t>(monster.getId()), static_cast<uint8_t>(FalloutMonsterDeathKind(monster)) });
	}
	return records;
}

void FalloutRestoreDeaths(const FalloutDeathRecords &records, bool animate)
{
	const auto valid = [](uint8_t kind) { return kind > 0 && kind < FalloutDeathKindCount; };
	for (const FalloutDeathRecords::Corpse &corpse : records.corpses) {
		if (corpse.x < MAXDUNX && corpse.y < MAXDUNY && valid(corpse.kind)) {
			CorpseKinds[corpse.x][corpse.y] = static_cast<FalloutDeathKind>(corpse.kind);
			CorpseTypes[corpse.x][corpse.y] = corpse.type;
		}
	}
	for (const FalloutDeathRecords::Dying &dying : records.dying) {
		if (dying.monster >= MaxMonsters || !valid(dying.kind))
			continue;
		Monster &monster = Monsters[dying.monster];
		if (monster.mode != MonsterMode::Death)
			continue;
		MonsterKinds[dying.monster] = static_cast<FalloutDeathKind>(dying.kind);
		if (animate)
			FalloutDeathAnimation(monster); // SyncMonsterAnim gave it the regular death at the same frame.
	}
}

} // namespace devilution
