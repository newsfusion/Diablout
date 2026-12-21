/**
 * @file fallout_saves_test.cpp
 *
 * Fallout 2 mod: save compatibility (plan 9.2, phase 11a), FALLOUT_AUTOTEST_SAVES with FALLOUT_AUTOTEST=1.
 *
 * =old: loads the save of slot FALLOUT_AUTOTEST_SAVES_SLOT (default 0) that an older build of the mod wrote, with the
 * record that build left beside it (oldsave.txt: character values, rads, caps, spells, every item by place, item index
 * and seed, a gun lying on another level). Checks that everything came over (spells through the K1 table into
 * abilities), each gun has a full magazine, the reserve is the start reserve once and the second weapon set is empty
 * (or the one an older build saved); then fires until a reload took rounds from the reserve, saves and loads three
 * times (no start reserve again, nothing multiplied or reset), goes up to the level where the gun lies and back down.
 *
 * =cases (town, a new hero): guns in hand, backpack, stash and the spare set with half-empty magazines and a pack
 * lying; repeated save and load, drop and pick up, sale to Slug (the rounds leave with the gun; Diablo has no buy-back),
 * a bought gun (full: a new item), Slug's repair and Vesper's recharge (no refill), a weapon swap and a save during a
 * reload. Rounds in reserve, magazines and lying packs are summed after every step and must not change except by what
 * the step itself is (a sale, a purchase, the test emptying a magazine). Logs AUTOTEST saves ... and AUTOTEST PASS saves.
 */
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "cursor.h"
#include "diablo.h"
#include "fallout_ammo.hpp"
#include "fallout_gear.hpp"
#include "fallout_looks.hpp"
#include "fallout_mod.hpp"
#include "fallout_weapons.hpp"
#include "gamemenu.h"
#include "inv.h"
#include "items.h"
#include "levels/gendung.h"
#include "loadsave.h"
#include "menu.h"
#include "monster.h"
#include "msg.h"
#include "pfile.h"
#include "player.h"
#include "qol/stash.h"
#include "spells.h"
#include "stores.h"
#include "tables/itemdat.h"
#include "tables/spelldat.h"
#include "utils/log.hpp"
#include "utils/paths.h"
#include "utils/str_cat.hpp"

namespace devilution {

bool FalloutSavesAutotestActive();
void FalloutAutotestSaves(Player &player, int tick);
void NextPlrLevel(Player &player); // player.cpp (declared only in debug builds)
void FalloutAutotestStress(Player &player, int tick); // fallout_stress_test.cpp

namespace {

int Failures = 0;
int Step = 0;
int Since = 0;

void Check(std::string_view what, bool ok)
{
	LogInfo("AUTOTEST saves check {}: {}", what, ok ? "ok" : "FAIL");
	if (!ok)
		Failures++;
}

void Next()
{
	Step++;
	Since = -1;
}

void Finish(std::string_view test)
{
	if (Failures == 0)
		LogInfo("AUTOTEST PASS {}", test);
	else
		LogInfo("AUTOTEST FAIL {}: {} problems", test, Failures);
	diablo_quit(Failures == 0 ? 0 : 1);
}

int IndexOf(std::string_view name)
{
	for (size_t i = 0; i < AllItemsList.size(); i++) {
		if (AllItemsList[i].iName == name)
			return static_cast<int>(i);
	}
	return -1;
}

Item Made(int index, uint32_t seed)
{
	Item item;
	GetItemAttrs(item, static_cast<_item_indexes>(std::max(index, 0)), 1);
	item._iSeed = seed;
	item._iCreateInfo = 1;
	item._iIdentified = true;
	item._iStatFlag = true;
	return item;
}

/** Rounds an item holds: a gun's magazine (shots times rounds a shot), a pack's rest. */
int Rounds(const Item &item)
{
	if (item.isEmpty())
		return 0;
	if (FalloutIsGun(item))
		return FalloutMagazine(item) * FalloutRoundsPerShot(item);
	if (FalloutIsAmmoPack(item))
		return FalloutPackRounds(item);
	return 0;
}

/** Every item the hero has: hands, body, backpack, belt, cursor, stash, spare set. */
template <typename F>
void ForEachCarried(F f)
{
	Player &player = *MyPlayer;
	for (Item &item : player.InvBody)
		f(item);
	for (int i = 0; i < player._pNumInv; i++)
		f(player.InvList[i]);
	for (Item &item : player.SpdList)
		f(item);
	f(player.HoldItem);
	for (Item &item : Stash.stashList)
		f(item);
	f(player.falloutSpareHands[0]);
	f(player.falloutSpareHands[1]);
}

template <typename F>
void ForEachGround(F f)
{
	for (uint8_t i = 0; i < ActiveItemCount; i++)
		f(Items[ActiveItems[i]]);
}

/** Reserve plus every magazine and pack the hero has (ground of this level apart). */
int CarriedRounds()
{
	int rounds = MyPlayer->falloutAmmo;
	ForEachCarried([&](const Item &item) { rounds += Rounds(item); });
	return rounds;
}

int GroundRounds()
{
	int rounds = 0;
	ForEachGround([&](const Item &item) { rounds += Rounds(item); });
	return rounds;
}

/** What a save and load must keep: the reserve, and per gun or pack (by seed) where it is, its count and its copies. */
struct Snapshot {
	int reserve = 0;
	int tier = 0;
	int set = 0;
	int carried = 0;
	int ground = 0;
	int caps = 0;
	std::map<uint32_t, int> charges; // Seed -> charges (shots fired / rounds taken).
	std::map<uint32_t, int> copies;  // Seed -> how many items carry it (carried and ground).
};

Snapshot Take()
{
	Snapshot s;
	const Player &player = *MyPlayer;
	s.reserve = player.falloutAmmo;
	s.tier = player.falloutAmmoTier;
	s.set = player.falloutWeaponSet;
	s.carried = CarriedRounds();
	s.ground = GroundRounds();
	s.caps = player._pGold;
	const auto note = [&s](const Item &item) {
		if (item.isEmpty() || !(FalloutIsGun(item) || FalloutIsAmmoPack(item)))
			return;
		s.charges[item._iSeed] = item._iCharges;
		s.copies[item._iSeed]++;
	};
	ForEachCarried(note);
	ForEachGround(note);
	return s;
}

void LogSnapshot(std::string_view what, const Snapshot &s)
{
	LogInfo("AUTOTEST saves rounds {}: reserve={} tier={} set={} carried={} ground={} total={} caps={} guns_and_packs={}", what, s.reserve, s.tier, s.set + 1, s.carried, s.ground,
	    s.carried + s.ground, s.caps, s.charges.size());
}

void Compare(std::string_view what, const Snapshot &before, bool sameLevel = true)
{
	const Snapshot now = Take();
	LogSnapshot(what, now);
	Check(StrCat(what, ": reserve, tier and set kept"), now.reserve == before.reserve && now.tier == before.tier && now.set == before.set);
	Check(StrCat(what, ": rounds carried kept"), now.carried == before.carried);
	if (sameLevel)
		Check(StrCat(what, ": rounds lying kept"), now.ground == before.ground);
	int changed = 0;
	int multiplied = 0;
	for (const auto &[seed, charges] : before.charges) {
		const auto found = now.charges.find(seed);
		if (found == now.charges.end()) {
			if (sameLevel)
				changed++;
			continue;
		}
		if (found->second != charges)
			changed++;
	}
	for (const auto &[seed, copies] : now.copies)
		multiplied += copies > 1 ? 1 : 0;
	Check(StrCat(what, ": every magazine and pack as before"), changed == 0);
	Check(StrCat(what, ": no gun or pack twice"), multiplied == 0);
}

// ---- Old saves ----------------------------------------------------------------------------------------------

struct OldItem {
	std::string where;
	int slot = 0;
	int index = 0;
	uint32_t seed = 0;
	int charges = 0;
	int durability = 0;
	int cursor = 0;
	std::string name;
};

struct OldSave {
	bool read = false;
	std::map<std::string, long long> values;
	std::vector<std::pair<int, int>> spells;
	std::vector<std::pair<int, int>> hotkeys; // id, type (slot = position)
	int rspell = -1;
	int rtype = 0;
	std::vector<OldItem> items;
	bool hasSpare = false;
	int groundLevel = -1;
	Point groundTile;
	int groundIndex = -1;
	uint32_t groundSeed = 0;
};

OldSave Old;

void ReadOld()
{
	const std::string path = paths::PrefPath() + "oldsave.txt";
	FILE *f = std::fopen(path.c_str(), "r");
	if (f == nullptr)
		return;
	char line[512];
	while (std::fgets(line, sizeof(line), f) != nullptr) {
		std::string text = line;
		while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
			text.pop_back();
		char key[32] = {};
		if (std::sscanf(text.c_str(), "%31s", key) != 1)
			continue;
		const std::string_view k = key;
		if (k == "item") {
			OldItem item;
			char where[16] = {};
			unsigned long seed = 0;
			int consumed = 0;
			if (std::sscanf(text.c_str(), "item %15s %d %d %lu %d %d %d %n", where, &item.slot, &item.index, &seed, &item.charges, &item.durability, &item.cursor, &consumed) >= 7) {
				item.where = where;
				item.seed = static_cast<uint32_t>(seed);
				item.name = text.substr(static_cast<size_t>(consumed));
				Old.hasSpare = Old.hasSpare || item.where == "spare";
				Old.items.push_back(item);
			}
		} else if (k == "spell") {
			int id = 0;
			int level = 0;
			if (std::sscanf(text.c_str(), "spell %d %d", &id, &level) == 2)
				Old.spells.emplace_back(id, level);
		} else if (k == "hotkey") {
			int slot = 0;
			int id = 0;
			int type = 0;
			if (std::sscanf(text.c_str(), "hotkey %d %d %d", &slot, &id, &type) == 3)
				Old.hotkeys.emplace_back(id, type);
		} else if (k == "rspell") {
			std::sscanf(text.c_str(), "rspell %d %d", &Old.rspell, &Old.rtype);
		} else if (k == "ground") {
			int x = 0;
			int y = 0;
			unsigned long seed = 0;
			if (std::sscanf(text.c_str(), "ground %d %d %d %d %lu", &Old.groundLevel, &x, &y, &Old.groundIndex, &seed) == 5) {
				Old.groundTile = { x, y };
				Old.groundSeed = static_cast<uint32_t>(seed);
			}
		} else if (k == "weaponset") {
			Old.hasSpare = true;
			long long value = 0;
			std::sscanf(text.c_str(), "weaponset %lld", &value);
			Old.values[key] = value;
		} else if (k != "build") {
			long long value = 0;
			if (std::sscanf(text.c_str() + k.size(), " %lld", &value) == 1)
				Old.values[key] = value;
		} else {
			LogInfo("AUTOTEST saves old save from build {}", text.substr(6));
		}
	}
	std::fclose(f);
	Old.read = true;
}

/** K1: a spell an older save knows -> the ability it becomes (same as loadsave.cpp). */
SpellID K1(SpellID spell)
{
	switch (spell) {
	case FalloutSmallGuns:
	case SpellID::Firebolt:
	case SpellID::Fireball:
	case SpellID::Inferno:
	case SpellID::FlameWave:
	case SpellID::BloodStar:
		return FalloutSmallGuns;
	case FalloutFirstAid:
	case SpellID::HolyBolt:
	case SpellID::Healing:
	case SpellID::HealOther:
	case SpellID::Resurrect:
		return FalloutFirstAid;
	case FalloutRepair:
	case SpellID::Guardian:
	case SpellID::Golem:
	case SpellID::StoneCurse:
	case SpellID::Telekinesis:
		return FalloutRepair;
	case FalloutOutdoorsman:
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

Item *OldPlace(const OldItem &item)
{
	Player &player = *MyPlayer;
	if (item.where == "body" && item.slot >= 0 && item.slot < NUM_INVLOC)
		return &player.InvBody[item.slot];
	if (item.where == "inv" && item.slot >= 0 && item.slot < player._pNumInv)
		return &player.InvList[item.slot];
	if (item.where == "belt" && item.slot >= 0 && item.slot < MaxBeltItems)
		return &player.SpdList[item.slot];
	if (item.where == "stash" && item.slot >= 0 && static_cast<size_t>(item.slot) < Stash.stashList.size())
		return &Stash.stashList[item.slot];
	if (item.where == "spare" && item.slot >= 0 && item.slot < 2)
		return &player.falloutSpareHands[item.slot];
	return nullptr;
}

long long OldValue(const char *key)
{
	const auto found = Old.values.find(key);
	return found != Old.values.end() ? found->second : -9999;
}

void CheckOldLoaded(Player &player)
{
	Check("old save record read", Old.read);
	Check("old save loaded as a game (not a new hero)", gbValidSaveFile);
	LogInfo("AUTOTEST saves old hero '{}' level={} clvl={} exp={} str={} mag={} dex={} vit={} statpts={} mana={}/{} caps={} stash caps={}", player._pName, currlevel,
	    player.getCharacterLevel(), player._pExperience, player._pBaseStr, player._pBaseMag, player._pBaseDex, player._pBaseVit, player._pStatPts, player._pMana.whole(),
	    player._pMaxMana.whole(), player._pGold, Stash.gold);
	Check("dungeon level kept", currlevel == OldValue("level"));
	Check("character level and experience kept", player.getCharacterLevel() == OldValue("clvl") && player._pExperience == OldValue("exp"));
	Check("base attributes and stat points kept", player._pBaseStr == OldValue("str") && player._pBaseMag == OldValue("mag") && player._pBaseDex == OldValue("dex")
	        && player._pBaseVit == OldValue("vit") && player._pStatPts == OldValue("statpts"));
	Check("base life kept", player._pMaxHPBase.whole() == OldValue("maxhpbase") && player._pHPBase.whole() == OldValue("hpbase"));
	if (OldValue("vanilla") == 1) {
		// A Diablo save (mod off): its mana was never radiation, so the hero starts clean (FalloutCalcRads).
		LogInfo("AUTOTEST saves Diablo mana {}/{} -> {}/{}", OldValue("mana"), OldValue("maxmana"), player._pMana.whole(), player._pMaxMana.whole());
		Check("radiation starts clean (Diablo mana save)", OldValue("maxmana") != 1000 && player._pMana.whole() == 1000 && player._pMaxMana.whole() == 1000);
	} else {
		Check("radiation kept (mana field, maximum 1000)", player._pMana.whole() == OldValue("mana") && player._pMaxMana.whole() == 1000 && OldValue("maxmana") == 1000);
	}
	Check("caps kept (backpack and stash)", player._pGold == OldValue("gold") && Stash.gold == OldValue("stashgold"));

	// Spells -> abilities through K1.
	std::map<int, int> expected;
	for (const auto &[id, level] : Old.spells) {
		const int target = static_cast<int>(K1(static_cast<SpellID>(id)));
		expected[target] = std::max(expected[target], std::min(level, static_cast<int>(FalloutMaxSkillLevel())));
	}
	int wrong = 0;
	for (int i = 1; i < 64; i++) {
		const auto found = expected.find(i);
		const int want = found != expected.end() ? found->second : 0;
		const bool known = (player._pMemSpells & GetSpellBitmask(static_cast<SpellID>(i))) != 0;
		if (player._pSplLvl[i] != want || known != (want != 0)) {
			LogInfo("AUTOTEST saves ability {} level={} known={} expected {}", i, player._pSplLvl[i], known, want);
			wrong++;
		} else if (want != 0) {
			LogInfo("AUTOTEST saves ability {} level={} (from the old spells)", i, want);
		}
	}
	Check("old spells mapped to abilities (K1)", wrong == 0 && !expected.empty());
	const auto mappedBinding = [](int id, int type, SpellID &wantId, SpellType &wantType) {
		wantId = static_cast<SpellID>(id);
		wantType = static_cast<SpellType>(type);
		if (!IsValidSpell(wantId) || wantType > SpellType::LAST) { // An empty binding reads as Invalid/Invalid (SanitizeBinding).
			wantId = SpellID::Invalid;
			wantType = SpellType::Invalid;
			return;
		}
		if (wantType != SpellType::Spell)
			return;
		wantId = K1(wantId);
		if (wantId == FalloutSmallGuns) {
			wantId = SpellID::Invalid;
			wantType = SpellType::Invalid;
		}
	};
	SpellID wantId;
	SpellType wantType;
	mappedBinding(Old.rspell, Old.rtype, wantId, wantType);
	LogInfo("AUTOTEST saves readied {} type {} (old {} type {})", static_cast<int>(player._pRSpell), static_cast<int>(player._pRSplType), Old.rspell, Old.rtype);
	Check("readied spell mapped", player._pRSpell == wantId && player._pRSplType == wantType);
	int hotkeysWrong = 0;
	for (size_t i = 0; i < Old.hotkeys.size() && i < NumHotkeys; i++) {
		mappedBinding(Old.hotkeys[i].first, Old.hotkeys[i].second, wantId, wantType);
		if (player._pSplHotKey[i] != wantId || player._pSplTHotKey[i] != wantType) {
			LogInfo("AUTOTEST saves hotkey {} is {} type {}, expected {} type {}", i, static_cast<int>(player._pSplHotKey[i]), static_cast<int>(player._pSplTHotKey[i]),
			    static_cast<int>(wantId), static_cast<int>(wantType));
			hotkeysWrong++;
		}
	}
	Check("hotkeys mapped (passive Small Guns unbound)", hotkeysWrong == 0);

	// Items: same place, item index and seed; every gun full.
	int missing = 0;
	int guns = 0;
	int notFull = 0;
	for (const OldItem &old : Old.items) {
		const Item *item = OldPlace(old);
		const bool same = item != nullptr && !item->isEmpty() && item->IDidx == old.index && item->_iSeed == old.seed;
		if (!same) {
			LogInfo("AUTOTEST saves item {} {} '{}' idx={} seed={} missing or changed", old.where, old.slot, old.name, old.index, old.seed);
			missing++;
			continue;
		}
		const bool gun = FalloutIsGun(*item);
		LogInfo("AUTOTEST saves item {} {} '{}' -> '{}' idx={} curs {} -> {} dur {} -> {}{}", old.where, old.slot, old.name, item->_iIName, static_cast<int>(item->IDidx), old.cursor,
		    static_cast<int>(item->_iCurs), old.durability, item->_iDurability,
		    gun ? StrCat(" magazine ", FalloutMagazine(*item), "/", FalloutMagazineSize(*item)) : std::string());
		if (item->_iDurability != old.durability)
			missing++;
		if (gun) {
			guns++;
			// A build before the ammunition saved no shots fired (0): the magazine is full. A later one keeps its count.
			notFull += item->_iCharges == old.charges && FalloutMagazine(*item) == FalloutMagazineSize(*item) - old.charges ? 0 : 1;
		}
	}
	Check("every item in hands, body, backpack, belt, stash (and spare set) kept", missing == 0 && !Old.items.empty());
	Check(OldValue("reserve") < 0 ? "every existing gun has a full magazine" : "every gun keeps its saved magazine", guns > 0 && notFull == 0);
	int carried = 0;
	ForEachCarried([&](const Item &item) { carried += item.isEmpty() ? 0 : 1; });
	LogInfo("AUTOTEST saves items carried now {} (record {}), guns {}", carried, Old.items.size(), guns);
	Check("no item added or lost", carried == static_cast<int>(Old.items.size()));
	if (!Old.hasSpare) {
		Check("second weapon set empty, set 1 in hand", player.falloutSpareHands[0].isEmpty() && player.falloutSpareHands[1].isEmpty() && player.falloutWeaponSet == 0);
	} else {
		Check("saved weapon set in hand", player.falloutWeaponSet == OldValue("weaponset"));
	}
	LogInfo("AUTOTEST saves ammo reserve={} tier={} start={} member_in_save={} unreadable={}", player.falloutAmmo, player.falloutAmmoTier, FalloutAmmoStart(),
	    FalloutAutotestHasAmmoMember(gSaveNumber), FalloutAmmoUnreadable());
	if (OldValue("reserve") < 0) {
		Check("start reserve given (no member yet)", player.falloutAmmo == FalloutAmmoStart() && player.falloutAmmoTier == 0 && !FalloutAutotestHasAmmoMember(gSaveNumber)
		        && !FalloutAmmoUnreadable());
	} else {
		Check("saved reserve kept (no start reserve on top)", player.falloutAmmo == OldValue("reserve") && FalloutAutotestHasAmmoMember(gSaveNumber) && !FalloutAmmoUnreadable());
	}
	const Item &chest = player.InvBody[INVLOC_CHEST];
	LogInfo("AUTOTEST saves armor '{}' curs={} look={}", chest.isEmpty() ? "-" : chest._iIName, chest.isEmpty() ? -1 : static_cast<int>(chest._iCurs), FalloutArmorChar(player, 'l', false));
}

int ReloadsBefore = 0;
int Rounds2 = 0;
Snapshot Saved;
int Round = 0;

void FireHeld(Player &player, bool on)
{
	if (on) {
		pcursmonst = -1;
		sgbMouseDown = CLICK_LEFT;
		LastPlayerAction = PlayerActionType::Attack;
		cursPosition = player.position.tile + Displacement { 1, 0 } * 3;
		NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, cursPosition);
	} else {
		sgbMouseDown = CLICK_NONE;
		LastPlayerAction = PlayerActionType::None;
	}
}

void Calm(Player &player)
{
	for (size_t i = 0; i < ActiveMonsterCount; i++)
		Monsters[ActiveMonsters[i]].mode = MonsterMode::Petrified; // Nobody hits the hero or walks into the line of fire.
	if (!player.hasNoLife())
		player._pHitPoints = player._pMaxHP;
}

int GroundSeed(uint32_t seed)
{
	for (uint8_t i = 0; i < ActiveItemCount; i++) {
		if (Items[ActiveItems[i]]._iSeed == seed)
			return ActiveItems[i];
	}
	return -1;
}


/**
 * FALLOUT_AUTOTEST_SAVES=makevanilla with the mod off ([Mods] fallout=0) and FALLOUT_START_LEVEL=2: a mid-game Diablo
 * hero (spells beyond the five Fallout skills, Diablo mana, Diablo items, stash, a bow lying on level 2) saved on level 3,
 * with oldsave.txt for =old.
 */
int FirstItem(bool (*pred)(const ItemData &))
{
	for (size_t i = 0; i < IDI_NUM_DEFAULT_ITEMS; i++) {
		if (pred(AllItemsList[i]))
			return static_cast<int>(i);
	}
	return -1;
}

std::string Record(const char *where, int slot, const Item &item)
{
	if (item.isEmpty())
		return {};
	return StrCat("item ", where, " ", slot, " ", static_cast<int>(item.IDidx), " ", item._iSeed, " ", item._iCharges, " ", item._iDurability, " ",
	    static_cast<int>(item._iCurs), " ", item._iIName, "\n");
}

Point MakerTile;
uint32_t MakerSeed = 0;
int MakerIndex = -1;

void AutotestMakeVanilla(Player &player, int tick)
{
	if (tick == 16) {
		Check("mod off", !IsFalloutModActive());
		Check("dungeon level 2", currlevel == 2);
		for (int i = 0; i < 7; i++)
			NextPlrLevel(player);
		player._pExperience = GetNextExperienceThresholdForLevel(player.getCharacterLevel() - 1) + 77;
		player._pBaseStr = 80;
		player._pBaseMag = 40;
		player._pBaseDex = 55;
		player._pBaseVit = 45;
		player._pStatPts = 4;
		const std::pair<SpellID, int> learned[] = { { SpellID::Firebolt, 5 }, { SpellID::Healing, 2 }, { SpellID::Lightning, 3 }, { SpellID::FireWall, 2 },
			{ SpellID::TownPortal, 1 }, { SpellID::StoneCurse, 1 }, { SpellID::Phasing, 2 }, { SpellID::ManaShield, 1 }, { SpellID::Fireball, 7 },
			{ SpellID::Guardian, 1 }, { SpellID::ChainLightning, 3 }, { SpellID::FlameWave, 1 }, { SpellID::Inferno, 2 }, { SpellID::Golem, 1 },
			{ SpellID::Teleport, 2 }, { SpellID::HolyBolt, 4 }, { SpellID::BoneSpirit, 1 }, { SpellID::Nova, 1 }, { SpellID::Apocalypse, 1 } };
		for (const auto &[spell, level] : learned) {
			player._pMemSpells |= GetSpellBitmask(spell);
			player._pSplLvl[static_cast<int>(spell)] = static_cast<uint8_t>(level);
		}
		player._pRSpell = SpellID::Fireball;
		player._pRSplType = SpellType::Spell;
		player._pSplHotKey[0] = SpellID::Teleport;
		player._pSplTHotKey[0] = SpellType::Spell;
		player._pSplHotKey[1] = SpellID::BoneSpirit;
		player._pSplTHotKey[1] = SpellType::Spell;
		player._pSplHotKey[2] = SpellID::Golem;
		player._pSplTHotKey[2] = SpellType::Spell;
		const auto make = [&player](int idx, uint32_t seed) {
			Item item = Made(idx, seed);
			item._iStatFlag = player.CanUseItem(item);
			return item;
		};
		player.InvBody[INVLOC_HAND_LEFT] = make(IDI_ROGUE, 0x0D1AB001); // Short Bow
		player.InvBody[INVLOC_HAND_RIGHT].clear();
		const int armor = FirstItem([](const ItemData &d) { return d.iLoc == ILOC_ARMOR && d.itype == ItemType::MediumArmor && d.iMinStr > 0 && d.iMinStr <= 80 && d.dropRate > 0; });
		player.InvBody[INVLOC_CHEST] = make(armor, 0x0D1AB002);
		const int longBow = FirstItem([](const ItemData &d) { return d.itype == ItemType::Bow && d.iMinStr > 25 && d.dropRate > 0; });
		AutoPlaceItemInInventory(player, make(IDI_WARRIOR, 0x0D1AB003));
		AutoPlaceItemInInventory(player, make(longBow, 0x0D1AB004));
		const int scroll = FirstItem([](const ItemData &d) { return d.iMiscId == IMISC_SCROLLT && d.iSpell == SpellID::Fireball; });
		if (scroll >= 0)
			AutoPlaceItemInInventory(player, make(scroll, 0x0D1AB005));
		Item caps;
		MakeGoldStack(caps, 2345);
		AutoPlaceItemInInventory(player, caps);
		player._pGold = CalculateGold(player);
		AutoPlaceItemInStash(make(longBow, 0x0D1AB006), true);
		AutoPlaceItemInStash(make(armor, 0x0D1AB007), true);
		Stash.gold = 321;
		Stash.dirty = true;
		CalcPlrInv(player, true);
		player._pMana -= Fixed26_6::fromInt(7); // Some mana spent: not the full Diablo value either.
		player._pManaBase -= Fixed26_6::fromInt(7);
		Item lying = make(longBow, 0x0D1AB008);
		MakerSeed = lying._iSeed;
		MakerIndex = lying.IDidx;
		MakerTile = GetSuperItemLoc(player.position.tile);
		PlaceItemInWorld(std::move(lying), MakerTile);
		LogInfo("AUTOTEST saves Diablo hero set up: clvl={} mana={}/{} spells={}", player.getCharacterLevel(), player._pMana.whole(), player._pMaxMana.whole(), std::size(learned));
	}
	if (tick == 22)
		StartNewLvl(player, WM_DIABNEXTLVL, currlevel + 1);
	if (tick == 60) {
		Check("on level 3", currlevel == 3);
		SaveGame();
		std::string out = "build current, mod off\nvanilla 1\n";
		out += StrCat("slot ", gSaveNumber, "\nlevel ", currlevel, "\nclvl ", player.getCharacterLevel(), "\nexp ", player._pExperience, "\n");
		out += StrCat("str ", player._pBaseStr, "\nmag ", player._pBaseMag, "\ndex ", player._pBaseDex, "\nvit ", player._pBaseVit, "\nstatpts ", player._pStatPts, "\n");
		out += StrCat("hpbase ", player._pHPBase.whole(), "\nmaxhpbase ", player._pMaxHPBase.whole(), "\nmana ", player._pMana.whole(), "\nmaxmana ", player._pMaxMana.whole(), "\n");
		out += StrCat("gold ", player._pGold, "\nstashgold ", Stash.gold, "\n");
		for (int i = 1; i < 64; i++) {
			if ((player._pMemSpells & GetSpellBitmask(static_cast<SpellID>(i))) != 0)
				out += StrCat("spell ", i, " ", player._pSplLvl[i], "\n");
		}
		out += StrCat("rspell ", static_cast<int>(player._pRSpell), " ", static_cast<int>(player._pRSplType), "\n");
		for (int i = 0; i < 4; i++)
			out += StrCat("hotkey ", i, " ", static_cast<int>(player._pSplHotKey[i]), " ", static_cast<int>(player._pSplTHotKey[i]), "\n");
		for (int i = 0; i < NUM_INVLOC; i++)
			out += Record("body", i, player.InvBody[i]);
		for (int i = 0; i < player._pNumInv; i++)
			out += Record("inv", i, player.InvList[i]);
		for (int i = 0; i < MaxBeltItems; i++)
			out += Record("belt", i, player.SpdList[i]);
		for (size_t i = 0; i < Stash.stashList.size(); i++)
			out += Record("stash", static_cast<int>(i), Stash.stashList[i]);
		out += StrCat("ground 2 ", MakerTile.x, " ", MakerTile.y, " ", MakerIndex, " ", MakerSeed, "\n");
		const std::string path = paths::PrefPath() + "oldsave.txt";
		FILE *f = std::fopen(path.c_str(), "w");
		Check("record written", f != nullptr);
		if (f != nullptr) {
			std::fputs(out.c_str(), f);
			std::fclose(f);
		}
		Finish("saves makevanilla");
	}
}

void AutotestOld(Player &player, int tick)
{
	Since++;
	if (tick > 4000) {
		Check("finished in time", false);
		Finish("saves old");
		return;
	}
	switch (Step) {
	case 0:
		ReadOld();
		CheckOldLoaded(player);
		Next();
		break;
	case 1: // Fire until a reload took rounds out of the reserve: the reserve is no longer the start reserve.
		Calm(player);
		if (Since == 0) {
			ReloadsBefore = FalloutReloadsCompleted();
			Rounds2 = CarriedRounds();
			const Item *gun = FalloutHandGun(player);
			LogInfo("AUTOTEST saves firing '{}' magazine {}/{} per shot {} reserve {}", gun != nullptr ? gun->_iIName : "-", gun != nullptr ? FalloutMagazine(*gun) : 0,
			    gun != nullptr ? FalloutMagazineSize(*gun) : 0, gun != nullptr ? FalloutRoundsPerShot(*gun) : 0, player.falloutAmmo);
			Check("a usable gun in hand", gun != nullptr && gun->_iStatFlag);
			FireHeld(player, true);
		}
		if (FalloutReloadsCompleted() > ReloadsBefore) {
			FireHeld(player, false);
			LogInfo("AUTOTEST saves reloaded after {} ticks: reserve {}", Since, player.falloutAmmo);
			Check("a reload took rounds from the reserve", player.falloutAmmo < (OldValue("reserve") < 0 ? FalloutAmmoStart() : OldValue("reserve")));
			Next();
		} else if (Since > 900) {
			FireHeld(player, false);
			Check("a reload within 900 ticks", false);
			Next();
		}
		break;
	case 2: // Save and load, three times.
		Calm(player);
		if (Since == 6) {
			Saved = Take();
			LogSnapshot(StrCat("before save ", Round + 1), Saved);
			SaveGame();
			Check("the save has the ammo member now", FalloutAutotestHasAmmoMember(gSaveNumber));
			gamemenu_load_game(true);
		}
		if (Since == 14) {
			Compare(StrCat("loaded ", Round + 1), Saved);
			Check(StrCat("loaded ", Round + 1, ": no second start reserve"), player.falloutAmmo != FalloutAmmoStart() || Saved.reserve == FalloutAmmoStart());
			Round++;
			Since = -1;
			if (Round == 3)
				Next();
		}
		break;
	case 3: // The level where the gun lies: its level file.
		if (Since == 0) {
			Saved = Take();
			LogInfo("AUTOTEST saves to level {} for the gun lying there", Old.groundLevel);
			if (Old.groundLevel >= 1 && Old.groundLevel < currlevel)
				StartNewLvl(player, WM_DIABPREVLVL, Old.groundLevel);
		}
		if (Since == 40) {
			Calm(player);
			const int found = GroundSeed(Old.groundSeed);
			LogInfo("AUTOTEST saves level {} gun lying: index={} at ({},{}) expected ({},{}) charges={}", currlevel, found, found >= 0 ? Items[found].position.x : -1,
			    found >= 0 ? Items[found].position.y : -1, Old.groundTile.x, Old.groundTile.y, found >= 0 ? Items[found]._iCharges : -1);
			Check("old level file loaded with the gun lying where it was, full",
			    currlevel == Old.groundLevel && found >= 0 && Items[found].IDidx == Old.groundIndex && Items[found].position == Old.groundTile
			        && FalloutMagazine(Items[found]) == FalloutMagazineSize(Items[found]));
			Compare("after going up", Saved, false);
			Saved = Take();
			SaveGame();
			gamemenu_load_game(true);
		}
		if (Since == 48) {
			Compare("level of the lying gun saved and loaded", Saved);
			StartNewLvl(player, WM_DIABNEXTLVL, currlevel + 1);
		}
		if (Since == 90) {
			Compare("down again", Saved, false);
			Check("back on the saved level", currlevel == OldValue("level"));
			Saved = Take();
			SaveGame();
			gamemenu_load_game(true);
		}
		if (Since == 98) {
			Compare("final save and load", Saved);
			Finish("saves old");
		}
		break;
	}
}

// ---- Special cases (9.2) in one profile -------------------------------------------------------------------

constexpr uint32_t SeedA = 0x5AFE0001; // 10mm pistol in hand
constexpr uint32_t SeedB = 0x5AFE0002; // hunting rifle in the backpack, dropped, picked up, sold
constexpr uint32_t SeedC = 0x5AFE0003; // 10mm pistol in the stash
constexpr uint32_t SeedD = 0x5AFE0004; // 10mm pistol in the spare set
constexpr uint32_t SeedP = 0x5AFE0005; // small pack lying

Item *FindSeed(uint32_t seed)
{
	Item *found = nullptr;
	ForEachCarried([&](Item &item) {
		if (!item.isEmpty() && item._iSeed == seed)
			found = &item;
	});
	if (found == nullptr) {
		const int ground = GroundSeed(seed);
		if (ground >= 0)
			found = &Items[ground];
	}
	return found;
}

int ChargesOf(uint32_t seed)
{
	const Item *item = FindSeed(seed);
	return item != nullptr ? item->_iCharges : -1;
}

int StashSeedIndex(uint32_t seed)
{
	for (size_t i = 0; i < Stash.stashList.size(); i++) {
		if (!Stash.stashList[i].isEmpty() && Stash.stashList[i]._iSeed == seed)
			return static_cast<int>(i);
	}
	return -1;
}

Snapshot Base;
int Expected = 0; // Total rounds the steps should keep.
int Sub = 0;
uint32_t BoughtSeed = 0;

int Total()
{
	return CarriedRounds() + GroundRounds();
}

void Rebase(std::string_view why)
{
	Expected = Total();
	LogInfo("AUTOTEST saves rounds rebased ({}): total={}", why, Expected);
}

void CheckTotal(std::string_view what)
{
	const int total = Total();
	LogInfo("AUTOTEST saves rounds {}: total={} expected={} reserve={}", what, total, Expected, MyPlayer->falloutAmmo);
	Check(StrCat(what, ": no round made or lost"), total == Expected);
}

/** Save and load, then compare (2 calls: Since 0 and Since 8 of the caller's step). @return true when done. */
bool SaveLoadCompare(std::string_view what, int since)
{
	if (since == 0) {
		Saved = Take();
		SaveGame();
		gamemenu_load_game(true);
	}
	if (since == 8) {
		Compare(what, Saved);
		CheckTotal(what);
		return true;
	}
	return false;
}

int StoreIndexOf(uint32_t seed)
{
	for (int i = 0; i < CurrentItemIndex && i < 48; i++) {
		if (!PlayerItems[i].isEmpty() && PlayerItems[i]._iSeed == seed)
			return i;
	}
	return -1;
}

bool InStoreLists(uint32_t seed)
{
	bool found = BoyItem._iSeed == seed && !BoyItem.isEmpty();
	for (const Item &item : SmithItems)
		found = found || item._iSeed == seed;
	for (const Item &item : PremiumItems)
		found = found || (!item.isEmpty() && item._iSeed == seed);
	for (const Item &item : WitchItems)
		found = found || item._iSeed == seed;
	for (const Item &item : HealerItems)
		found = found || item._iSeed == seed;
	return found;
}

void AutotestCases(Player &player, int tick)
{
	Since++;
	if (tick > 4000) {
		Check("finished in time", false);
		Finish("saves cases");
		return;
	}
	if (!player.hasNoLife())
		player._pHitPoints = player._pMaxHP;
	switch (Step) {
	case 0: {
		Check("town", leveltype == DTYPE_TOWN);
		player._pBaseStr = player._pStrength = 250;
		player._pBaseDex = player._pDexterity = 250;
		const int pistol = IndexOf("10mm Pistol");
		const int rifle = IndexOf("Hunting Rifle");
		Check("10mm Pistol and Hunting Rifle rows", pistol >= 0 && rifle >= 0);
		Item a = Made(pistol, SeedA);
		a._iCharges = 4;
		player.InvBody[INVLOC_HAND_LEFT] = a;
		player.InvBody[INVLOC_HAND_RIGHT].clear();
		Item b = Made(rifle, SeedB);
		b._iCharges = 3;
		Check("rifle into the backpack", AutoPlaceItemInInventory(player, b));
		Item c = Made(pistol, SeedC);
		c._iCharges = 5;
		Check("pistol into the stash", AutoPlaceItemInStash(c, true));
		Item d = Made(pistol, SeedD);
		d._iCharges = 1;
		player.falloutSpareHands[0] = d;
		player.falloutSpareHands[1].clear();
		player.falloutWeaponSet = 0;
		Item caps;
		MakeGoldStack(caps, 5000);
		AutoPlaceItemInInventory(player, caps);
		player._pGold = CalculateGold(player);
		player.falloutAmmo = 50;
		PlaceItemInWorld(Made(FalloutAmmoPackIndex(0), SeedP), GetSuperItemLoc(player.position.tile + Displacement { 2, 0 }));
		CalcPlrInv(player, true);
		Rebase("set up: magazines 8/12 in hand, 3 of 5 rifle shots fired in the backpack, 7/12 in the stash, 11/12 in the spare set, a pack lying, 50 in reserve");
		LogSnapshot("set up", Take());
		Check("pack lying", GroundSeed(SeedP) >= 0);
		Next();
	} break;
	case 1: // Repeated save and load.
		if (SaveLoadCompare(StrCat("save and load ", Sub + 1), Since)) {
			Since = -1;
			if (++Sub == 3) {
				Sub = 0;
				Next();
			}
		}
		break;
	case 2: // Drop the half-empty rifle as a click does (cursor, CMD_PUTITEM), save and load with it lying, pick it up.
		if (Since == 0) {
			for (int i = 0; i < player._pNumInv; i++) {
				if (player.InvList[i]._iSeed == SeedB) {
					player.HoldItem = player.InvList[i];
					player.RemoveInvItem(i);
					break;
				}
			}
			NewCursor(player.HoldItem);
			IsStashOpen = true;
			CloseStash(); // Drops the cursor's item next to the hero.
		}
		if (Since == 12) {
			const int lying = GroundSeed(SeedB);
			LogInfo("AUTOTEST saves rifle dropped: lying={} charges={}", lying >= 0, ChargesOf(SeedB));
			Check("dropped rifle lies with its 3 shots fired", lying >= 0 && Items[lying]._iCharges == 3 && player.HoldItem.isEmpty());
			CheckTotal("dropped");
		}
		if (Since >= 13 && Since <= 21 && SaveLoadCompare("saved and loaded with the rifle lying", Since - 13)) {
			const int lying = GroundSeed(SeedB);
			if (lying >= 0)
				AutoGetItem(player, &Items[lying], lying);
		}
		if (Since == 30) {
			const Item *item = FindSeed(SeedB);
			const bool carried = item != nullptr && GroundSeed(SeedB) < 0;
			LogInfo("AUTOTEST saves rifle picked up: carried={} charges={}", carried, ChargesOf(SeedB));
			Check("picked up rifle keeps its 3 shots fired", carried && item->_iCharges == 3);
			CheckTotal("picked up");
			Next();
		}
		break;
	case 3: { // Slug: sell the half-empty rifle, buy a gun, repair, and Vesper's recharge.
		if (Since != 0)
			break;
		const int roundsB = Rounds(*FindSeed(SeedB));
		const int caps = player._pGold;
		StartStore(TalkID::SmithSell);
		const int idx = StoreIndexOf(SeedB);
		const int price = idx >= 0 ? PlayerItems[idx]._iIvalue : 0;
		bool confirmed = false;
		if (idx >= 0) {
			ScrollPos = idx;
			CurrentTextLine = 5;
			StoreEnter();
			confirmed = ActiveStore == TalkID::Confirm;
			CurrentTextLine = 18;
			StoreEnter();
		}
		ActiveStore = TalkID::None;
		LogInfo("AUTOTEST saves sold rifle: listed={} confirm={} price={} caps {} -> {} rounds in it {}", idx >= 0, confirmed, price, caps, player._pGold, roundsB);
		Check("half-empty rifle sold", idx >= 0 && confirmed && FindSeed(SeedB) == nullptr && player._pGold == caps + price);
		Check("the sold rifle is in no store list (no buy-back)", !InStoreLists(SeedB));
		Expected -= roundsB; // Rule: the rounds in a sold gun's magazine leave with it.
		CheckTotal("sold, its magazine left with it");

		// Buy a gun from Slug: a new item, its magazine full.
		int gunAt = -1;
		for (size_t i = FalloutSmithPinnedItems(); i < SmithItems.size(); i++) {
			if (FalloutIsGun(SmithItems[i]) && SmithItems[i]._iIvalue <= player._pGold) {
				gunAt = static_cast<int>(i);
				break;
			}
		}
		if (gunAt < 0) {
			LogInfo("AUTOTEST saves Slug offers no affordable gun today: purchase skipped");
		} else {
			BoughtSeed = SmithItems[gunAt]._iSeed;
			const int cost = SmithItems[gunAt]._iIvalue;
			const int before = player._pGold;
			StartStore(TalkID::SmithBuy);
			ScrollPos = gunAt;
			CurrentTextLine = 5;
			StoreEnter();
			const bool confirm = ActiveStore == TalkID::Confirm;
			CurrentTextLine = 18;
			StoreEnter();
			ActiveStore = TalkID::None;
			const Item *bought = FindSeed(BoughtSeed);
			LogInfo("AUTOTEST saves bought '{}' for {} caps: confirm={} carried={} magazine {}/{}", bought != nullptr ? bought->_iIName : "-", cost, confirm, bought != nullptr,
			    bought != nullptr ? FalloutMagazine(*bought) : 0, bought != nullptr ? FalloutMagazineSize(*bought) : 0);
			Check("bought gun carried, paid, magazine full", bought != nullptr && player._pGold == before - cost && bought->_iCharges == 0);
			if (bought != nullptr)
				Expected += Rounds(*bought); // Rule: a new gun comes full, paid at the store's price.
			CheckTotal("bought a gun");
		}

		// Repair the half-empty pistol in hand: durability back, magazine unchanged.
		Item &a = player.InvBody[INVLOC_HAND_LEFT];
		a._iDurability = 1;
		StartStore(TalkID::SmithRepair);
		const int repairAt = StoreIndexOf(SeedA);
		if (repairAt >= 0) {
			ScrollPos = repairAt;
			CurrentTextLine = 5;
			StoreEnter();
			CurrentTextLine = 18;
			StoreEnter();
		}
		ActiveStore = TalkID::None;
		LogInfo("AUTOTEST saves repaired pistol: listed={} durability {}/{} charges {}", repairAt >= 0, a._iDurability, a._iMaxDur, a._iCharges);
		Check("repair restores durability, not the magazine", repairAt >= 0 && a._iDurability == a._iMaxDur && a._iCharges == 4);

		// Vesper's recharge lists no gun (its charges count shots fired, a recharge would refill it for free).
		StartStore(TalkID::WitchRecharge);
		int gunsListed = 0;
		for (int i = 0; i < CurrentItemIndex && i < 48; i++)
			gunsListed += FalloutIsGun(PlayerItems[i]) ? 1 : 0;
		ActiveStore = TalkID::None;
		LogInfo("AUTOTEST saves Vesper's recharge list: {} items, {} guns", CurrentItemIndex, gunsListed);
		Check("no gun to recharge", gunsListed == 0);
		CheckTotal("stores");
		Next();
	} break;
	case 4: // A swap while the empty pistol reloads: interrupted, nothing moved; back, the reload completes.
		if (Since == 0) {
			Item &a = player.InvBody[INVLOC_HAND_LEFT];
			a._iCharges = FalloutMagazineSize(a);
			Rebase("the test emptied the pistol's magazine");
		}
		if (Since == 3) {
			LogInfo("AUTOTEST saves reloading={} ({}/{})", FalloutReloading(), FalloutReloadDone(), FalloutReloadTotal());
			Check("empty pistol reloads by itself", FalloutReloading());
			Rounds2 = player.falloutAmmo;
			FalloutRequestWeaponSwap();
		}
		if (Since == 8) {
			LogInfo("AUTOTEST saves swapped mid-reload: set={} reloading={} reserve={} spare charges={}", player.falloutWeaponSet + 1, FalloutReloading(), player.falloutAmmo,
			    ChargesOf(SeedA));
			Check("swap interrupts the reload, nothing moved", player.falloutWeaponSet == 1 && !FalloutReloading() && player.falloutAmmo == Rounds2
			        && ChargesOf(SeedA) == FalloutMagazineSize(*FindSeed(SeedA)));
			CheckTotal("swapped mid-reload");
		}
		if (Since >= 9 && Since <= 17 && SaveLoadCompare("saved and loaded with the empty pistol in the spare set", Since - 9)) {
			ReloadsBefore = FalloutReloadsCompleted();
			FalloutRequestWeaponSwap();
		}
		if (Since > 20 && FalloutReloadsCompleted() > ReloadsBefore) {
			const Item &a = player.InvBody[INVLOC_HAND_LEFT];
			LogInfo("AUTOTEST saves reload done after the swap back: magazine {}/{} reserve {}", FalloutMagazine(a), FalloutMagazineSize(a), player.falloutAmmo);
			Check("pistol back in hand and reloaded", a._iSeed == SeedA && FalloutMagazine(a) > 0);
			CheckTotal("reloaded after the swap back");
			Next();
		} else if (Since > 400) {
			Check("reload after the swap back", false);
			Next();
		}
		break;
	case 5: // Save while reloading: the reload goes on after loading.
		if (Since == 0) {
			Item &a = player.InvBody[INVLOC_HAND_LEFT];
			a._iCharges = FalloutMagazineSize(a);
			Rebase("the test emptied the pistol's magazine again");
		}
		if (Since == 6) {
			Rounds2 = FalloutReloadDone();
			LogInfo("AUTOTEST saves saving mid-reload: {}/{}", FalloutReloadDone(), FalloutReloadTotal());
			Check("reloading when saved", FalloutReloading() && Rounds2 > 0);
			Saved = Take();
			SaveGame();
			ReloadsBefore = FalloutReloadsCompleted();
			gamemenu_load_game(true);
		}
		if (Since == 10) {
			LogInfo("AUTOTEST saves loaded mid-reload: reloading={} {}/{}", FalloutReloading(), FalloutReloadDone(), FalloutReloadTotal());
			Check("the reload goes on after loading", FalloutReloading() && FalloutReloadDone() >= Rounds2);
			Compare("loaded mid-reload", Saved);
			CheckTotal("loaded mid-reload");
		}
		if (Since > 10 && FalloutReloadsCompleted() > ReloadsBefore) {
			const Item &a = player.InvBody[INVLOC_HAND_LEFT];
			LogInfo("AUTOTEST saves reload done after loading: magazine {}/{} reserve {}", FalloutMagazine(a), FalloutMagazineSize(a), player.falloutAmmo);
			Check("reloaded after loading", FalloutMagazine(a) > 0);
			CheckTotal("reloaded after loading");
			Next();
		} else if (Since > 400) {
			Check("reload completes after loading", false);
			Next();
		}
		break;
	case 6: { // Phase 8/9 state: a pouch tier, learned abilities with cooldowns running, the stash gun taken out and put back.
		struct Ability {
			SpellID id;
			uint8_t level;
			int remaining;
			int total;
		};
		static const Ability Abilities[] = { { FalloutFirstAid, 3, 0, 0 }, { SpellID::Fireball, 2, 300, 400 }, { SpellID::Mana, 1, 0, 0 },
			{ SpellID::Jester, 4, 150, 160 }, { SpellID::Teleport, 5, 60, 160 } };
		static int saved[std::size(Abilities)];
		const auto checkAbilities = [&](std::string_view what) {
			int wrong = 0;
			for (size_t i = 0; i < std::size(Abilities); i++) {
				const Ability &a = Abilities[i];
				const size_t id = static_cast<size_t>(a.id);
				const int left = player.falloutCooldowns[id];
				const bool known = (player._pMemSpells & GetSpellBitmask(a.id)) != 0;
				// A cooldown runs on while the test waits: at most the saved value, at most 20 ticks less, its total kept.
				const bool cooldownOk = a.total == 0 ? left == 0 : (left <= saved[i] && left >= saved[i] - 20 && player.falloutCooldownTotals[id] == a.total);
				if (player._pSplLvl[id] != a.level || !known || !cooldownOk) {
					LogInfo("AUTOTEST saves ability {} level={} known={} cooldown={}/{} saved {}", id, player._pSplLvl[id], known, left, player.falloutCooldownTotals[id], saved[i]);
					wrong++;
				}
			}
			Check(StrCat(what, ": abilities, levels and running cooldowns kept"), wrong == 0);
			Check(StrCat(what, ": pouch tier 2 and its capacity kept"), player.falloutAmmoTier == 2 && FalloutAmmoCapacity(player) == FalloutAmmoCapacityAt(2));
		};
		const auto remember = [&]() {
			for (size_t i = 0; i < std::size(Abilities); i++)
				saved[i] = player.falloutCooldowns[static_cast<size_t>(Abilities[i].id)];
		};
		if (Since == 0) {
			player.falloutAmmoTier = 2;
			for (const Ability &a : Abilities) {
				const size_t id = static_cast<size_t>(a.id);
				player._pSplLvl[id] = a.level;
				player._pMemSpells |= GetSpellBitmask(a.id);
				player.falloutCooldowns[id] = a.remaining;
				player.falloutCooldownTotals[id] = a.total;
			}
			// The stash pistol into the backpack.
			for (size_t i = 0; i < Stash.stashList.size(); i++) {
				if (!Stash.stashList[i].isEmpty() && Stash.stashList[i]._iSeed == SeedC) {
					Item gun = Stash.stashList[i];
					Stash.RemoveStashItem(static_cast<StashStruct::StashCell>(i));
					Check("stash pistol into the backpack", AutoPlaceItemInInventory(player, gun));
					break;
				}
			}
			CalcPlrInv(player, true);
			Rebase("pouch tier 2 set, stash pistol carried");
			LogInfo("AUTOTEST saves phase 8/9 state: tier {} capacity {}", player.falloutAmmoTier, FalloutAmmoCapacity(player));
			remember();
		}
		if (Since >= 1 && Since <= 9 && SaveLoadCompare("pouch, abilities, stash pistol carried", Since - 1)) {
			checkAbilities("loaded with the stash pistol carried");
			Check("stash pistol carried with its 5 shots fired", ChargesOf(SeedC) == 5 && StashSeedIndex(SeedC) < 0);
			for (int i = 0; i < player._pNumInv; i++) {
				if (player.InvList[i]._iSeed == SeedC) {
					const Item gun = player.InvList[i];
					player.RemoveInvItem(i);
					Check("stash pistol back into the stash", AutoPlaceItemInStash(gun, true));
					break;
				}
			}
			remember();
		}
		if (Since >= 10 && Since <= 18 && SaveLoadCompare("pouch, abilities, stash pistol back", Since - 10)) {
			checkAbilities("loaded with the stash pistol back");
			Check("stash pistol in the stash with its 5 shots fired", StashSeedIndex(SeedC) >= 0 && ChargesOf(SeedC) == 5);
			remember();
		}
		if (Since >= 19 && Since <= 27 && SaveLoadCompare("pouch and abilities once more", Since - 19)) {
			checkAbilities("loaded once more");
			Next();
		}
	} break;
	case 7: // Repeated save and load once more.
		if (SaveLoadCompare(StrCat("final save and load ", Sub + 1), Since)) {
			Since = -1;
			if (++Sub == 3) {
				Check("stash pistol kept its 5 shots fired", ChargesOf(SeedC) == 5);
				Check("pack still lying", GroundSeed(SeedP) >= 0);
				Finish("saves cases");
			}
		}
		break;
	}
}

} // namespace

bool FalloutSavesAutotestActive()
{
	static const bool Active = std::getenv("FALLOUT_AUTOTEST_SAVES") != nullptr;
	return Active;
}

void FalloutAutotestSaves(Player &player, int tick)
{
	static const std::string Mode = std::getenv("FALLOUT_AUTOTEST_SAVES") != nullptr ? std::getenv("FALLOUT_AUTOTEST_SAVES") : "";
	if (Mode == "old")
		AutotestOld(player, tick);
	else if (Mode == "cases")
		AutotestCases(player, tick);
	else if (Mode == "makevanilla")
		AutotestMakeVanilla(player, tick);
	else if (Mode == "stress")
		FalloutAutotestStress(player, tick);
	else if (tick == 16) {
		LogInfo("AUTOTEST FAIL saves: unknown mode '{}' (old, cases, stress, makevanilla)", Mode);
		diablo_quit(1);
	}
}

} // namespace devilution
