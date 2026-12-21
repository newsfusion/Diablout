/** Three runs in a shared disposable town profile. Disable Fallout for the middle run. */
#include <string_view>

#include "diablo.h"
#include "fallout_gear.hpp"
#include "gamemenu.h"
#include "inv.h"
#include "items.h"
#include "loadsave.h"
#include "menu.h"
#include "pfile.h"
#include "player.h"
#include "qol/stash.h"
#include "spells.h"
#include "utils/log.hpp"

namespace devilution {
namespace {

constexpr uint32_t PackManualSeed = 0x5EED0937;
constexpr uint32_t PackPotionSeed = 0x5EED0938;
constexpr uint32_t StashManualSeed = 0x5EED0939;
constexpr uint32_t StashPotionSeed = 0x5EED093A;

Item Seeded(_item_indexes index, uint32_t seed)
{
	Item item;
	InitializeItem(item, index);
	item._iSeed = seed;
	if (index == IDI_BOOK1) {
		// Homing Shot's manual: ability id 37-39, a slot Diablo's own books never use.
		item._iSpell = SpellID::Jester;
		item._iMinMag = GetSpellData(SpellID::Jester).minInt;
		FalloutNameBook(item);
	}
	return item;
}

/** A manual 37-39 and a potion after it, in the backpack and the stash: what is there, and is anything misaligned? */
bool CheckManuals(const Player &player, std::string_view mode)
{
	const auto find = [](const Item *begin, const Item *end, uint32_t seed) -> const Item * {
		for (const Item *item = begin; item != end; ++item)
			if (!item->isEmpty() && item->_iSeed == seed)
				return item;
		return nullptr;
	};
	const Item *packBook = find(player.InvList, player.InvList + player._pNumInv, PackManualSeed);
	const Item *packPotion = find(player.InvList, player.InvList + player._pNumInv, PackPotionSeed);
	const Item *stashBook = find(Stash.stashList.data(), Stash.stashList.data() + Stash.stashList.size(), StashManualSeed);
	const Item *stashPotion = find(Stash.stashList.data(), Stash.stashList.data() + Stash.stashList.size(), StashPotionSeed);
	int empty = 0;
	for (int i = 0; i < player._pNumInv; ++i)
		empty += player.InvList[i].isEmpty() ? 1 : 0;
	for (const Item &item : Stash.stashList)
		empty += item.isEmpty() ? 1 : 0;
	LogInfo("AUTOTEST stats {} manuals: pack book={} spell={} potion={} stash book={} spell={} potion={} empty={}", mode, packBook != nullptr,
	    packBook != nullptr ? static_cast<int>(packBook->_iSpell) : -1, packPotion != nullptr, stashBook != nullptr,
	    stashBook != nullptr ? static_cast<int>(stashBook->_iSpell) : -1, stashPotion != nullptr, empty);
	const auto report = [&](std::string_view what, bool good) {
		LogInfo("AUTOTEST stats {} {}: {}", mode, what, good ? "ok" : "FAIL");
		return good;
	};
	bool good = report("no item shifted or left empty", packPotion != nullptr && packPotion->IDidx == IDI_HEAL && stashPotion != nullptr && stashPotion->IDidx == IDI_HEAL && empty == 0);
	if (mode == "modoff")
		return good; // Diablo has no row for the manual: it may be gone, but nothing after it may shift.
	// Known loss (like the appended guns and armor): the mod-off run saved without the backpack manual.
	if (mode == "prepare")
		good &= report("manual 37-39 in the backpack", packBook != nullptr && packBook->_iSpell == SpellID::Jester);
	else
		good &= report("manual 37-39 in the backpack dropped by the mod-off save (expected known loss)", packBook == nullptr);
	good &= report("manual 37-39 in the stash intact", stashBook != nullptr && stashBook->_iSpell == SpellID::Jester);
	return good;
}

} // namespace

void FalloutAutotestStats(Player &player, int tick, std::string_view mode)
{
	if (tick == 16 && mode != "prepare") {
		gSaveNumber = 0;
		gamemenu_load_game(true);
		return;
	}
	if (tick != (mode == "prepare" ? 16 : 24))
		return;

	bool ok = gSaveNumber == 0 && FalloutGearActive() == (mode != "modoff");
	auto check = [&](const Player &hero, int magic, int dexterity, int strength, int points) {
		LogInfo("AUTOTEST stats {} INT={} DEX={} STR={} unspent={}", mode, hero._pBaseMag, hero._pBaseDex, hero._pBaseStr, hero._pStatPts);
		ok &= hero._pBaseMag == magic && hero._pBaseDex == dexterity && hero._pBaseStr == strength && hero._pStatPts == points;
	};
	if (mode == "prepare") {
		player._pBaseMag = player._pBaseDex = 100;
		player._pBaseStr = 30;
		player._pStatPts = 2;
		player._pSplLvl[static_cast<size_t>(SpellID::Jester)] = 3;
		player._pMemSpells |= GetSpellBitmask(SpellID::Jester);
		player._pSplHotKey[0] = SpellID::Jester;
		player._pSplTHotKey[0] = SpellType::Spell;
		ok &= AutoPlaceItemInInventory(player, Seeded(IDI_BOOK1, PackManualSeed));
		ok &= AutoPlaceItemInInventory(player, Seeded(IDI_HEAL, PackPotionSeed));
		Stash = {};
		ok &= AutoPlaceItemInStash(Seeded(IDI_BOOK1, StashManualSeed), true);
		ok &= AutoPlaceItemInStash(Seeded(IDI_HEAL, StashPotionSeed), true);
		Stash.dirty = true;
		CalcPlrInv(player, false);
		SaveGame();
		check(player, 100, 100, 30, 2);
	} else if (mode == "modoff") {
		check(player, 50, 60, 30, 2);
		// Simulate losing two DEX to a shrine and spending one point each on DEX and STR.
		player._pBaseDex = 59;
		player._pBaseStr = 31;
		player._pStatPts = 0;
		CalcPlrInv(player, false);
		SaveGame();
	} else {
		check(player, 100, 99, 31, 0);
		ok &= player._pSplHotKey[0] == SpellID::Jester && player._pSplLvl[static_cast<size_t>(SpellID::Jester)] == 3;
		SaveGame();
	}
	ok &= CheckManuals(player, mode);
	Player copy {};
	pfile_read_player_from_save(gSaveNumber, copy);
	check(copy, player._pBaseMag, player._pBaseDex, player._pBaseStr, player._pStatPts);
	LogInfo("AUTOTEST {} stats {}", ok ? "PASS" : "FAIL", mode);
	diablo_quit(ok ? 0 : 1);
}

} // namespace devilution
