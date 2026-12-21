/**
 * @file fallout_shrines.cpp
 *
 * Fallout 2 mod: shrines are carved Arroyo stones (tools/fallout/props.py). Their names, messages and sounds come from
 * txtdata\fallout\shrines.tsv (tools/fallout/shrines.py); what the shrines do stays in objects.cpp.
 */
#include "fallout_shrines.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <unordered_map>

#include "capture.h"
#include "control/control.hpp"
#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "effects.h"
#include "engine/sound.h"
#include "fallout_gear.hpp"
#include "fallout_mod.hpp"
#include "fallout_rads.hpp"
#include "game_mode.hpp"
#include "levels/gendung.h"
#include "levels/tile_properties.hpp"
#include "objects.h"
#include "player.h"
#include "spells.h"
#include "utils/log.hpp"
#include "utils/str_cat.hpp"

namespace devilution {

namespace {

constexpr int ShrineTypes = 34; // NumberOfShrineTypes in objects.cpp.

struct ShrineTable {
	std::unordered_map<std::string, std::string> texts; // Diablo's English text -> the mod's.
	std::unordered_map<std::string, std::string> uses;  // Diablo's object name -> the mod's message on use.
	std::string names[ShrineTypes];
	int effects[ShrineTypes];
	std::unordered_map<std::string, std::string> results[ShrineTypes];
	std::vector<std::string> messages[ShrineTypes]; // The mod's messages of each type, for the autotest.
	std::vector<std::string> diablo;                // Diablo's messages, for the autotest.
};

const ShrineTable &Table()
{
	static ShrineTable Table;
	static bool Loaded = false;
	if (Loaded)
		return Table;
	Loaded = true; // Also on failure; set first, as loading might ask for a translation.
	std::fill(std::begin(Table.effects), std::end(Table.effects), -1);
	constexpr std::string_view Filename = "txtdata\\fallout\\shrines.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogInfo("Fallout shrines: no {}, shrines keep Diablo's names and messages", Filename);
		return Table;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		int shrine = -1;
		std::string what;
		std::string diablo;
		std::string text;
		int effect = -1;
		reader.readInt("shrine", shrine);
		reader.readString("what", what);
		reader.readString("diablo", diablo);
		reader.readString("text", text);
		reader.readInt("effect", effect);
		const bool type = shrine >= 0 && shrine < ShrineTypes;
		if (what == "result") {
			if (type) {
				Table.results[shrine][diablo] = text;
				Table.messages[shrine].push_back(text);
			}
		} else if (what == "use") {
			Table.uses[diablo] = text;
		} else if (what == "name" && type) {
			Table.names[shrine] = text;
			// Another effects.tsv may have won (see GunStyles in fallout_mod.cpp).
			if (effect > static_cast<int>(SfxID::LAST) && static_cast<size_t>(effect) < GetSfxCount())
				Table.effects[shrine] = effect;
		} else {
			if (what == "message" && type) {
				Table.messages[shrine].push_back(text);
				Table.diablo.push_back(diablo);
			}
			Table.texts[diablo] = text;
		}
	}
	return Table;
}

/** Shrine texts are shown in game only; before that the mod list may not be read yet. */
bool InUse()
{
	return gbRunGame && IsFalloutModActive();
}

} // namespace

std::optional<std::string_view> FalloutShrineText(std::string_view key)
{
	if (!InUse())
		return std::nullopt;
	const auto &texts = Table().texts;
	const auto found = texts.find(std::string(key));
	if (found == texts.end())
		return std::nullopt;
	return std::string_view(found->second);
}

std::optional<std::string_view> FalloutShrineName(int shrineType)
{
	if (!InUse() || shrineType < 0 || shrineType >= ShrineTypes || Table().names[shrineType].empty())
		return std::nullopt;
	return std::string_view(Table().names[shrineType]);
}

SfxID FalloutShrineSound(int shrineType, SfxID sound)
{
	if (sound != SfxID::OperateShrine || !InUse() || shrineType < 0 || shrineType >= ShrineTypes || Table().effects[shrineType] < 0)
		return sound;
	return static_cast<SfxID>(Table().effects[shrineType]);
}

bool FalloutShrineResult(int shrineType, std::string_view outcome)
{
	if (!InUse() || shrineType < 0 || shrineType >= ShrineTypes)
		return false;
	const auto &results = Table().results[shrineType];
	const auto found = results.find(std::string(outcome));
	if (found == results.end())
		return false;
	InitDiabloMsg(found->second);
	return true;
}

void FalloutObjectUsed(std::string_view diabloName)
{
	if (!InUse())
		return;
	const auto &uses = Table().uses;
	const auto found = uses.find(std::string(diabloName));
	if (found != uses.end())
		InitDiabloMsg(found->second);
}

// ---------------------------------------------------------------------------------------------------- autotest

bool FalloutShrineAutotestActive()
{
	static const bool Active = FalloutAutotestActive() && std::getenv("FALLOUT_AUTOTEST_SHRINES") != nullptr;
	return Active;
}

std::vector<_object_id> FalloutShrineAutotestObjects()
{
	if (!FalloutShrineAutotestActive())
		return {};
	return { OBJ_SHRINEL, OBJ_GOATSHRINE, OBJ_BLOODFTN, OBJ_PURIFYINGFTN, OBJ_MURKYFTN, OBJ_TEARFTN };
}

namespace {

/** A free floor tile near the hero with free tiles behind it (large fountains take four). */
std::optional<Point> FreeSpot(const Player &player)
{
	for (int distance = 2; distance <= 10; distance++) {
		for (int dy = -distance; dy <= distance; dy++) {
			for (int dx = -distance; dx <= distance; dx++) {
				if (std::max(std::abs(dx), std::abs(dy)) != distance)
					continue;
				const Point position = player.position.tile + Displacement { dx, dy };
				bool free = true;
				for (const Displacement d : { Displacement { 0, 0 }, Displacement { 0, -1 }, Displacement { -1, 0 }, Displacement { -1, -1 } }) {
					const Point p = position + d;
					free = free && InDungeonBounds(p) && !IsTileSolid(p) && dObject[p.x][p.y] == 0 && dMonster[p.x][p.y] == 0 && dItem[p.x][p.y] == 0 && dPlayer[p.x][p.y] == 0;
				}
				if (free)
					return position;
			}
		}
	}
	return std::nullopt;
}

/** The hero whole and clean again, so no shrine works on a sick or dying hero. */
void Restore(Player &player)
{
	player._pHitPoints = player._pMaxHP;
	player._pHPBase = player._pMaxHPBase;
	player._pMana = player._pMaxMana;
	player._pManaBase = player._pMaxManaBase;
}

} // namespace

void FalloutAutotestShrines(Player &player, int tick)
{
	// Each case: shrine types first (Holy, which moves the hero, last), then the goat shrine and the four fountains.
	struct Case {
		int object;
		int level = 0;
		int gunsLevel = 0;
	};
	static std::vector<Case> cases;
	static size_t next = 0;
	static int due = 0;     // Tick of the next step.
	static int checkAt = 0; // Tick to check the sound of the case just operated.
	static int failures = 0;
	static int checked = 0;
	static Object *shrine = nullptr;
	static SelectionRegion region = SelectionRegion::None;
	static Object *current = nullptr;
	static std::vector<SfxID> expected;
	static std::string line;
	constexpr int Goat = 100;
	constexpr int FountainBase = 101; // + 0 blood, 1 purifying, 2 murky, 3 tears.
	constexpr _object_id Fountains[] = { OBJ_BLOODFTN, OBJ_PURIFYINGFTN, OBJ_MURKYFTN, OBJ_TEARFTN };
	constexpr int Shots[] = { 0, 9, 17, 22 }; // Mysterious, Fascinating, Spiritual, Secluded.
	const ShrineTable &table = Table();
	const bool sound = gbSndInited && gbSoundOn;
	const auto fail = [](std::string_view what) {
		LogInfo("AUTOTEST FAIL shrines: {}", what);
		diablo_quit(1);
	};

	if (player.hasNoLife())
		fail("the hero died");
	if (tick == 16) {
		if (leveltype == DTYPE_TOWN)
			fail("needs a dungeon level");
		for (int type = 0; type < ShrineTypes; type++) {
			if (type == 15)
				continue;
			cases.push_back({ type });
			if (type == 7) {
				cases.push_back({ type, 1, 0 }); // Only one learned skill.
				for (int level : { 1, 2, 5 })
					cases.push_back({ type, level, level });
				// Same shrine seed picks the same skill to reduce. One ordering cannot change either skill.
				cases.push_back({ type, 1, 5 });
				cases.push_back({ type, 5, 1 });
			}
			if (type == 9 || type == 16 || type == 23) {
				for (int level : { 4, 5 })
					cases.push_back({ type, level });
			}
		}
		cases.push_back({ 15 });
		cases.push_back({ Goat });
		for (int i = 0; i < 4; i++)
			cases.push_back({ FountainBase + i });
		// Room in the object table (MAXOBJECTS) for the six test objects: the barrels farthest away go (deleted next tick).
		std::vector<std::pair<int, int>> barrels;
		for (int i = 0; i < ActiveObjectCount; i++) {
			const Object &object = Objects[ActiveObjects[i]];
			if (object._otype == OBJ_BARREL || object._otype == OBJ_BARRELEX)
				barrels.emplace_back(player.position.tile.ManhattanDistance(object.position), ActiveObjects[i]);
		}
		std::sort(barrels.rbegin(), barrels.rend());
		const int needed = 6 - (MAXOBJECTS - ActiveObjectCount);
		for (int k = 0; k < needed && k < static_cast<int>(barrels.size()); k++)
			Objects[barrels[k].second]._oDelFlag = true;
		due = 18;
		return;
	}
	Restore(player); // Every tick: a trap shrine's fire or flash must not kill him.
	if (tick < due && tick != checkAt)
		return;

	if (tick == checkAt && current != nullptr) {
		const bool playing = std::any_of(expected.begin(), expected.end(), [](SfxID id) { return effect_is_playing(id); });
		const bool ok = playing || !sound;
		LogInfo("AUTOTEST shrines {} playing={}{}", line, playing, ok ? "" : " FAIL");
		failures += ok ? 0 : 1;
		return;
	}

	if (next == cases.size()) {
		LogInfo("AUTOTEST shrines checked {} objects, sound {}, problems {}", checked, sound ? "on" : "off", failures);
		LogInfo(failures == 0 ? "AUTOTEST PASS shrines" : "AUTOTEST FAIL shrines: {} problems", failures);
		diablo_quit(failures == 0 ? 0 : 1);
	}
	const auto [which, level, gunsLevel] = cases[next++];
	const bool isShrine = which < ShrineTypes;
	if (isShrine && shrine == nullptr) {
		const std::optional<Point> spot = FreeSpot(player);
		shrine = spot ? AddObject(OBJ_SHRINEL, *spot) : nullptr;
		if (shrine == nullptr)
			fail("no place for the shrine");
		region = shrine->selectionRegion;
	}
	if (isShrine) {
		current = shrine;
		shrine->_oVar1 = which;
		shrine->selectionRegion = region;
		shrine->_oAnimFlag = false;
		shrine->_oAnimFrame = 1;
	} else {
		const _object_id type = which == Goat ? OBJ_GOATSHRINE : Fountains[which - FountainBase];
		const std::optional<Point> spot = FreeSpot(player);
		current = spot ? AddObject(type, *spot) : nullptr;
		if (current == nullptr)
			fail("no place for an object");
	}
	Object &object = *current;

	// The name, as the info box shows it on hover.
	GetObjectStr(object);
	const std::string name(InfoString.str());
	constexpr std::string_view OtherNames[] = { "Totem Fire", "Red Basin", "Clean Water Basin", "Murky Basin", "Bitter Basin" };
	bool ok = !name.empty() && (isShrine ? name == table.names[which] : name == OtherNames[which - Goat]);

	// Seed learned levels independently of the shrine's mapping and the Warrior's innate Repair ability.
	const bool wisdom = which == 9 || which == 16 || which == 23;
	const SpellID skill = which == 9 ? FalloutSmallGuns : which == 16 ? FalloutScience : FalloutFirstAid;
	const auto learn = [&player](SpellID id, int value) {
		player._pSplLvl[static_cast<size_t>(id)] = static_cast<uint8_t>(value);
		if (value == 0)
			player._pMemSpells &= ~GetSpellBitmask(id);
		else
			player._pMemSpells |= GetSpellBitmask(id);
	};
	if (wisdom)
		learn(skill, level);
	if (which == 7) {
		learn(FalloutFirstAid, level);
		learn(FalloutSmallGuns, gunsLevel);
	}

	sound_stop(); // The sound of the case before would pass for this one.
	ClrDiabloMsg();
	if (which == FountainBase)
		player._pHitPoints = player._pHPBase = player._pMaxHP / 2; // The blood fountain heals only the hurt.
	FalloutAddRads(player, Fixed26_6::fromInt(100)); // Some rads, so the log shows what cleans them (also the purifying spring).
	const int radsBefore = FalloutRads(player);
	OperateObject(player, object);

	// Which shrine spoke: a goat shrine works as a random one.
	const int type = isShrine ? which : which == Goat ? object._oVar1 : -1;
	expected.clear();
	if (isShrine) {
		// Independent of FalloutShrineSound and the table under test.
		std::string_view path;
		switch (type) {
		case 1:
		case 6:
		case 8:
		case 10:
		case 15:
		case 22:
		case 24:
		case 29:
		case 30:
		case 33:
			path = "sfx\\fallout\\shrine_tech.wav";
			break;
		case 4:
		case 11:
		case 12:
		case 14:
		case 31:
			path = "sfx\\fallout\\shrine_medical.wav";
			break;
		case 9:
		case 16:
		case 23:
		case 27:
			path = "sfx\\fallout\\shrine_radiation.wav";
			break;
		default:
			expected = { SfxID::OperateShrine, SfxID::OperateShrine1 };
		}
		if (!path.empty()) {
			for (size_t i = static_cast<size_t>(SfxID::LAST) + 1; i < GetSfxCount(); ++i) {
				if (GetSFXPath(static_cast<SfxID>(i)) == path)
					expected.push_back(static_cast<SfxID>(i));
			}
			if (expected.size() != 1)
				fail("missing or duplicate shrine sound");
		}
		if (sound && ((type == 10 && effect_is_playing(SfxID::SpellNova)) || (type == 15 && effect_is_playing(SfxID::SpellTeleport))))
			ok = false;
	} else {
		expected = { which == Goat ? SfxID::OperateGoatShrine : SfxID::OperateFountain };
	}

	const std::vector<std::string> shown = DiabloMsgTexts();
	std::string messages;
	bool own = type < 0;
	for (const std::string &text : shown) {
		messages += (messages.empty() ? "'" : " | '") + text + "'";
		if (std::find(table.diablo.begin(), table.diablo.end(), text) != table.diablo.end())
			ok = false; // Diablo's own words.
		if (type >= 0 && std::find(table.messages[type].begin(), table.messages[type].end(), text) != table.messages[type].end())
			own = true;
	}
	const auto has = [&shown](const auto &lookup, const char *key) {
		const auto it = lookup.find(key);
		return it != lookup.end() && std::find(shown.begin(), shown.end(), it->second) != shown.end();
	};
	if (wisdom) {
		const int after = player._pSplLvl[static_cast<size_t>(skill)];
		ok = ok && after == std::min(5, level + 2) && FalloutRads(player) == radsBefore + 250;
		if (level == 0)
			ok = ok && messages.find("+2") != std::string::npos;
		else
			ok = ok && has(table.results[type], level == 4 ? "one" : "capped");
	}
	if (which == 7) {
		const int first = player._pSplLvl[static_cast<size_t>(FalloutFirstAid)];
		const int guns = player._pSplLvl[static_cast<size_t>(FalloutSmallGuns)];
		if (gunsLevel == 0) {
			ok = ok && first == level && guns == 0 && has(table.results[type], "untrained");
		} else {
			const bool firstReduced = first == std::max(1, level - 1) && guns == std::min(5, gunsLevel + 1);
			const bool gunsReduced = guns == std::max(1, gunsLevel - 1) && first == std::min(5, level + 1);
			ok = ok && (firstReduced || gunsReduced);
			const bool rose = first > level || guns > gunsLevel;
			const bool fell = first < level || guns < gunsLevel;
			if (rose && fell)
				ok = ok && shown.size() == 1 && !table.messages[type].empty() && shown.front() == table.messages[type].front();
			else
				ok = ok && has(table.results[type], rose ? "gain" : fell ? "loss" : "unchanged");
		}
	}
	if (which == FountainBase + 2) {
		own = player._pInfraFlag && shown.size() == 1 && has(table.uses, "Murky Pool");
		// Advance only gear timers through expiry. A normal sensor must keep its own battery text.
		const auto expireSight = [&player] {
			for (int i = 0; player._pInfraFlag && i < 15000; ++i)
				FalloutGearTick();
			return DiabloMsgTexts();
		};
		const auto expired = expireSight();
		const auto end = table.uses.find("Murky Pool expired");
		ok = ok && !player._pInfraFlag && end != table.uses.end()
		    && std::find(expired.begin(), expired.end(), end->second) != expired.end();
		ClrDiabloMsg();
		ok = ok && FalloutUse(player, MissileID::Infravision) && player._pInfraFlag;
		const auto sensor = expireSight();
		ok = ok && !player._pInfraFlag && sensor.size() == 2 && sensor[0] == "The motion sensor is on."
		    && sensor[1] == "The motion sensor's battery is empty.";
	}
	if (which == FountainBase + 3)
		own = has(table.uses, "Fountain of Tears");
	ok = ok && own;
	const std::string_view path = GetSFXPath(expected.front());
	line = StrCat(isShrine ? "shrine" : which == Goat ? "goat" : "fountain", " type=", type, " name='", name, "' sound=", path, " rads ", radsBefore, "->", FalloutRads(player),
	    " messages=", messages.empty() ? std::string("none") : messages);
	LogInfo("AUTOTEST shrines {}{}", line, ok ? "" : " FAIL");
	failures += ok ? 0 : 1;
	checked++;

	checkAt = tick + 2;
	due = tick + 10; // snd_play_snd ignores a sound started again within 80 ms: the next case may play the same.
	if (which == 15)
		due = tick + 20; // The hero is moved: let him land first.
	if (isShrine && level == 0 && std::find(std::begin(Shots), std::end(Shots), which) != std::end(Shots)) {
		LogInfo("AUTOTEST screenshot shrine_{} at tick {}", which, tick);
		CaptureScreen();
	}
}

} // namespace devilution
