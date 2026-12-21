/**
 * @file fallout_gear.cpp
 *
 * Fallout 2 mod: gear and skills in place of spells (see fallout_gear.hpp).
 */
#include "fallout_kick.hpp"
#include "fallout_balance.hpp"
#include "fallout_gear.hpp"
#include "inv_iterators.hpp"
#include "fallout_abilities.hpp"
#include "fallout_skills.hpp"
#include "fallout_traps.hpp"
#include "loadsave.h"
#include "missiles.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <unordered_map>
#include <unordered_set>

#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "diablo_msg.hpp"
#include "effects.h"
#include "engine/backbuffer_state.hpp"
#include "fallout_rads.hpp"
#include "fallout_shrines.hpp"
#include "inv.h"
#include "items.h"
#include "levels/gendung.h"
#include "monster.h"
#include "player.h"
#include "spells.h"
#include "utils/is_of.hpp"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"
#include "utils/utf8.hpp"

namespace devilution {

namespace {

constexpr int TicksPerSecond = 20;
constexpr int MaxSkill = 5;        // From books and shrines.
constexpr int MaxSkillWithGear = 7;
constexpr int AverageIntelligence = 10;
constexpr int MaxThrowBonus = 100; // Percent more blast damage from Intelligence.

constexpr int BuffoutPoints = 10;
constexpr int BuffoutSeconds = 30;
constexpr int BuffoutCrashSeconds = 30;
constexpr int BuffoutCrashVitality = 5;
constexpr int BuffoutCrashAim = 10;
constexpr int JetSeconds = 30;
constexpr int JetCrashSeconds = 15;
constexpr int JetCrashAim = 20;
constexpr int JetFrames = 3;
constexpr int PsychoSeconds = 30;
constexpr int RadXSeconds = 60;
constexpr int RadXResist = 50;
constexpr int StealthSeconds = 20;
constexpr int StealthSecondsPerScience = 3;
constexpr int SensorSeconds = 300;
constexpr int SensorSecondsPerScience = 60;
constexpr int BeerRads = 50;
constexpr int RumRads = 100;

struct Skill {
	SpellID spell;
	std::string book;
	uint8_t cursor = ICURS_BOOK_GREY;
	bool passive = false;
	std::string name;
	int seconds = 0;
	std::string target;
	std::string hint;
};

/** Ticks left of each effect on the local hero. */
struct Effects {
	int buffout = 0;
	int buffoutCrash = 0;
	int jet = 0;
	int jetCrash = 0;
	int psycho = 0;
	int radX = 0;
	int stealth = 0;
	int sensor = 0;
	bool basinSight = false;
};
Effects Active;
bool Recalculate = true; // The hero's values may still hold points of chems that ended with the level or were saved with him.

const std::vector<Skill> &Skills()
{
	static std::vector<Skill> List;
	static bool Loaded = false;
	if (Loaded)
		return List;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\skills.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogError("Fallout gear: no {}, skill books have no names (rerun tools/fallout/convert.py)", Filename);
		return List;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string spell;
		std::string cursor;
		int passive = 0;
		Skill skill;
		reader.readString("spell", spell);
		reader.readString("book", skill.book);
		reader.readString("cursor", cursor);
		reader.readInt("passive", passive);
		reader.readString("name", skill.name);
		reader.readInt("seconds", skill.seconds);
		reader.readString("target", skill.target);
		reader.readString("help", skill.hint);
		const auto id = ParseSpellId(spell);
		if (!id)
			continue;
		skill.spell = *id;
		skill.cursor = FalloutCursorGraphic(cursor).value_or(ICURS_BOOK_GREY);
		skill.passive = passive != 0;
		List.push_back(std::move(skill));
	}
	return List;
}

const Skill *FindSkill(SpellID spell)
{
	const auto &skills = Skills();
	const auto found = std::find_if(skills.begin(), skills.end(), [spell](const Skill &skill) { return skill.spell == spell; });
	return found != skills.end() ? &*found : nullptr;
}

const std::unordered_set<std::string> &Machines()
{
	static std::unordered_set<std::string> Names;
	static bool Loaded = false;
	if (Loaded)
		return Names;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\robots.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile)
		return Names;
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string name;
		reader.readString("monster", name);
		Names.insert(name);
	}
	return Names;
}

const std::unordered_map<std::string, int> &Sounds()
{
	static std::unordered_map<std::string, int> Rows;
	static bool Loaded = false;
	if (Loaded)
		return Rows;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\gearsounds.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile)
		return Rows;
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string name;
		int effect = -1;
		reader.readString("name", name);
		reader.readInt("effect", effect);
		// Another effects.tsv may have won (see GunStyles in fallout_mod.cpp).
		if (effect > static_cast<int>(SfxID::LAST) && static_cast<size_t>(effect) < GetSfxCount())
			Rows[name] = effect;
	}
	return Rows;
}

bool IsLocal(const Player &player)
{
	return &player == MyPlayer && FalloutGearActive();
}

void Tell(const Player &player, std::string_view text)
{
	if (&player == MyPlayer)
		InitDiabloMsg(text);
}

Fixed26_6 PartOfLife(const Player &player, int percent)
{
	return Fixed26_6::fromRaw(player._pMaxHP.raw() * percent / 100);
}

/** Heals like a Stimpak: radiation sickness takes its share, and the base life follows. */
bool Heal(Player &player, int percent)
{
	if (player._pHitPoints >= player._pMaxHP) {
		Tell(player, "You are not hurt.");
		return false;
	}
	const Fixed26_6 life = FalloutHealing(player, PartOfLife(player, percent));
	const Fixed26_6 gain = std::min(life, player._pMaxHP - player._pHitPoints);
	player._pHitPoints += gain;
	player._pHPBase += gain;
	RedrawComponent(PanelDrawComponent::Health);
	return true;
}

int FirstAidPercent(const Player &player, int level)
{
	return 15 + 7 * level + std::clamp(player._pMagic - AverageIntelligence, 0, 90) / 5;
}

std::string TimeLeft(int ticks)
{
	const int seconds = (ticks + TicksPerSecond - 1) / TicksPerSecond;
	return seconds >= 120 ? StrCat(seconds / 60, " minutes") : StrCat(seconds, seconds == 1 ? " second" : " seconds");
}

bool HasUnidentified(Player &player)
{
	for (const Item &item : PlayerItemsRange { player }) {
		if (!item.isEmpty() && !item._iIdentified && item._iMagical != ITEM_QUALITY_NORMAL)
			return true;
	}
	return false;
}

/** Blast damage after the hero's level and Intelligence. */
int Scaled(const Player &player, int damage)
{
	const int bonus = std::clamp(player._pMagic - AverageIntelligence, 0, MaxThrowBonus);
	return (damage + player.getCharacterLevel()) * (100 + bonus) / 100;
}

struct GearLine {
	SpellID spell;
	std::string_view text;
};

constexpr GearLine GearLines[] = {
	{ SpellID::Healing, "Heals half of your life" },
	{ SpellID::BloodRitual, "Heals a quarter, +50 rads" },
	{ SpellID::Invisibility, "Heals half, +100 rads" },
	{ SpellID::Identify, "Identifies an item" },
	{ SpellID::TownPortal, "One use: shaft to town and back" },
	{ SpellID::Infravision, "Shows enemies in the dark" },
	{ SpellID::Etherealize, "Hides you for 20 s or more" },
	{ SpellID::Golem, "One use: build a robot sentry" },
	{ SpellID::Rage, "+10 Str, Dex and Vit for 30 s" },
	{ SpellID::Phasing, "Move and attack faster for 30 s" },
	{ SpellID::ManaShield, "Half damage for 30 s" },
	{ SpellID::DoomSerpents, "+50% rad resistance for 60 s" },
};

/** Missile of a thrown item. */
std::optional<MissileID> ThrownMissile(SpellID spell)
{
	switch (spell) {
	case SpellID::Fireball:
		return MissileID::ChainBall;
	case SpellID::Elemental:
		return MissileID::BloodHit;
	case SpellID::Flash:
		return MissileID::BoneHit;
	case SpellID::Apocalypse:
		return MissileID::MetalHit;
	case SpellID::Inferno:
		return MissileID::FireOnly;
	default:
		return std::nullopt;
	}
}

/** Brings the hero's values up to the chems that act now. */
void RecalculateHero(Player &player)
{
	Recalculate = true;
	CalcPlrInv(player, true);
	Recalculate = false;
}

/** Counts down; true on the tick it runs out. */
bool RunsOut(int &ticks)
{
	return ticks > 0 && --ticks == 0;
}

} // namespace

bool FalloutGearActive()
{
	return FalloutRadsActive();
}

int FalloutSkillLevel(const Player &player, SpellID skill)
{
	if (!FalloutGearActive())
		return 0;
	const uint64_t mask = GetSpellBitmask(skill);
	const bool classSkill = (player._pAblSpells & mask) != 0; // Repair for the Warrior, others for other classes.
	if (!classSkill && (player._pMemSpells & mask) == 0)
		return 0;
	return std::clamp(player._pSplLvl[static_cast<size_t>(skill)] + player._pISplLvlAdd, classSkill && skill != FalloutRepair ? 1 : 0, MaxSkillWithGear);
}

uint8_t FalloutMaxSkillLevel()
{
	return FalloutGearActive() ? MaxSkill : MaxSpellLevel;
}

int FalloutMaxSkillLevelWithGear()
{
	return MaxSkillWithGear;
}

SpellID FalloutSkillFor(SpellID spell)
{
	if (!FalloutGearActive() || IsAnyOf(spell, FalloutFirstAid, FalloutSmallGuns, FalloutRepair, FalloutScience, FalloutOutdoorsman))
		return spell;
	switch (spell) {
	case SpellID::Firebolt:
	case SpellID::Fireball:
	case SpellID::Inferno:
	case SpellID::FlameWave:
	case SpellID::BloodStar:
		return FalloutSmallGuns;
	case SpellID::HolyBolt:
	case SpellID::Healing:
	case SpellID::HealOther:
	case SpellID::Resurrect:
		return FalloutFirstAid;
	case SpellID::Guardian:
	case SpellID::Golem:
	case SpellID::StoneCurse:
	case SpellID::Telekinesis:
		return FalloutRepair;
	case SpellID::ManaShield:
	case SpellID::FireWall:
	case SpellID::TownPortal:
	case SpellID::Phasing:
	case SpellID::Teleport:
		return FalloutOutdoorsman;
	default:
		return FalloutScience;
	}
}

bool FalloutLearnedChannel(SpellType type)
{
	return FalloutGearActive() && IsAnyOf(type, SpellType::Spell, SpellType::Skill);
}

std::string_view FalloutAbilityName(SpellID id)
{
	const Skill *skill = FindSkill(id);
	return skill != nullptr ? std::string_view(skill->name) : std::string_view {};
}

bool FalloutAbilityAllowedInTown(SpellID id)
{
	const Skill *skill = FindSkill(id);
	return skill != nullptr && skill->target == "town";
}

bool FalloutAbilityTargeted(SpellID id)
{
	const Skill *skill = FindSkill(id);
	return skill != nullptr && skill->target == "target";
}

namespace {

bool IsMedical(SpellID id)
{
	return IsAnyOf(id, FalloutFirstAid, SpellID::BloodRitual, SpellID::HealOther, SpellID::Resurrect);
}

int Expertise(const Player &player)
{
	return std::clamp(player._pMagic - AverageIntelligence, 0, 90);
}

} // namespace

int FalloutEnergyCost(SpellID id)
{
	if (IsAnyOf(id, SpellID::Firebolt, SpellID::Inferno, SpellID::HolyBolt, SpellID::BloodStar))
		return 4;
	if (IsAnyOf(id, SpellID::Healing, SpellID::Flash, SpellID::ChargedBolt, SpellID::Jester))
		return 6;
	if (id == SpellID::Fireball)
		return 8;
	if (IsAnyOf(id, SpellID::ChainLightning, SpellID::FlameWave, SpellID::FireWall, SpellID::Nova))
		return 12;
	if (id == SpellID::Apocalypse)
		return 40;
	return 0;
}

int FalloutAbilityDuration(const Player &player, SpellID id)
{
	if (FalloutEnergyCost(id) > 0)
		return 0;
	const Skill *skill = FindSkill(id);
	if (skill == nullptr)
		return 0;
	// Plan 8.2: the traps share a fixed eight seconds; Intelligence improves their level, not their recovery.
	if (IsFalloutTrapSkill(id))
		return skill->seconds * TicksPerSecond;
	// At INT 100 recovery is 30% shorter. Round up to the next tick.
	return (skill->seconds * TicksPerSecond * (100 - Expertise(player) / 3) + 99) / 100;
}

int FalloutLongestAbilityDuration(SpellID id)
{
	const Skill *skill = FindSkill(id);
	return skill != nullptr ? skill->seconds * TicksPerSecond : 0; // Intelligence only shortens it.
}

FalloutCooldown FalloutAbilityRest(const Player &player, SpellID id)
{
	if (!FalloutGearActive() || !IsValidSpell(id))
		return {};
	const size_t index = static_cast<size_t>(id);
	FalloutCooldown rest { player.falloutCooldowns[index], player.falloutCooldownTotals[index] };
	if (IsMedical(id) && player.falloutHealingCooldown > rest.remaining)
		rest = { player.falloutHealingCooldown, std::max(player.falloutHealingCooldown, FalloutAbilityDuration(player, FalloutFirstAid)) };
	if (player.falloutCooldowns[0] > rest.remaining)
		rest = { player.falloutCooldowns[0], player.falloutCooldownTotals[0] };
	return rest;
}

void FalloutReduceCooldowns(Player &player, int ticks)
{
	for (size_t i = 1; i < player.falloutCooldowns.size(); ++i)
		player.falloutCooldowns[i] = std::max(0, player.falloutCooldowns[i] - ticks);
	player.falloutHealingCooldown = std::max(0, player.falloutHealingCooldown - ticks);
}

bool FalloutCastSkill(Player &player, SpellID id, Point src, Point dst)
{
	if (!IsLocal(player) || !IsValidSpell(id) || !FalloutLearnedChannel(player.executedSpell.spellType)
	    || !FalloutSkillReady(player, id, player.executedSpell.spellType)
	    || (leveltype == DTYPE_TOWN && !FalloutAbilityAllowedInTown(id)))
		return false;
	const int level = FalloutSkillLevel(player, id);
	if (level <= 0 && id != FalloutRepair)
		return false;
	if (id == FalloutKick) {
		if (!FalloutTryKick(player, dst))
			return false;
		FalloutReveal(player);
	} else if (IsFalloutTrapSkill(id)) {
		if (!FalloutPlaceTrap(player, id, dst, level + Expertise(player) / 20))
			return false;
	} else if (IsAnyOf(id, FalloutRepair, FalloutScience, FalloutOutdoorsman, FalloutFirstAid)) {
		if (AddMissile(src, dst, player._pdir, GetSpellData(id).sMissiles[0], TARGET_MONSTERS, player, 0, level) == nullptr)
			return false;
	} else if (!FalloutApplyAbility(player, id, src, dst, level + Expertise(player) / 20)) {
		return false;
	}
	if (Balance != nullptr)
		++Balance->casts;
	if (Balance != nullptr && id == SpellID::Golem)
		++Balance->robots;
	// Offensive actions break concealment just like a shot or grenade.
	if (IsAnyOf(id, SpellID::Firebolt, SpellID::Healing, SpellID::Flash, SpellID::FireWall,
	        SpellID::StoneCurse, SpellID::Fireball, SpellID::Guardian, SpellID::ChainLightning,
	        SpellID::FlameWave, SpellID::DoomSerpents, SpellID::Nova, SpellID::Inferno,
	        SpellID::Golem, SpellID::Resurrect, SpellID::Apocalypse, SpellID::Elemental,
	        SpellID::ChargedBolt, SpellID::HolyBolt, SpellID::BloodStar, SpellID::Jester))
		FalloutReveal(player);
	const size_t index = static_cast<size_t>(id);
	player.falloutCooldownTotals[index] = player.falloutCooldowns[index] = FalloutAbilityDuration(player, id);
	if (IsFalloutTrapSkill(id)) {
		// All three timers travel with the other saved skills, including unlearned ones.
		for (size_t slot = static_cast<size_t>(SpellID::LightningWall); slot <= static_cast<size_t>(SpellID::Warp); ++slot)
			player.falloutCooldownTotals[slot] = player.falloutCooldowns[slot] = player.falloutCooldowns[index];
		FalloutReveal(player);
	}
	const int cost = FalloutEnergyCost(id);
	if (cost > 0) {
		if (Balance != nullptr)
			Balance->energySpent += cost;
		player.falloutEnergy -= cost;
		player.falloutEnergyDelay = TicksPerSecond;
	}
	player.falloutCooldownTotals[0] = player.falloutCooldowns[0] = cost > 0 ? 0 : TicksPerSecond / 2;
	if (IsMedical(id))
		player.falloutHealingCooldown = FalloutAbilityDuration(player, FalloutFirstAid);
	return true;
}

SpellID FalloutSkillOnPage(size_t page, size_t entry)
{
	const auto &skills = Skills();
	const size_t index = page * 7 + entry;
	return entry < 7 && index < skills.size() ? skills[index].spell : SpellID::Invalid;
}

std::string FalloutSkillText(const Player &player, SpellID skill)
{
	const Skill *entry = FindSkill(skill);
	if (entry == nullptr)
		return {};
	const int level = FalloutSkillLevel(player, skill);
	if (level == 0 && skill != FalloutRepair)
		return StrCat("INT ", GetSpellData(skill).minInt, "  ", entry->book);
	if (skill == FalloutSmallGuns)
		return StrCat("+", 3 * level, "% to hit with guns");
	if (IsAnyOf(skill, SpellID::ManaShield, SpellID::Etherealize) && player.falloutShieldTicks > 0)
		return StrCat("Shield ", player.falloutShieldHp, " HP, ", TimeLeft(player.falloutShieldTicks));
	if (const int cost = FalloutEnergyCost(skill); cost > 0)
		return StrCat(entry->hint, "  ", cost, " energy");
	const int remaining = FalloutAbilityRest(player, skill).remaining;
	if (remaining > 0)
		return StrCat("Ready in ", TimeLeft(remaining));
	const int seconds = (FalloutAbilityDuration(player, skill) + TicksPerSecond - 1) / TicksPerSecond;
	if (skill == FalloutFirstAid)
		return StrCat("Heals ", FirstAidPercent(player, level), "%  ", seconds, "s");
	if (skill == FalloutOutdoorsman)
		return StrCat("Disarm, +", 3 * level, "% rad resist.");
	return StrCat(entry->hint, "  ", seconds, "s");
}

bool FalloutListsSpell(SpellID spell, SpellType type)
{
	if (!FalloutGearActive() || type != SpellType::Spell)
		return true;
	const Skill *skill = FindSkill(spell); // A hero from before the mod's skills may still know Diablo's spells.
	return skill != nullptr && !skill->passive && (MyPlayer->_pAblSpells & GetSpellBitmask(spell)) == 0;
}

bool FalloutSkillReady(const Player &player, SpellID spell, SpellType type)
{
	if (!IsLocal(player) || IsNoneOf(type, SpellType::Spell, SpellType::Skill))
		return true;
	const Skill *skill = FindSkill(spell);
	if (skill == nullptr)
	{
		Tell(player, "You have nothing ready."); // Readied before the mod's skills replaced Diablo's spells.
		return false;
	}
	if (skill->passive) {
		Tell(player, "This skill works by itself.");
		return false;
	}
	if (FalloutSkillsUnreadable()) {
		Tell(player, "Cannot read saved skills.");
		return false;
	}
	if (player.falloutEnergy < FalloutEnergyCost(spell)) {
		Tell(player, "Energy cell recharging.");
		return false;
	}
	const int rest = FalloutAbilityRest(player, spell).remaining;
	if (rest > 0) {
		Tell(player, StrCat("You can do that again in ", TimeLeft(rest), "."));
		return false;
	}
	return true;
}

std::optional<uint8_t> FalloutCursorGraphic(std::string_view name)
{
	if (name == "ELIXIR_OF_STRENGTH")
		return ICURS_ELIXIR_OF_STRENGTH;
	if (name == "ELIXIR_OF_MAGIC")
		return ICURS_ELIXIR_OF_MAGIC;
	if (name == "ELIXIR_OF_DEXTERITY")
		return ICURS_ELIXIR_OF_DEXTERITY;
	constexpr std::string_view Prefix = "FALLOUT_";
	constexpr int Guns = 10;
	constexpr int FirstGear = 168; // Hellfire's pictures, which the Diablo game never shows (items.py FIRST_EXTRA_CURSOR).
	if (!name.starts_with(Prefix))
		return std::nullopt;
	name.remove_prefix(Prefix.size());
	const bool gun = name.starts_with("GUN_");
	if (gun)
		name.remove_prefix(4);
	int number = -1;
	const auto result = std::from_chars(name.data(), name.data() + name.size(), number);
	if (result.ec != std::errc {} || result.ptr != name.data() + name.size() || number < 0)
		return std::nullopt;
	if (gun && number < 17)
		return static_cast<uint8_t>(ICURS_FALLOUT_FIRST + number);
	if (gun || number > 70)
		return std::nullopt;
	const int cursor = number < Guns ? ICURS_FALLOUT_FIRST + number : FirstGear + number - Guns;
	if (number >= Guns && cursor >= ICURS_FALLOUT_FIRST)
		return std::nullopt;
	return static_cast<uint8_t>(cursor);
}

const std::vector<std::pair<uint8_t, std::string>> &FalloutGroundPictures()
{
	static std::vector<std::pair<uint8_t, std::string>> Pictures;
	static bool Loaded = false;
	if (Loaded)
		return Pictures;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\gearcursors.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile)
		return Pictures;
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string graphic;
		std::string ground;
		reader.readString("graphic", graphic);
		reader.readString("ground", ground);
		if (const auto cursor = FalloutCursorGraphic(graphic))
			Pictures.emplace_back(*cursor, ground);
	}
	return Pictures;
}

const std::vector<std::pair<std::string, std::string>> &FalloutGroundSounds()
{
	static std::vector<std::pair<std::string, std::string>> Sounds;
	static bool Loaded = false;
	if (Loaded)
		return Sounds;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\groundsounds.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile)
		return Sounds;
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		auto &[ground, like] = Sounds.emplace_back();
		reader.readString("ground", ground);
		reader.readString("sounds like", like);
	}
	return Sounds;
}

void FalloutNameBook(Item &item)
{
	if (!FalloutGearActive() || item._iMiscId != IMISC_BOOK)
		return;
	const Skill *skill = FindSkill(item._iSpell);
	if (skill == nullptr)
		return;
	CopyUtf8(item._iName, skill->book, ItemNameLength);
	CopyUtf8(item._iIName, skill->book, ItemNameLength);
	item._iCurs = skill->cursor;
}

void FalloutRefreshItem(Item &item)
{
	if (!FalloutGearActive() || item.isEmpty() || item.IDidx < 0 || static_cast<size_t>(item.IDidx) >= AllItemsList.size())
		return;
	const ItemData &data = AllItemsList[item.IDidx];
	if (item._itype == ItemType::Staff) {
		if (!IsValidSpell(item._iSpell))
			return;
		item._iSpell = SpellID::Null;
		item._iCharges = 0;
		item._iMaxCharges = 0;
		item._iMinMag = data.iMinMag;
		CopyUtf8(item._iName, data.iName, ItemNameLength);
		if (item._iMagical != ITEM_QUALITY_UNIQUE)
			CopyUtf8(item._iIName, data.iName, ItemNameLength); // It named the spell.
		return;
	}
	if (item._itype != ItemType::Misc)
		return;
	if (item._iMiscId == IMISC_BOOK) {
		const SpellID skill = FindSkill(item._iSpell) != nullptr ? item._iSpell : FalloutSkillFor(item._iSpell);
		if (skill != item._iSpell) {
			item._iSpell = skill;
			item._iMinMag = GetSpellData(skill).minInt;
			item._ivalue = item._iIvalue = static_cast<int>(GetSpellData(skill).bookCost());
		}
		FalloutNameBook(item);
		return;
	}
	const bool gear = IsAnyOf(data.iMiscId, IMISC_SCROLL, IMISC_SCROLLT);
	const bool potion = data.iMiscId > IMISC_USEFIRST && data.iMiscId < IMISC_USELAST;
	if (!gear && !potion)
		return;
	CopyUtf8(item._iName, data.iName, ItemNameLength);
	CopyUtf8(item._iIName, data.iName, ItemNameLength);
	item._iCurs = data.iCurs;
	item._iMiscId = data.iMiscId;
	item._iSpell = data.iSpell;
	item._iMinMag = data.iMinMag;
	item._ivalue = item._iIvalue = data.iValue;
}

bool FalloutThrowable(SpellID spell)
{
	return FalloutGearActive() && ThrownMissile(spell).has_value();
}

int FalloutThrowCount(const Player &player, SpellID spell)
{
	int count = 0;
	for (const Item &item : InventoryAndBeltPlayerItemsRange { player }) {
		if (item.isScrollOf(spell))
			count += 1 + item._iCharges;
	}
	return count;
}

FalloutAccessory FalloutAccessoryBonus(const Item &item)
{
	if (!IsAnyOf(item._itype, ItemType::Ring, ItemType::Amulet) || !FalloutGearActive()
	    || item.IDidx < 0 || static_cast<size_t>(item.IDidx) >= AllItemsList.size())
		return {};
	const std::string_view name = AllItemsList[item.IDidx].iName;
	if (name == "Tribal Talisman" || name == "Lucky Dice" || name == "Ring")
		return { .vitality = 1 };
	if (name == "Sheriff's Badge" || name == "Dog Tags")
		return { .vitality = 2 };
	if (name == "Gold Watch")
		return { .armor = 3 };
	if (name == "Ranger Pin" || name == "Wrist Chrono")
		return { .armor = 5 };
	if (name == "Rad Medallion" || name == "Memory Implant")
		return { .vitality = 4 };
	if (name == "Tanker Fob")
		return { .armor = 7 };
	return {};
}

std::string FalloutAccessoryText(const Item &item)
{
	const auto bonus = FalloutAccessoryBonus(item);
	if (bonus.vitality != 0)
		return StrCat("+", bonus.vitality, " to vitality");
	if (bonus.armor != 0)
		return StrCat("+", bonus.armor, " armor");
	return {};
}

Fixed26_6 FalloutArmoredHit(const Player &player, Fixed26_6 damage)
{
	if (!IsLocal(player) || damage <= 0)
		return damage;
	// Six equipment AC absorb one HP. Even weak hits retain 5% damage.
	const int armor = std::max(0, player._pIAC + player._pIBonusAC);
	return Fixed26_6::fromRaw(std::max((damage.raw() + 19) / 20, damage.raw() - armor * 64 / 6));
}

std::string FalloutGearText(const Item &item)
{
	if (!FalloutGearActive() || MyPlayer == nullptr || !item.isScroll())
		return {};
	if (const auto missile = ThrownMissile(item._iSpell)) {
		const FalloutBlast blast = *FalloutBlastOf(*missile, *MyPlayer);
		if (*missile == MissileID::FireOnly)
			return StrCat("x", 1 + item._iCharges, "  Burns: ", blast.minDamage * TicksPerSecond / 64, " per second");
		return StrCat("x", 1 + item._iCharges, "  Damage: ", blast.minDamage, "-", blast.maxDamage, blast.machinesOnly ? ", machines only" : "");
	}
	if (item._iSpell == SpellID::Guardian) {
		const FalloutTurret turret = FalloutTurretOf(*MyPlayer);
		return StrCat("One turret: ", turret.minDamage, "-", turret.maxDamage, " dmg, ", turret.ticks / TicksPerSecond, " s");
	}
	for (const auto &[spell, text] : GearLines) {
		if (spell == item._iSpell)
			return std::string(text);
	}
	return {};
}

bool FalloutBookUseless(const Player &player, const Item &item)
{
	if (FalloutGearActive() && item._iMiscId == IMISC_BOOK && FalloutSkillsUnreadable()) {
		Tell(player, "Cannot read saved skills.");
		return true;
	}
	if (!FalloutGearActive() || item._iMiscId != IMISC_BOOK || player._pSplLvl[static_cast<size_t>(item._iSpell)] < MaxSkill)
		return false;
	Tell(player, "You learn nothing new from this book.");
	return true;
}

std::optional<bool> FalloutVendorSells(const ItemData &item, bool healer)
{
	if (!FalloutGearActive())
		return std::nullopt;
	if (item.itype == ItemType::Staff)
		return false;
	if (IsNoneOf(item.iMiscId, IMISC_SCROLL, IMISC_SCROLLT))
		return std::nullopt;
	const bool medicine = IsAnyOf(item.iSpell, SpellID::Healing, SpellID::BloodRitual, SpellID::Invisibility, SpellID::Rage, SpellID::Phasing, SpellID::ManaShield, SpellID::DoomSerpents);
	if (healer)
		return medicine;
	// Vesper always has a shaft map in stock already, and nobody sells the Holy Hand Grenade.
	return !medicine && IsNoneOf(item.iSpell, SpellID::TownPortal, SpellID::Apocalypse);
}

bool FalloutCanIdentify(Player &player)
{
	if (!FalloutGearActive() || &player != MyPlayer || HasUnidentified(player))
		return true;
	Tell(player, "You have nothing to examine.");
	return false;
}

namespace {
void StartSight(Player &player, int science, bool basin)
{
	Active.sensor = (SensorSeconds + SensorSecondsPerScience * science) * TicksPerSecond;
	Active.basinSight = basin;
	player._pInfraFlag = true;
}
} // namespace

void FalloutBasinSight(Player &player)
{
	if (!IsLocal(player))
		return;
	StartSight(player, FalloutSkillLevel(player, FalloutScience), true);
	FalloutObjectUsed("Murky Pool");
}

bool FalloutUse(Player &player, MissileID kind, int abilityLevel)
{
	// Rank one matches the device. Further ranks include the learned cast's INT bonus.
	const int bonus = abilityLevel - 1;
	const bool local = &player == MyPlayer;
	const int science = FalloutSkillLevel(player, FalloutScience);
	switch (kind) {
	case MissileID::Healing:
		return Heal(player, 50);
	case MissileID::BloodRitual:
	case MissileID::Invisibility: {
		const bool rum = kind == MissileID::Invisibility;
		if (!Heal(player, rum ? 50 : 25))
			return false;
		FalloutAddRads(player, Fixed26_6::fromInt(rum ? RumRads : BeerRads));
		return true;
	}
	case MissileID::HealOther: {
		const int level = FalloutSkillLevel(player, FalloutFirstAid);
		return level > 0 && Heal(player, FirstAidPercent(player, level));
	}
	default:
		break;
	}
	if (!local)
		return true; // Lasting effects are kept for the local hero only.
	switch (kind) {
	case MissileID::StaffRecharge:
		if (science == 0)
			return false;
		if (!FalloutCanIdentify(player))
			return false;
		return true;
	case MissileID::Rage:
		Active.buffout = (BuffoutSeconds + 2 * bonus) * TicksPerSecond;
		Active.buffoutCrash = 0;
		CalcPlrInv(player, true);
		Tell(player, "You feel strong.");
		return true;
	case MissileID::Telekinesis:
		Active.jet = JetSeconds * TicksPerSecond;
		Active.jetCrash = 0;
		Tell(player, "Everything around you slows down.");
		return true;
	case MissileID::ManaShield:
		Active.psycho = PsychoSeconds * TicksPerSecond;
		Tell(player, "You feel no pain.");
		return true;
	case MissileID::DoomSerpents:
		Active.radX = RadXSeconds * TicksPerSecond;
		CalcPlrInv(player, true);
		Tell(player, "Your body resists radiation.");
		return true;
	case MissileID::Etherealize:
		Active.stealth = (StealthSeconds + StealthSecondsPerScience * science + bonus) * TicksPerSecond;
		FalloutGearSound("power", player.position.tile);
		Tell(player, "The Stealth Boy hides you.");
		return true;
	case MissileID::Infravision:
		StartSight(player, science, false);
		Active.sensor += 30 * bonus * TicksPerSecond;
		FalloutGearSound("power", player.position.tile);
		Tell(player, "The motion sensor is on.");
		return true;
	default:
		return false;
	}
}

std::optional<FalloutBlast> FalloutBlastOf(MissileID missile, const Player &player)
{
	const auto blast = [&player](int low, int high, int radius, MissileGraphicID graphic, std::string_view sound, bool machines = false) {
		return FalloutBlast { Scaled(player, low), Scaled(player, high), radius, graphic, sound, machines };
	};
	switch (missile) {
	case MissileID::ChainBall:
		return blast(10, 17, 1, MissileGraphicID::BoneHit, "frag");
	case MissileID::BloodHit:
		return blast(20, 45, 1, MissileGraphicID::Spurt, "plasma");
	case MissileID::BoneHit:
		return blast(20, 35, 1, MissileGraphicID::DoomSerpents, "pulse", true);
	case MissileID::MetalHit:
		return blast(150, 250, 2, MissileGraphicID::Etherealize, "holy");
	case MissileID::FireOnly: {
		const int perTick = (player.getCharacterLevel() + 6) * 3 / 2; // A third of a Frag Grenade's price: it bars the way rather than kills.
		return FalloutBlast { perTick, perTick, 1, MissileGraphicID::None, "molotov", false };
	}
	default:
		return std::nullopt;
	}
}

FalloutTurret FalloutTurretOf(const Player &player)
{
	const int repair = FalloutSkillLevel(player, FalloutRepair);
	const int level = player.getCharacterLevel();
	return { (4 + level / 2) * (10 + repair) / 10, (12 + level / 2) * (10 + repair) / 10, (30 + 5 * repair) * TicksPerSecond };
}

uint8_t FalloutRobotLevel(const Player &player)
{
	return static_cast<uint8_t>(std::min(player.getCharacterLevel() / 2 + 1 + FalloutSkillLevel(player, FalloutRepair), static_cast<int>(MaxSpellLevel)));
}

bool FalloutAlwaysHits(MissileID missile)
{
	return FalloutGearActive() && IsAnyOf(missile, MissileID::ChainBall, MissileID::BloodHit, MissileID::BoneHit, MissileID::MetalHit, MissileID::FireWall, MissileID::FireMan);
}

bool FalloutIsMachine(const Monster &monster)
{
	return FalloutGearActive() && Machines().contains(std::string(monster.data().spritePath()));
}

void FalloutGearSound(std::string_view name, Point position)
{
	const auto &sounds = Sounds();
	if (const auto found = sounds.find(std::string(name)); found != sounds.end())
		PlaySfxLoc(static_cast<SfxID>(found->second), position, false);
}

bool FalloutHeroHidden(const Player &player)
{
	return Active.stealth > 0 && IsLocal(player);
}

void FalloutReveal(const Player &player)
{
	if (!FalloutHeroHidden(player))
		return;
	Active.stealth = 0;
	Tell(player, "Your attack gives you away.");
}

void FalloutBoostStats(const Player &player, int &strength, int &dexterity, int &vitality)
{
	if (!IsLocal(player))
		return;
	if (Active.buffout > 0) {
		strength += BuffoutPoints;
		dexterity += BuffoutPoints;
		vitality += BuffoutPoints;
	} else if (Active.buffoutCrash > 0) {
		vitality -= BuffoutCrashVitality;
	}
}

int FalloutAimBonus(const Player &player, bool gun)
{
	int bonus = gun ? 3 * FalloutSkillLevel(player, FalloutSmallGuns) : 0;
	if (IsLocal(player)) {
		if (Active.buffoutCrash > 0)
			bonus -= BuffoutCrashAim;
		if (Active.jetCrash > 0)
			bonus -= JetCrashAim;
	}
	return bonus;
}

int FalloutFasterFrames(const Player &player)
{
	return Active.jet > 0 && IsLocal(player) ? JetFrames : 0;
}

int FalloutWalkFramesSkipped(const Player &player)
{
	return Active.jet > 0 && IsLocal(player) ? 2 : 0;
}

int FalloutGearResist(const Player &player)
{
	return 3 * FalloutSkillLevel(player, FalloutOutdoorsman) + (Active.radX > 0 && IsLocal(player) ? RadXResist : 0);
}

Fixed26_6 FalloutTakenDamage(Player &player, Fixed26_6 damage)
{
	if (!IsLocal(player) || damage <= 0)
		return damage;
	if (Active.psycho > 0)
		damage = std::max(damage / 2, Fixed26_6::fromRaw(1));
	if (player.falloutShieldTicks > 0 && player.falloutShieldHp > 0) {
		const auto absorbed = std::min(damage, Fixed26_6::fromInt(player.falloutShieldHp));
		if (Balance != nullptr && absorbed.raw() > 0)
			++Balance->shieldHits;
		player.falloutShieldHp -= (absorbed.raw() + 63) / 64;
		if (player.falloutShieldHp == 0)
			player.falloutShieldTicks = 0;
		damage -= absorbed;
	}
	return damage;
}

bool FalloutSparesHero(const Player &player)
{
	return Recalculate && IsLocal(player) && player._pmode != PM_DEATH;
}

void FalloutEndEffects()
{
	const bool sensor = Active.sensor > 0;
	Active = {};
	if (MyPlayer == nullptr || !FalloutGearActive())
		return;
	if (sensor)
		MyPlayer->_pInfraFlag = false;
	Recalculate = true;
}

void FalloutShrineGift(Player &player)
{
	if (!FalloutGearActive())
		return;
	const auto grenade = std::find_if(AllItemsList.begin(), AllItemsList.end(), [](const ItemData &data) {
		return data.iSpell == SpellID::Fireball && IsAnyOf(data.iMiscId, IMISC_SCROLL, IMISC_SCROLLT);
	});
	if (grenade == AllItemsList.end())
		return;
	Item item;
	InitializeItem(item, static_cast<_item_indexes>(grenade - AllItemsList.begin()));
	GenerateNewSeed(item);
	item._iIdentified = true;
	item._iStatFlag = true;
	if (!AutoPlaceItemInBelt(player, item, true, true) && !AutoPlaceItemInInventory(player, item, true) && ActiveItemCount < MAXITEMS)
		PlaceItemInWorld(std::move(item), GetSuperItemLoc(player.position.tile));
}

void FalloutGearTick()
{
	if (MyPlayer == nullptr || !FalloutGearActive())
		return;
	Player &player = *MyPlayer;
	if (!player.plractive || player._pLvlChanging)
		return;
	if (Recalculate)
		RecalculateHero(player);
	if (player.falloutThrowDelay > 0)
		--player.falloutThrowDelay;
	if (player.falloutEnergyDelay > 0)
		--player.falloutEnergyDelay;
	else if (player.falloutEnergy < 120) {
		++player.falloutEnergy;
		player.falloutEnergyDelay = 1;
	}
	FalloutReduceCooldowns(player, 1);
	RunsOut(player.falloutCooldowns[0]);
	if (RunsOut(player.falloutShieldTicks))
		player.falloutShieldHp = 0;
	player.pManaShield = false; // From a save: Psycho replaces it.

	if (player.hasNoLife())
		return;
	if (IsAnyOf(player._pmode, PM_ATTACK, PM_RATTACK))
		FalloutReveal(player);
	if (RunsOut(Active.buffout)) {
		Active.buffoutCrash = BuffoutCrashSeconds * TicksPerSecond;
		RecalculateHero(player);
		Tell(player, "The Buffout wears off. You feel weak.");
	}
	if (RunsOut(Active.buffoutCrash))
		RecalculateHero(player);
	if (RunsOut(Active.jet)) {
		Active.jetCrash = JetCrashSeconds * TicksPerSecond;
		Tell(player, "The Jet wears off. Your hands shake.");
	}
	RunsOut(Active.jetCrash);
	if (RunsOut(Active.psycho))
		Tell(player, "The Psycho wears off.");
	if (RunsOut(Active.radX)) {
		CalcPlrInv(player, true);
		Tell(player, "The Rad-X wears off.");
	}
	if (RunsOut(Active.stealth))
		Tell(player, "The Stealth Boy is empty.");
	if (Active.sensor > 0)
		player._pInfraFlag = true;
	if (RunsOut(Active.sensor)) {
		player._pInfraFlag = false;
		if (Active.basinSight)
			FalloutObjectUsed("Murky Pool expired");
		else
			Tell(player, "The motion sensor's battery is empty.");
	}
}

} // namespace devilution
