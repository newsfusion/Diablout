/** Phase 9 integration tests. Only run with FALLOUT_AUTOTEST_SKILLS=1 in a disposable profile. */
#include "fallout_kick.hpp"
#include "fallout_skills.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "capture.h"
#include "control/control.hpp"
#include "cursor.h"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "engine/backbuffer_state.hpp"
#include "fallout_gear.hpp"
#include "fallout_rads.hpp"
#include "gamemenu.h"
#include "inv.h"
#include "items.h"
#include "levels/gendung.h"
#include "loadsave.h"
#include "msg.h"
#include "menu.h"
#include "pack.h"
#include "panels/spell_list.hpp"
#include "pfile.h"
#include "player.h"
#include "spells.h"
#include "utils/log.hpp"

namespace devilution {
namespace {

int Failures = 0;

void Check(std::string_view what, bool ok)
{
	LogInfo("AUTOTEST skills {}: {}", what, ok ? "ok" : "FAIL");
	if (!ok)
		++Failures;
}

void Shot(std::string_view name)
{
	ClrDiabloMsg();
	RedrawEverything();
	LogInfo("AUTOTEST screenshot {}", name);
	CaptureScreen();
}

void Finish()
{
	LogInfo("AUTOTEST {} skills failures={}", Failures == 0 ? "PASS" : "FAIL", Failures);
	diablo_quit(Failures == 0 ? 0 : 1);
}

void CheckManual(Player &player)
{
	Item manual;
	GetItemAttrs(manual, IDI_BOOK1, 1);
	manual._iSeed = 123456;
	manual._iCreateInfo = 1;
	manual._iSpell = SpellID::Jester;
	FalloutNameBook(manual);
	manual.updateRequiredStatsCacheForPlayer(player);
	Check("advanced manual requires INT", !player.CanUseItem(manual));
	player._pMagic = 100;
	manual.updateRequiredStatsCacheForPlayer(player);
	Check("advanced manual readable", player.CanUseItem(manual));
	ItemPack packed;
	PackItem(packed, manual, false);
	Item copy;
	UnPackItem(packed, player, copy, false);
	Check("manual keeps identity in hero pack", copy._iSpell == manual._iSpell && copy._iCurs == manual._iCurs);
	ItemNetPack net;
	PackNetItem(manual, net);
	RecreateItem(player, net.item, copy);
	Check("manual keeps identity after drop", copy._iSpell == manual._iSpell && copy._iCurs == manual._iCurs);
	player._pMagic = 10;
}

bool Cast(Player &player, SpellID id)
{
	player.executedSpell.spellId = id;
	player.executedSpell.spellType = SpellType::Spell;
	return FalloutCastSkill(player, id, player.position.tile, player.position.tile);
}

} // namespace

void FalloutAutotestAbilityEffects(Player &, int);
void FalloutAutotestStats(Player &, int, std::string_view);

void FalloutAutotestSkills(Player &player, int tick)
{
	const std::string_view mode = std::getenv("FALLOUT_AUTOTEST_SKILLS");
	if (mode == "prepare" || mode == "modoff" || mode == "restore") {
		FalloutAutotestStats(player, tick, mode);
		return;
	}
	if (mode == "effects") {
		FalloutAutotestAbilityEffects(player, tick);
		return;
	}
	static int savedRads;
	static int savedAmmo;
	static int shield;
	if (tick == 16) {
		Check("42 learned skills plus Kick", SpellsData.size() == 44 && GetSpellBookLevel(FalloutKick) < 0
		    && FalloutSkillLevel(player, FalloutKick) == 1 && FalloutAbilityName(FalloutKick) == "Kick");
		Check("attribute limits", player.GetMaximumAttributeValue(CharacterAttribute::Magic) == 100
		        && player.GetMaximumAttributeValue(CharacterAttribute::Dexterity) == 100);
		std::array<bool, 43> seen {};
		for (size_t i = 0; i < 42; ++i) {
			const auto id = FalloutSkillOnPage(i / 7, i % 7);
			if (!IsValidSpell(id) || static_cast<size_t>(id) >= seen.size() || seen[static_cast<size_t>(id)]) {
				Check("invalid or duplicate page entry", false);
				Finish();
				return;
			}
			seen[static_cast<size_t>(id)] = true;
			Check(FalloutAbilityName(id), !FalloutAbilityName(id).empty() && GetSpellBookLevel(id) >= 1 && GetManaAmount(player, id).raw() == 0);
		}
		player._pMagic = 10;
		CheckManual(player);
		Check("base cooldown", FalloutAbilityDuration(player, FalloutFirstAid) == 240);
		player._pMagic = 150;
		Check("cooldown reduction capped", FalloutAbilityDuration(player, FalloutFirstAid) == 168);
		player._pMagic = 10;
		SpellbookFlag = true;
		SpellbookTab = 2;
		Shot("skills_unlearned");
		for (size_t i = 1; i < seen.size(); ++i)
			UseItem(player, IMISC_BOOK, static_cast<SpellID>(i), -1);
		for (int i = 0; i < 6; ++i)
			UseItem(player, IMISC_BOOK, SpellID::Jester, -1);
	}
	if (tick == 20) {
		Check("books learned, level cap", FalloutSkillLevel(player, SpellID::Jester) == 5 && FalloutSkillLevel(player, SpellID::Resurrect) == 1
		        && FalloutSkillLevel(player, SpellID::Nova) == 1 && FalloutSkillLevel(player, SpellID::Apocalypse) == 1);
		Check("passive excluded", !FalloutListsSpell(FalloutSmallGuns, SpellType::Spell));
		Check("separate gear identity", FalloutAbilityName(SpellID::Fireball) == "Plasma Blast" && GetSpellData(SpellID::Fireball).sNameText == "Frag Grenade");
		Check("separate town permissions", !FalloutAbilityAllowedInTown(SpellID::Healing) && GetSpellData(SpellID::Healing).isAllowedInTown());
		player._pRSpell = FalloutFirstAid;
		player._pRSplType = SpellType::Spell;
		SetPlayerHitPoints(player, player._pMaxHP / 2);
		const auto before = player._pHitPoints;
		savedRads = FalloutRads(player);
		savedAmmo = player.falloutAmmo;
		Check("first aid works", Cast(player, FalloutFirstAid) && player._pHitPoints > before);
		Check("shared medical", FalloutAbilityRest(player, SpellID::BloodRitual).remaining == 240 && !Cast(player, SpellID::BloodRitual));
		Check("global", FalloutAbilityRest(player, SpellID::Firebolt).remaining == 10 && !Cast(player, SpellID::Firebolt));
		Check("HUD", FalloutSkillCooldown(player).value_or(FalloutCooldown {}).remaining == 240);
		if (leveltype == DTYPE_TOWN) {
			player.falloutCooldowns[0] = 0;
			Check("no attack in town", !Cast(player, SpellID::Healing));
			// The Pip-Boy grays Electric Pulse (Healing's slot) by the ability's town flag, not by the gear row's.
			SpellbookFlag = true;
			SpellbookTab = 1;
			return;
		}
	}
	if (leveltype == DTYPE_TOWN && tick > 20) {
		if (tick == 22) {
			Shot("skills_town_book");
			SpellbookFlag = false;
			Finish();
		}
		return;
	}
	if (tick >= 21 && tick <= 36 && (tick - 21) % 3 == 0) {
		SpellbookTab = (tick - 21) / 3;
		Shot("skills_page");
	}
	if (tick == 39) {
		SpellbookFlag = false;
		SpellSelectFlag = true;
		const auto list = GetSpellListItems();
		Check("41 selectable skills plus Kick", list.size() == 42 && std::any_of(list.begin(), list.end(), [](const SpellListItem &item) {
			return item.id == FalloutKick && item.type == SpellType::Skill;
		}));
		Shot("skills_quick");
	}
	if (tick == 43) {
		SpellSelectFlag = false;
		Check("individual and medical timers persist", FalloutAbilityRest(player, SpellID::Firebolt).remaining == 0 && !Cast(player, FalloutFirstAid));
		Check("shield starts", Cast(player, SpellID::ManaShield));
		const auto life = player._pHitPoints;
		shield = player.falloutShieldHp - 7;
		ApplyPlrDamage(DamageType::Physical, player, Fixed26_6::fromInt(7));
		Check("shield absorbs damage without rads", player._pHitPoints == life && shield > 0 && player.falloutShieldHp == shield
		        && FalloutRads(player) == savedRads && player.falloutAmmo == savedAmmo);
		player._pRSpell = SpellID::ManaShield;
		player._pSplHotKey[0] = SpellID::Jester;
		player._pSplTHotKey[0] = SpellType::Spell;
		SaveGame();
		player.falloutShieldHp = 0;
		player._pSplLvl[39] = 0;
		gamemenu_load_game(true);
	}
	if (tick == 50) {
		Check("save restores timers, shield, skill and key", player.falloutShieldHp == shield && player.falloutShieldTicks > 0
		        && player.falloutHealingCooldown > 0 && player._pSplLvl[39] == 5 && player._pSplHotKey[0] == SpellID::Jester
		        && IsValidSpeedSpell(0) && FalloutSkillCooldown(player).has_value());
		Shot("skills_loaded");
		Player hero {};
		pfile_read_player_from_save(gSaveNumber, hero);
		Check("hero-only restoration", hero.falloutShieldHp == shield && hero._pSplLvl[39] == 5 && hero._pSplHotKey[0] == SpellID::Jester);
		Check("global cooldown survives reload", FalloutAbilityRest(player, SpellID::Fireball).remaining > 0);
		// Out-of-range timers and shield points in the member are clamped on load, not taken raw.
		const int healing = player.falloutHealingCooldown;
		const int hp = player.falloutShieldHp;
		const int ticks = player.falloutShieldTicks;
		player.falloutHealingCooldown = player.falloutShieldHp = player.falloutShieldTicks = 60000;
		SaveGame();
		Player bounded {};
		pfile_read_player_from_save(gSaveNumber, bounded);
		LogInfo("AUTOTEST skills bounded healing={} shield={} ticks={}", bounded.falloutHealingCooldown, bounded.falloutShieldHp, bounded.falloutShieldTicks);
		Check("member values bounded on load", bounded.falloutHealingCooldown == 240 && bounded.falloutShieldHp == 60 + 12 * (FalloutMaxSkillLevelWithGear() + 4)
		        && bounded.falloutShieldTicks == 300 && !FalloutSkillsUnreadable());
		player.falloutHealingCooldown = healing;
		player.falloutShieldHp = hp;
		player.falloutShieldTicks = ticks;
		SaveGame();
	}
	if (tick == 60) {
		Check("global cooldown expired", FalloutAbilityRest(player, SpellID::Fireball).remaining == 0);
		// Exercise the command queue, animation and release frame for a skill sharing a slot with gear.
		player._pRSpell = SpellID::Fireball;
		player._pRSplType = SpellType::Spell;
		cursPosition = player.position.tile; // Always reachable, including beside walls.
		pcursmonst = -1;
		PlayerUnderCursor = nullptr;
		CheckPlrSpell(true);
	}
	if (tick == 92) {
		Check("queued plasma skill fired without grenade", player.falloutEnergy < 120 && player.falloutCooldowns[static_cast<size_t>(SpellID::Fireball)] == 0
		        && player.falloutAmmo == savedAmmo && FalloutRads(player) == savedRads);
		FalloutAutotestRewriteSkills(gSaveNumber);
		LoadFalloutSkills(player, gSaveNumber);
		Check("future member locked", FalloutSkillsUnreadable() && !Cast(player, FalloutRepair));
		SaveGame();
		LoadFalloutSkills(player, gSaveNumber);
		Check("future member retained", FalloutSkillsUnreadable());
		FalloutAutotestRemoveSaveMember(gSaveNumber, "falloutSkills");
		player._pMemSpells = GetSpellBitmask(FalloutFirstAid) | GetSpellBitmask(SpellID::Firebolt);
		player._pSplLvl[3] = 2;
		player._pSplLvl[1] = 4;
		LoadFalloutSkills(player, gSaveNumber);
		Check("old hero migration", !FalloutSkillsUnreadable() && FalloutSkillLevel(player, FalloutFirstAid) == 2
		        && FalloutSkillLevel(player, FalloutSmallGuns) == 4 && FalloutSkillLevel(player, SpellID::Healing) == 0);
		Finish();
	}
}

} // namespace devilution
