// Integration route for a fresh single-player game with Randomize Quests=0.
// Moves between encounters and invokes combat deaths directly. Quest state, drops,
// rewards, dialogue, map changes and level persistence run through game code.
#include "fallout_mod.hpp"
#include "fallout_waterline.hpp"

#include <cstdlib>
#include <cstring>

#include "capture.h"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "effects.h"
#include "engine/backbuffer_state.hpp"
#include "inv.h"
#include "items.h"
#include "levels/gendung.h"
#include "levels/trigs.h"
#include "levels/tile_properties.hpp"
#include "lighting.h"
#include "minitext.h"
#include "monster.h"
#include "objects.h"
#include "quests.h"
#include "stores.h"
#include "tables/textdat.h"
#include "tables/townerdat.hpp"
#include "towners.h"
#include "utils/log.hpp"

namespace devilution {
namespace {

using Boss = UniqueMonsterType;
int Step;
int Wait;
int Problems;

void Check(bool ok, std::string_view what)
{
	if (!ok) {
		LogInfo("STORY FAIL step={} level={} set={} {}", Step, currlevel, setlevel, what);
		++Problems;
	}
}

void Shot(std::string_view label)
{
	LogInfo("STORY screenshot {}", label);
	CaptureScreen();
}

void Go(int level)
{
	LogInfo("STORY travel {} -> {}", currlevel, level);
	StartNewLvl(*MyPlayer, WM_DIABNEXTLVL, level);
	Wait = 5;
}

void Place(Point tile)
{
	Player &hero = *MyPlayer;
	dPlayer[hero.position.tile.x][hero.position.tile.y] = 0;
	hero.position.tile = tile;
	StartStand(hero, Direction::North);
}

void Enter(quest_id id)
{
	auto &quest = Quests[id];
	Check(quest._qlevel == currlevel && quest.position != Point {}, "missing entrance");
	Place(quest.position);
	Wait = 8; // CheckQuests enters the sublevel on the next tick.
}

void Leave()
{
	if (setlevel)
		StartNewLvl(*MyPlayer, WM_DIABRTNLVL, GetMapReturnLevel());
	else
		Check(false, "not on quest map");
	Wait = 5;
}

void Reward(_unique_items id)
{
	for (int i = 0; i < ActiveItemCount; ++i) {
		const Item &item = Items[ActiveItems[i]];
		if (item._iUid == id && item._iMagical == ITEM_QUALITY_UNIQUE) {
			LogInfo("STORY reward {}", item._iIName);
			return;
		}
	}
	Check(false, UniqueItems[id].UIName);
}

void Talk(_talker_id type, _speech_id expected)
{
	Towner *npc = GetTowner(type);
	Check(npc != nullptr, "missing settler");
	if (npc == nullptr)
		return;
	npc->talk(*MyPlayer, *npc);
	const auto &line = Speeches[expected];
	LogInfo("STORY {}: {}", npc->name, line.txtstr.substr(0, 60));
	Check(qtextflag && effect_is_playing(line.sfxnr), "settler dialogue mismatch");
	ActiveStore = TalkID::None;
	switch (expected) {
	case TEXT_BANNER3: Reward(UITEM_HARCREST); break;
	case TEXT_POISON5: Reward(UITEM_TRING); break;
	case TEXT_INFRA7: Reward(UITEM_INFRARING); break;
	case TEXT_ANVIL7: Reward(UITEM_GRISWOLD); break;
	default: break;
	}
}

void Use(_object_id type, _object_id alternate = OBJ_NULL)
{
	for (int i = 0; i < ActiveObjectCount; ++i) {
		Object &object = Objects[ActiveObjects[i]];
		if ((object._otype == type || (alternate != OBJ_NULL && object._otype == alternate)) && object.canInteractWith()) {
			LogInfo("STORY use {} at {},{}", static_cast<int>(object._otype), object.position.x, object.position.y);
			OperateObject(*MyPlayer, object);
			return;
		}
	}
	LogInfo("STORY missing object {}", static_cast<int>(type));
	Check(false, "object unavailable");
}

void Get(_item_indexes id)
{
	for (int i = 0; i < ActiveItemCount; ++i) {
		const int index = ActiveItems[i];
		Item &item = Items[index];
		if (item.IDidx != id)
			continue;
		LogInfo("STORY collect {} {}", item._iName, item._iIName);
		AutoGetItem(*MyPlayer, &item, index);
		Check(HasInventoryOrBeltItemWithId(*MyPlayer, id) || id == IDI_ARMOFVAL || id == IDI_OPTAMULET, "pickup failed");
		return;
	}
	LogInfo("STORY missing item {}", static_cast<int>(id));
	Check(false, "item unavailable");
}

void Encounter(Boss type, _speech_id speech = TEXT_NONE)
{
	Monster *boss = FindUniqueMonster(type);
	Check(boss != nullptr, "missing quest NPC");
	if (boss == nullptr)
		return;
	LogInfo("STORY encounter {}", boss->name());
	if (speech == TEXT_NONE) {
		M_StartKill(*boss, *MyPlayer);
		return;
	}
	boss->activeForTicks = UINT8_MAX;
	TalktoMonster(*MyPlayer, *boss);
	Check(boss->talkMsg == speech, "wrong monster dialogue");
}

void Done(quest_id id)
{
	LogInfo("STORY quest '{}' state={} stage={} log={}", QuestsData[id]._qlstr, static_cast<int>(Quests[id]._qactive), Quests[id]._qvar1, Quests[id]._qlog);
	Check(Quests[id]._qactive == QUEST_DONE, QuestsData[id]._qlstr);
}

Monster *FindDoctor()
{
	for (size_t i = 0; i < ActiveMonsterCount; ++i) {
		Monster &m = Monsters[ActiveMonsters[i]];
		if (m.type().type == MT_LRDSAYTR)
			return &m;
	}
	return nullptr;
}

void EnterClinic()
{
	Monster *creature = FindUniqueMonster(Boss::Butcher);
	Monster *doctor = FindDoctor();
	Check(creature != nullptr && doctor != nullptr, "missing clinic actors");
	if (creature == nullptr || doctor == nullptr)
		return;
	Check(doctor->name() == "Dr. Bleed" && creature->name() == "Dr. Bleed's Creature", "wrong clinic actors");
	bool naturalColors = creature->uniqueMonsterTRN != nullptr;
	for (int i = 0; naturalColors && i < 256; ++i)
		naturalColors = creature->uniqueMonsterTRN[i] == i;
	Check(naturalColors, "unexpected tint on Dr. Bleed's creature");
	const Point center = creature->position.tile;
	Check(center.WalkingDistance(doctor->position.tile) <= 2 && !IsTileSolid(doctor->position.tile), "doctor outside clinic");
	Check(Quests[Q_BUTCHER]._qvar2 == 0, "premature release");
	for (const Displacement offset : { Displacement { 3, 2 }, { 2, 3 }, { 2, 2 }, { 1, 2 }, { 2, 1 } }) {
		if (!IsTileOccupied(center + offset)) {
			Place(center + offset);
			break;
		}
	}
	Check(MyPlayer->position.tile.WalkingDistance(center) <= 3, "missing clinic floor");
	ViewPosition = center;
	DoVision(center, 8, MAP_EXP_NONE, true);
	Wait = 24;
}

void FinishClinic()
{
	Monster *creature = FindUniqueMonster(Boss::Butcher);
	Monster *doctor = FindDoctor();
	if (creature == nullptr || doctor == nullptr)
		return;
	Check(Quests[Q_BUTCHER]._qvar2 == 1 && creature->activeForTicks != 0, "Creature never activated");
	Check(creature->mode != MonsterMode::Delay && doctor->mode == MonsterMode::Delay, "wrong attack order");
	Check(creature->position.future != SetPiece.position.megaToWorld() + Displacement { 4, 4 }, "Creature blocked by equipment");
	const bool doctorFirst = std::getenv("FALLOUT_SIGN_TO_RATS") == nullptr;
	M_StartKill(doctorFirst ? *doctor : *creature, *MyPlayer);
	Check(Quests[Q_BUTCHER]._qactive != QUEST_DONE, "clinic completed after one death");
	M_StartKill(doctorFirst ? *creature : *doctor, *MyPlayer);
	Done(Q_BUTCHER);
	Reward(UITEM_CLEAVER);
}

void Station(Point tile)
{
	Object *station = FindObjectAtPosition(tile);
	Check(station != nullptr, "lab station missing");
	if (station != nullptr) {
		Place(tile + Direction::SouthWest);
		OperateObject(*MyPlayer, *station);
		Wait = 10;
	}
}

void AuditDialogue()
{
	int count = 0;
	for (int i = TEXT_KING1; i <= TEXT_INTRO; ++i) {
		const auto &line = Speeches[i];
		if (line.txtstr.empty())
			continue;
		InitQTextMsg(static_cast<_speech_id>(i));
		Check(qtextflag == line.scrlltxt && GetSFXLength(line.sfxnr) > 0, line.txtstr);
		++count;
		qtextflag = false;
		stream_stop();
		ClrDiabloMsg();
	}
	LogInfo("STORY dialogue entries={}", count);
	Check(count == 253, "incomplete speech table");
}

} // namespace

void FalloutStoryTestTick()
{
	Player &hero = *MyPlayer;
	hero._pInvincible = true;
	if (Wait > 0) {
		if (Step == 8 && Wait == 19) {
			const auto messages = DiabloMsgTexts();
			Check(!messages.empty() && messages.front().find("Hold this one down!") != std::string::npos, "missing order");
			std::memset(dLight, 0, sizeof(dLight));
			Shot("Bleed gives the order");
			ClrDiabloMsg();
		}
		if (Step == 8 && Wait == 16) {
			std::memset(dLight, 0, sizeof(dLight));
			Shot("infirmary");
		}
		// Record the actual entrances after the wasteland briefing and the lab.
		if (currlevel == 15 && !setlevel && (Step == 103 || Step == 112)) {
			ViewPosition = Quests[Q_BETRAYER].position;
			if (Step == 112) {
				for (int i = 0; i < numtrigs; ++i) {
					if (trigs[i]._tmsg == WM_DIABNEXTLVL)
						ViewPosition = trigs[i].position;
				}
			}
			std::memset(dLight, 0, sizeof(dLight));
			if (Wait == 1)
				Shot(Step == 103 ? "lab entrance" : "command lift");
		}
		--Wait;
		return;
	}
	if (Step == 111) {
		Check(qtextflag, "final briefing not scrolling");
		Shot("briefing");
	}
	if (Step == 114) {
		Check(IsDiabloMsgAvailable(), "missing Horrigan greeting");
		Shot("radio");
	}
	if (Step == 116) {
		Check(IsDiabloMsgAvailable(), "missing epilogue");
		Shot("epilogue");
	}
	qtextflag = false;
	stream_stop();
	ClrDiabloMsg();
	Wait = 3;
	++Step;
	LogInfo("STORY step={} level={} set={} monsters={}", Step, currlevel, setlevel, ActiveMonsterCount);
	switch (Step) {
	case 1:
		for (int i = 0; i <= Q_BETRAYER; ++i)
			Check(Quests[i]._qactive != QUEST_NOTAVAIL, "disable Randomize Quests");
		if (currlevel != 0 || !IsFalloutModActive() || Problems != 0)
			diablo_quit(1);
		AuditDialogue();
		break;
	case 2: Talk(TOWN_TAVERN, TEXT_INTRO); break;
	case 3:
		Talk(TOWN_DEADGUY, TEXT_BUTCH9);
		Check(GetTownerQuestDialog(TOWN_DRUNK, Q_BUTCHER) == TEXT_BUTCH6, "missing Rotgut testimony");
		break;
	case 4: Go(1); break;
	case 5: Go(0); break;
	case 6: Talk(TOWN_HEALER, TEXT_POISON3); break;
	case 7: Go(2); break;
	case 8: EnterClinic(); break;
	case 9: FinishClinic(); Enter(Q_PWATER); break;
	case 10:
		if (setlevel && setlvlnum == SL_POISONWATER) {
			for (size_t i = 0; i < ActiveMonsterCount; ++i) {
				Monster &m = Monsters[ActiveMonsters[i]];
				if (m.hitPoints > 0 && !m.isPlayerMinion())
					M_StartKill(m, hero);
			}
			Wait = 65;
		}
		break;
	case 11: Done(Q_PWATER); Leave(); break;
	case 12: Go(0); break;
	case 13: Talk(TOWN_HEALER, TEXT_POISON5); break;
	case 14: Talk(TOWN_TAVERN, TEXT_KING2); break;
	case 15: Go(3); break;
	case 16: Enter(Q_SKELKING); break;
	case 17:
		Check(CheckWaterline(), "missing toll booth in Set's lair");
		if (const auto till = WaterlineLocation()) {
			ViewPosition = *till;
			std::memset(dLight, 0, sizeof(dLight));
			RedrawEverything();
			Shot("Set's till");
		}
		Encounter(Boss::SkeletonKing);
		break;
	case 18: Leave(); break;
	case 19: Go(0); break;
	case 20: Talk(TOWN_TAVERN, TEXT_KING4); break;
	case 21: Talk(TOWN_TAVERN, TEXT_BANNER2); break;
	case 22: Go(4); break;
	case 23: Use(OBJ_STORYBOOK); break;
	case 24: Encounter(Boss::Garbud, TEXT_GARBUD1); break;
	case 25: Encounter(Boss::Garbud, TEXT_GARBUD2); break;
	case 26: Encounter(Boss::Garbud, TEXT_GARBUD3); break;
	case 27: Encounter(Boss::Garbud, TEXT_GARBUD4); break;
	case 28: Encounter(Boss::Garbud); break;
	case 29: Encounter(Boss::SnotSpill, TEXT_BANNER10); break;
	case 30: Use(OBJ_SIGNCHEST); break;
	case 31: Get(IDI_BANNER); break;
	case 32:
		if (std::getenv("FALLOUT_SIGN_TO_RATS") != nullptr)
			Encounter(Boss::SnotSpill, TEXT_BANNER12);
		break;
	case 33: Go(0); break;
	case 34:
		if (std::getenv("FALLOUT_SIGN_TO_RATS") == nullptr)
			Talk(TOWN_TAVERN, TEXT_BANNER3);
		break;
	case 35: Talk(TOWN_SMITH, TEXT_INFRA5); break;
	case 36: Go(5); break;
	case 37: Get(IDI_ROCK); break;
	case 38: Use(OBJ_BLOODBOOK); break;
	case 39: case 41: case 43: Get(IDI_BLDSTONE); break;
	case 40: case 42: case 44: Use(OBJ_PEDESTAL); break;
	case 45: Get(IDI_ARMOFVAL); break;
	case 46: Go(0); break;
	case 47: Talk(TOWN_SMITH, TEXT_INFRA7); break;
	case 48: Go(6); break;
	case 49: Use(OBJ_BOOK2R); break;
	case 50: Enter(Q_SCHAMB); break;
	case 51: case 52: Use(OBJ_LEVER, OBJ_SWITCHSKL); break;
	case 53: Use(OBJ_BOOK2L); break;
	case 54: Leave(); break;
	case 55: Go(7); break;
	case 56: Use(OBJ_BLINDBOOK); break;
	case 57: Get(IDI_OPTAMULET); break;
	case 58: Go(8); break;
	case 59: Use(OBJ_STORYBOOK); break;
	case 60: Encounter(Boss::Zhar, TEXT_ZHAR1); break;
	case 61: Use(OBJ_BOOKCASEL, OBJ_BOOKCASER); break;
	case 62: Encounter(Boss::Zhar); break;
	case 63: Go(9); break;
	case 64: Get(IDI_FUNGALTM); break;
	case 65: Go(0); break;
	case 66: Talk(TOWN_SMITH, TEXT_ANVIL5); break;
	case 67: Talk(TOWN_WITCH, TEXT_MUSH8); break;
	case 68: Talk(TOWN_WITCH, TEXT_MUSH9); break;
	case 69: Go(9); break;
	case 70: Use(OBJ_MUSHPATCH); break;
	case 71: Get(IDI_MUSHROOM); break;
	case 72: Go(0); break;
	case 73: Talk(TOWN_WITCH, TEXT_MUSH10); break;
	case 74: Go(10); break;
	case 75:
		Get(IDI_ANVIL);
		for (size_t i = 0; i < ActiveMonsterCount; ++i) {
			Monster &m = Monsters[ActiveMonsters[i]];
			if (m.hitPoints > 0 && !m.isPlayerMinion() && m.uniqueType == Boss::None) {
				M_StartKill(m, hero);
				break;
			}
		}
		break;
	case 76: Get(IDI_BRAIN); break;
	case 77: Go(0); break;
	case 78:
		Check(GetTownerQuestDialog(TOWN_HEALER, Q_MUSHROOM) == TEXT_MUSH3, "missing doctor topic");
		Check(GetTownerQuestDialog(TOWN_WITCH, Q_MUSHROOM) == TEXT_NONE, "stale mushroom request");
		Talk(TOWN_WITCH, TEXT_MUSH11);
		break;
	case 79: Talk(TOWN_HEALER, TEXT_MUSH4); break;
	case 80: Get(IDI_SPECELIX); break;
	case 81: Talk(TOWN_SMITH, TEXT_ANVIL7); break;
	case 82: Go(9); break;
	case 83: Go(0); break;
	case 84:
		Check(GetTownerQuestDialog(TOWN_HEALER, Q_MUSHROOM) == TEXT_NONE, "doctor still wants brain");
		Check(Quests[Q_MUSHROOM]._qmsg == TEXT_MUSH4, "stale journal after serum");
		Talk(TOWN_WITCH, TEXT_MUSH12);
		break;
	case 85: Go(11); break;
	case 86: Go(12); break;
	case 87: Use(OBJ_STORYBOOK); break;
	case 88: Go(13); break;
	case 89: Use(OBJ_STEELTOME); break;
	case 90: Encounter(Boss::WarlordOfBlood, TEXT_WARLRD9); break;
	case 91: Encounter(Boss::WarlordOfBlood); break;
	case 92: Go(14); break;
	case 93: Encounter(Boss::Lachdan, TEXT_VEIL9); break;
	case 94: Go(15); break;
	case 95: Get(IDI_GLDNELIX); break;
	case 96: Use(OBJ_LAZSTAND); break;
	case 97: Get(IDI_LAZSTAFF); break;
	case 98: Go(14); break;
	case 99:
		if (Monster *m = FindUniqueMonster(Boss::Lachdan))
			DoVision(m->position.tile, 5, MAP_EXP_NONE, true);
		Encounter(Boss::Lachdan, TEXT_VEIL11);
		break;
	case 100: Reward(UITEM_STEELVEIL); break;
	case 101: Go(0); break;
	case 102: Talk(TOWN_STORY, TEXT_VILE1); break;
	case 103: Go(15); break;
	case 104: Enter(Q_BETRAYER); break;
	case 105: Station({ 26, 45 }); break;
	case 106: Station({ 45, 46 }); break;
	case 107:
		if (setlevel)
			Place({ 35, 36 });
		Wait = 20;
		break;
	case 108:
		Shot("lab");
		Check(Quests[Q_BETRAYER]._qvar1 >= 5, "lab gate did not open");
		Encounter(Boss::Lazarus);
		break;
	case 109: Leave(); break;
	case 110: Go(0); break;
	case 111: Talk(TOWN_STORY, TEXT_VILE3); Wait = 510; break;
	case 112: Go(15); break;
	case 113:
		Check(Quests[Q_DIABLO]._qlog, "final objective missing");
		for (int i = 0; i < numtrigs; ++i) {
			if (trigs[i]._tmsg == WM_DIABNEXTLVL) {
				Place(trigs[i].position);
				Wait = 8;
				return;
			}
		}
		Check(false, "final stairs unavailable");
		diablo_quit(1);
		break;
	case 114: {
		int levers = 0;
		Check(currlevel == 16 && !setlevel, "failed to descend to level 16");
		for (int i = 0; i < ActiveObjectCount; ++i) {
			Object &obj = Objects[ActiveObjects[i]];
			if ((obj._otype == OBJ_SWITCHSKL || obj._otype == OBJ_LEVER) && obj.canInteractWith()) {
				OperateObject(hero, obj);
				++levers;
			}
		}
		LogInfo("STORY security levers={}", levers);
		Check(levers > 0, "missing security levers");
		Wait = 50; // The radio call is scheduled 40 ticks after entering the level.
		break;
	}
	case 115:
		for (size_t i = 0; i < ActiveMonsterCount; ++i) {
			Monster &m = Monsters[ActiveMonsters[i]];
			if (m.type().type == MT_DIABLO) {
				LogInfo("STORY final boss {}", m.name());
				Check(m.name() == "Frank Horrigan", "wrong final boss name");
				ViewPosition = m.position.tile + Displacement { 2, 2 };
				std::memset(dLight, 0, sizeof(dLight));
				DoVision(m.position.tile, 8, MAP_EXP_NONE, true);
				break;
			}
		}
		break;
	case 116:
		Shot("Horrigan");
		for (size_t i = 0; i < ActiveMonsterCount; ++i) {
			Monster &m = Monsters[ActiveMonsters[i]];
			if (m.type().type == MT_DIABLO) {
				M_StartKill(m, hero);
				break;
			}
		}
		Wait = 10;
		break;
	case 117:
		for (int i = 0; i <= Q_BETRAYER; ++i)
			Done(static_cast<quest_id>(i));
		LogInfo("AUTOTEST {} story problems={}", Problems == 0 ? "PASS" : "FAIL", Problems);
		diablo_quit(Problems == 0 ? 0 : 1);
		break;
	}
}
} // namespace devilution
