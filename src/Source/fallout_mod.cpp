#include "fallout_balance.hpp"
#include "fallout_mod.hpp"
#include "fallout_waterline.hpp"
#include "fallout_hud.hpp"
#include "fallout_interiors.hpp"

#include <climits>

#include "utils/file_util.h"
#include "utils/paths.h"
#include "fallout_text.hpp"
#include "fallout_dialog.hpp"
#include "fallout_menu.hpp"
#include "fallout_rads.hpp"
#include "fallout_combat.hpp"
#include "fallout_combat_test.hpp"
#include "fallout_gear.hpp"
#include "fallout_skills.hpp"
#include "fallout_traps.hpp"
#include "fallout_ground.hpp"
#include "fallout_looks.hpp"
#include "fallout_shrines.hpp"
#include "fallout_temple.hpp"
#include "fallout_weapons.hpp"
#include "fallout_ammo.hpp"
#include "fallout_ambience.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "automap.h"
#include "cursor.h"
#include "capture.h"
#include "diablo.h"
#include "game_mode.hpp"
#include "diablo_msg.hpp"
#include "parse_sfx_id.hpp"
#include "effects.h"
#include "headless_mode.hpp"
#include "gamemenu.h"
#include "loadsave.h"
#include "menu.h"
#include "engine/assets.hpp"
#include "engine/sound.h"
#include "engine/direction.hpp"
#include "engine/displacement.hpp"
#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "engine/load_cel.hpp"
#include "engine/light_tables.hpp"
#include "engine/load_cl2.hpp"
#include "engine/load_clx.hpp"
#include "engine/render/clx_render.hpp"
#include "engine/render/primitive_render.hpp"
#include "engine/render/scrollrt.h"
#include "engine/palette.h"
#include "engine/point.hpp"
#include "help.h"
#include "interfac.h"
#include "inv.h"
#include "inv_iterators.hpp"
#include "items.h"
#include "lighting.h"
#include "minitext.h"
#include "levels/gendung.h"
#include "levels/dun_tile_data.hpp"
#include "monster.h"
#include "missiles.h"
#include "msg.h"
#include "multi.h"
#include "objects.h"
#include "options.h"
#include "pack.h"
#include "pfile.h"
#include "player.h"
#include "portal.h"
#include "qol/chatlog.h"
#include "qol/itemlabels.h"
#include "quests.h"
#include "levels/tile_properties.hpp"
#include "levels/trigs.h"
#include "towners.h"
#include "control/control.hpp"
#include "controls/control_mode.hpp"
#include "controls/plrctrls.h"
#include "engine/backbuffer_state.hpp"
#include "panels/quest_log.hpp"
#include "panels/spell_list.hpp"
#include "qol/stash.h"
#include "qol/visual_store.h"
#include "spells.h"
#include "stores.h"
#include "tables/playerdat.hpp"
#include "tables/textdat.h"
#include "tables/townerdat.hpp"
#include "utils/format.hpp"
#include "utils/language.h"
#include "utils/log.hpp"

namespace devilution {

bool FalloutHudAutotestActive();
void FalloutAutotestHud(Player &player, int tick);
bool FalloutSavesAutotestActive();
void FalloutAutotestSaves(Player &player, int tick);

namespace {

int AutotestTickCount = 0;
int AutotestTargetId = -1;
int AutotestShots = 0;
bool AutotestWasFiring = false;
bool AutotestFiringCaptured = false;
int AutotestDeadSince = -1;
bool AutotestRunFound = false;
Point AutotestRunStart;

void Capture(const char *what)
{
	LogInfo("AUTOTEST screenshot {} at tick {}", what, AutotestTickCount);
	CaptureScreen();
}

Monster *SpawnTarget(const Player &player)
{
	// Type 0 is reserved for golems. Unique-only types (the Butcher) regenerate and outlast the test: take a scattered one.
	size_t type = 1;
	while (type < LevelMonsterTypeCount && (LevelMonsterTypes[type].placeFlags & PLACE_SCATTER) == 0)
		type++;
	if (type >= LevelMonsterTypeCount)
		return nullptr;
	for (int distance = 5; distance < 9; distance++) {
		for (const Displacement offset : { Displacement { distance, 0 }, Displacement { 0, distance }, Displacement { -distance, 0 }, Displacement { 0, -distance } }) {
			const Point position = player.position.tile + offset;
			if (PosOkPlayer(player, position) && LineClearMissile(player.position.tile, position))
				return AddMonster(position, Direction::South, type, true);
		}
	}
	return nullptr;
}

struct Prop {
	_object_id type;
	int frame; // 0 keeps the frame the object starts with.
	bool onHero = false; // Placed on the hero's own tile: a walkable floor object, such as a circle that glows while stood on.
	int wall = 0; // 1: against a wall on the tile's north-east edge, 2: north-west edge, as Theme_Library places its bookcase (TFit_Shrine).
};

/** FALLOUT_AUTOTEST_PROPS: 0 when unset, else the group 1-6 (anything else means 1). */
int PropGroup()
{
	const char *value = std::getenv("FALLOUT_AUTOTEST_PROPS");
	if (value == nullptr)
		return 0;
	const int group = std::atoi(value);
	return group >= 1 && group <= 6 ? group : 1;
}

/** The objects of one autotest screenshot. Group 1: level 1-4 furniture, 2: shrine, skeleton and library rooms, 3: the other theme rooms and Leoric's crypt,
 * 4: chests (closed and open, both looks), 5: wall traps and doors (closed and open, free-standing),
 * 6: Lazarus' circles (UpdateCircle shows a circle on only while the hero stands on it, so one lies under him), altar and staff stand (with and without the staff). */
std::vector<Prop> PropList(int group)
{
	switch (group) {
	case 2:
		return { { OBJ_BANNERL, 0 }, { OBJ_BANNERM, 0 }, { OBJ_BANNERR, 0 }, { OBJ_BOOKCASEL, 3, false, 2 }, { OBJ_BOOKCASER, 4, false, 1 }, { OBJ_BOOKCASEL, 1, false, 2 },
			{ OBJ_SHRINEL, 1 }, { OBJ_SHRINEL, 6 }, { OBJ_SHRINER, 11 }, { OBJ_SHRINER, 12 }, { OBJ_SKFIRE, 0 }, { OBJ_CANDLE2, 0 },
			{ OBJ_SKELBOOK, 4 }, { OBJ_BOOKSTAND, 1 }, { OBJ_BOOKSTAND, 3 }, { OBJ_STORYBOOK, 1 }, { OBJ_STORYBOOK, 2 }, { OBJ_BOOKCANDLE, 0 } };
	case 3:
		return { { OBJ_CRUX1, 1 }, { OBJ_CRUX2, 8 }, { OBJ_CRUX3, 15 }, { OBJ_TBCROSS, 0 }, { OBJ_PURIFYINGFTN, 0 }, { OBJ_MURKYFTN, 0 },
			{ OBJ_GOATSHRINE, 0 }, { OBJ_BLOODFTN, 0 }, { OBJ_TEARFTN, 0 }, { OBJ_LEVER, 1 }, { OBJ_LEVER, 2 }, { OBJ_SKPILE, 0 },
			{ OBJ_DECAP, 1 }, { OBJ_DECAP, 4 }, { OBJ_DECAP, 8 } };
	case 4:
		return { { OBJ_CHEST1, 1 }, { OBJ_CHEST1, 3 }, { OBJ_CHEST1, 4 }, { OBJ_CHEST1, 6 }, { OBJ_CHEST2, 1 }, { OBJ_CHEST2, 3 }, { OBJ_CHEST2, 4 },
			{ OBJ_CHEST2, 6 }, { OBJ_CHEST3, 1 }, { OBJ_CHEST3, 3 }, { OBJ_CHEST3, 4 }, { OBJ_CHEST3, 6 } };
	case 5:
		return { { OBJ_TRAPL, 1 }, { OBJ_TRAPR, 2 }, { OBJ_L1LDOOR, 1 }, { OBJ_L1LDOOR, 3 }, { OBJ_L1RDOOR, 2 }, { OBJ_L1RDOOR, 4 } };
	case 6:
		return { { OBJ_MCIRCLE1, 1, true }, { OBJ_MCIRCLE1, 1 }, { OBJ_MCIRCLE2, 3 }, { OBJ_ALTBOY, 0 }, { OBJ_LAZSTAND, 1 }, { OBJ_LAZSTAND, 2 } };
	default: {
		// Rows are filled from the back. The low coffins come last, in front, so the tall stakes do not cover them.
		std::vector<Prop> props;
		// The bodies of the Butcher's room: FalloutAutotestObjectFiles loads their files whether his quest is on this level or not.
		for (const _object_id type : { OBJ_TNUDEM1, OBJ_TNUDEM2, OBJ_TNUDEM3, OBJ_TNUDEM4, OBJ_TNUDEW1, OBJ_TNUDEW2, OBJ_TNUDEW3,
		         OBJ_TORTURE1, OBJ_TORTURE2, OBJ_TORTURE3, OBJ_TORTURE4, OBJ_TORTURE5 })
			props.push_back({ type, 0 });
		props.insert(props.end(), { { OBJ_L1LIGHT, 0 }, { OBJ_SARC, 1 }, { OBJ_SARC, 3 }, { OBJ_SARC, 5 } }); // Closed, half open, open.
		return props;
	}
	}
}

/** A full level has no slot left in the object table (MAXOBJECTS): the barrels farthest from the hero go (ProcessObjects deletes them next tick). */
void MakeRoomForProps(const Player &player, size_t wanted)
{
	std::vector<std::pair<int, int>> barrels; // Distance, object index.
	for (int i = 0; i < ActiveObjectCount; i++) {
		const Object &object = Objects[ActiveObjects[i]];
		if (object._otype == OBJ_BARREL || object._otype == OBJ_BARRELEX)
			barrels.emplace_back(player.position.tile.ManhattanDistance(object.position), ActiveObjects[i]);
	}
	std::sort(barrels.rbegin(), barrels.rend());
	const int needed = static_cast<int>(wanted) - (MAXOBJECTS - ActiveObjectCount);
	for (int k = 0; k < needed && k < static_cast<int>(barrels.size()); k++)
		Objects[barrels[k].second]._oDelFlag = true;
	LogInfo("AUTOTEST props room: {} objects, removing {} barrels", ActiveObjectCount, std::max(0, std::min(needed, static_cast<int>(barrels.size()))));
}

/** Puts the reskinned level objects of one group around the hero, so one screenshot shows them all. Returns whether every one found a place. */
bool SpawnProps(const Player &player, int group)
{
	std::vector<Prop> props;
	size_t placed = 0;
	for (const Prop &prop : PropList(group)) {
		if (!prop.onHero) {
			props.push_back(prop);
			continue;
		}
		const Object *object = AddObject(prop.type, player.position.tile);
		LogInfo("AUTOTEST prop {} on the hero at ({},{}) drawn={}", static_cast<int>(prop.type), player.position.tile.x, player.position.tile.y, object != nullptr && object->_oAnimData.has_value());
		if (object != nullptr)
			placed++;
	}
	// Every second tile within PropReach, so neighbors do not cover each other; a crowded room may need the far ones.
	// Each prop takes the first such tile that suits it, so a prop that needs a wall does not hold up the others.
	constexpr int PropReach = 16;
	const auto suits = [&](const Prop &prop, Point position) {
		if (position == player.position.tile)
			return false;
		if (prop.wall != 0) {
			// A flat wall face behind the object (as TFit_Shrine asks: a tile a wall trap could sit in), open floor on both sides along it.
			const bool northEast = prop.wall == 1;
			return InDungeonBounds(position) && !IsTileSolid(position) && dObject[position.x][position.y] == 0 && dMonster[position.x][position.y] == 0
			    && dItem[position.x][position.y] == 0 && TileHasAny(position + (northEast ? Direction::NorthEast : Direction::NorthWest), TileProperties::Trap)
			    && !IsTileSolid(position + (northEast ? Direction::NorthWest : Direction::NorthEast))
			    && !IsTileSolid(position + (northEast ? Direction::SouthEast : Direction::SouthWest))
			    && dObject[(position + (northEast ? Direction::NorthWest : Direction::NorthEast)).x][(position + (northEast ? Direction::NorthWest : Direction::NorthEast)).y] == 0;
		}
		// The tile and the ones behind it: large fountains take all four, tall objects reach over the one behind.
		for (const Displacement d : { Displacement { 0, 0 }, Displacement { 0, -1 }, Displacement { -1, 0 }, Displacement { -1, -1 } }) {
			const Point p = position + d;
			if (!InDungeonBounds(p) || IsTileSolid(p) || dObject[p.x][p.y] != 0 || dMonster[p.x][p.y] != 0 || dItem[p.x][p.y] != 0)
				return false;
		}
		return true;
	};
	size_t next = 0;
	for (const Prop &prop : props) {
		std::optional<Point> spot;
		for (int dy = -PropReach; dy <= PropReach && !spot; dy += 2) {
			for (int dx = -PropReach; dx <= PropReach && !spot; dx += 2) {
				// Walls run on any tile, so wall props look at the odd tiles too.
				for (int odd = 0; odd <= (prop.wall != 0 ? 3 : 0) && !spot; odd++) {
					const Point position = player.position.tile + Displacement { dx + odd % 2, dy + odd / 2 };
					if (suits(prop, position))
						spot = position;
				}
			}
		}
		if (!spot)
			continue;
		Object *object = AddObject(prop.type, *spot);
		if (object == nullptr)
			break; // The level's object table is full.
		if (prop.frame != 0)
			object->_oAnimFrame = prop.frame;
		LogInfo("AUTOTEST prop {} frame {} at ({},{}) drawn={}", static_cast<int>(prop.type), object->_oAnimFrame, spot->x, spot->y, object->_oAnimData.has_value());
		next++;
	}
	placed += next;
	const size_t wanted = PropList(group).size();
	LogInfo("AUTOTEST props placed {} of {}", placed, wanted);
	return placed == wanted;
}

} // namespace

namespace {
// The town asks for every tile of every frame, and the mod list is built anew on each call: look again only now and then.
bool ModActive = false;
uint32_t ModCheckedAt = 0;
bool ModChecked = false;
} // namespace

namespace {
OptionalOwnedClxSpriteList DialogFrames;
} // namespace

void FalloutModsChanged()
{
	DialogFrames = std::nullopt;
	ModChecked = false;
	FalloutDeathsModsChanged();
}

bool IsFalloutModActive()
{
	constexpr uint32_t RefreshMs = 250;
	bool &Active = ModActive;
	uint32_t &CheckedAt = ModCheckedAt;
	bool &Checked = ModChecked;
	const uint32_t now = SDL_GetTicks();
	if (!Checked || now - CheckedAt >= RefreshMs) {
		Checked = true;
		CheckedAt = now;
		Active = false;
		for (const std::string_view mod : GetOptions().Mods.GetActiveModList())
			Active = Active || mod == "fallout";
	}
	return Active;
}

void FalloutAutotestObjectFiles(uint16_t filesWidths[])
{
	const int group = PropGroup();
	std::vector<_object_id> types = FalloutShrineAutotestObjects(); // FALLOUT_AUTOTEST_SHRINES.
	if (!FalloutAutotestActive() || (group == 0 && types.empty()))
		return;
	if (group != 0) {
		for (const Prop &prop : PropList(group))
			types.push_back(prop.type);
	}
	constexpr size_t MaxObjectFiles = 40; // Size of pObjCels in objects.cpp.
	// LoadLevelObjects adds the files of this level type (doors, braziers) afterwards; count them too.
	std::vector<bool> used(ObjMasterLoadList.size());
	for (size_t i = 0; i < used.size(); i++)
		used[i] = filesWidths[i] != 0;
	for (const ObjectData &data : AllObjects) {
		if (data.olvltype == leveltype)
			used[data.ofindex] = true;
	}
	size_t files = std::count(used.begin(), used.end(), true);
	for (const _object_id type : types) {
		const ObjectData &data = AllObjects[type];
		if (used[data.ofindex])
			continue;
		if (files == MaxObjectFiles) {
			LogInfo("AUTOTEST FAIL props: no room for more object files");
			return;
		}
		filesWidths[data.ofindex] = data.animWidth;
		used[data.ofindex] = true;
		files++;
	}
}

namespace {

/** One row of txtdata/fallout/guns.tsv (convert.py): what a Fallout gun changes besides its item row. */
struct GunStyle {
	std::string baseName; // Original bow rows have no appended cursor index.
	char sprite = WepChar[static_cast<size_t>(PlayerWeaponGraphic::Bow)]; // Letter of the hero's sprite files.
	int effect = -1;                                                       // Row of the shot in the mod's effects.tsv, past Diablo's own.
	std::string tracer;                                                    // Missile file of the bullet, empty: Diablo's arrow slot (the yellow tracer).
	std::string damage;                                                    // Fallout's damage type (convert.DAMAGE_TYPES), empty in mod folders from before.
	OptionalOwnedClxSpriteList tracerSprites;
	bool tracerLoaded = false;
};

std::vector<GunStyle> &GunStyles()
{
	static std::vector<GunStyle> Styles;
	static bool Loaded = false;
	if (Loaded)
		return Styles;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\guns.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogInfo("Fallout guns: no {}, every gun looks and sounds like the pistol", Filename);
		return Styles;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		// Fields by position: the damage column is new (phase 5), a mod folder from before has four.
		std::vector<std::string> fields;
		for (DataFileField field : record)
			fields.emplace_back(field.value());
		fields.resize(std::max<size_t>(fields.size(), 5));
		GunStyle &style = Styles.emplace_back();
		if (fields.size() > 5 && fields[5] == "1")
			style.baseName = fields[0];
		const std::string &sprite = fields[1]; // fields[0]: the gun's name, for people reading the file.
		const std::string &effect = fields[2];
		style.tracer = fields[3];
		style.damage = fields[4];
		if (sprite.size() == 1)
			style.sprite = sprite[0];
		const int row = effect.empty() ? -1 : std::atoi(effect.c_str());
		// Past every SfxID and inside the loaded table (another effects.tsv, e.g. Hellfire's, may have won): else the bow sound plays.
		style.effect = row > static_cast<int>(SfxID::LAST) && static_cast<size_t>(row) < GetSfxCount() ? row : -1;
		if (style.effect < 0)
			LogError("Fallout guns: shot row {} is not in the effects table, the gun sounds like the pistol", effect);
	}
	if (std::count_if(Styles.begin(), Styles.end(), [](const GunStyle &s) { return s.baseName.empty(); }) != FalloutGunCount())
		LogError("Fallout guns: {} styles in {} for {} appended guns", Styles.size(), Filename, FalloutGunCount());
	return Styles;
}

/** The style of the Fallout gun the player shoots with (the hand GetPlrAnimWeaponId takes the weapon graphic from), or none. */
GunStyle *HeldGun(const Player &player)
{
	if (!IsFalloutModActive())
		return nullptr;
	const Item *weapon = nullptr;
	for (const inv_body_loc hand : { INVLOC_HAND_LEFT, INVLOC_HAND_RIGHT }) {
		const Item &item = player.InvBody[hand];
		if (!item.isEmpty() && item._iClass == ICLASS_WEAPON && player.CanUseItem(item))
			weapon = &item;
	}
	if (weapon == nullptr || weapon->_itype != ItemType::Bow)
		return nullptr;
	std::vector<GunStyle> &styles = GunStyles();
	if (weapon->_iCurs < ICURS_FALLOUT_FIRST) {
		if (weapon->IDidx < 0 || static_cast<size_t>(weapon->IDidx) >= AllItemsList.size())
			return nullptr;
		for (GunStyle &style : styles) {
			if (!style.baseName.empty() && style.baseName == AllItemsList[weapon->IDidx].iName)
				return &style;
		}
		return nullptr;
	}
	const size_t index = static_cast<size_t>(weapon->_iCurs - ICURS_FALLOUT_FIRST);
	return index < styles.size() ? &styles[index] : nullptr;
}

char GunSprite(const Player &player)
{
	// convert.py builds the gun sets for the Warrior only; other classes keep the bow's files.
	const GunStyle *gun = player._pClass == HeroClass::Warrior ? HeldGun(player) : nullptr;
	return gun != nullptr ? gun->sprite : WepChar[static_cast<size_t>(PlayerWeaponGraphic::Bow)];
}

/** Gun set each player's sprites were last loaded with, 0 before the first load. */
std::array<char, MAX_PLRS> LoadedGunSprite {};

} // namespace

int FalloutGunCount()
{
	int guns = 0;
	for (size_t i = IDI_NUM_DEFAULT_ITEMS; i < AllItemsList.size(); ++i)
		guns += AllItemsList[i].itype == ItemType::Bow ? 1 : 0;
	return guns;
}

char FalloutWeaponChar(const Player &player, PlayerWeaponGraphic graphic, bool remember)
{
	const char gun = GunSprite(player);
	const size_t id = player.getId();
	if (remember && id < LoadedGunSprite.size())
		LoadedGunSprite[id] = gun;
	return graphic == PlayerWeaponGraphic::Bow ? gun : WepChar[static_cast<size_t>(graphic)];
}

bool FalloutGunSpritesStale(const Player &player)
{
	const size_t id = player.getId();
	return id < LoadedGunSprite.size() && LoadedGunSprite[id] != 0 && LoadedGunSprite[id] != GunSprite(player);
}

bool FalloutPlayShot(const Player &player)
{
	const GunStyle *gun = HeldGun(player);
	if (gun == nullptr || gun->effect < 0)
		return false;
	PlaySfxLoc(static_cast<SfxID>(gun->effect), player.position.tile);
	return true;
}

std::string_view FalloutGunDamageType(const Player &player)
{
	const GunStyle *gun = HeldGun(player);
	return gun != nullptr ? std::string_view(gun->damage) : std::string_view {};
}

void FalloutGunTracer(Missile &missile, const Player &player)
{
	GunStyle *gun = HeldGun(player);
	if (gun == nullptr || gun->tracer.empty() || HeadlessMode)
		return;
	if (!gun->tracerLoaded) {
		gun->tracerLoaded = true;
		const std::string path = "missiles\\" + gun->tracer; // The loader adds .cl2.
		auto sprites = LoadCl2WithStatus(path.c_str(), missile._miAnimWidth);
		if (sprites)
			gun->tracerSprites = std::move(*sprites);
		else
			LogError("Fallout guns: tracer {}: {}", path, sprites.error());
	}
	// One frame per direction, like the arrow (_miAnimFrame is the direction).
	if (gun->tracerSprites && gun->tracerSprites->numSprites() == missile._miAnimData->numSprites())
		missile._miAnimData = ClxSpriteList { *gun->tracerSprites };
}

namespace {

/** One row of txtdata/fallout/gunsets.tsv (convert.py): from which frame of a gun set's attack the gun is up. */
struct GunSetAim {
	char sprite;
	char look; // Armor look (fallout_looks.hpp): each outfit's shot has its own frame count in Fallout.
	int aimFrame; // First frame of the attack with the gun up; the ones before it are the raise.
	int frames;   // Frames of the attack.
};

const std::vector<GunSetAim> &GunSetAims()
{
	static std::vector<GunSetAim> Aims;
	static bool Loaded = false;
	if (Loaded)
		return Aims;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\gunsets.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogInfo("Fallout guns: no {}, the gun drops between shots", Filename);
		return Aims;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string sprite;
		std::string look;
		GunSetAim aim {};
		reader.readString("sprite", sprite);
		reader.readString("look", look);
		reader.readInt("aimFrame", aim.aimFrame);
		reader.readInt("frames", aim.frames);
		if (sprite.size() != 1 || look.size() != 1 || aim.aimFrame < 0 || aim.aimFrame >= aim.frames) {
			LogError("Fallout guns: bad row in {}: '{}' {} {}", Filename, sprite, aim.aimFrame, aim.frames);
			continue;
		}
		aim.sprite = sprite[0];
		aim.look = look[0];
		Aims.push_back(aim);
	}
	return Aims;
}

/** Whether the local hero's gun is up: set once an attack of a held button reached its aim frame, cleared on release. */
bool GunUp = false;

/** The aim of the gun set the local Warrior holds, when its attack sprites are loaded and match the table; else none. */
const GunSetAim *HeldGunSetAim(const Player &player)
{
	if (&player != MyPlayer || player._pClass != HeroClass::Warrior || !IsFalloutModActive() || !player.UsesRangedWeapon() || FalloutGunSpritesStale(player) || FalloutLookSpritesStale(player))
		return nullptr;
	const char sprite = GunSprite(player);
	const char look = FalloutArmorChar(player, ArmourChar[player._pgfxnum >> 4], false);
	const PlayerAnimationData &attack = player.AnimationData[static_cast<size_t>(player_graphic::Attack)];
	if (!attack.sprites)
		return nullptr;
	for (const GunSetAim &aim : GunSetAims()) {
		if (aim.sprite == sprite && aim.look == look)
			return attack.spritesForDirection(player._pdir).numSprites() == static_cast<uint32_t>(aim.frames) ? &aim : nullptr;
	}
	return nullptr;
}

/** Whether the attack button is held down for an attack (RepeatPlayerAction keeps shooting then). */
bool AttackHeld()
{
	return (sgbMouseDown == CLICK_LEFT || ControllerActionHeld == GameActionType_PRIMARY_ACTION)
	    && IsAnyOf(LastPlayerAction, PlayerActionType::Attack, PlayerActionType::AttackMonsterTarget, PlayerActionType::AttackPlayerTarget);
}

} // namespace

bool FalloutHoldingFire()
{
	return AttackHeld() && !FalloutWeaponSwapPending() && pcurs == CURSOR_HAND;
}

void FalloutGunAimTick()
{
	if (MyPlayer == nullptr) {
		GunUp = false;
		return;
	}
	const Player &player = *MyPlayer;
	const GunSetAim *aim = HeldGunSetAim(player);
	if (aim == nullptr || !AttackHeld() || FalloutReloading())
		GunUp = false;
	else if (player._pmode == PM_RATTACK)
		GunUp = GunUp || player.AnimInfo.currentFrame >= aim->aimFrame;
	else if (player._pmode != PM_STAND)
		GunUp = false; // Walking, hit, blocking, casting: the gun goes down.
}

std::optional<ClxSprite> FalloutAimedSprite(const Player &player)
{
	if (!GunUp || &player != MyPlayer || !AttackHeld())
		return std::nullopt;
	const GunSetAim *aim = HeldGunSetAim(player);
	if (aim == nullptr)
		return std::nullopt;
	// Between shots the hero stands (or shows the preview of the next shot, its first frame: the gun down).
	const bool raising = player._pmode == PM_RATTACK && player.AnimInfo.currentFrame < aim->aimFrame; // Same counter as FalloutGunAimTick.
	if (!raising && player._pmode != PM_STAND)
		return std::nullopt;
	// The attack's last frame: aimed, the recoil over.
	return player.AnimationData[static_cast<size_t>(player_graphic::Attack)].spritesForDirection(player._pdir)[aim->frames - 1];
}

namespace {

/** Sound -> message of txtdata/fallout/herolines.tsv. */
const std::unordered_map<SfxID, std::string> &HeroLines()
{
	static std::unordered_map<SfxID, std::string> Lines;
	static bool Loaded = false;
	if (Loaded)
		return Lines;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\herolines.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogInfo("Fallout hero lines: no {}, the hero's lines show no message", Filename);
		return Lines;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		SfxID sfx = SfxID::None;
		std::string text;
		reader.read("sfx", sfx, ParseSfxId);
		reader.readString("text", text);
		Lines[sfx] = std::move(text);
	}
	return Lines;
}

} // namespace

namespace {

SfxID DelayedHeroLine = SfxID::None;
std::string HeroLineInstead;

} // namespace

void FalloutHeroLine(const Player &player, SfxID sfx)
{
	if (&player != MyPlayer || sfx == SfxID::None || !IsFalloutModActive())
		return;
	const auto &lines = HeroLines();
	const auto found = lines.find(sfx);
	if (found != lines.end())
		InitDiabloMsg(HeroLineInstead.empty() ? found->second : HeroLineInstead, 2500);
}

void FalloutHeroLineLater(const Player &player, SfxID sfx)
{
	DelayedHeroLine = &player == MyPlayer ? sfx : SfxID::None;
}

void FalloutBossLine(SfxID sfx)
{
	if (!IsFalloutModActive())
		return;
	switch (sfx) {
	case SfxID::ButcherGreeting:
		InitDiabloMsg("Dr. Bleed: Roll up your sleeve. Hold this one down!", 2800, true);
		break;
	case SfxID::LeoricGreeting:
		InitDiabloMsg(Speeches[TEXT_KING11].txtstr);
		break;
	case SfxID::LazarusGreeting:
		InitDiabloMsg(Speeches[TEXT_VILE13].txtstr);
		break;
	case SfxID::Warlord:
		InitDiabloMsg(Speeches[TEXT_WARLRD9].txtstr);
		break;
	case SfxID::DiabloGreeting:
		InitDiabloMsg("Your ride's over, mutie. Time to die.");
		break;
	default:
		break;
	}
}

void FalloutHeroLineDue(SfxID sfx)
{
	FalloutBossLine(sfx);
	if (sfx == DelayedHeroLine && MyPlayer != nullptr)
		FalloutHeroLine(*MyPlayer, sfx);
	DelayedHeroLine = SfxID::None;
}

void FalloutHeroLineInstead(std::string_view text)
{
	HeroLineInstead = text;
}

bool FalloutAimsAtBarrel(const Player &player, const Object &object)
{
	return IsFalloutModActive() && player.UsesRangedWeapon() && object.isExplosive() && !object.IsBroken() && object.canInteractWith()
	    && player.position.tile.WalkingDistance(object.position) >= 2 && LineClearMovingMissile(player.position.tile, object.position);
}

bool FalloutShotHitsBarrel(Missile &missile, Point position)
{
	if (!IsFalloutModActive() || missile.sourceType() != MissileSource::Player || IsNoneOf(missile._mitype, MissileID::Arrow, MissileID::FireArrow, MissileID::LightningArrow,
	        MissileID::ChainBall, MissileID::BloodHit, MissileID::MetalHit, MissileID::FireOnly))
		return false;
	Object *object = FindObjectAtPosition(position);
	if (object == nullptr || !object->isExplosive() || object->IsBroken() || !object->canInteractWith())
		return false;
	BreakObject(*missile.sourcePlayer(), *object);
	return true;
}

void FalloutBarrelBlast(const Player &player, Monster &monster, int &minDamage, int &maxDamage)
{
	if (!IsFalloutModActive())
		return;
	minDamage = 8 + 2 * currlevel;
	maxDamage = 16 + 2 * currlevel;
	if (!monster.isPlayerMinion())
		monster.tag(player);
}

bool FalloutRadsActive()
{
	return IsFalloutModActive();
}

bool FalloutFullFlaskDome()
{
	return IsFalloutModActive();
}

namespace {

constexpr uint8_t AutomapBrightSlot = PAL8_BLUE;
constexpr uint8_t AutomapDimSlot = PAL8_RED;
constexpr SDL_Color AutomapBrightGreen { 150, 255, 140, 255 };
constexpr SDL_Color AutomapDimGreen { 40, 200, 70, 255 }; // The Pip-Boy's screen.

} // namespace

uint8_t FalloutAutomapColor(bool bright, uint8_t diabloColor)
{
	if (!IsFalloutModActive())
		return diabloColor;
	return bright ? AutomapBrightSlot : AutomapDimSlot;
}

void FalloutAutomapPalette()
{
	if (!IsFalloutModActive())
		return;
	logical_palette[AutomapBrightSlot] = AutomapBrightGreen;
	logical_palette[AutomapDimSlot] = AutomapDimGreen;
}

namespace {

int DialogTextDepth = 0;
FalloutTextStyle DialogTextStyle = FalloutTextStyle::Dialog;

/** Stable palette colors of the dialog text (besides the automap's greens). */
constexpr uint8_t DialogYellow = PAL8_YELLOW + 1; // Fallout's highlighted option, light yellow.
constexpr uint8_t DialogBlue = PAL8_BLUE + 1;     // Magic items; Diablo's own pale blue (176) looks white on black.
constexpr uint8_t DialogRed = 227;                // Diablo's unusable item red (red.trn).
constexpr uint8_t LabelYellow = PAL16_YELLOW + 2; // Fallout's headings (ARMOR, SKILLS): khaki ddc47e.
constexpr uint8_t ButtonKhaki = PAL16_YELLOW + 4; // Fallout's button lettering: pale khaki bca86c ...
constexpr uint8_t ButtonPushed = PAL16_YELLOW + 7; // ... darker while pressed.
/** Diablo's font ramp: 192 brightest .. 207 darkest; Fallout's sheets use 192 only (tools/fallout/fonts.py INK). */
constexpr uint8_t FontRampFirst = 192;
constexpr uint8_t FontRampBright = 199;
constexpr uint8_t FontRampLast = 207;

} // namespace

FalloutDialogText::FalloutDialogText(FalloutTextStyle style)
    : previous_(DialogTextStyle)
{
	DialogTextDepth++;
	DialogTextStyle = style;
}

FalloutDialogText::~FalloutDialogText()
{
	DialogTextDepth--;
	DialogTextStyle = previous_;
}

bool FalloutDialogTextActive()
{
	return DialogTextDepth > 0 && IsFalloutModActive();
}

std::string FalloutCapitals(std::string_view text)
{
	std::string out(text);
	if (FalloutDialogTextActive()) {
		for (char &c : out)
			c = (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
	}
	return out;
}

bool FalloutDialogFont(uint16_t row)
{
	return row == 0 && FalloutDialogTextActive();
}

namespace {
bool MenuHighlightOn = false;
} // namespace

bool FalloutMenuFont()
{
	return DialogTextStyle == FalloutTextStyle::Menu;
}

FalloutMenuHighlight::FalloutMenuHighlight(bool on)
    : previous_(MenuHighlightOn)
{
	MenuHighlightOn = on;
}

FalloutMenuHighlight::~FalloutMenuHighlight()
{
	MenuHighlightOn = previous_;
}

const uint8_t *FalloutDialogColors(text_color color)
{
	if (!FalloutDialogTextActive())
		return nullptr;
	if (DialogTextStyle == FalloutTextStyle::Menu)
		return FalloutMenuColors(color, MenuHighlightOn);
	uint8_t ink;
	if (DialogTextStyle != FalloutTextStyle::Dialog && color != ColorBlack) {
		if (DialogTextStyle == FalloutTextStyle::Label)
			ink = LabelYellow;
		else
			ink = color == ColorButtonpushed ? ButtonPushed : ButtonKhaki;
	} else switch (color) {
	case ColorWhitegold:
	case ColorUiGold:
	case ColorUiGoldDark:
		ink = AutomapBrightSlot;
		break;
	case ColorBlue:
		ink = DialogBlue;
		break;
	case ColorRed:
	case ColorDialogRed:
	case ColorInGameDialogRed:
		ink = DialogRed;
		break;
	case ColorYellow:
	case ColorOrange:
	case ColorInGameDialogYellow:
		ink = DialogYellow;
		break;
	case ColorBlack:
		ink = 0;
		break;
	default:
		ink = AutomapDimSlot;
		break;
	}
	static std::unordered_map<uint8_t, std::array<uint8_t, 256>> Tables;
	auto [it, added] = Tables.try_emplace(ink);
	if (added) {
		for (int i = 0; i < 256; i++)
			it->second[i] = static_cast<uint8_t>(i);
		for (int i = FontRampFirst; i <= FontRampLast; i++)
			it->second[i] = i <= FontRampBright ? ink : 0;
	}
	return it->second.data();
}

bool FalloutDialogBack(const Surface &out, int x, int y, int width, int height)
{
	if (!FalloutDialogTextActive())
		return false;
	// The store and quest windows have a ten-pixel bezel outside their text area.
	if (height == 297 && (width == 585 || width == 265)) {
		if (!DialogFrames)
			DialogFrames = LoadClx("data\\fallout\\dialogs.clx");
		ClxDraw(out, { x - 10, y + height + 9 }, (*DialogFrames)[width == 585 ? 0 : 1]);
	} else {
		FillRect(out, x, y, width, height, 0);
	}
	return true;
}

UiFlags FalloutDialogSelected(UiFlags flags)
{
	if (!FalloutDialogTextActive())
		return flags;
	constexpr UiFlags Colors = UiFlags::ColorYellow | UiFlags::ColorGold | UiFlags::ColorBlack | UiFlags::ColorWhite | UiFlags::ColorWhitegold
	    | UiFlags::ColorRed | UiFlags::ColorBlue | UiFlags::ColorOrange | UiFlags::ColorUiGold | UiFlags::ColorUiSilver | UiFlags::ColorUiGoldDark
	    | UiFlags::ColorUiSilverDark | UiFlags::ColorDialogWhite | UiFlags::ColorDialogYellow | UiFlags::ColorDialogRed
	    | UiFlags::ColorButtonface | UiFlags::ColorButtonpushed;
	return (flags & ~Colors) | UiFlags::ColorYellow;
}

bool FalloutDialogHidesSelector()
{
	return FalloutDialogTextActive();
}

namespace {

/** Top left of a counter's first digit in panel coordinates (tools/fallout/panels.py COUNTERS, less the 16 rows above
 * the panel line) and the digit size. */
constexpr Point CounterPositions[] = { { 125, 102 }, { 491, 102 } };
constexpr Size CounterDigit { 9, 17 };
constexpr int CounterDigits = 3;
OptionalOwnedClxSpriteList CounterSprites;
bool CounterSpritesTried = false;

void DrawCounter(const Surface &out, Point position, int value, int maximum, int left)
{
	// Fallout's HP counter: white, yellow at half or less left, red at a quarter or less (frames 0-9, 10-19, 20-29).
	int color = 0;
	if (maximum <= 0)
		color = 0; // No mana at all: nothing to warn about.
	else if (left * 4 <= maximum)
		color = 2;
	else if (left * 2 <= maximum)
		color = 1;
	value = std::clamp(value, 0, 999); // Fallout's counters have three digits; more life shows as 999.
	for (int i = CounterDigits - 1; i >= 0; i--) {
		RenderClxSprite(out, (*CounterSprites)[color * 10 + value % 10], position + Displacement { i * CounterDigit.width, 0 });
		value /= 10;
	}
}

} // namespace

void FalloutDrawCounters(const Surface &out)
{
	if (!IsFalloutModActive() || MyPlayer == nullptr)
		return;
	if (!CounterSpritesTried) {
		CounterSpritesTried = true;
		CounterSprites = LoadOptionalClx("data\\fallout\\counter.clx");
	}
	if (!CounterSprites || CounterSprites->numSprites() < 30)
		return;
	const Point panel = GetMainPanel().position;
	const Player &player = *MyPlayer;
	DrawCounter(out, panel + Displacement { CounterPositions[0].x, CounterPositions[0].y }, player._pHitPoints.whole(), player._pMaxHP.whole(), player._pHitPoints.whole());
	if (!FalloutHudActive()) // Phase 8: the Geiger dial in place of the RAD counter.
		DrawCounter(out, panel + Displacement { CounterPositions[1].x, CounterPositions[1].y }, FalloutRads(player), FalloutMaxRads, FalloutMaxRads - FalloutRads(player));
}

Rectangle FalloutCounterRect(int counter)
{
	if (!IsFalloutModActive() || (counter == 1 && FalloutHudActive()))
		return {};
	const Point position = GetMainPanel().position + Displacement { CounterPositions[counter].x, CounterPositions[counter].y };
	return { position, { CounterDigit.width * CounterDigits, CounterDigit.height } };
}

bool FalloutPlainSlot(int itemQuality)
{
	return IsFalloutModActive() && itemQuality == ITEM_QUALITY_NORMAL;
}

int FalloutQuestTextLineHeight(int diabloLineHeight)
{
	// Fallout's 9 px glyphs at 2x are 18 px; Fallout's dialogs leave a third of the glyph between lines.
	return IsFalloutModActive() ? 26 : diabloLineHeight;
}

bool FalloutIsTown()
{
	return leveltype == DTYPE_TOWN && IsFalloutModActive();
}

std::optional<std::string_view> FalloutText(std::string_view key, bool plural)
{
	struct Entry {
		std::string_view key;
		std::string_view singular;
		std::string_view plural;
	};
	// Keys are the English source texts (ngettext pairs by their singular).
	static constexpr Entry Texts[] = {
		{ "{:s} gold piece", "{:s} cap", "{:s} caps" },
		{ "You have {:s} gold piece. How many do you want to remove?", "You have {:s} cap. How many do you want to remove?", "You have {:s} caps. How many do you want to remove?" },
		{ "{:s} gold", "{:s} caps", {} },
		{ " Gold", " Caps", {} },
		{ "Gold: ", "Caps: ", {} },
		{ "Your gold: {:s}", "Your caps: {:s}", {} },
		{ "You do not have enough gold", "You do not have enough caps", {} },
		{ "but it will cost 50 gold", "but it will cost 50 caps", {} },
		{ "How many gold pieces do you want to withdraw?", "How many caps do you want to withdraw?", {} },
		{ "Doubles gold capacity", "Doubles caps capacity", {} },
		{ "$Gold:", "$Caps:", {} },
		{ "You can select a specific amount of gold to drop by right-clicking on a pile of gold in your inventory.", "You can select a specific amount of caps to drop by right-clicking on a pile of caps in your inventory.", {} },
		// There is no mana: radiation (fallout_rads.hpp).
		{ "Mana", "Rads, rad resist", {} },
		{ "Mana: {:d}", "Rads: {:d}", {} },
		{ "Mana: {:+d}", "Rad resistance: {:+d}%", {} },
		{ "Mana Shield", "Force Field", {} },
		{ "restore some mana", "lowers radiation by 150 rads", {} },
		{ "restore all mana", "lowers radiation by 500 rads", {} },
		{ "restore some life and mana", "restore some life, -150 rads", {} },
		{ "restore all life and mana", "restore all life, -500 rads", {} },
		{ "user loses all mana", "contaminated: irradiates the user", {} },
		{ "hit steals 3% mana", "hits lower radiation (3%)", {} },
		{ "hit steals 5% mana", "hits lower radiation (5%)", {} },
		{ "increase magic", "increase intelligence, resist radiation", {} },
		{ "Show mana values", "Show radiation values", {} },
		{ "Displays current / max mana value on mana globe.", "Displays current / lethal radiation on the radiation globe.", {} },
		{ "Mana Potion Pickup", "Nuka-Cola Pickup", {} },
		{ "Number of Mana potions to pick up automatically.", "Number of Nuka-Colas to pick up automatically.", {} },
		{ "Full Mana Potion Pickup", "RadAway Pickup", {} },
		{ "Number of Full Mana potions to pick up automatically.", "Number of RadAways to pick up automatically.", {} },
		{ "Use mana potion", "Use Nuka-Cola or RadAway", {} },
		{ "Use mana potions from belt.", "Use Nuka-Cola or RadAway from belt.", {} },
		// Gear and skills replace spells (fallout_gear.hpp).
		{ "{:d} Scroll", "{:d} left", "{:d} left" },
		{ "spells are increased {:d} level", "skills are increased {:d} level", "skills are increased {:d} levels" },
		{ "spells are decreased {:d} level", "skills are decreased {:d} level", "skills are decreased {:d} levels" },
		{ "Magic", "Intelligence", {} },
		{ "Magic:", "Intelligence:", {} }, // Hero boxes of the front end.
		{ " {:d} Mag", " {:d} Int", {} },
		{ "{:+d} to magic", "{:+d} to intelligence", {} },
		{ "{:s} Spell", "{:s}", {} },
		{ "Scroll of {:s}", "{:s}", {} },
		{ "Spell", "Skill", {} },
		{ "Scroll", "Item", {} },
		{ "Resist magic", "Resist energy", {} },
		{ "Resist Magic: {:+d}%", "Resist Energy: {:+d}%", {} },
		{ "Resist Magic: {:+d}% MAX", "Resist Energy: {:+d}% MAX", {} },
		{ " Magic", " Energy", {} },
		{ "No magic resistance", "No resistances", {} },
		{ "Some Magic Resistances", "Some Resistances", {} },
		{ "Some Magic Immunities", "Some Immunities", {} },
		{ "Quick Cast", "Quick Use", {} },
		{ "Spell hotkeys instantly cast the spell, rather than switching the readied spell.", "Hotkeys instantly use the skill or item, rather than readying it.", {} },
		{ "Previous quick spell", "Previous quick choice", {} },
		{ "Selects the previous quick spell (cycles).", "Selects the previous quick skill or item (cycles).", {} },
		{ "Next quick spell", "Next quick choice", {} },
		{ "Selects the next quick spell (cycles).", "Selects the next quick skill or item (cycles).", {} },
		{ "Speedbook", "Quick choice", {} },
		{ "Open Speedbook.", "Open the quick choice of skills and items.", {} },
		{ "Spell action", "Use action", {} },
		{ "Cast the active spell.", "Use the readied skill or item.", {} },
		{ "Gamepad hotspell menu", "Gamepad hotkey menu", {} },
		{ "Hold to set or use spell hotkeys.", "Hold to set or use hotkeys.", {} },
		{ "A Spellbook", "A Handbook", {} },
		{ "Spell Level {:d}", "Level {:d}", {} },
		{ "Spell Level 0 - Unusable", "Level 0", {} },
		{ "Spell Hotkey {:s}", "Hotkey {:s}", {} },
		{ "spells", "skills", {} },
		{ "Spell book", "Skills", {} },
		{ "Spellbook", "Skills", {} },
		{ "Open Spellbook.", "Open the list of skills.", {} },
		{ "Select current spell button", "Choose a skill or item", {} },
		{ "Quick spell {}", "Quick skill or item {}", {} },
		{ "Hotkey for skill or spell.", "Hotkey for a skill or item.", {} },
		{ "Town Portal", "Maintenance Shaft", {} },
		{ "from {:s}", "opened by {:s}", {} },
		{ "spell levels unchanged (?)", "skill levels unchanged (?)", {} },
		{ "Right-click to read, then\nleft-click to target", "Right-click to use, then\nleft-click to target", {} },
		{ "Select from spell book, then\ncast spell to read", "Select from the list of skills,\nthen cast to use", {} },
		{ "Select from spell book,\nthen {} to read", "Select from the list of skills,\nthen {} to use", {} },
		{ "S: Open Speedbook", "S: Choose a skill or item", {} },
		{ "B: Open Spellbook", "B: Open the list of skills", {} },
		{ "F5, F6, F7, F8:     Set hotkey for skill or spell", "F5, F6, F7, F8:     Set hotkey for a skill or item", {} },
		{ "Useable items that are small in size, such as potions or scrolls, are automatically placed in your 'belt' located at the top of the Interface bar . When an item is placed in the belt, a small number appears in that box. Items may be used by either pressing the corresponding number or right-clicking on the item.", "Useable items that are small in size, such as Stimpaks, chems or grenades, are automatically placed in your 'belt' located at the top of the Interface bar . When an item is placed in the belt, a small number appears in that box. Items may be used by either pressing the corresponding number or right-clicking on the item.", {} },
		{ "$Skills & Spells:", "$Skills & Gear:", {} },
		{ "You can access your list of skills and spells by left-clicking on the 'SPELLS' button in the interface bar. Memorized spells and those available through staffs are listed here. Left-clicking on the spell you wish to cast will ready the spell. A readied spell may be cast by simply right-clicking in the play area.", "You can access your list of skills, grenades, chems and devices by left-clicking on the 'SKILLS' button in the interface bar. Left-clicking on the one you wish to use will ready it. What is ready may be used by simply right-clicking in the play area.", {} },
		{ "$Using the Speedbook for Spells:", "$Quick Choice:", {} },
		{ "Left-clicking on the 'readied spell' button will open the 'Speedbook' which allows you to select a skill or spell for immediate use. To use a readied skill or spell, simply right-click in the main play area.", "Left-clicking on the picture of the readied skill or item opens a quick choice of all you can use. Right-click in the main play area to use it: grenades fly to where you point, up to ten tiles.", {} },
		{ "Shift + Left-clicking on the 'select current spell' button will clear the readied spell.", "Shift + Left-clicking on that picture will clear it.", {} },
		{ "$Setting Spell Hotkeys:", "$Setting Hotkeys:", {} },
		{ "You can assign up to four Hotkeys for skills, spells or scrolls. Start by opening the 'speedbook' as described in the section above. Press the F5, F6, F7 or F8 keys after highlighting the spell you wish to assign.", "You can assign up to four Hotkeys for skills, grenades, chems or devices. Open the quick choice as described in the section above and press the F5, F6, F7 or F8 keys after highlighting the one you wish to assign.", {} },
		{ "$Spell Books:", "$Skill Books:", {} },
		{ "Reading more than one book increases your knowledge of that spell, allowing you to cast the spell more effectively.", "Read manuals to raise skills up to level five. Intelligence improves treatment and technology and cuts recovery time by up to 30%. Medical skills share a timer. Skills cost no ammo or rads.", {} },
		// The townsfolk's new names (PEOPLE and NAMES in tools/fallout/town.py).
		{ "Griswold", "Slug", {} },
		{ "Talk to Griswold", "Talk to Slug", {} },
		{ "Pepin", "Doc Yarrow", {} },
		{ "Talk to Pepin", "Talk to Doc Yarrow", {} },
		{ "Ogden", "Tubbs", {} },
		{ "Talk to Ogden", "Talk to Tubbs", {} },
		{ "Cain", "Sage", {} },
		{ "Talk to Cain", "Talk to Sage", {} },
		{ "Farnham", "Rotgut", {} },
		{ "Talk to Farnham", "Talk to Rotgut", {} },
		{ "Adria", "Vesper", {} },
		{ "Talk to Adria", "Talk to Vesper", {} },
		{ "Gillian", "Dusty", {} },
		{ "Talk to Gillian", "Talk to Dusty", {} },
		{ "Wirt", "Stub", {} },
		{ "Talk to Wirt", "Talk to Stub", {} },
		{ "Farnham the Drunk", "Rotgut the Drunk", {} },
		{ "Wirt the Peg-legged boy", "Stub the Peg-legged Kid", {} },
		{ "Slain Townsman", "Dead Settler", {} },
		{ "King Leoric's Tomb", "Set's Lair", {} },
		{ "Skeleton King's Lair", "Set's Lair", {} },
		{ "A Dark Passage", "the Pump Intake", {} },
		{ "Archbishop Lazarus' Lair", "Reverend Ward's Lab", {} },
		{ "Unholy Altar", "Reverend Ward's Lab", {} },
		{ "The Unholy Altar", "Reverend Ward's Lab", {} },
		{ "Down to dungeon", "Down to the temple", {} },
		{ "Down to catacombs", "Down to the gang hideouts", {} },
		{ "Down to caves", "Down to the mines", {} },
		{ "Down to hell", "Enter the Enclave Vault", {} },
		{ "Portal to", "Security lift to", {} },
		{ "Down to Diablo", "Command deck: Frank Horrigan", {} },
		{ "The Great Conflict", "Pump Crew: First Shift", {} },
		{ "The Wages of Sin are War", "Pump Crew: Second Line", {} },
		{ "The Tale of the Horadrim", "Pump Crew: Final Shift", {} },
		{ "The Dark Exile", "Lost and Found", {} },
		{ "The Sin War", "Transport Receipt", {} },
		{ "The Binding of the Three", "Intake Test", {} },
		{ "The Realms Beyond", "Radio Club: First Transmission", {} },
		{ "Tale of the Three", "Radio Club: Second Transmission", {} },
		{ "The Black King", "Radio Club: Last Transmission", {} },
		{ "Ancient Tome", "Research Archive", {} },
		{ "Mythical Book", "Ward Register", {} },
		{ "Book of Vileness", "Lab Station", {} },
		{ "Book of the Blind", "Range Log", {} },
		{ "Book of Blood", "Quartermaster's Note", {} },
		{ "Steel Tome", "Armory Order", {} },
		{ "Vile Stand", "Reverend Ward's Stand", {} },
		{ "Skull Lever", "Security Lever", {} },
		{ "Sarcophagus", "Coffin", {} },
		{ "Crucified Skeleton", "Bone Totem", {} },
		{ "Skeleton Tome", "Burial Register", {} },
		{ "Decapitated Body", "Dead Scavenger", {} },
		{ "Large Chest", "Ammo Crate", {} },
		{ "Chest", "Footlocker", {} },
		{ "Poisoned Water Supply", "Pump Intake", {} },
		{ "Blacksmith's shop", "Gunsmith's shop", {} },
		{ "Healer's home", "Doctor's office", {} },
		{ "Leave Healer's home", "Leave the office", {} },
		{ "Witch's shack", "Chemist's shack", {} },
		{ "Auto Gold Pickup", "Auto Caps Pickup", {} },
		{ "Gold is automatically collected when in close proximity to the player.", "Caps are automatically collected when in close proximity to the player.", {} },
	};
	static const std::unordered_map<std::string_view, const Entry *> ByKey = [] {
		std::unordered_map<std::string_view, const Entry *> map;
		for (const Entry &entry : Texts)
			map.emplace(entry.key, &entry);
		return map;
	}();
	const auto found = ByKey.find(key);
	if (found == ByKey.end())
		return FalloutShrineText(key); // Shrine messages and object names (txtdata\fallout\shrines.tsv).
	if (!IsFalloutModActive())
		return std::nullopt;
	const Entry &entry = *found->second;
	return plural && !entry.plural.empty() ? entry.plural : entry.singular;
}

std::string_view FalloutGoldLabel()
{
	return IsFalloutModActive() ? "Caps" : LanguageTranslate("Gold");
}

namespace {
struct Warp {
	Point tile;
	dungeon_type type;
};
// The town's warp manholes, as in town.py WARPS; each has (2 * CoverSpan + 1)^2 cover frames after the map's.
constexpr Warp Warps[] = { { { 49, 21 }, DTYPE_CATACOMBS }, { { 17, 69 }, DTYPE_CAVES }, { { 41, 80 }, DTYPE_HELL }, { { 57, 40 }, DTYPE_NONE } };

/** The last one is the maintenance shaft of the hero's shaft map (town.py SHAFT): open as long as his portal is. */
bool IsCoverOpen(const Warp &warp)
{
	return warp.type != DTYPE_NONE ? IsWarpOpen(warp.type) : Portals[MyPlayerId].open;
}
constexpr int CoverSpan = 1;
constexpr int CoverFrames = (2 * CoverSpan + 1) * (2 * CoverSpan + 1);
} // namespace

bool FalloutDrawTownTile(const Surface &out, Point tilePosition, Point targetBufferPosition, bool ground)
{
	constexpr int TownTiles = 96;
	constexpr int MapColumns = TownTiles * TownTiles;
	constexpr int ColumnCount = MapColumns + 3; // Hideout shutter. The Vault shaft uses ground frames.
	constexpr int LegacyVaultEnd = MapColumns + 15;
	constexpr int GroundTiles = 112; // Include the visible margin beyond the town sectors.
	if (leveltype != DTYPE_TOWN || !IsFalloutModActive())
		return false;
	static OptionalOwnedClxSpriteList Ground;
	static OptionalOwnedClxSpriteList Columns;
	static bool Tried = false;
	if (!Tried) {
		Tried = true;
		{
			auto loadedGround = LoadCelWithStatus("levels\\towndata\\fgrnd", 64);
			auto loadedColumns = LoadCelWithStatus("levels\\towndata\\fcols", 64);
			// One frame per tile, then the warps' covers; a stale or partial file from an older conversion falls back to Diablo's town.
			if (loadedGround && loadedColumns && loadedGround->numSprites() == GroundTiles * GroundTiles + std::size(Warps) * CoverFrames
			    && (loadedColumns->numSprites() == ColumnCount || loadedColumns->numSprites() == MapColumns
			        || loadedColumns->numSprites() == LegacyVaultEnd || loadedColumns->numSprites() == LegacyVaultEnd + 3)) {
				Ground = std::move(*loadedGround);
				Columns = std::move(*loadedColumns);
			} else {
				LogError("fallout: town pictures missing or of the wrong size, drawing Diablo's town");
			}
		}
	}
	if (!Ground || !Columns)
		return false;
	if (tilePosition.x < 0 || tilePosition.y < 0 || tilePosition.x >= GroundTiles || tilePosition.y >= GroundTiles)
		return true;
	int groundFrame = tilePosition.y * GroundTiles + tilePosition.x;
	if (tilePosition.x >= TownTiles || tilePosition.y >= TownTiles) {
		if (ground)
			ClxDraw(out, targetBufferPosition, (*Ground)[groundFrame]);
		return true;
	}
	int frame = tilePosition.y * TownTiles + tilePosition.x;
	// Older conversions stored the closed Vault door in two rows of columns.
	if (!ground && Columns->numSprites() >= LegacyVaultEnd && tilePosition.x <= 44 && !IsCoverOpen(Warps[2])) {
		if (tilePosition.y == 79 && tilePosition.x >= 37)
			frame = MapColumns + tilePosition.x - 37;
		if (tilePosition.y == 78 && tilePosition.x >= 38)
			frame = MapColumns + 8 + tilePosition.x - 38;
	}
	// The hideout shutter replaces the three wall columns behind the trigger.
	const Point door = Warps[0].tile;
	if (!ground && (Columns->numSprites() == ColumnCount || Columns->numSprites() == LegacyVaultEnd + 3) && tilePosition.y == door.y - 1
	    && std::abs(tilePosition.x - door.x) <= 1 && !IsCoverOpen(Warps[0]))
		frame = static_cast<int>(Columns->numSprites()) - 3 + tilePosition.x - door.x + 1;
	// A warp the hero has not opened yet shows its closed trapdoor (town.py WARPS, townart.cover_frames).
	for (size_t k = 0; k < std::size(Warps); k++) {
		const Displacement d = tilePosition - Warps[k].tile;
		if (std::abs(d.deltaX) <= CoverSpan && std::abs(d.deltaY) <= CoverSpan && !IsCoverOpen(Warps[k]))
			groundFrame = GroundTiles * GroundTiles + static_cast<int>(k) * CoverFrames + (d.deltaY + CoverSpan) * (2 * CoverSpan + 1) + d.deltaX + CoverSpan;
	}
	// The engine only runs its floor pass on open tiles.
	if (ground || TileHasAny(tilePosition, TileProperties::Solid | TileProperties::BlockMissile))
		ClxDraw(out, targetBufferPosition, (*Ground)[groundFrame]);
	if (!ground)
		ClxDraw(out, targetBufferPosition, (*Columns)[frame]);
	return true;
}

int FalloutWasteDistance(Point tile)
{
	if (leveltype != DTYPE_CAVES || setlevel || currlevel < 9 || currlevel > 12 || !IsFalloutModActive())
		return 3;

	const bool repository = FalloutWasteRepository();
	int nearest = 3;
	for (int y = tile.y - 2; y <= tile.y + 2; ++y) {
		for (int x = tile.x - 2; x <= tile.x + 2; ++x) {
			const Point source { x, y };
			const int distance = tile.WalkingDistance(source);
			if (distance >= nearest || !InDungeonBounds(source))
				continue;

			const int piece = dPiece[x][y];
			// L3 pieces with animated runoff pixels (palette slots 1–31).
			const bool river = FalloutRunoffPiece(piece);
			// Only barrel6/7 in mines.py carry radioactive waste. Tank and cart tiles change on 11–12.
			const bool drums = repository
			    ? IsAnyOf(piece, 183, 191, 195, 197, 229, 270, 275, 293, 295)
			    : IsAnyOf(piece, 187, 197, 243, 290);
			if ((river || drums) && (distance < 2 || LineClearMissile(tile, source)))
				nearest = distance;
		}
	}
	return nearest;
}

int FalloutVaultFloor()
{
	return !setlevel && currlevel >= 13 && currlevel <= 16 && IsFalloutModActive() ? currlevel : 0;
}

VaultTiles FalloutVaultTiles()
{
	switch (FalloutVaultFloor()) {
	case 14:
		return { "levels\\l4data\\l4_14.cel", "levels\\l4data\\l4_14.min" };
	case 15:
		return { "levels\\l4data\\l4_15.cel", "levels\\l4data\\l4_15.min" };
	case 16:
		return { "levels\\l4data\\l4_16.cel", "levels\\l4data\\l4_16.min" };
	default:
		return { "levels\\l4data\\l4.cel", "levels\\l4data\\l4.min" };
	}
}

bool FalloutContainment()
{
	return currlevel == 12 && FalloutWasteRepository();
}

bool FalloutWasteRepository()
{
	return !setlevel && (currlevel == 11 || currlevel == 12) && IsFalloutModActive();
}

int FalloutInteriorVariant()
{
	if (setlevel || currlevel < 6 || currlevel > 8 || !IsFalloutModActive())
		return 0;
	return currlevel - 5;
}

// Stable wear and fittings without consuming gameplay RNG.
static unsigned HideoutPattern(Point tile)
{
	unsigned key = tile.x * 73856093U ^ tile.y * 19349663U ^ currlevel * 83492791U;
	key ^= key >> 16;
	key *= 0x7feb352dU;
	return key ^ (key >> 15);
}

// A single impact on a solid wall anchors the spray and the trail below.
// Both passes use the same coordinates, even when furniture obscures the base.
static bool HideoutImpact(Point wall, bool left)
{
	const auto impact = [left](Point p) {
		return dPiece[p.x][p.y] == (left ? 0 : 4) && dObject[p.x][p.y] == 0 && HideoutPattern(p) % 4 == 1;
	};
	if (!impact(wall))
		return false;
	const Point previous = wall - (left ? Displacement { 0, 2 } : Displacement { 2, 0 });
	return !InDungeonBounds(previous) || !impact(previous);
}

static int HideoutBlood(Point tile)
{
	const auto clear = [](Point p) {
		return IsAnyOf(dPiece[p.x][p.y], 1, 6, 8, 9, 10, 11) && dObject[p.x][p.y] == 0 && dSpecial[p.x][p.y] == 0;
	};
	if (!clear(tile))
		return -1;
	for (bool left : { true, false }) {
		const Displacement step = left ? Displacement { 1, 0 } : Displacement { 0, 1 };
		Point p = tile;
		for (int distance = 1; distance <= 3; ++distance) {
			p = p - step;
			if (HideoutImpact(p, left)) {
				const unsigned variant = HideoutPattern(p) >> 8;
				if (distance == 1)
					return 12 + variant % 3;
				if (distance == 2) {
					if (variant % 5 == 1)
						return 17 + (variant >> 4) % 2;
					return 15 + (left ? 0 : 1);
				}
				if (variant % 5 == 1 || variant % 5 == 2)
					return -1;
				if (variant % 5 == 0)
					return 17 + (variant >> 4) % 2;
				return 19 + (left ? 0 : 1);
			}
			if (!clear(p))
				break;
		}
	}
	return -1;
}

// Floor pass only. Follow actual objects, including their positions after a
// reload. These marks must stay underneath actors, loot and the furniture.
void FalloutFloorDetails(const Surface &out, Point tile, Point screen, int light)
{
	if (setlevel || !IsFalloutModActive() || tile.x < 4 || tile.y < 4 || tile.x >= MAXDUNX - 4 || tile.y >= MAXDUNY - 4)
		return;
	int frame = -1;
	if (currlevel == 3 || currlevel == 7) {
		for (int axis = 0; axis < 2 && frame < 0; ++axis) {
			for (int step = 1; step <= 3; ++step) {
				const Point p = tile - (axis == 0 ? Displacement { step, 0 } : Displacement { 0, step });
				const Object *target = FindObjectAtPosition(p);
				if (currlevel == 3 && target != nullptr && target->_otype == (axis == 0 ? OBJ_L1LDOOR : OBJ_L1RDOOR)) {
					for (int side : { -2, 2 }) {
						const Point bars = p + (axis == 0 ? Displacement { 0, side } : Displacement { side, 0 });
						if (IsAnyOf(dPiece[bars.x][bars.y], 47, 61, 62, 63))
							frame = step - 1;
					}
				}
				if (currlevel == 7 && ((target != nullptr && target->IsChest()) || dPiece[p.x][p.y] == 270))
					frame = 3 + axis;
				if (frame >= 0 || IsTileSolid(p))
					break;
			}
		}
	} else if (currlevel == 12 && !FalloutRunoffPiece(dPiece[tile.x][tile.y])) {
		for (int dx = -1; dx <= 1; ++dx) {
			for (int dy = -1; dy <= 1; ++dy) {
				const Object *obj = FindObjectAtPosition(tile + Displacement { dx, dy });
				if (obj != nullptr && obj->_otype == OBJ_STORYBOOK)
					frame = 5;
			}
		}
	} else if (currlevel == 14) {
		// The hospital table and the adjacent monitor share a light floor.
		for (const Displacement offset : { Displacement { 0, 0 }, Displacement { -1, 0 }, Displacement { 0, -1 } }) {
			const Point p = tile + offset;
			const Object *obj = FindObjectAtPosition(p);
			if ((obj != nullptr && IsAnyOf(obj->_otype, OBJ_TNUDEM1, OBJ_TNUDEM4)) || IsAnyOf(dPiece[p.x][p.y], 203, 209))
				frame = 6;
		}
	}
	if (currlevel >= 5 && currlevel <= 8 && leveltype == DTYPE_CATACOMBS) {
		const int blood = HideoutBlood(tile);
		if (blood >= 0)
			frame = blood;
	}
	const int piece = dPiece[tile.x][tile.y];
	if (frame < 0 && currlevel >= 13 && currlevel <= 16 && piece >= 16 && piece <= 19
	    && dObject[tile.x][tile.y] == 0 && HideoutPattern(tile) % 103 == 0) {
		// Isolated debris on ordinary deck only. Leave the lift approaches clear.
		frame = 7 + (HideoutPattern(tile) >> 8) % 4;
	}
	if (frame < 0 && currlevel >= 5 && currlevel <= 8 && piece >= 8 && piece <= 11) {
		const unsigned pattern = HideoutPattern(tile);
		if (currlevel == 8 && pattern % 27 == 0)
			frame = 11; // Recessed steel grate
		else if (pattern % 33 == 0)
			frame = 7 + (pattern >> 8) % 4;
	}
	if (frame < 0)
		return;
	static const OptionalOwnedClxSpriteList Marks = []() -> OptionalOwnedClxSpriteList {
		auto loaded = LoadCelWithStatus("data\\fallout\\floor_details", 64);
		if (loaded && loaded->numSprites() >= 7)
			return std::move(*loaded);
		return {};
	}();
	if (Marks && static_cast<unsigned>(frame) < Marks->numSprites())
		ClxDrawTRN(out, screen, (*Marks)[frame], LightTables[light].data());
}

// Draw only at straight sections of solid wall. Nothing enters the object grid,
// so paths, line of fire, save records and door operations stay unchanged.
void FalloutDrawFurniture(const Surface &out, Point tile, Point screen, int light)
{
	if (setlevel || !IsTileSolid(tile) || !IsFalloutModActive())
		return;
	const bool vault = leveltype == DTYPE_HELL;
	const int area = vault ? currlevel - 9 : currlevel - 5;
	if (area < (vault ? 4 : 0) || area >= (vault ? 8 : 4))
		return;

	const auto leftWall = [vault](Point p) {
		return vault ? dPiece[p.x][p.y] < 4 : TileHasAny(p, TileProperties::TransparentLeft);
	};
	const bool left = leftWall(tile);
	const auto available = [&](Point p) {
		if (!InDungeonBounds(p) || !IsTileSolid(p) || dObject[p.x][p.y] != 0 || leftWall(p) != left)
			return false;
		const int piece = dPiece[p.x][p.y];
		const bool plain = piece == 0 || piece == 2 || piece == 4 || piece == 5;
		if (!plain && (vault || !((piece >= 59 && piece <= 112) || (piece >= 274 && piece <= 303))))
			return false;
		const Point front = p + (left ? Displacement { 1, 0 } : Displacement { 0, 1 });
		return InDungeonBounds(front) && !IsTileSolid(front) && dObject[front.x][front.y] == 0 && dSpecial[front.x][front.y] == 0;
	};
	if (!available(tile))
		return;

	static OptionalOwnedClxSpriteList Furniture;
	static bool Tried = false;
	if (!Tried) {
		Tried = true;
		auto loaded = LoadCelWithStatus("data\\fallout\\interiors", 96);
		if (loaded && loaded->numSprites() >= 8 * 2 * 8)
			Furniture = std::move(*loaded);
	}
	if (!Furniture)
		return;
	// Plain wall halves only. Anchor signs above the furniture, away from windows.
	if (!vault && Furniture->numSprites() >= 152 && IsAnyOf(dPiece[tile.x][tile.y], 0, 4)
	    && !TransList[dTransVal[tile.x][tile.y]]) {
		const unsigned pattern = HideoutPattern(tile);
		if (Furniture->numSprites() >= 156 && HideoutImpact(tile, left)) {
			const int spray = 152 + (left ? 0 : 2) + (pattern >> 9) % 2;
			ClxDrawTRN(out, { screen.x - 16 + (left ? -16 : 16), screen.y - 23 }, (*Furniture)[spray], LightTables[light].data());
		} else if (pattern % 2 == 0) {
			const int sign = 128 + area * 6 + (left ? 0 : 3) + (pattern >> 8) % 3;
			ClxDrawTRN(out, { screen.x - 16 + (left ? -16 : 16), screen.y - 54 }, (*Furniture)[sign], LightTables[light].data());
		}
	}
	// Evaluate a complete group from either member, with a gap between
	// groups. Prefer two adjacent clear positions near the middle of a bay.
	const int along = left ? tile.y : tile.x;
	const int across = left ? tile.x : tile.y;
	const int phase = along + 3 * across + currlevel;
	const int offset = phase % 7;
	if (offset >= 5)
		return;
	const auto at = [&](int i) -> Point {
		const int coord = along - offset + i;
		return left ? Point { across, coord } : Point { coord, across };
	};
	int start = -1;
	bool paired = false;
	for (int i : { 2, 1, 3, 0, 4 }) {
		if (!available(at(i)))
			continue;
		if (start == -1)
			start = i;
		if (i < 4 && available(at(i + 1))) {
			start = i;
			paired = true;
			break;
		}
	}
	const int slot = offset - start;
	if (slot < 0 || slot > (paired ? 1 : 0))
		return;
	// Only the approach gets a sentry in the barracks. Elsewhere cycle
	// between work areas without consuming the dungeon random stream.
	const int pattern = phase / 7 * 3 + across * 7 + currlevel + across / 4 + (left ? 1 : 0);
	int pair = currlevel == 6 ? 1 + pattern % 3 : pattern % 4;
	for (int i = 0; i < numtrigs; ++i) {
		if (at(start).WalkingDistance(trigs[i].position) <= 6 && (currlevel != 6 || (pattern % 3 == 0))) {
			pair = 0;
			break;
		}
	}
	const int frame = area * 16 + (left ? 0 : 8) + (paired ? pair * 2 + slot : 7);
	// Spread wide seats and desks along the wall's 2:1 axis.
	const int spread = vault && currlevel >= 14 ? 10 : 6;
	const int shift = paired ? (slot == 0 ? spread : -spread) : 0;
	// Full-depth Vault walls meet the floor on the front edge of the tile.
	const int depth = vault ? 30 : 7;
	const Point pos { screen.x - 16 + (left ? depth + shift : -depth - shift), screen.y + (vault ? 14 : 2) - shift / 2 };
	ClxDrawTRN(out, pos, (*Furniture)[frame], LightTables[light].data());
}

bool FalloutGangCampaign = false;
bool FalloutMineCampaign = false;
bool FalloutTempleCampaign = false;
bool FalloutClinicCampaign = false;

bool FalloutHasGangRoster()
{
	// A partial conversion must never silently change the generated monster
	// indices. Extra unrelated unique rows may follow the two ranks.
	std::array<bool, 16> present {};
	for (const auto &data : UniqueMonstersData) {
		const bool ace = data.mTrnName == "foace";
		if (!ace && data.mTrnName != "fochief")
			continue;
		if (data.mlevel < 1 || data.mlevel > 8 || (data.mlevel >= 5 && !IsGoat(data.mtype)))
			return false;
		const size_t slot = 2 * (data.mlevel - 1) + (ace ? 1 : 0);
		if (present[slot])
			return false;
		present[slot] = true;
	}
	return std::all_of(present.begin(), present.end(), [](bool found) { return found; });
}

void FalloutApplyStartLevel()
{
	FalloutGangCampaign = IsFalloutModActive() && FalloutHasGangRoster();
	FalloutMineCampaign = IsFalloutModActive();
	FalloutTempleCampaign = IsFalloutModActive();
	FalloutClinicCampaign = IsFalloutModActive();
	FalloutWaterlineCampaign = FalloutGangCampaign;
	const char *value = std::getenv("FALLOUT_START_LEVEL");
	if (value == nullptr || !(IsFalloutModActive() || FalloutAutotestActive()))
		return;
	const int level = std::clamp(std::atoi(value), 0, 16);
	Player &myPlayer = *MyPlayer;
	myPlayer.setLevel(static_cast<uint8_t>(level));
	setlevel = false;
	currlevel = static_cast<uint8_t>(level);
	leveltype = GetLevelType(currlevel);
	// The two entrances normally exclude one another in a campaign.
	if (FalloutAutotestActive() && std::getenv("FALLOUT_AUTOTEST_INTAKE") != nullptr && (level == 2 || level == 3)) {
		Quests[Q_PWATER]._qactive = level == 2 ? QUEST_INIT : QUEST_NOTAVAIL;
		Quests[Q_SKELKING]._qactive = level == 3 ? QUEST_INIT : QUEST_NOTAVAIL;
	}
	// FALLOUT_AUTOTEST_SEED=n: the same dungeon in every run, to compare shots.
	if (const char *sample = std::getenv("FALLOUT_BALANCE_SAMPLE"); FalloutBalanceActive() && sample != nullptr && std::string_view(sample) == "route")
		return; // Preserve the campaign-generated seed for a direct navigation replay.
	if (const char *seed = std::getenv("FALLOUT_AUTOTEST_SEED"); seed != nullptr && FalloutAutotestActive())
		DungeonSeeds[level] = static_cast<uint32_t>(std::strtoul(seed, nullptr, 10));
}

bool FalloutAutotestActive()
{
	static const bool Active = std::getenv("FALLOUT_AUTOTEST") != nullptr;
	return Active;
}

namespace {

/** The same folder, after resolving links and dots (an empty path when it does not exist). */
std::string Canonical(const std::string &path)
{
	char resolved[PATH_MAX];
	if (realpath(path.c_str(), resolved) == nullptr)
		return {};
	return resolved;
}

} // namespace

bool FalloutAutotestCreateHero(uint32_t &saveNumber)
{
	if (FalloutBalanceActive()) {
		const char *seed = std::getenv("FALLOUT_AUTOTEST_SEED");
		FalloutBalanceSeed(seed == nullptr ? 1 : std::strtoul(seed, nullptr, 10));
	}
	// The autotests save and load: never in either player profile, whatever slot.
	std::string base = paths::BasePath();
	if (!base.empty() && base.back() != '/')
		base += '/';
	for (const char *folder : { "userdata", "userdata-demo" }) {
		const std::string userdata = Canonical(base + folder);
		if (!userdata.empty() && (Canonical(paths::PrefPath()) == userdata || Canonical(paths::ConfigPath()) == userdata)) {
			LogError("AUTOTEST FAIL refused: protected profile ({}); use a disposable --save-dir and --config-dir", userdata);
			diablo_quit(2);
		}
	}
	if (const char *saves = std::getenv("FALLOUT_AUTOTEST_SAVES"); saves != nullptr && std::string_view(saves) == "old") {
		// A save written by an older build of the mod (fallout_saves_test.cpp): no hero created. The test saves and loads
		// many times (slot and shared stash), so it works on a copy: every save file and the record go into a fresh
		// subfolder that becomes the save folder; the source files are never written.
		const std::string source = paths::PrefPath();
		if (!FileExists((source + "oldsave.txt").c_str())) {
			LogError("AUTOTEST FAIL refused: =old needs the record oldsave.txt beside the save in {}", source);
			diablo_quit(2);
		}
		const std::string copy = source + "saves-old-copy/";
		RecursivelyCreateDir(copy.c_str());
		for (const std::string &name : ListFiles(copy.c_str()))
			RemoveFile((copy + name).c_str());
		for (const std::string &name : ListFiles(source.c_str())) {
			const bool save = name.size() > 3 && name.compare(name.size() - 3, 3, ".sv") == 0;
			if (save || name == "oldsave.txt")
				CopyFileOverwrite((source + name).c_str(), (copy + name).c_str());
		}
		paths::SetPrefPath(copy);
		LogInfo("AUTOTEST saves working on a copy in {}", copy);
		const char *slot = std::getenv("FALLOUT_AUTOTEST_SAVES_SLOT");
		saveNumber = static_cast<uint32_t>(std::clamp(slot != nullptr ? std::atoi(slot) : 0, 0, static_cast<int>(MAX_CHARACTERS) - 1));
		if (!OpenSaveArchive(saveNumber)) {
			LogError("AUTOTEST FAIL saves: no save in slot {} of {}", saveNumber, paths::PrefPath());
			diablo_quit(1);
		}
		return true;
	}
	_uiheroinfo info {};
	// Never over a hero already in the save folder: the files on disk decide (the autotest skips the hero list, hero_names is empty).
	info.saveNumber = pfile_first_save_num_free_on_disk();
	if (info.saveNumber >= MAX_CHARACTERS) {
		LogError("AUTOTEST FAIL refused: every save slot of {} is taken", paths::PrefPath());
		diablo_quit(2);
	}
	info.heroclass = HeroClass::Warrior;
	if (const char *model = std::getenv("FALLOUT_HERO_MODEL"); model != nullptr && std::string_view(model) == "female")
		info.falloutHeroModel = FalloutHeroModel::Female;
	CopyUtf8(info.name, "Autotest", sizeof(info.name));
	pfile_ui_save_create(&info);
	saveNumber = info.saveNumber;
	return false;
}

void FalloutTestKitTick()
{
	static const bool Kit = std::getenv("FALLOUT_TEST_KIT") != nullptr;
	static std::string checked; // The hero already looked at: each hero once per run, a later new hero too.
	if (!Kit || !IsFalloutModActive() || MyPlayer == nullptr || !MyPlayer->plractive || checked == MyPlayer->_pName)
		return;
	Player &player = *MyPlayer;
	checked = player._pName;
	bool hasGun = false;
	const auto isGun = [](const Item &item) { return !item.isEmpty() && item.IDidx >= IDI_NUM_DEFAULT_ITEMS && FalloutIsGun(item); };
	for (const Item &item : InventoryAndBeltPlayerItemsRange { player })
		hasGun = hasGun || isGun(item);
	for (const Item &item : player.InvBody)
		hasGun = hasGun || isGun(item);
	if (player.getCharacterLevel() != 1 || player._pExperience != 0 || hasGun) {
		LogInfo("Fallout test kit: only a new hero without Fallout guns gets it");
		return;
	}
	player._pBaseStr = std::max(player._pBaseStr, std::min(100, player.GetMaximumAttributeValue(CharacterAttribute::Strength)));
	player._pBaseDex = player.GetMaximumAttributeValue(CharacterAttribute::Dexterity);
	int onGround = 0;
	const auto place = [&](Item item) {
		GenerateNewSeed(item);
		item._iIdentified = true;
		item._iStatFlag = true;
		if (AutoPlaceItemInInventory(player, item) || ActiveItemCount >= MAXITEMS)
			return;
		PlaceItemInWorld(std::move(item), GetSuperItemLoc(player.position.tile)); // Nearest free floor, never a wall or another item.
		onGround++;
	};
	for (size_t i = 0; i < AllItemsList.size(); i++) {
		if (i < IDI_NUM_DEFAULT_ITEMS && AllItemsList[i].itype != ItemType::Bow)
			continue;
		Item gun;
		GetItemAttrs(gun, static_cast<_item_indexes>(i), 1);
		if (FalloutIsAmmoPack(gun) || FalloutPouchTier(gun) > 0)
			continue; // The rounds go into the reserve instead; pouches are never carried.
		place(gun);
	}
	FalloutAmmoFill(player);
	// Each piece of gear (fallout_gear.hpp) and a book of every skill.
	std::vector<SpellID> given;
	for (size_t i = 0; i < IDI_NUM_DEFAULT_ITEMS; i++) {
		const ItemData &data = AllItemsList[i];
		if (IsNoneOf(data.iMiscId, IMISC_SCROLL, IMISC_SCROLLT) || std::find(given.begin(), given.end(), data.iSpell) != given.end())
			continue;
		given.push_back(data.iSpell);
		Item gear;
		InitializeItem(gear, static_cast<_item_indexes>(i));
		if (FalloutThrowable(gear._iSpell))
			gear._iCharges = 19;
		place(gear);
	}
	player._pBaseMag = player.GetMaximumAttributeValue(CharacterAttribute::Magic);
	for (size_t i = 1; i < SpellsData.size(); ++i) {
		const SpellID skill = static_cast<SpellID>(i);
		if (GetSpellBookLevel(skill) < 0)
			continue;
		Item book;
		InitializeItem(book, IDI_BOOK1);
		book._iSpell = skill;
		book._iMinMag = GetSpellData(skill).minInt;
		FalloutNameBook(book);
		place(book);
	}
	CalcPlrInv(player, true);
	LogInfo("Fallout test kit: {} guns and armors, {} pieces of gear, {} things on the ground", AllItemsList.size() - IDI_NUM_DEFAULT_ITEMS, given.size(), onGround);
}

namespace {

/**
 * FALLOUT_AUTOTEST_RADS=1 (with FALLOUT_AUTOTEST=1): radiation in place of mana (fallout_rads.cpp). On a dungeon level with
 * ghouls (1-4): barrel, a ghoul's real blow, spells, chems, resistance, hero files, the loss of life and death.
 * In town (FALLOUT_START_LEVEL=0): nobody dies there, and Pepin washes it off.
 */
void AutotestRads(Player &player, int tick)
{
	static int failures = 0;
	static int skipped = 0;
	static int before = 0;
	static int lifeBefore = 0;
	static Monster *ghoul = nullptr;
	const auto check = [](const char *what, bool ok, int value) {
		LogInfo("AUTOTEST rads {} value={} {}", what, value, ok ? "ok" : "FAIL");
		failures += ok ? 0 : 1;
	};
	const auto setRads = [&player](int rads) {
		FalloutAddRads(player, Fixed26_6::fromInt(rads) + player._pMana - player._pMaxMana);
	};
	const auto finish = []() {
		LogInfo("AUTOTEST rads parts skipped (no room or no such monster): {}", skipped);
		LogInfo(failures == 0 ? "AUTOTEST PASS rads" : "AUTOTEST FAIL rads: {} problems", failures);
		diablo_quit(failures == 0 ? 0 : 1);
	};

	if (std::string_view(std::getenv("FALLOUT_AUTOTEST_RADS")) == "mine") {
		// Isolate terrain on a real generated floor. Run exactly one game second per sample.
		const auto monsters = ActiveMonsterCount;
		ActiveMonsterCount = 0;
		const Point start = player.position.tile;
		const int resistance = player.radResist;
		const int dose = (currlevel - 8) * 4;
		for (int distance : { 1, 2, 3 }) {
			bool found = false;
			for (int y = 16; y < 96 && !found; ++y) {
				for (int x = 16; x < 96; ++x) {
					const Point tile { x, y };
					if (!PosOkPlayer(player, tile) || FalloutWasteDistance(tile) != distance)
						continue;
					player.position.tile = tile;
					found = true;
					break;
				}
			}
			check("mine sample tile", found, distance);
			if (!found)
				continue;
			if (distance == 3) {
				// Check both layouts independently of the random scenery on this floor.
				const Point tile = player.position.tile;
				auto &piece = dPiece[tile.x + 1][tile.y];
				const auto savedPiece = piece;
				piece = 96;
				check("river", FalloutWasteDistance(tile) == 1, piece);
				piece = 187; // Shallow drums become a containment tank.
				check("shallow drums", FalloutWasteDistance(tile) == (currlevel < 11 ? 1 : 3), piece);
				piece = 183; // A mine cart becomes a pile of drums.
				check("deep drums", FalloutWasteDistance(tile) == (currlevel >= 11 ? 1 : 3), piece);
				piece = 273;
				check("ordinary barrel", FalloutWasteDistance(tile) == 3, piece);
				piece = savedPiece;
			}
			const int expected = distance == 1 ? dose : (distance == 2 ? dose / 2 : 0);
			for (int resist : { 0, 50 }) {
				player.radResist = resist;
				setRads(0);
				for (int i = 0; i < 20; ++i)
					FalloutRadsTick();
				check(resist == 0 ? "mine dose" : "mine dose resisted", FalloutRads(player) == expected * (100 - resist) / 100, FalloutRads(player));
			}
		}
		ActiveMonsterCount = monsters;
		player.position.tile = start;
		player.radResist = resistance;
		setRads(0);
		finish();
		return;
	}

	if (leveltype == DTYPE_TOWN) {
		if (tick == 16) {
			setRads(FalloutMaxRads);
			SetPlayerHitPoints(player, Fixed26_6::fromInt(2));
		}
		if (tick == 120) {
			check("town keeps the last point of life", !player.hasNoLife() && player._pHitPoints.whole() == 1, player._pHitPoints.whole());
			StartStore(TalkID::Healer);
			check("pepin washes it off", FalloutRads(player) == 0 && player._pHitPoints == player._pMaxHP, FalloutRads(player));
			finish();
		}
		return;
	}

	if (tick == 14)
		MakeRoomForProps(player, 4);
	if (tick == 16) {
		check("new hero is clean", FalloutRads(player) == 0 && player._pMaxMana == FalloutMaxRads, FalloutRads(player));
		check("no resistance at the start", player.radResist == 0, player.radResist);
		// Two drums at once: a chain counts once and a half.
		int barrels = 0;
		for (const Displacement offset : { Displacement { 1, 0 }, Displacement { 0, 1 }, Displacement { -1, 0 }, Displacement { 0, -1 }, Displacement { 1, 1 }, Displacement { -1, -1 } }) {
			const Point spot = player.position.tile + offset;
			if (barrels == 2 || !PosOkPlayer(player, spot) || FindObjectAtPosition(spot) != nullptr)
				continue;
			Object *barrel = AddObject(OBJ_BARRELEX, spot);
			if (barrel == nullptr)
				continue;
			barrels++;
			BreakObject(player, *barrel);
		}
		check("barrels placed", barrels > 0, barrels);
		before = barrels == 2 ? 300 : 200;
	}
	if (tick == 17)
		check("barrels", FalloutRads(player) == before, FalloutRads(player));
	if (tick == 18)
		Capture("rads_barrel");
	if (tick == 60) {
		ClrDiabloMsg();
		before = FalloutRads(player);
		// A real blow: the first kind of ghoul on the level, next to the hero and too strong to miss.
		for (size_t type = 1; type < LevelMonsterTypeCount && ghoul == nullptr; type++) {
			const std::string_view sprite = LevelMonsterTypes[type].data().spritePath();
			if (sprite != "zombie\\zombie" && sprite != "skelaxe\\sklax") // Not the Glowing Ones: their aura would do without a blow.
				continue;
			for (const Displacement offset : { Displacement { 1, 0 }, Displacement { 0, 1 }, Displacement { -1, 0 }, Displacement { 0, -1 }, Displacement { 1, 1 }, Displacement { -1, -1 }, Displacement { 1, -1 }, Displacement { -1, 1 } }) {
				const Point spot = player.position.tile + offset;
				if (ghoul == nullptr && PosOkPlayer(player, spot))
					ghoul = AddMonster(spot, Direction::South, type, true);
			}
		}
		if (ghoul == nullptr) {
			LogInfo("AUTOTEST rads no ghoul on this level or no room: blow not tested");
			skipped++;
		} else {
			LogInfo("AUTOTEST rads ghoul '{}'", ghoul->name());
			ghoul->activeForTicks = 255;
			player._pIAC = -500;
		}
	}
	if (tick > 60 && tick < 400 && ghoul != nullptr) {
		ghoul->hitPoints = ghoul->maxHitPoints;
		player._pIAC = -500;
		if (FalloutRads(player) > before || tick == 399) {
			check("ghoul's blow", FalloutRads(player) > before && FalloutRads(player) <= before + 50, FalloutRads(player) - before);
			ghoul->hitPoints = Fixed26_6::fromInt(0);
			M_StartKill(*ghoul, player);
			ghoul = nullptr;
			setRads(0);
		}
	}
	// A Glowing One, if the level has any: two tiles away, held still, it irradiates without a blow.
	static Monster *glowing = nullptr;
	if (tick == 402 && ghoul == nullptr) {
		for (size_t type = 1; type < LevelMonsterTypeCount && glowing == nullptr; type++) {
			if (std::string_view(LevelMonsterTypes[type].data().spritePath()) != "skelsd\\sklsr")
				continue;
			for (const Displacement offset : { Displacement { 2, 0 }, Displacement { 0, 2 }, Displacement { -2, 0 }, Displacement { 0, -2 }, Displacement { 2, 2 }, Displacement { -2, -2 } }) {
				const Point spot = player.position.tile + offset;
				if (glowing == nullptr && PosOkPlayer(player, spot) && LineClearMissile(spot, player.position.tile))
					glowing = AddMonster(spot, Direction::South, type, true);
			}
		}
		if (glowing == nullptr) {
			LogInfo("AUTOTEST rads no Glowing One on this level or no room: aura not tested");
			skipped++;
		} else {
			glowing->mode = MonsterMode::Petrified;
		}
		setRads(0);
	}
	if (tick == 442 && glowing != nullptr) { // 2 seconds.
		check("a Glowing One's aura", FalloutRads(player) == 20, FalloutRads(player));
		glowing->mode = MonsterMode::Stand;
		glowing->hitPoints = Fixed26_6::fromInt(0);
		M_StartKill(*glowing, player);
	}
	// A drum three tiles away, shot by the hero, harms the monster behind it and does not reach the hero.
	static Object *drum = nullptr;
	static Item powerArmor;
	static Monster *victim = nullptr;
	static int blastDamage = 0;
	static uint32_t experience = 0;
	static Point heroAt;
	if (tick == 446) {
		setRads(0);
		for (const Displacement d : { Displacement { 1, 0 }, Displacement { 0, 1 }, Displacement { -1, 0 }, Displacement { 0, -1 }, Displacement { 1, 1 }, Displacement { -1, -1 }, Displacement { 1, -1 }, Displacement { -1, 1 } }) {
			int free = 0;
			while (free < 4 && PosOkPlayer(player, player.position.tile + d * (free + 1)) && FindObjectAtPosition(player.position.tile + d * (free + 1)) == nullptr)
				free++;
			if (free < 4)
				continue;
			const Point spot = player.position.tile + d * 3;
			drum = AddObject(OBJ_BARRELEX, spot);
			victim = AddMonster(spot + d, Direction::South, 1, true);
			break;
		}
		if (drum == nullptr || victim == nullptr) {
			LogInfo("AUTOTEST rads no room for a drum: shot not tested");
			skipped++;
			if (drum != nullptr)
				drum->_oDelFlag = true;
			drum = nullptr;
		} else {
			victim->mode = MonsterMode::Petrified; // Always hit, stands still.
			victim->resistance = 0;
			victim->whoHit = 0;
			victim->hitPoints = victim->maxHitPoints = Fixed26_6::fromInt(500);
			check("a click shoots at the drum", FalloutAimsAtBarrel(player, *drum), drum->position.WalkingDistance(player.position.tile));
			player._pIFlags &= ~(ItemSpecialEffect::FireArrows | ItemSpecialEffect::LightningArrows);
			experience = player._pExperience;
		}
	}
	if (drum != nullptr && tick == 448) {
		// A real click on it: the mouse searches the screen for the drum, then the button goes down and up.
		bool found = false;
		for (int y = 100; y < 600 && !found; y += 8) {
			for (int x = 200; x < 1080 && !found; x += 8) {
				MousePosition = { x, y };
				CheckCursMove();
				found = ObjectUnderCursor == drum && pcursmonst == -1 && pcursitem == -1;
			}
		}
		check("the drum under the mouse", found, MousePosition.x);
		SDL_Event click {};
		click.type = SDL_MOUSEBUTTONDOWN;
		click.button.button = SDL_BUTTON_LEFT;
		click.button.state = SDL_PRESSED;
		click.button.x = MousePosition.x;
		click.button.y = MousePosition.y;
		SDL_PushEvent(&click);
		click.type = SDL_MOUSEBUTTONUP;
		click.button.state = SDL_RELEASED;
		SDL_PushEvent(&click);
		heroAt = player.position.tile;
	}
	if (drum != nullptr && tick > 446 && tick < 512) {
		static int brokenAt = 0;
		if (drum->IsBroken() && brokenAt == 0) {
			// Even a petrified target regenerates fractional life every tick.
			blastDamage = 500 - victim->hitPoints.whole();
			brokenAt = tick;
		}
		if (brokenAt != 0 && tick == brokenAt + 4)
			Capture("rads_drum_shot");
	}
	if (drum != nullptr && tick == 512) {
		check("the hero shot from where he stood", player.position.tile == heroAt, player.position.tile.WalkingDistance(heroAt));
		check("the shot sets it off", drum->IsBroken() && !FalloutAimsAtBarrel(player, *drum), drum->_oBreak);
		check("the blast harms the monster", blastDamage >= 8 + 2 * currlevel && blastDamage <= 16 + 2 * currlevel && victim->whoHit != 0, blastDamage);
		check("three tiles are far enough", FalloutRads(player) == 0, FalloutRads(player));
		// A second drum in its place kills the victim: the experience is the hero's.
		victim->hitPoints = Fixed26_6::fromInt(1);
		Object *second = AddObject(OBJ_BARRELEX, drum->position);
		if (second != nullptr)
			BreakObject(player, *second);
		check("a kill by the blast gives experience", second != nullptr && victim->hasNoLife() && player._pExperience > experience, static_cast<int>(player._pExperience - experience));
	}
	constexpr int Later = 110; // After the aura and the drum.
	if (tick == 410 + Later) {
		setRads(700);
		UseItem(player, IMISC_FULLMANA, SpellID::Null, 0);
		check("RadAway", FalloutRads(player) == 200, FalloutRads(player));
		UseItem(player, IMISC_MANA, SpellID::Null, 0);
		check("Nuka-Cola", FalloutRads(player) == 50, FalloutRads(player));
		UseItem(player, IMISC_MANA, SpellID::Null, 0);
		check("never below zero", FalloutRads(player) == 0, FalloutRads(player));

		player._pSplLvl[static_cast<size_t>(FalloutFirstAid)] = 1;
		player._pMemSpells |= GetSpellBitmask(FalloutFirstAid);
		player.executedSpell.spellType = SpellType::Spell;
		ConsumeSpell(player, FalloutFirstAid);
		check("a skill costs no rads", GetManaAmount(player, FalloutFirstAid).whole() == 0 && FalloutRads(player) == 0, FalloutRads(player));
		setRads(FalloutMaxRads);
		check("skills work past the limit", CheckSpell(player, FalloutFirstAid, SpellType::Spell, true) == SpellCheckResult::Success, FalloutRads(player));
		player._pMemSpells = 0;

		setRads(400);
		ModifyPlrMag(player, 30);
		check("intelligence resists, rads stay", player.radResist == 10 && FalloutRads(player) == 400, player.radResist);
		setRads(490);

		PlayerPack pack;
		PackPlayer(pack, player);
		static Player loaded; // Too large for the stack.
		UnPackPlayer(pack, loaded);
		check("hero file keeps the rads", FalloutRads(loaded) == 490, FalloutRads(loaded));
		pack.pMaxManaBase = Swap32LE(15 << 6); // A hero from before the radiation: 3 of 15 mana left.
		pack.pManaBase = Swap32LE(3 << 6);
		UnPackPlayer(pack, loaded);
		check("old hero starts clean", FalloutRads(loaded) == 0, FalloutRads(loaded));
		// Life from items still counts, and goes with the item (a ring of 20 life and 5 vitality; the Warrior has 2 per point).
		const Fixed26_6 maxLife = player._pMaxHP;
		player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(70);
		CalcPlrInv(player, false);
		const int plain = player._pMaxHP.whole();
		Item ring;
		InitializeItem(ring, IDI_GOLD);
		ring._itype = ItemType::Ring;
		ring._iMagical = ITEM_QUALITY_NORMAL;
		ring._iStatFlag = true;
		ring._iPLHP = Fixed10_6::fromInt(20);
		ring._iPLVit = 5;
		ring._iPLMana = Fixed10_6::fromInt(20);
		player.InvBody[INVLOC_RING_LEFT] = ring;
		CalcPlrInv(player, false);
		check("life from items", player._pMaxHP.whole() == plain + 30 && player._pHitPoints == player._pMaxHP, player._pMaxHP.whole() - plain);
		check("resistance from items", player.radResist == 20, player.radResist);
		player.InvBody[INVLOC_RING_LEFT].clear();
		CalcPlrInv(player, false);
		check("life goes with the item", player._pMaxHP.whole() == plain && player.radResist == 10, player._pMaxHP.whole());
		player._pMaxHPBase = player._pHPBase = maxLife;
		CalcPlrInv(player, false);

		// Radiation sickness in three stages.
		setRads(0);
		player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(200);
		CalcPlrInv(player, false);
		player.InvBody[INVLOC_RING_LEFT] = ring; // Life from an item, so life and base life differ.
		CalcPlrInv(player, false);
		player._pHPBase = player._pMaxHPBase;
		CalcPlrInv(player, false);
		const int wholeLife = player._pMaxHP.whole();
		const int aim = player.GetRangedToHit();
		const int blow = player.GetMeleeToHit();
		const auto healed = [&]() { // By a Super Stimpak.
			SetPlayerHitPoints(player, Fixed26_6::fromInt(1));
			player.RestoreFullLife();
			return player._pHitPoints.whole();
		};
		setRads(299);
		check("healthy: a Super Stimpak heals all", healed() == wholeLife, healed());
		setRads(300);
		check("stage 1: it heals a quarter less", healed() == 1 + wholeLife * 3 / 4 && player.GetRangedToHit() == aim, healed());
		setRads(600);
		check("stage 2: worse aim", player.GetRangedToHit() == aim - 20 && player.GetMeleeToHit() == blow - 20 && player._pMaxHP.whole() == wholeLife, player.GetRangedToHit() - aim);
		SetPlayerHitPoints(player, player._pMaxHP);
		setRads(900);
		check("stage 3: a quarter of the life is gone", player._pMaxHP.whole() == wholeLife * 3 / 4 && player._pHitPoints == player._pMaxHP, player._pMaxHP.whole());
		SetPlayerHitPoints(player, player._pMaxHP - Fixed26_6::fromInt(30));
		for (int i = 0; i < 3; i++) {
			FalloutLimitLife(player);
			CalcPlrInv(player, false);
		}
		check("stage 3: changing gear neither heals nor harms", player._pMaxHP.whole() == wholeLife * 3 / 4 && player._pHitPoints.whole() == wholeLife * 3 / 4 - 30, player._pHitPoints.whole());
		// A Super Stimpak and RadAway in the same tick: no life for free at the next change of gear.
		const Fixed26_6 hurt = player._pHitPoints;
		player.RestoreFullLife();
		UseItem(player, IMISC_FULLMANA, SpellID::Null, 0);
		CalcPlrInv(player, false);
		check("life lost to sickness stays lost", player._pMaxHP.whole() == wholeLife && player._pHitPoints.whole() == wholeLife * 3 / 4, player._pHitPoints.whole());
		setRads(900);
		SetPlayerHitPoints(player, hurt);
		player.InvBody[INVLOC_RING_LEFT].clear();
		CalcPlrInv(player, false);
		check("stage 3: without the ring", player._pMaxHP.whole() == 150 && player._pHitPoints.whole() == hurt.whole() - 30, player._pHitPoints.whole());
		PackPlayer(pack, player);
		UnPackPlayer(pack, loaded);
		check("stage 3: hero file", loaded._pMaxHP == player._pMaxHP && loaded._pHitPoints == player._pHitPoints && loaded._pMaxHPBase == player._pMaxHPBase, loaded._pHitPoints.whole());
		UseItem(player, IMISC_FULLREJUV, SpellID::Null, 0);
		check("Super Jet cleans first, then heals", FalloutRads(player) == 400 && player._pMaxHP.whole() == 200 && player._pHitPoints.whole() == 200, player._pHitPoints.whole());

		// Base accessory effects must work even without a rolled magic power.
		const int initialVit = player._pVitality;
		const int initialAC = player.GetArmor();
		int accessories = 0;
		for (size_t i = 0; i < AllItemsList.size(); ++i) {
			const auto &data = AllItemsList[i];
			if (!IsAnyOf(data.itype, ItemType::Ring, ItemType::Amulet) || data.dropRate == 0)
				continue;
			auto &slot = player.InvBody[data.itype == ItemType::Ring ? INVLOC_RING_LEFT : INVLOC_AMULET];
			const Item previous = slot;
			slot = {}; // Item::clear only resets the type. Discard the previous test ring powers.
			GetItemAttrs(slot, static_cast<_item_indexes>(i), 1);
			CalcPlrInv(player, false);
			const auto bonus = FalloutAccessoryBonus(slot);
			check("accessory bonus", !FalloutAccessoryText(slot).empty() && player._pVitality == initialVit + bonus.vitality
			        && player.GetArmor() == initialAC + bonus.armor, bonus.vitality + bonus.armor);
			++accessories;
			slot = previous;
			CalcPlrInv(player, false);
		}
		check("accessories removed", accessories >= 9 && player._pVitality == initialVit && player.GetArmor() == initialAC, accessories);

		// Armor.
		const int strength = player._pBaseStr;
		const Item worn = player.InvBody[INVLOC_CHEST];
		const int bare = player.radResist;
		int protecting = 0;
		bool advancedSeen = false;
		for (size_t i = 0; i < AllItemsList.size(); i++) {
			if (AllItemsList[i].iLoc != ILOC_ARMOR || AllItemsList[i].dropRate == 0)
				continue;
			Item armor;
			GetItemAttrs(armor, static_cast<_item_indexes>(i), 1);
			armor._iStatFlag = true;
			player._pStrength = player._pBaseStr = 250; // Strong enough for every one.
			player.InvBody[INVLOC_CHEST] = armor;
			CalcPlrInv(player, false);
			LogInfo("AUTOTEST rads armor '{}'{} resist={}", armor._iName, FalloutArmorText(armor), player.radResist - bare);
			const auto hit = FalloutArmoredHit(player, Fixed26_6::fromInt(10));
			check("armor absorbs damage", hit > 0 && hit < Fixed26_6::fromInt(10), hit.raw());
			if (std::string_view(armor._iName) == "Power Armor" || std::string_view(armor._iName) == "Advanced Power Armor")
				check("power armor stops 95% of weak hit", hit.raw() == 32, hit.raw());
			protecting += FalloutArmorResist(armor) > 0 ? 1 : 0;
			if (player.radResist - bare != FalloutArmorResist(armor))
				check("worn armor protects", false, player.radResist - bare);
			if (std::string_view(armor._iName) == "Power Armor") {
				check("Power Armor", player.radResist == bare + 40, player.radResist - bare);
				player._pBaseStr = 10;
				CalcPlrInv(player, false);
				check("too heavy to absorb damage", FalloutArmoredHit(player, Fixed26_6::fromInt(10)) == Fixed26_6::fromInt(10), player.GetArmor());
				check("too heavy to use: no protection", player.radResist == bare, player.radResist - bare);
				powerArmor = armor;
			}
			if (std::string_view(armor._iName) == "Advanced Power Armor") {
				check("Advanced Power Armor", player.radResist == bare + 60, player.radResist - bare);
				advancedSeen = true;
			}
		}
		check("armors that protect (Advanced Power Armor included since phase 3)", protecting == 10 && advancedSeen, protecting);
		player.InvBody[INVLOC_CHEST] = worn;
		player._pBaseStr = strength;
		CalcPlrInv(player, false);
		player._pMaxHPBase = player._pHPBase = maxLife;
		CalcPlrInv(player, false);
		ClrDiabloMsg();
	}
	if (tick == 412 + Later) {
		setRads(650);
		CharFlag = true;
		SpellbookFlag = true;
		RedrawEverything();
	}
	if (tick == 416 + Later)
		Capture("rads_panels");
	if (tick == 418 + Later) {
		CharFlag = false;
		SpellbookFlag = false;
		ClrDiabloMsg();
		// The items, next to the hero and in the inventory.
		const _item_indexes shown[] = { IDI_MANA, IDI_FULLMANA };
		const Displacement spots[] = { { 1, 1 }, { 2, 0 } };
		for (int i = 0; i < 2; i++) {
			SpawnQuestItem(shown[i], player.position.tile + spots[i], 0, SelectionRegion::None, false);
			Item item;
			InitializeItem(item, shown[i]);
			GenerateNewSeed(item);
			item._iStatFlag = true;
			AutoPlaceItemInBelt(player, item, true);
			LogInfo("AUTOTEST rads item '{}'", item._iName);
		}
		player._pMaxHP = player._pMaxHPBase = player._pHitPoints = player._pHPBase = Fixed26_6::fromInt(200);
		CalcPlrInv(player, false);
		player._pHitPoints = player._pMaxHP;
		player._pHPBase = player._pMaxHPBase;
		// The armor's description: the mouse over the body slot.
		player.InvBody[INVLOC_CHEST] = powerArmor;
		MousePosition = GetRightPanel().position + Displacement { 160, 120 };
		for (size_t i = 0; i < ActiveMonsterCount; i++) // Only the radiation may take life now.
			Monsters[ActiveMonsters[i]].mode = MonsterMode::Petrified;
		setRads(FalloutMaxRads);
		lifeBefore = player._pHitPoints.whole();
		invflag = true;
		RedrawEverything();
	}
	if (tick == 428 + Later)
		Capture("rads_full");
	if (tick == 518 + Later) { // 100 ticks, 5 of the 40 seconds: an eighth of the life.
		const int lost = lifeBefore - player._pHitPoints.whole();
		check("life runs out", std::abs(lost - lifeBefore / 8) <= 2, lost);
		invflag = false;
		MousePosition = { 640, 40 };
		SetPlayerHitPoints(player, Fixed26_6::fromInt(1));
	}
	if (tick == 540 + Later)
		check("dies of radiation", player._pmode == PM_DEATH && player.hasNoLife(), player._pHitPoints.whole());
	if (tick == 550 + Later)
		Capture("rads_death");
	if (tick == 552 + Later)
		finish();
}

/**
 * FALLOUT_AUTOTEST_GEAR=1 (with FALLOUT_AUTOTEST=1, on a dungeon level): gear and skills in place of spells (fallout_gear.cpp).
 * Throws every grenade at a monster, sets up turret and robot, takes the chems, reads the books, and goes to town and back
 * through the maintenance shaft. Everything is used as the player does it, with the item readied and a click on the floor.
 */
void AutotestGear(Player &player, int tick)
{
	static int failures = 0;
	static int skipped = 0;
	static int step = 0;
	static int since = 0; // Ticks in this step.
	static Monster *victim = nullptr;
	static Point spot;
	static Displacement way;
	static int value = 0;
	const auto check = [](const char *what, bool ok, int got) {
		LogInfo("AUTOTEST gear {} value={} {}", what, got, ok ? "ok" : "FAIL");
		failures += ok ? 0 : 1;
	};
	const auto give = [&player](SpellID spell) {
		for (size_t i = 0; i < AllItemsList.size(); i++) {
			if (AllItemsList[i].iSpell != spell || IsNoneOf(AllItemsList[i].iMiscId, IMISC_SCROLL, IMISC_SCROLLT))
				continue;
			Item item;
			InitializeItem(item, static_cast<_item_indexes>(i));
			GenerateNewSeed(item);
			item._iIdentified = true;
			item._iStatFlag = true;
			return AutoPlaceItemInInventory(player, item);
		}
		return false;
	};
	const auto count = [&player](SpellID spell) {
		int n = 0;
		for (const Item &item : InventoryAndBeltPlayerItemsRange { player })
			n += item.isScrollOf(spell) ? 1 : 0;
		return n;
	};
	const auto use = [&player](SpellID spell, Point target, SpellType type = SpellType::Scroll) {
		player._pRSpell = spell;
		player._pRSplType = type;
		cursPosition = target;
		pcursmonst = -1;
		PlayerUnderCursor = nullptr;
		ClrDiabloMsg();
		CheckPlrSpell(true);
	};
	const auto missiles = [](MissileID id) {
		int n = 0;
		for (const Missile &missile : Missiles)
			n += missile._mitype == id ? 1 : 0;
		return n;
	};
	const auto next = [] {
		step++;
		since = -1;
	};
	const auto renew = [&] { // The victim, whole again and held still.
		if (victim == nullptr)
			return;
		victim->mode = MonsterMode::Petrified;
		victim->hitPoints = victim->maxHitPoints = Fixed26_6::fromInt(2000);
		victim->resistance = 0;
		victim->flags &= ~MFLAG_ALLOW_SPECIAL; // A stone gargoyle takes no harm from the first hit.
	};
	const auto harm = [] { return victim == nullptr ? 0 : 2000 - victim->hitPoints.whole(); };
	const auto expire = [](int seconds) {
		for (int i = 0; i < seconds * 20; i++)
			FalloutGearTick();
	};
	const auto finish = [] {
		LogInfo("AUTOTEST gear parts skipped: {}", skipped);
		LogInfo(failures == 0 ? "AUTOTEST PASS gear" : "AUTOTEST FAIL gear: {} problems", failures);
		diablo_quit(failures == 0 ? 0 : 1);
	};
	struct Throw {
		SpellID spell;
		MissileID missile;
		const char *name;
		int low;
		int high;
	};
	const int level = player.getCharacterLevel();
	const Throw throws[] = {
		{ SpellID::Fireball, MissileID::ChainBall, "frag", 10 + level, 2 * (17 + level) },
		{ SpellID::Elemental, MissileID::BloodHit, "plasma", 20 + level, 2 * (45 + level) },
		{ SpellID::Flash, MissileID::BoneHit, "pulse", 20 + level, 2 * (35 + level) },
		{ SpellID::Apocalypse, MissileID::MetalHit, "holy", 150 + level, 2 * (250 + level) },
	};

	if (player._pLvlChanging || player._pmode == PM_NEWLVL)
		return;
	if (step < 100) { // Nothing but the test may hurt him.
		player._pIAC = 1000;
		player._pIGetHit = 0;
	}
	if (step == 0 && leveltype == DTYPE_TOWN) { // Started in town: what Adria and Pepin sell, and gear from an old save.
		const auto wrong = [](const Item &item) {
			const std::string_view name = item._iIName;
			return item._itype == ItemType::Staff || IsValidSpell(item._iSpell) != (item.isScroll() || item._iMiscId == IMISC_BOOK) || name.starts_with("Scroll") || name.starts_with("Book of");
		};
		if (since == 0) {
			int bad = 0;
			const auto list = [&](std::string_view who, auto &items) {
				for (const Item &item : items) {
					if (item.isEmpty())
						continue;
					LogInfo("AUTOTEST gear {} sells '{}' for {}", who, item._iIName, item._iIvalue);
					bad += wrong(item) ? 1 : 0;
				}
			};
			list("Adria", WitchItems);
			list("Pepin", HealerItems);
			check("no magic on sale", bad == 0, bad);
			Item old;
			InitializeItem(old, IDI_PORTAL);
			CopyUtf8(old._iName, "Scroll of Town Portal", ItemNameLength);
			CopyUtf8(old._iIName, "Scroll of Town Portal", ItemNameLength);
			const std::string name = AllItemsList[IDI_PORTAL].iName;
			old._iCurs = ICURS_SCROLL_OF;
			FalloutRefreshItem(old);
			check("a scroll from an old save is gear", old._iIName == name && old._iCurs == AllItemsList[IDI_PORTAL].iCurs && old.isScroll(), old._iCurs);
			ChatLogFlag = false;
			StartStore(TalkID::Witch);
		}
		if (since == 10) {
			Capture("gear_adria");
			StartStore(TalkID::Healer);
		}
		if (since == 20) {
			Capture("gear_pepin");
			ActiveStore = TalkID::None;
			ViewPosition = Warps[3].tile;
		}
		if (since == 26) {
			Capture("gear_closed_hatch");
			finish();
		}
		since++;
		return;
	}
	switch (step) {
	case 0: {
		MakeRoomForProps(player, 4);
		for (int i = 0; i < 2 && ActiveMonsterCount > MaxMonsters - 2; i++) { // A full level has no room for the test's own.
			const int last = static_cast<int>(ActiveMonsters[--ActiveMonsterCount]);
			for (auto &column : dMonster) {
				for (auto &id : column) {
					if (std::abs(id) == last + 1)
						id = 0;
				}
			}
		}
		player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(400);
		CalcPlrInv(player, false);
		SetPlayerHitPoints(player, player._pMaxHP);
		for (size_t i = 0; i < ActiveMonsterCount; i++)
			Monsters[ActiveMonsters[i]].mode = MonsterMode::Petrified;
		int best = 0;
		for (const Displacement d : { Displacement { 1, 0 }, Displacement { 0, 1 }, Displacement { -1, 0 }, Displacement { 0, -1 }, Displacement { 1, 1 }, Displacement { -1, -1 }, Displacement { 1, -1 }, Displacement { -1, 1 } }) {
			int free = 0;
			while (free < 5 && PosOkPlayer(player, player.position.tile + d * (free + 1)) && FindObjectAtPosition(player.position.tile + d * (free + 1)) == nullptr)
				free++;
			if (free > best) {
				best = free;
				way = d;
			}
		}
		check("room to throw", best >= 2, best);
		// A machine if the level has one, for the pulse grenade.
		size_t kind = 0;
		for (size_t type = 1; type < LevelMonsterTypeCount; type++) {
			if ((LevelMonsterTypes[type].placeFlags & PLACE_SCATTER) == 0)
				continue;
			Monster probe {};
			probe.levelType = static_cast<uint8_t>(type);
			if (kind == 0 || FalloutIsMachine(probe))
				kind = type;
		}
		spot = player.position.tile + way * std::min(best, 4);
		victim = AddMonster(spot, Direction::South, kind, true);
		check("victim", victim != nullptr, static_cast<int>(kind));
		if (victim == nullptr) {
			finish();
			return;
		}
		LogInfo("AUTOTEST gear victim '{}' machine={}", victim->name(), FalloutIsMachine(*victim));
		next();
	} break;
	case 1:
	case 2:
	case 3:
	case 4: {
		const Throw &thrown = throws[step - 1];
		static bool seen = false;
		if (since == 0) {
			renew();
			seen = false;
			check(thrown.name, give(thrown.spell) && count(thrown.spell) == 1, count(thrown.spell));
			value = player._pHitPoints.whole();
			use(thrown.spell, spot);
		}
		for (const Missile &missile : Missiles) {
			if (missile._mitype != thrown.missile)
				continue;
			if (!seen && step == 1 && missile.var4 == 6)
				Capture("gear_flight");
			if (missile.var5 != 0 && !seen && missile._miAnimFrame >= 4) {
				seen = true;
				Capture((std::string("gear_") + thrown.name).c_str());
			}
		}
		if (since == 70) {
			const bool fits = FalloutIsMachine(*victim) || step != 3;
			const int healed = 2 + victim->level(DIFF_NORMAL) * 70 / 2 / 64; // Monsters mend a little every tick.
			check("blast seen", seen, missiles(thrown.missile));
			check("the grenade is used up", count(thrown.spell) == 0, count(thrown.spell));
			check("harm", fits ? harm() >= thrown.low - healed && harm() <= thrown.high : harm() == 0, harm());
			check("the hero is unhurt", player._pHitPoints.whole() == value, player._pHitPoints.whole());
			next();
		}
	} break;
	case 5:
		if (since == 0) {
			renew();
			give(SpellID::Inferno);
			use(SpellID::Inferno, spot);
		}
		if (since == 0)
			value = 0;
		value = std::max(value, harm()); // Strong monsters mend it soon after.
		if (since == 60)
			Capture("gear_fire");
		if (since == 180) {
			check("fire burns", value > 0, value);
			check("the fire went out", missiles(MissileID::FireWall) == 0, missiles(MissileID::FireWall));
			next();
		}
		break;
	case 6: {
		static bool clear;
		if (since == 0) {
			clear = false;
			renew();
			give(SpellID::Guardian);
			use(SpellID::Guardian, player.position.tile + Displacement { way.deltaY, -way.deltaX });
		}
		if (since == 30)
			Capture("gear_turret_rise");
		if (since == 90)
			Capture("gear_turret");
		if (since == 120) {
			check("turret blueprint used up", count(SpellID::Guardian) == 0, count(SpellID::Guardian));
			check("turret stands", missiles(MissileID::Guardian) == 1, missiles(MissileID::Guardian));
			for (const Missile &missile : Missiles) {
				if (missile._mitype == MissileID::Guardian)
					check("turret not on the hero", missile.position.tile != player.position.tile, missile.position.tile.WalkingDistance(player.position.tile));
			}
			for (const Missile &missile : Missiles) {
				if (missile._mitype == MissileID::Guardian)
					clear = LineClearMissile(missile.position.tile, victim->position.tile);
			}
			if (clear) // Beside a wall it may have no line of fire.
				check("turret hurts", harm() > 0, harm());
			else
				skipped++;
			victim->hitPoints = Fixed26_6::fromInt(1);
		}
		if (since == 170) {
			if (clear)
				check("turret kills", victim->hasNoLife(), victim->hitPoints.whole());
			victim = nullptr;
			for (Missile &missile : Missiles) {
				if (missile._mitype == MissileID::Guardian)
					missile.duration = 1;
			}
			next();
		}
	} break;
	case 7:
		if (since == 0) {
			give(SpellID::Golem);
			give(SpellID::Golem);
			use(SpellID::Golem, player.position.tile + way);
		}
		if (since == 8)
			Capture("gear_turret_end");
		if (since == 60) {
			check("the turret is gone", missiles(MissileID::Guardian) == 0, missiles(MissileID::Guardian));
			const Monster *robot = FindGolemForPlayer(player);
			check("robot runs", robot != nullptr && count(SpellID::Golem) == 1, robot != nullptr ? robot->maxHitPoints.whole() : 0);
			Capture("gear_robot");
			use(SpellID::Golem, player.position.tile + way);
		}
		if (since == 100) {
			check("a second one is not wasted", count(SpellID::Golem) == 1, count(SpellID::Golem));
			next();
		}
		break;
	case 8: { // Chems.
		const int strength = player._pStrength;
		const int aim = player.GetRangedToHit();
		check("Buffout", FalloutUse(player, MissileID::Rage) && player._pStrength == strength + 10 && player._pDexterity >= 10, player._pStrength - strength);
		expire(30);
		check("Buffout wears off", player._pStrength == strength && player.GetRangedToHit() == aim - 10, player.GetRangedToHit() - aim);
		expire(30);
		check("weakness passes", player._pStrength == strength && player.GetRangedToHit() == aim, player.GetRangedToHit() - aim);
		// The life Buffout lends goes again, the hero stays: at its end, and when the level or a save ends it.
		const int whole = player._pMaxHP.whole();
		FalloutUse(player, MissileID::Rage);
		check("Buffout lends life", player._pMaxHP.whole() > whole, player._pMaxHP.whole() - whole);
		SetPlayerHitPoints(player, Fixed26_6::fromInt(10));
		expire(30);
		check("the end of Buffout does not kill", player._pHitPoints.whole() == 1 && player._pmode != PM_DEATH, player._pHitPoints.whole());
		expire(30);
		FalloutUse(player, MissileID::Rage);
		SetPlayerHitPoints(player, Fixed26_6::fromInt(10));
		FalloutEndEffects();
		CalcPlrInv(player, false);
		FalloutGearTick();
		check("nor does the next level", player._pHitPoints.whole() == 1 && player._pMaxHP.whole() == whole, player._pHitPoints.whole());
		SetPlayerHitPoints(player, player._pMaxHP);
		check("Jet", FalloutUse(player, MissileID::Telekinesis) && FalloutFasterFrames(player) == 3 && FalloutWalkFramesSkipped(player) == 2, FalloutFasterFrames(player));
		expire(30);
		check("Jet wears off", FalloutFasterFrames(player) == 0 && FalloutWalkFramesSkipped(player) == 0 && player.GetRangedToHit() == aim - 20, player.GetRangedToHit() - aim);
		expire(15);
		FalloutUse(player, MissileID::ManaShield);
		const int life = player._pHitPoints.whole();
		ApplyPlrDamage(DamageType::Physical, player, Fixed26_6::fromInt(40));
		check("Psycho halves damage", player._pHitPoints.whole() == life - 20, life - player._pHitPoints.whole());
		expire(30);
		const int resist = player.radResist;
		check("Rad-X", FalloutUse(player, MissileID::DoomSerpents) && player.radResist == std::min(resist + 50, 75), player.radResist);
		expire(60);
		check("Rad-X wears off", player.radResist == resist, player.radResist);
		SetPlayerHitPoints(player, Fixed26_6::fromInt(100));
		check("beer", FalloutUse(player, MissileID::BloodRitual) && player._pHitPoints.whole() == 100 + player._pMaxHP.whole() / 4 && FalloutRads(player) == 50, player._pHitPoints.whole());
		FalloutAddRads(player, Fixed26_6::fromInt(-50));
		SetPlayerHitPoints(player, Fixed26_6::fromInt(100));
		check("First Aid Kit", FalloutUse(player, MissileID::Healing) && player._pHitPoints.whole() == 100 + player._pMaxHP.whole() / 2, player._pHitPoints.whole());
		SetPlayerHitPoints(player, player._pMaxHP);
		check("no kit for a healthy hero", !FalloutUse(player, MissileID::Healing), player._pHitPoints.whole());
		check("motion sensor", FalloutUse(player, MissileID::Infravision) && player._pInfraFlag, player._pInfraFlag);
		next();
	} break;
	case 9: // Skills.
		if (since == 0) {
			for (const SpellID skill : { FalloutFirstAid, FalloutSmallGuns, FalloutRepair, FalloutOutdoorsman, FalloutScience }) {
				for (int i = 0; i < 2; i++)
					UseItem(player, IMISC_BOOK, skill, -1);
			}
			SetPlayerHitPoints(player, Fixed26_6::fromInt(100));
		}
		if (since == 4) { // The levels come back as messages.
			check("two books each", FalloutSkillLevel(player, FalloutFirstAid) == 2 && FalloutSkillLevel(player, FalloutSmallGuns) == 2 && FalloutSkillLevel(player, FalloutRepair) == 2 && FalloutSkillLevel(player, FalloutOutdoorsman) == 2 && FalloutSkillLevel(player, FalloutScience) == 2, FalloutSkillLevel(player, FalloutRepair));
			check("Small Guns", FalloutAimBonus(player, true) == 6 && FalloutAimBonus(player, false) == 0, FalloutAimBonus(player, true));
			use(FalloutFirstAid, player.position.tile, SpellType::Spell);
		}
		if (since == 40) {
			value = player._pHitPoints.whole();
			check("First Aid", value == 100 + player._pMaxHP.whole() * 29 / 100, value);
			use(FalloutFirstAid, player.position.tile, SpellType::Spell);
		}
		if (since == 80) {
			check("First Aid needs a rest", player._pHitPoints.whole() == value, player._pHitPoints.whole());
			ClrDiabloMsg();
			SpellbookFlag = true;
			RedrawEverything();
		}
		if (since == 84)
			Capture("gear_skills");
		if (since == 86) {
			SpellbookFlag = false;
			for (const SpellID spell : { SpellID::Fireball, SpellID::Elemental, SpellID::Flash, SpellID::Apocalypse, SpellID::Inferno, SpellID::Healing, SpellID::BloodRitual, SpellID::Invisibility, SpellID::Identify, SpellID::TownPortal, SpellID::Infravision, SpellID::Etherealize, SpellID::Guardian, SpellID::Golem, SpellID::Rage, SpellID::Phasing, SpellID::ManaShield, SpellID::DoomSerpents })
				check("gear exists", give(spell), count(spell));
			player._pRSpell = SpellID::Elemental;
			player._pRSplType = SpellType::Scroll;
			DoSpeedBook();
			RedrawEverything();
		}
		if (since == 90)
			Capture("gear_quick_choice");
		if (since == 92) {
			SpellSelectFlag = false;
			invflag = true;
			MousePosition = GetRightPanel().position + Displacement { 32, 240 };
			RedrawEverything();
		}
		if (since == 98) {
			Capture("gear_inventory");
			invflag = false;
			MousePosition = { 640, 40 };
			next();
		}
		break;
	case 10: // All of it on the floor.
		if (since == 0) {
			std::vector<Item> items;
			for (int i = 0; i < player._pNumInv; i++) {
				if (player.InvList[i].isScroll())
					items.push_back(player.InvList[i]);
			}
			for (Item &item : items) {
				if (ActiveItemCount < MAXITEMS)
					PlaceItemInWorld(std::move(item), GetSuperItemLoc(player.position.tile));
			}
		}
		if (since == 40) {
			Capture("gear_floor");
			next();
		}
		break;
	case 11: { // The Stealth Boy.
		static Monster *watcher = nullptr;
		if (since == 0) {
			use(SpellID::Etherealize, player.position.tile);
		}
		if (since == 40) {
			check("hidden", FalloutHeroHidden(player), FalloutHeroHidden(player));
			ClrDiabloMsg();
			for (size_t type = 1; type < LevelMonsterTypeCount && watcher == nullptr; type++) {
				if ((LevelMonsterTypes[type].placeFlags & PLACE_SCATTER) != 0)
					watcher = AddMonster(spot, Direction::South, type, true);
			}
			if (Monster *robot = FindGolemForPlayer(player); robot != nullptr)
				robot->mode = MonsterMode::Petrified;
		}
		if (since == 44)
			Capture("gear_stealth");
		if (since == 80) {
			if (watcher != nullptr)
				check("a monster does not see him", watcher->activeForTicks == 0, watcher->activeForTicks);
			NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, spot);
		}
		if (since == 110) {
			check("shooting gives him away", !FalloutHeroHidden(player), FalloutHeroHidden(player));
			if (watcher != nullptr) {
				check("now it sees him", watcher->activeForTicks != 0, watcher->activeForTicks);
				// Or it stands in the hatch. Only once: the shot may have killed it, and a second death puts a monster
				// that is gone already back on the map (dMonster), the level keeps it and draws it on return without pictures.
				if (!watcher->hasNoLife() && watcher->mode != MonsterMode::Death) {
					watcher->hitPoints = Fixed26_6::fromInt(0);
					M_StartKill(*watcher, player);
				}
			}
			next();
		}
	} break;
	case 12: { // Through the shaft to town and back.
		static Point hatch;
		if (since == 0) {
			value = currlevel;
			use(SpellID::TownPortal, player.position.tile + way);
		}
		if (since == 24)
			Capture("gear_hatch_opening");
		if (since == 60) {
			check("shaft map used up", count(SpellID::TownPortal) == 0, count(SpellID::TownPortal));
			check("the shaft is open", missiles(MissileID::TownPortal) == 1, missiles(MissileID::TownPortal));
			for (const Missile &missile : Missiles) {
				if (missile._mitype == MissileID::TownPortal)
					hatch = missile.position.tile;
			}
			Capture("gear_hatch");
			ClrDiabloMsg();
			NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, hatch);
		}
		if (since > 60 && leveltype == DTYPE_TOWN) {
			next();
			break;
		}
		if (since > 60 && since % 60 == 0 && player._pmode == PM_STAND) { // A hit on the way stops him, as it does in play.
			LogInfo("AUTOTEST gear walks on from {},{} to {},{} monster={}", player.position.tile.x, player.position.tile.y, hatch.x, hatch.y, dMonster[hatch.x][hatch.y]);
			NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, hatch);
		}
		if (since == 400) {
			LogInfo("AUTOTEST gear hero {},{} mode={} life={} hatch {},{} object={} solid={} steps={}", player.position.tile.x, player.position.tile.y, static_cast<int>(player._pmode), player._pHitPoints.whole(),
			    hatch.x, hatch.y, IsObjectAtPosition(hatch), IsTileSolid(hatch), player.walkpath[0]);
			check("the shaft leads to town", false, currlevel);
			finish();
		}
	} break;
	case 13:
		if (since == 20) {
			check("comes out at the shaft", player.position.tile.WalkingDistance(Point { 57, 40 }) <= 2, player.position.tile.WalkingDistance(Point { 57, 40 }));
			check("open in town", missiles(MissileID::TownPortal) == 1, missiles(MissileID::TownPortal));
			Capture("gear_town_shaft");
			check("the effects ended with the level", !player._pInfraFlag, player._pInfraFlag);
			NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, Point { 57, 40 });
		}
		if (since > 20 && leveltype != DTYPE_TOWN)
			next();
		if (since == 400) {
			check("the shaft leads back", false, currlevel);
			finish();
		}
		break;
	case 14:
		if (since == 20) {
			check("back where he was", currlevel == value, currlevel);
			Capture("gear_back");
			finish();
		}
		break;
	default:
		break;
	}
	since++;
}

} // namespace

static bool CheckStairs()
{
	if (leveltype != DTYPE_CATACOMBS || setlevel)
		return numtrigs > 0;
	int up = 0;
	int down = 0;
	int town = 0;
	for (int i = 0; i < numtrigs; ++i) {
		const Point pos = trigs[i].position;
		if (!IsTileWalkable(pos, false))
			return false;
		const auto piece = dPiece[pos.x][pos.y];
		up += piece == 266 && trigs[i]._tmsg == WM_DIABPREVLVL;
		down += piece == 270 && trigs[i]._tmsg == WM_DIABNEXTLVL;
		town += piece == 558 && trigs[i]._tmsg == WM_DIABTWARPUP && trigs[i]._tlvl == 0;
	}
	return up == 1 && down == 1 && town == (currlevel == 5 ? 1 : 0) && numtrigs == up + down + town;
}

static void CaptureStairs(int tick)
{
	// The stairs: full light (light 0 everywhere, set every tick, the engine recomputes it when something moves),
	// the view on each trigger in turn.
	memset(dLight, 0, sizeof(dLight));
	if (tick == 0) {
		QuestLogIsOpen = false;
		LogInfo("AUTOTEST stairs triggers={} cutscene_bytes={}", numtrigs, FindAsset(leveltype == DTYPE_CATACOMBS ? "gendata\\cut2.cel" : "gendata\\cutl1d.cel").size());
	}
	for (int i = 0; i < std::min(numtrigs, 4); i++) {
		if (tick == 2 + i * 4) {
			ViewPosition = trigs[i].position;
			RedrawEverything();
		}
		if (tick == 4 + i * 4) {
			LogInfo("AUTOTEST stairs {} msg={} at ({},{}) piece={}", i, static_cast<int>(trigs[i]._tmsg), trigs[i].position.x, trigs[i].position.y,
			    dPiece[trigs[i].position.x][trigs[i].position.y]);
			Capture("stairs");
		}
	}
}

namespace {

struct GossipLine {
	_speech_id id;
	std::string voice; // Talking head and line, as in voices.py.
	std::string text;
};

std::vector<GossipLine> LoadGossipLines()
{
	constexpr std::string_view Filename = "txtdata\\fallout\\gossip.tsv";
	std::vector<GossipLine> lines;
	auto dataFile = DataFile::load(Filename);
	if (!dataFile)
		return lines;
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		GossipLine &line = lines.emplace_back();
		reader.read("text id", line.id, ParseSpeechId);
		reader.readString("voice", line.voice);
		reader.readString("text", line.text);
	}
	return lines;
}

/** Loudness (RMS of the samples) of a 16 bit mono WAV written by convert.py, 0 when missing or silent. */
int WavLoudness(std::string_view path)
{
	const auto asset = LoadAsset(path);
	constexpr size_t Header = 44;
	if (!asset || asset->size <= Header + 2 || std::memcmp(asset->data.get(), "RIFF", 4) != 0)
		return 0;
	double sum = 0;
	const size_t count = (asset->size - Header) / 2;
	for (size_t i = 0; i < count; i++) {
		int16_t sample;
		std::memcpy(&sample, &asset->data[Header + 2 * i], sizeof(sample));
		sum += static_cast<double>(SDL_SwapLE16(sample)) * SDL_SwapLE16(sample);
	}
	return static_cast<int>(std::sqrt(sum / static_cast<double>(count)));
}

/** Every gossip entry of every towner (InitTowner draws one at random): it scrolls, its sound plays and is no silence, its text is
 * the recording's (txtdata/fallout/gossip.tsv). Returns whether all are done. */
bool AutotestGossip(int tick)
{
	constexpr int TicksPerLine = 3;
	constexpr int SilentBelow = 1000; // Silence is 0, the quietest line about 5000.
	constexpr int ShortestMs = 700;
	static const std::vector<GossipLine> Lines = LoadGossipLines();
	static std::vector<std::pair<std::string_view, _speech_id>> entries;
	static int voiced = 0;
	if (tick == 0) {
		for (const TownerDataEntry &towner : TownersDataEntries) {
			for (const _speech_id id : towner.gossipTexts)
				entries.emplace_back(towner.name, id);
		}
	}
	const auto index = static_cast<size_t>(tick / TicksPerLine);
	if (index < entries.size()) {
		const auto &[name, id] = entries[index];
		if (tick % TicksPerLine == 0)
			InitQTextMsg(id);
		if (tick % TicksPerLine == TicksPerLine - 1) {
			const Speech &speech = Speeches[id];
			const auto line = std::find_if(Lines.begin(), Lines.end(), [id = id](const GossipLine &l) { return l.id == id; });
			const bool playing = effect_is_playing(speech.sfxnr);
			const int loudness = WavLoudness(GetSFXPath(speech.sfxnr));
			const int ms = GetSFXLength(speech.sfxnr);
			const bool matches = line != Lines.end() && !speech.txtstr.empty() && speech.txtstr == line->text;
			const bool ok = qtextflag && playing && loudness >= SilentBelow && ms >= ShortestMs && matches;
			voiced += ok ? 1 : 0;
			LogInfo("AUTOTEST gossip {} '{}' text={} voice={} ms={} loudness={} playing={} matches={}: {}", ok ? "ok" : "BAD", name, static_cast<int>(id),
			    line != Lines.end() ? line->voice : "none", ms, loudness, playing, matches, speech.txtstr);
			qtextflag = false;
			stream_stop();
		}
		return false;
	}
	LogInfo("AUTOTEST gossip voiced {} of {}", voiced, entries.size());
	if (entries.empty() || voiced != static_cast<int>(entries.size())) {
		LogInfo("AUTOTEST FAIL gossip");
		diablo_quit(1);
	}
	return true;
}

/** Drops and picks up a small, a medium and a large pile of caps as a click does, with the inventory closed (the caps go into the
 * pack) and open: picture, name and sound each time. Returns whether all are done. */
bool AutotestCaps(Player &player, int tick)
{
	struct Pile {
		int value;
		int cursor;
		const char *size;
	};
	static constexpr Pile Piles[] = { { 300, ICURS_GOLD_SMALL, "small" }, { 2000, ICURS_GOLD_MEDIUM, "medium" }, { 4000, ICURS_GOLD_LARGE, "large" } };
	enum class Step : uint8_t { Drop, Dropping, PickUp, PickingUp };
	constexpr int Patience = 200;
	static size_t run = 0;
	static Step step = Step::Drop;
	static int since = 0;
	static int goldBefore = 0;
	static bool good = true;
	if (run == std::size(Piles) * 2) {
		invflag = false;
		LogInfo(good ? "AUTOTEST PASS caps" : "AUTOTEST FAIL caps");
		if (!good)
			diablo_quit(1);
		return true;
	}
	const Pile &pile = Piles[run % std::size(Piles)];
	const bool open = run >= std::size(Piles);
	const Point spot = player.position.tile + Displacement { 1, 0 };
	const bool playing = effect_is_playing(SfxID::ItemGold);
	const auto wait = [&](Step next) { step = next; since = tick; };
	switch (step) {
	case Step::Drop:
		if (playing)
			break; // The sound before has to end: it would pass for this one.
		ViewPosition = player.position.tile;
		invflag = open;
		if (run == 0)
			LogInfo("AUTOTEST caps file={} loudness={}", GetSFXPath(SfxID::ItemGold), WavLoudness(GetSFXPath(SfxID::ItemGold)));
		MakeGoldStack(player.HoldItem, pile.value);
		NetSendCmdPItem(true, CMD_PUTITEM, spot, player.HoldItem);
		player.HoldItem.clear();
		NewCursor(CURSOR_HAND);
		wait(Step::Dropping);
		break;
	case Step::Dropping: {
		const int index = dItem[spot.x][spot.y] - 1;
		if (index >= 0 && playing) {
			Item &item = Items[index];
			GetItemStr(item);
			const bool ok = item._itype == ItemType::Gold && item._iCurs == pile.cursor && item._iName == std::string_view(AllItemsList[IDI_GOLD].iName)
			    && InfoString.str().find("caps") != std::string_view::npos && std::string_view(item._iName) == "Caps";
			LogInfo("AUTOTEST caps {} dropped: picture={} name='{}' label='{}' sound playing={} ok={}", pile.size, static_cast<int>(item._iCurs), std::string_view(item._iName), InfoString.str(), playing, ok);
			good = good && ok;
			wait(Step::PickUp);
		}
		break;
	}
	case Step::PickUp: {
		const int index = dItem[spot.x][spot.y] - 1;
		if (playing || index < 0 || Items[index]._iAnimFlag)
			break;
		if (run < std::size(Piles))
			Capture("caps");
		goldBefore = player._pGold;
		NetSendCmdLocParam1(true, open ? CMD_GOTOGETITEM : CMD_GOTOAGETITEM, spot, static_cast<uint16_t>(index));
		wait(Step::PickingUp);
		break;
	}
	case Step::PickingUp:
		if (dItem[spot.x][spot.y] == 0 && playing) {
			const bool ok = player._pGold == goldBefore + pile.value && player.HoldItem.isEmpty();
			LogInfo("AUTOTEST caps {} picked up inventory_open={}: gold {} -> {} sound playing={} ok={}", pile.size, open, goldBefore, player._pGold, playing, ok);
			good = good && ok;
			run++;
			wait(Step::Drop);
		}
		break;
	}
	if (tick - since > Patience) {
		LogInfo("AUTOTEST FAIL caps {}: no {} within {} ticks", pile.size, step == Step::PickingUp || step == Step::PickUp ? "pick up" : "drop", Patience);
		diablo_quit(1);
	}
	return false;
}

/** An item of the tables with the inventory picture `cursor`, lying or (without `lying`) falling. */
Item *PutOnGround(_item_indexes id, int cursor, Point spot, bool lying)
{
	SpawnQuestItem(id, spot, 0, SelectionRegion::None, false);
	const int index = dItem[spot.x][spot.y] - 1;
	if (index < 0)
		return nullptr;
	Item &item = Items[index];
	item._iCurs = cursor;
	item.setNewAnimation(!lying);
	return &item;
}

/** Whether the item lies there in its own picture: the mod's file, at the last frame of the fall. */
bool LiesInOwnPicture(const Item &item)
{
	const OptionalClxSpriteList own = FalloutGroundSprites(item._iCurs);
	// The Star Shard on its stand never rests: the engine cycles through its raised frames (ProcessItems).
	const bool onStand = item._iCurs == ICURS_MAGIC_ROCK && item.selectionRegion == SelectionRegion::Middle && item.AnimInfo.currentFrame >= 10;
	return own && item.AnimInfo.sprites && item.AnimInfo.sprites->data() == own->data()
	    && (item.AnimInfo.isLastFrame() || onStand) && item.AnimInfo.numberOfFrames < static_cast<int>(own->numSprites());
}

/** Moves the mouse over an item and around it: where the game picks it. */
bool CheckItemHover(int index)
{
	const Item &item = Items[index];
	const ClxSprite sprite = item.AnimInfo.currentSprite();
	const Point corner = GetScreenPosition(item.position) + Displacement { TILE_WIDTH / 2, 0 }; // The tile's lower corner.
	constexpr int Step = 2;
	int area = 0;
	int drawn = 0;
	int drawnPicks = 0;
	int covered = 0; // Drawn pixels where an item in front is picked.
	Point low { 99, 99 };
	Point high { -99, -99 };
	for (int y = -72; y < 16; y += Step) {
		for (int x = -48; x < 48; x += Step) {
			MousePosition = corner + Displacement { x, y };
			CheckCursMove();
			const bool picked = pcursitem == index;
			const Point inSprite { x + sprite.width() / 2, y + sprite.height() };
			const bool onPicture = Rectangle { { 0, 0 }, { sprite.width(), sprite.height() } }.contains(inSprite) && IsPointWithinClx(inSprite, sprite);
			drawn += onPicture ? 1 : 0;
			drawnPicks += onPicture && picked ? 1 : 0;
			covered += onPicture && !picked && pcursitem >= 0 ? 1 : 0;
			if (!picked)
				continue;
			area++;
			low = { std::min(low.x, x), std::min(low.y, y) };
			high = { std::max(high.x, x), std::max(high.y, y) };
		}
	}
	const auto bounds = ClxMeasureSolidHorizontalBounds(sprite);
	LogInfo("AUTOTEST ground hover '{}' curs={} picture={} width={} pixels={} of them pick={} covered={} area={} from ({},{}) to ({},{})", std::string_view(item._iName), static_cast<int>(item._iCurs),
	    FalloutGroundPicture(item._iCurs), bounds.second - bounds.first, drawn * Step * Step, drawnPicks * Step * Step, covered * Step * Step, area * Step * Step, low.x, low.y, high.x, high.y);
	// Each drawn pixel picks it or an item in front, and it is picked on at least three quarters of a tile's diamond.
	return drawnPicks + covered == drawn && area * Step * Step >= TILE_WIDTH * TILE_HEIGHT / 2 * 3 / 4;
}

/**
 * FALLOUT_AUTOTEST_GROUND=1 (with FALLOUT_AUTOTEST=1): every inventory picture of the item tables on the ground around the hero, some at a
 * time, first a mixed page: each must lie in its own picture and be picked by the mouse on it. In the dungeon each page is shot in
 * the hero's light, full and dim light. Then item labels, a fall, saving and loading with one item still falling, and picking up.
 * FALLOUT_AUTOTEST_GROUND=load instead loads the hero of the second save slot (single_1.sv), to look at the items in a save from elsewhere;
 * =diablo shows Diablo's drop animations on the same spots (with a mod folder that has Hellfire's), to compare with before.
 */
void AutotestGround(Player &player, int tick)
{
	struct Kind {
		_item_indexes id;
		int cursor;
	};
	static const bool LoadOnly = std::string_view(std::getenv("FALLOUT_AUTOTEST_GROUND")) == "load";
	static std::vector<Kind> kinds;
	static std::vector<Point> spots;
	static size_t page = 0;
	static int since = 0;
	static int bad = 0;
	static size_t saved = 0;
	static uint8_t lit[MAXDUNX][MAXDUNY];
	constexpr int DimRadius = 4;
	constexpr int HeroRadius = 10;
	const bool dungeon = leveltype != DTYPE_TOWN;
	const auto fail = [](const char *what) {
		LogInfo("AUTOTEST FAIL ground: {}", what);
		diablo_quit(1);
	};
	const auto clear = [] {
		while (ActiveItemCount > 0) {
			const Item &item = Items[ActiveItems[0]];
			dItem[item.position.x][item.position.y] = 0;
			DeleteItem(0);
		}
	};
	const auto put = [&](size_t which) {
		for (size_t i = 0; i < spots.size() && which * spots.size() + i < kinds.size(); i++) {
			const Kind &kind = kinds[which * spots.size() + i];
			if (PutOnGround(kind.id, kind.cursor, spots[i], true) == nullptr)
				fail("an item did not spawn");
		}
		RedrawEverything();
	};
	const auto check = [&](bool hover) {
		for (int i = 0; i < ActiveItemCount; i++) {
			const Item &item = Items[ActiveItems[i]];
			const bool own = LiesInOwnPicture(item);
			if (!own)
				LogInfo("AUTOTEST ground '{}' curs={} frame {} of {}: not its own picture", std::string_view(item._iName), static_cast<int>(item._iCurs), item.AnimInfo.currentFrame, item.AnimInfo.numberOfFrames);
			const bool picked = !hover || CheckItemHover(ActiveItems[i]);
			bad += own && picked ? 0 : 1;
		}
		MousePosition = { 640, 40 };
	};

	if (LoadOnly) {
		if (tick == 16) {
			gSaveNumber = 1;
			gamemenu_load_game(true);
		}
		if (tick == 40) {
			check(false);
			LogInfo("AUTOTEST ground loaded level={} items={} not in their own picture={}", currlevel, ActiveItemCount, bad);
			Capture("ground_loaded");
			LogInfo(bad == 0 && ActiveItemCount > 0 ? "AUTOTEST PASS ground load" : "AUTOTEST FAIL ground load");
			diablo_quit(bad == 0 && ActiveItemCount > 0 ? 0 : 1);
		}
		return;
	}

	if (tick == 16) {
		player._pMaxHP = player._pHitPoints = player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(2000);
		for (size_t i = 0; i < ActiveMonsterCount; i++)
			Monsters[ActiveMonsters[i]].mode = MonsterMode::Petrified;
		const auto add = [](int id, int cursor) {
			if (id != IDI_NONE && cursor < ICURS_FALLOUT_FIRST + FalloutGunCount() && std::none_of(kinds.begin(), kinds.end(), [cursor](const Kind &kind) { return kind.cursor == cursor; }))
				kinds.push_back({ static_cast<_item_indexes>(id), cursor });
		};
		for (const int cursor : std::initializer_list<int> { ICURS_SHORT_BOW, ICURS_LONG_WAR_BOW, ICURS_SHORT_BATTLE_BOW, ICURS_FALLOUT_FIRST + 9, ICURS_SHORT_SWORD, ICURS_SCIMITAR, ICURS_BROAD_SWORD, ICURS_AXE, ICURS_CLUB, ICURS_MACE,
		         ICURS_HELM, ICURS_CAP, ICURS_LEATHER_ARMOR, ICURS_CHAIN_MAIL, ICURS_FIELD_PLATE, ICURS_FULL_PLATE_MAIL, ICURS_ROBE, ICURS_RING, ICURS_AMULET,
		         ICURS_GOLD_SMALL, ICURS_POTION_OF_HEALING, ICURS_POTION_OF_MANA, ICURS_BOOK_RED, ICURS_SHORT_STAFF }) {
			for (size_t i = 0; i < AllItemsList.size(); i++) {
				if (AllItemsList[i].iCurs == cursor) {
					add(static_cast<int>(i), cursor);
					break;
				}
			}
		}
		for (size_t i = 0; i < AllItemsList.size(); i++)
			add(static_cast<int>(i), AllItemsList[i].iCurs);
		for (const UniqueItem &unique : UniqueItems)
			add(IDI_GOLD, unique.UICurs); // Only the picture counts here.
		clear();
		// Every second tile in sight, then the ones between.
		for (const int odd : { 0, 1 }) {
			for (int reach = 1; reach <= 6; reach++) {
				for (int dx = -reach; dx <= reach; dx++) {
					for (int dy = -reach; dy <= reach; dy++) {
						const Point spot = player.position.tile + Displacement { dx, dy };
						if (std::max(std::abs(dx), std::abs(dy)) != reach || (dx & 1) != odd || (dy & 1) != odd || spots.size() >= 30)
							continue;
						bool clear = InDungeonBounds(spot) && !IsTileSolid(spot) && dSpecial[spot.x][spot.y] == 0 && LineClearMissile(player.position.tile, spot);
						// Nothing on the tile nor tall in front of it.
						for (const Displacement front : { Displacement { 0, 0 }, Displacement { 1, 0 }, Displacement { 0, 1 }, Displacement { 1, 1 }, Displacement { 2, 1 }, Displacement { 1, 2 }, Displacement { 2, 2 } }) {
							const Point tile = spot + front;
							clear = clear && InDungeonBounds(tile) && dObject[tile.x][tile.y] == 0 && dMonster[tile.x][tile.y] == 0;
						}
						if (clear)
							spots.push_back(spot);
					}
				}
			}
		}
		LogInfo("AUTOTEST ground kinds={} spots={}", kinds.size(), spots.size());
		if (spots.size() < 8)
			return fail("no room around the hero, run again");
	}

	const size_t pages = (kinds.size() + spots.size() - 1) / spots.size();
	const int step = since++;
	if (page < pages) {
		if (step == 0)
			put(page);
		if (step == 3) {
			ClrDiabloMsg(); // Quest and shrine messages would hide the items.
			check(true);
			Capture("ground");
			memcpy(lit, dLight, sizeof(dLight)); // The engine relights only around lights that change: full light must be undone by hand.
		}
		if (dungeon && (step == 4 || step == 5))
			memset(dLight, 0, sizeof(dLight));
		if (dungeon && step == 5)
			RedrawEverything();
		if (dungeon && step == 6) {
			Capture("ground_full_light");
			memcpy(dLight, lit, sizeof(dLight));
			ChangeLightRadius(player.lightId, DimRadius);
		}
		if (dungeon && step == 10) {
			Capture("ground_dim_light");
			ChangeLightRadius(player.lightId, HeroRadius);
		}
		if (step == (dungeon ? 12 : 4)) {
			clear();
			page++;
			since = 0;
		}
		return;
	}
	const Point spot = spots.back();
	switch (step) {
	case 0:
		put(0);
		HighlightKeyPressed(true);
		break;
	case 4:
		ClrDiabloMsg();
		Capture("ground_labels");
		HighlightKeyPressed(false);
		clear(); // Alone: a tall picture in front (the banner) rightly takes the mouse.
		if (PutOnGround(kinds[0].id, kinds[0].cursor, spots[0], true) == nullptr)
			return fail("an item did not spawn");
		ControlMode = ControlTypes::KeyboardAndMouse; // Otherwise the engine picks what is nearest to the hero, as for a gamepad.
		MousePosition = GetScreenPosition(spots[0]) + Displacement { TILE_WIDTH / 2, -TILE_HEIGHT / 2 };
		break;
	case 7:
		LogInfo("AUTOTEST ground mouse at ({},{}) item={} at ({},{}) expected={} at ({},{}) label={}", MousePosition.x, MousePosition.y, pcursitem, cursPosition.x, cursPosition.y, dItem[spots[0].x][spots[0].y] - 1, spots[0].x, spots[0].y, IsItemLabelHighlighted());
		if (pcursitem != dItem[spots[0].x][spots[0].y] - 1)
			return fail("the mouse does not hold the item it is on");
		ClrDiabloMsg();
		Capture("ground_hover");
		MousePosition = { 640, 40 };
		clear();
		put(0);
		Items[dItem[spots[0].x][spots[0].y] - 1].setNewAnimation(true);
		break;
	case 8:
	case 10:
	case 12:
		ClrDiabloMsg();
		Capture("ground_fall");
		break;
	case 13:
		clear();
		put(0);
		PutOnGround(IDI_HEAL, ICURS_POTION_OF_HEALING, player.position.tile, false);
		break;
	case 17: {
		const int index = dItem[player.position.tile.x][player.position.tile.y] - 1;
		if (index < 0 || !Items[index]._iAnimFlag)
			return fail("nothing falls");
		LogInfo("AUTOTEST ground saved with an item falling at frame {} of {}", Items[index].AnimInfo.currentFrame, Items[index].AnimInfo.numberOfFrames);
		saved = ActiveItemCount;
		SaveGame();
		gamemenu_load_game(true);
		LogInfo("AUTOTEST ground items saved={} loaded={}", saved, ActiveItemCount);
		if (ActiveItemCount != saved)
			return fail("items lost in the save");
		break;
	}
	case 45:
		check(false);
		ClrDiabloMsg();
		Capture("ground_reloaded");
		NetSendCmdLocParam1(true, CMD_GOTOAGETITEM, spot, static_cast<uint16_t>(dItem[spot.x][spot.y] - 1));
		break;
	case 200:
		if (dItem[spot.x][spot.y] != 0)
			return fail("the item was not picked up");
		LogInfo("AUTOTEST ground kinds={} bad={}", kinds.size(), bad);
		if (FalloutAllDropTypes()) { // Diablo's drop pictures, for a comparison: none can lie in its own.
			LogInfo("AUTOTEST ground diablo: shots of Diablo's drop pictures taken");
			return diablo_quit(0);
		}
		if (bad != 0)
			return fail("items without their own picture or not picked by the mouse");
		LogInfo("AUTOTEST PASS ground");
		diablo_quit(0);
		break;
	default:
		break;
	}
}

} // namespace

void FalloutAutotestTick()
{
	if (!FalloutAutotestActive())
		return;
	Player &player = *MyPlayer;
	if (FalloutBalanceActive()) {
		FalloutBalanceTick();
		return;
	}
	const int tick = ++AutotestTickCount;
	if (const char *death = std::getenv("FALLOUT_AUTOTEST_DEATHSCREEN"); death != nullptr) {
		const bool saved = std::string_view(death) == "saved";
		if (tick == 16 && saved)
			SaveGame();
		if (tick == 20)
			StartPlayerKill(player, DeathReason::Unknown);
		if (tick == 100) {
			Capture("death_screen");
			const bool ok = MyPlayerIsDead && gbValidSaveFile == saved;
			LogInfo("AUTOTEST {} deathscreen saved={}", ok ? "PASS" : "FAIL", gbValidSaveFile);
			diablo_quit(ok ? 0 : 1);
		}
		return;
	}
	static const bool Ambience = std::getenv("FALLOUT_AUTOTEST_AMBIENCE") != nullptr;
	if (Ambience) {
		FalloutAmbienceTestTick(tick);
		return;
	}
	static const bool Story = std::getenv("FALLOUT_AUTOTEST_STORY") != nullptr;
	if (Story) {
		if (tick >= 10)
			FalloutStoryTestTick();
		return;
	}
	// FALLOUT_AUTOTEST_SAVES: old saves and the save special cases (fallout_saves_test.cpp); nothing else touches the hero.
	if (FalloutSavesAutotestActive()) {
		if (tick >= 16)
			FalloutAutotestSaves(player, tick);
		return;
	}
	if (tick == 10) {
		// The mod's tracks differ in size from Diablo's, so the sizes show whose file the engine found. playing: the track started.
		const auto size = [](const char *path) {
			auto ref = FindAsset(path);
			return ref.ok() ? ref.size() : 0;
		};
		LogInfo("AUTOTEST music playing={} track={} level_bytes={} town_bytes={}", sgnMusicTrack != NUM_MUSIC, static_cast<int>(sgnMusicTrack),
		    sgnMusicTrack == NUM_MUSIC ? 0 : size(GetMusicTrackPath(sgnMusicTrack)), size("music\\dtowne.wav"));
	}

	if (std::getenv("FALLOUT_AUTOTEST_INTAKE") != nullptr && (setlevel || currlevel == 2 || currlevel == 3)) {
		memset(dLight, 0, sizeof(dLight));
		TransList.fill(false);
		if (!setlevel) {
			auto &quest = Quests[currlevel == 2 ? Q_PWATER : Q_SKELKING];
			ViewPosition = quest.position;
			if (tick == 16) {
				Capture("entrance");
				if (currlevel == 3)
					diablo_quit(0);
				setlvltype = quest._qlvltype;
				StartNewLvl(player, WM_DIABSETLVL, quest._qslvl);
			}
			if (tick > 80)
				diablo_quit(1);
			return;
		}
		static int intakeTick = 0;
		++intakeTick;
		ViewPosition = { 38, 27 }; // River bend in foulwatr.dun.
		if (intakeTick == 12) {
			Capture("intake_foul");
			LogInfo("AUTOTEST intake monsters={} track={} green={} blue={}", ActiveMonsterCount, static_cast<int>(sgnMusicTrack), logical_palette[1].g, logical_palette[1].b);
			if (ActiveMonsterCount <= 4 || sgnMusicTrack != TMUSIC_INTAKE || logical_palette[1].g <= logical_palette[1].b)
				diablo_quit(1);
			// Simulate the last kill. CheckQuests sees only the four reserved golem slots.
			for (size_t i = 0; i < ActiveMonsterCount; ++i) {
				Monster &monster = Monsters[ActiveMonsters[i]];
				if (monster.type().type != MT_GOLEM)
					monster.isInvalid = true;
			}
		}
		if (intakeTick > 15 && std::all_of(logical_palette.begin() + 1, logical_palette.begin() + 32, [](const SDL_Color &color) { return color.b > color.g; })) {
			Capture("intake_clean");
			const bool ok = Quests[Q_PWATER]._qactive == QUEST_DONE;
			LogInfo("AUTOTEST {} intake", ok ? "PASS" : "FAIL");
			diablo_quit(ok ? 0 : 1);
		}
		if (intakeTick > 200)
			diablo_quit(1);
		return;
	}

	static const bool ShowRads = std::getenv("FALLOUT_AUTOTEST_RADS") != nullptr;
	if (ShowRads && tick >= 16) {
		AutotestRads(player, tick);
		return;
	}

	if (std::getenv("FALLOUT_AUTOTEST_ACTION") != nullptr && tick >= 16) {
		static int failures = 0;
		const auto check = [](const char *name, bool ok) {
			LogInfo("AUTOTEST action {} {}", name, ok ? "ok" : "FAIL");
			failures += ok ? 0 : 1;
		};
		constexpr SpellID Blast = SpellID::Fireball;
		static Fixed26_6 lifeBeforeThrows;
		cursPosition = player.position.tile;
		pcursmonst = -1;
		PlayerUnderCursor = nullptr;
		if (tick == 16) {
			lifeBeforeThrows = player._pHitPoints;
			bool forward = true;
			const WorldTilePosition origin { 56, 56 };
			for (int x = -10; x <= 10; ++x) {
				for (int y = -10; y <= 10; ++y) {
					if (x == 0 && y == 0)
						continue;
					const WorldTilePosition target = origin + Displacement { x, y };
					for (int side = -3; side <= 3; ++side) {
						const auto offset = FalloutSpreadOffset(origin, target, side, 10);
						forward &= (x + offset.deltaX) * x + (y + offset.deltaY) * y > 0;
					}
				}
			}
			check("minigun spread stays forward", forward);
			check("stock", FalloutSmithPinnedItems() == 5);
			check("all appended guns", FalloutGunCount() == 17);
			const auto uniqueGunBase = [](std::string_view uniqueName, std::string_view gunName) {
				const auto unique = std::find_if(UniqueItems.begin(), UniqueItems.end(), [uniqueName](const UniqueItem &item) {
					return item.UIName == uniqueName;
				});
				const auto gun = std::find_if(AllItemsList.begin(), AllItemsList.end(), [gunName](const ItemData &item) {
					return item.iName == gunName && item.itype == ItemType::Bow && item.dropRate > 0;
				});
				if (unique == UniqueItems.end() || gun == AllItemsList.end() || unique->UIItemId != gun->iItemId)
					return UITYPE_NONE;
				return unique->UIItemId;
			};
			const auto lastWord = uniqueGunBase("The Last Word", "Vindicator Minigun");
			const auto redShift = uniqueGunBase("Red Shift", "Gatling Laser");
			check("unique weapons", lastWord != UITYPE_NONE && redShift != UITYPE_NONE && lastWord != redShift);
			check("no orphan shield uniques", std::none_of(UniqueItems.begin(), UniqueItems.end(), [](const UniqueItem &item) {
				return IsAnyOf(item.UIItemId, UITYPE_BUCKLER, UITYPE_SMALLSHIELD, UITYPE_LARGESHIELD, UITYPE_KITESHIELD, UITYPE_GOTHSHIELD);
			}));
			LogInfo("AUTOTEST action enemies={}", ActiveMonsterCount);
			Item bundle;
			GetItemAttrs(bundle, static_cast<_item_indexes>(FalloutSmithStockIndex(3)), 1);
			bundle.updateRequiredStatsCacheForPlayer(player);
			check("usable", bundle._iStatFlag);
			check("merge", AutoPlaceItemInBelt(player, bundle, true, false) && AutoPlaceItemInBelt(player, bundle, true, false)
			        && FalloutThrowCount(player, Blast) == 6);
			player._pRSpell = Blast;
			player._pRSplType = SpellType::Scroll;
			sgbMouseDown = CLICK_RIGHT;
			CheckPlrSpell(true);
		}
		if (tick == 52) {
			const int left = FalloutThrowCount(player, Blast);
			check("continuous throws", left > 0 && left <= 4);
			Capture("action_frag");
		}
		if (tick == 156) {
			sgbMouseDown = CLICK_NONE;
			LastPlayerAction = PlayerActionType::None;
			LogInfo("AUTOTEST action remaining={} mode={} ready={}", FalloutThrowCount(player, Blast), static_cast<int>(player._pmode), static_cast<int>(player._pRSpell));
			check("held throws", FalloutThrowCount(player, Blast) == 0 && !player.hasNoLife());
			if (currlevel == 1)
				check("grenades leave life unchanged", player._pHitPoints == lifeBeforeThrows);
			player._pMemSpells |= GetSpellBitmask(Blast);
			player._pSplLvl[static_cast<int>(Blast)] = 1;
			player.executedSpell.spellType = SpellType::Spell;
			int fired = 0;
			for (int i = 0; i < 16; ++i)
				fired += FalloutCastSkill(player, Blast, player.position.tile, player.position.tile) ? 1 : 0;
			check("15 blasts", fired == 15 && player.falloutEnergy == 0);
			player._pRSpell = Blast;
			player._pRSplType = SpellType::Spell;
		}
		if (tick == 197) {
			Item bundle;
			GetItemAttrs(bundle, static_cast<_item_indexes>(FalloutSmithStockIndex(3)), 1);
			bundle.updateRequiredStatsCacheForPlayer(player);
			check("restock", AutoPlaceItemInBelt(player, bundle, true, false));
			check("regeneration", player.falloutEnergy > 0 && player.falloutEnergy < 120);
			Capture("action_energy");
			SaveGame();
			player.falloutEnergy = 120;
			gamemenu_load_game(true);
		}
		if (tick == 202) {
			Missile *rocket = AddMissile(player.position.tile, player.position.tile, Direction::South, MissileID::ChainBall, TARGET_MONSTERS, player, 0, 0);
			check("rocket launched", rocket != nullptr);
			if (rocket != nullptr) {
				rocket->var7 = 20;
				rocket->var3 = 1;
				rocket->duration = 2;
			}
		}
		if (tick == 210) {
			check("rocket apocalypse effect", std::any_of(Missiles.begin(), Missiles.end(), [](const Missile &missile) {
				return missile._mitype == MissileID::ChainBall && missile._miAnimType == MissileGraphicID::Etherealize && missile._miAnimLen == 15;
			}));
			Capture("action_rocket");
			check("save", player.falloutEnergy > 0 && player.falloutEnergy < 120 && FalloutThrowCount(player, Blast) == 3);
			LogInfo("AUTOTEST {} action failures={}", failures == 0 ? "PASS" : "FAIL", failures);
			diablo_quit(failures == 0 ? 0 : 1);
		}
		return;
	}

	static const bool ShowGear = std::getenv("FALLOUT_AUTOTEST_GEAR") != nullptr;
	if (ShowGear && tick >= 16) {
		AutotestGear(player, tick);
		return;
	}

	static const bool ShowGround = std::getenv("FALLOUT_AUTOTEST_GROUND") != nullptr;
	if (ShowGround && tick >= 16) {
		AutotestGround(player, tick);
		return;
	}

	// FALLOUT_AUTOTEST_CRITS / FALLOUT_AUTOTEST_DEATHS: critical hits and special deaths (fallout_combat_test.cpp).
	if (FalloutCombatAutotestActive() && tick >= 16) {
		FalloutAutotestCombat(player, tick);
		return;
	}

	// FALLOUT_AUTOTEST_ARMOR: every armor look with each weapon set (fallout_looks.cpp).
	if (FalloutArmorAutotestActive() && tick >= 16) {
		FalloutAutotestArmor(player, tick);
		return;
	}

	// FALLOUT_AUTOTEST_AMMO: magazines, reloading, the reserve, packs and Slug's (fallout_ammo_test.cpp).
	if (std::getenv("FALLOUT_AUTOTEST_TRAPS") != nullptr && tick >= 16) {
		FalloutAutotestTraps(player, tick);
		return;
	}
	if (std::getenv("FALLOUT_AUTOTEST_SKILLS") != nullptr && tick >= 16) {
		FalloutAutotestSkills(player, tick);
		return;
	}
	if (FalloutHudAutotestActive() && tick >= 16) {
		FalloutAutotestHud(player, tick);
		return;
	}
	if (FalloutAmmoAutotestActive() && tick >= 16) {
		FalloutAutotestAmmo(player, tick);
		return;
	}

	// FALLOUT_AUTOTEST_SWAP: the two weapon sets (fallout_weapons_test.cpp).
	if (FalloutSwapAutotestActive() && tick >= 16) {
		FalloutAutotestSwap(player, tick);
		return;
	}

	// FALLOUT_AUTOTEST_SHRINES: every shrine type, the goat shrine and the fountains (fallout_shrines.cpp).
	if (FalloutShrineAutotestActive() && tick >= 16) {
		FalloutAutotestShrines(player, tick);
		return;
	}

	// FALLOUT_AUTOTEST_TEMPLE: the entrance clicked from the road, level 1, the stairs back up, saves (fallout_temple.cpp).
	if (FalloutTempleAutotestActive() && tick >= 16) {
		FalloutAutotestTemple(player, tick);
		return;
	}

	if (std::getenv("FALLOUT_AUTOTEST_INTERIORS") != nullptr) {
		if (std::getenv("FALLOUT_AUTOTEST_LIGHTING") != nullptr && tick <= 11) {
			if (tick == 11)
				Capture("arrival");
			return;
		}
		memset(dLight, 0, sizeof(dLight));
		TransList.fill(false);
		if (tick == 12) {
			// Piece map for offline renders of the converted tileset.
			const std::string dumpPath = paths::PrefPath() + "dpiece.txt";
			FILE *out = std::fopen(dumpPath.c_str(), "w");
			bool dumped = out != nullptr;
			if (out != nullptr) {
				dumped = std::fprintf(out, "%d %d\n", currlevel, static_cast<int>(leveltype)) > 0;
				for (int y = 0; y < MAXDUNY; ++y) {
					for (int x = 0; x < MAXDUNX; ++x)
						dumped = std::fprintf(out, "%d ", dPiece[x][y]) > 0 && dumped;
					dumped = std::fputc('\n', out) != EOF && dumped;
				}
				dumped = std::fclose(out) == 0 && dumped;
			}
			if (!dumped)
				LogError("AUTOTEST dpiece dump failed: {}", dumpPath);
			if (leveltype == DTYPE_CAVES) {
				for (size_t i = 0; i < LevelMonsterTypeCount; ++i) {
					int count = 0;
					for (size_t j = 0; j < ActiveMonsterCount; ++j)
						count += &Monsters[ActiveMonsters[j]].type() == &LevelMonsterTypes[i];
					LogInfo("AUTOTEST mine roster {} count={}", LevelMonsterTypes[i].data().name, count);
				}
			}
			if (currlevel == 0) {
				player.pTownWarps = 0;
				ViewPosition = Warps[2].tile;
			}
			RedrawEverything();
		}
		if (tick == 13 && WaterlineLocation()) {
			ViewPosition = *WaterlineLocation();
			RedrawEverything();
		}
		if (tick == 14 && currlevel != 0)
			Capture("waterline");
		if (tick == 15 || tick == 20 || tick == 25)
			Capture("interior");
		if (tick == 17) {
			if (currlevel == 0)
				player.pTownWarps = 7;
			else if (numtrigs > 1)
				ViewPosition = trigs[1].position;
			RedrawEverything();
		}
		if (currlevel == 0 && (tick == 14 || tick == 19)) {
			InitTownTriggers();
			MousePosition = { 640, 40 };
			cursPosition = Warps[2].tile;
			CheckTrigForce();
			if (trigflag != (tick == 19) || !IsTileWalkable(Warps[2].tile, false)
			    || !IsTileWalkable(Warps[2].tile + Displacement { 0, 1 }, false)) {
				LogError("AUTOTEST FAIL Vault shaft at tick {}", tick);
				diablo_quit(1);
			}
		}
		if (tick == 22) {
			if (currlevel == 0)
				ViewPosition = { 17, 69 };
			else if (numtrigs > 2)
				ViewPosition = trigs[2].position;
			else
				ViewPosition = { 56, 56 };
			RedrawEverything();
		}
		// Optional samples of rooms that can be far from all entrances.
		if (tick == 22 && std::getenv("FALLOUT_AUTOTEST_DETAILS") != nullptr) {
			for (int i = 0; i < ActiveObjectCount; ++i) {
				const Object &obj = Objects[ActiveObjects[i]];
				if ((currlevel == 3 && obj._otype == OBJ_L1LIGHT && dPiece[obj.position.x][obj.position.y] != 269)
				    || (currlevel == 7 && obj.IsChest()) || (currlevel == 12 && obj._otype == OBJ_STORYBOOK)
				    || (currlevel == 14 && obj._otype == OBJ_TNUDEM1)) {
					ViewPosition = obj.position;
					RedrawEverything();
					break;
				}
			}
		}
		if (currlevel == 0 && (tick == 26 || tick == 30)) {
			player.pTownWarps = tick == 26 ? 0 : 7;
			ViewPosition = Warps[0].tile;
			InitTownTriggers();
			MousePosition = { 640, 40 };
			cursPosition = ViewPosition + Displacement { -2, -2 };
			CheckTrigForce();
			if (trigflag != (tick == 30) || (trigflag && cursPosition != ViewPosition)
			    || !IsTileSolid(ViewPosition + Displacement { 0, -1 })
			    || !IsTileWalkable(ViewPosition, false) || !IsTileWalkable(ViewPosition + Displacement { 0, 1 }, false)) {
				LogError("AUTOTEST FAIL hideout gate at tick {}", tick);
				diablo_quit(1);
			}
			RedrawEverything();
		}
		if (currlevel == 0 && (tick == 29 || tick == 33))
			Capture(tick == 29 ? "hideout_closed" : "hideout_open");
		if (tick == 26 && FalloutWasteRepository()) {
			int clusters = 0;
			for (int y = 16; y < 96; ++y) {
				for (int x = 16; x < 96; ++x) {
					// Drum groups in mines.py's WASTE layout.
					const int piece = dPiece[x][y];
					if (piece == 183 || piece == 195 || piece == 229 || piece == 270 || piece == 275 || piece == 293) {
						if (++clusters == 1 || piece == 183)
							ViewPosition = { x, y };
					}
				}
			}
			LogInfo("AUTOTEST repository drum groups={}", clusters);
			RedrawEverything();
		}
		if (tick == 29 && FalloutWasteRepository())
			Capture("repository");
		if (tick == 26 && currlevel == 15) {
			const auto tile = player.position.tile + Direction::South;
			ViewPosition = tile;
			AddMissile(tile, tile, Direction::South, MissileID::RedPortal, TARGET_MONSTERS, player, 0, 0);
		}
		if (tick == 46 && currlevel == 15)
			Capture("lab_lift");
		if (tick == (currlevel == 0 ? 34 : currlevel == 15 ? 47 : (FalloutWasteRepository() ? 30 : 27))) {
			const bool ok = CheckWaterline() && numtrigs > 0 && CheckStairs() && sgnMusicTrack == GetLevelMusic(leveltype);
			LogInfo("AUTOTEST {} interiors floor={} triggers={} music={}", ok ? "PASS" : "FAIL", currlevel, numtrigs, static_cast<int>(sgnMusicTrack));
			diablo_quit(ok ? 0 : 1);
		}
		return;
	}
	if (leveltype == DTYPE_TOWN) {
		if (tick == 15)
			Capture("town_start");
		if (tick == 20) {
			int problems = 0;
			for (const Towner &towner : Towners) {
				const bool solid = IsTileSolid(towner.position);
				LogInfo("AUTOTEST towner '{}' at ({},{}) piece={} solid={}", towner.name, towner.position.x, towner.position.y, dPiece[towner.position.x][towner.position.y], solid);
				problems += solid ? 1 : 0;
			}
			for (int i = 0; i < numtrigs; i++)
				LogInfo("AUTOTEST trigger {} at ({},{}) piece={}", i, trigs[i].position.x, trigs[i].position.y, dPiece[trigs[i].position.x][trigs[i].position.y]);
			MousePosition = { 640, 40 }; // CheckTrigForce ignores the world while hovering over the panel.
			cursPosition = FalloutTempleTarget().value_or(Point { 25, 29 }) + Direction::SouthWest; // In front of the doorway (or Diablo's stairs).
			CheckTrigForce();
			const bool trigger = trigflag;
			LogInfo("AUTOTEST town trigger hit={} text='{}' cursor=({},{}) problems={}", trigger, InfoString.str(), cursPosition.x, cursPosition.y, problems);
			if (problems != 0 || !trigger)
				diablo_quit(1);
		}
		static const Point Spots[] = { { 25, 33 }, { 58, 66 }, { 58, 18 }, { 60, 42 }, { 78, 24 }, { 12, 53 } };
		for (int i = 0; i < 6; i++) {
			if (tick == 30 + i * 6)
				ViewPosition = Spots[i];
			if (tick == 33 + i * 6)
				Capture("town_spot");
		}
		// The town's panels: stash, visual store, store dialog, caps split.
		if (tick == 66) {
			// Tabs (3284) and caps dialog differ in size from Diablo's and DevilutionX's own files, so they show whose file the
			// engine found; stash and store are one opaque 320x352 frame either way (114418), only the screenshots tell them apart.
			LogInfo("AUTOTEST panels stash_bytes={} store_bytes={} tabs_bytes={} caps_bytes={}", FindAsset("data\\stash.clx").size(),
			    FindAsset("data\\store.clx").size(), FindAsset("data\\tabBtnUp.clx").size(), FindAsset("ctrlpan\\golddrop.cel").size());
			ViewPosition = Spots[0];
			MousePosition = { 640, 40 }; // Over the town, so no item label covers the panels.
			IsStashOpen = true;
			invflag = true;
			RedrawEverything();
		}
		if (tick == 70)
			Capture("stash");
		if (tick == 72) {
			IsStashOpen = false;
			OpenVisualStore(VisualStoreVendor::Smith);
			RedrawEverything();
		}
		if (tick == 76)
			Capture("visual_store");
		if (tick == 78) {
			ViewPosition = player.position.tile;
			CloseVisualStore();
			invflag = false;
			StartStore(TalkID::Smith);
			RedrawEverything();
		}
		if (tick == 82)
			Capture("store_dialog");
		if (tick == 84) {
			LogInfo("AUTOTEST store open={} visual_store_closed={}", ActiveStore == TalkID::Smith, !IsVisualStoreOpen);
			if (ActiveStore != TalkID::Smith) {
				LogInfo("AUTOTEST FAIL store dialog did not open");
				diablo_quit(1);
			}
			ActiveStore = TalkID::None;
			invflag = true;
			int gold = -1;
			for (int i = 0; i < player._pNumInv; i++) {
				if (player.InvList[i]._itype == ItemType::Gold)
					gold = i;
			}
			LogInfo("AUTOTEST caps in inventory slot {}", gold);
			if (gold < 0) {
				LogInfo("AUTOTEST FAIL no caps in the inventory");
				diablo_quit(1);
			}
			OpenGoldDrop(static_cast<int8_t>(INVITEM_INV_FIRST + gold), player.InvList[gold]._ivalue);
			RedrawEverything();
		}
		if (tick == 88)
			Capture("caps_split");
		if (tick == 90) {
			CloseGoldDrop();
			invflag = false;
			ViewPosition = FalloutTempleTarget().value_or(Point { 25, 29 }) + Displacement { 1, 2 }; // The way down: the temple's doorway.
		}
		if (tick == 94)
			Capture("town_temple");
		if (tick == 96) {
			ViewPosition = Warps[0].tile;
			LogInfo("AUTOTEST town warp catacombs open={}", IsWarpOpen(DTYPE_CATACOMBS));
		}
		if (tick == 100)
			Capture("town_warp");
		// Fallout voices (tools/fallout/voices.py): the greeting file differs in size from Diablo's (healer37.wav, 27866 bytes),
		// the gossip text is a Fallout line (Diablo's begins "If you're looking"), and the caption is captured while the sound plays.
		if (tick == 102) {
			ViewPosition = player.position.tile;
			const Speech &gossip = Speeches[TEXT_GRISWOLD2];
			LogInfo("AUTOTEST voices greeting_bytes={} gossip_bytes={} gossip='{}'", FindAsset("sfx\\towners\\healer37.wav").size(),
			    FindAsset("sfx\\towners\\bsmith45.wav").size(), std::string_view(gossip.txtstr).substr(0, 40));
			InitQTextMsg(TEXT_GRISWOLD2);
		}
		if (tick == 104) {
			const bool playing = effect_is_playing(Speeches[TEXT_GRISWOLD2].sfxnr);
			LogInfo("AUTOTEST voices gossip playing={} scrolling={}", playing, qtextflag);
			if (!playing || !qtextflag || FindAsset("sfx\\towners\\healer37.wav").size() == 27866 || Speeches[TEXT_GRISWOLD2].txtstr.rfind("What's news", 0) != 0) {
				LogInfo("AUTOTEST FAIL voices");
				diablo_quit(1);
			}
		}
		if (tick == 140)
			Capture("gossip");
		// The hero's lines (voices.hero_lines): a line he says shows its message, a book he reads aloud has a sound timed
		// for reading (Halls of the Blind), so its text scrolls (a short sound gives speed 0: the
		// text stands still, qtextflag stays on either way, the `book` screenshot shows the scroll).
		if (tick == 142) {
			qtextflag = false;
			stream_stop();
			ClrDiabloMsg();
			MyPlayer->Say(HeroSpeech::ICantCarryAnymore);
		}
		if (tick == 144) {
			const SfxID book = GetHeroSound(MyPlayer->_pClass, HeroSpeech::HallsOfTheBlindLore);
			const int bookMs = GetSFXLength(book);
			LogInfo("AUTOTEST hero line message={} book_ms={}", IsDiabloMsgAvailable(), bookMs);
			if (!IsDiabloMsgAvailable() || bookMs < 10000) {
				LogInfo("AUTOTEST FAIL hero lines");
				diablo_quit(1);
			}
		}
		if (tick == 150)
			Capture("hero_line");
		if (tick == 152) {
			ClrDiabloMsg();
			InitQTextMsg(TEXT_BLINDING);
		}
		if (tick == 252)
			Capture("book");
		// Dialog text in Fallout's font, green on black (tools/fallout/fonts.py, FalloutDialogText): a store's item list
		// (selected item yellow, magic blue, plain green) and the help screen (blue headings).
		if (tick == 254) {
			qtextflag = false;
			stream_stop();
			const size_t fontBytes = FindAsset("fonts\\fallout\\12-00.clx").size();
			const size_t questFontBytes = FindAsset("fonts\\fallout\\30-00.clx").size();
			LogInfo("AUTOTEST dialog font bytes={} quest_bytes={}", fontBytes, questFontBytes);
			if (fontBytes == 0 || questFontBytes == 0) {
				LogInfo("AUTOTEST FAIL dialog font missing");
				diablo_quit(1);
			}
			StartStore(TalkID::SmithPremiumBuy);
			RedrawEverything();
		}
		if (tick == 258)
			Capture("store_list");
		if (tick == 260) {
			ActiveStore = TalkID::None;
			DisplayHelp();
			RedrawEverything();
		}
		if (tick == 264)
			Capture("help");
		if (tick == 266) {
			HelpFlag = false;
			// The townsfolk's new names (tools/fallout/town.py, voices.py): no old one is left in a name, menu or dialog text, and
			// Sage's briefing has enough reading time for its scroll.
			static constexpr std::string_view OldNames[] = { "Griswold", "Pepin", "Ogden", "Cain", "Farnham", "Adria", "Gillian", "Wirt" };
			static constexpr std::string_view OldRoles[] = { "witch", "Witch", "toryteller", "Deckard", "Leoric", "Albrecht", "Tristram", "Archbishop", "Horadrim", "GECK", "Healer's home", "Blacksmith's shop" };
			int old = 0;
			const auto check = [&old](std::string_view text) {
				for (const std::string_view name : OldNames) {
					if (text.find(name) != std::string_view::npos) {
						LogInfo("AUTOTEST old name '{}' in '{}'", name, text.substr(0, 60));
						old++;
					}
				}
				for (const std::string_view role : OldRoles) {
					// Match the old occupation, not the end of Twitch's name.
					size_t pos = text.find(role);
					while (role == "witch" && pos != std::string_view::npos && pos > 0 && std::isalpha(static_cast<unsigned char>(text[pos - 1])) != 0)
						pos = text.find(role, pos + role.size());
					if (pos != std::string_view::npos) {
						LogInfo("AUTOTEST old role '{}' in '{}'", role, text.substr(0, 60));
						old++;
					}
				}
			};
			for (const char *heading : { "Blacksmith's shop", "Healer's home", "Leave Healer's home", "Witch's shack", "Farnham the Drunk", "Wirt the Peg-legged boy" })
				check(_(heading));
			for (const UniqueItem &item : UniqueItems)
				check(item.UIName);
			for (const Towner &towner : Towners)
				check(towner.name);
			for (const std::string_view name : OldNames) {
				check(LanguageTranslate(std::string(name)));
				check(_(StrCat("Talk to ", name)));
			}
			for (const QuestData &quest : QuestsData)
				check(_(quest._qlstr));
			for (int id = TEXT_KING1; id <= TEXT_INTRO; id++)
				check(Speeches[id].txtstr);
			const int length = GetSFXLength(Speeches[TEXT_VILE1].sfxnr);
			LogInfo("AUTOTEST townsfolk old_names={} vile_ms={}", old, length);
			if (old != 0 || length < 30000) {
				LogInfo("AUTOTEST FAIL townsfolk names");
				diablo_quit(1);
			}
			ViewPosition = { 62, 71 };
		}
		if (tick == 270)
			Capture("elder");
		if (tick == 272)
			ViewPosition = { 80, 20 };
		if (tick == 276)
			Capture("chemist");
		static constexpr TalkID Menus[] = { TalkID::Smith, TalkID::Witch, TalkID::Boy, TalkID::Healer, TalkID::Storyteller, TalkID::Tavern, TalkID::Drunk, TalkID::Barmaid };
		for (int i = 0; i < 8; i++) {
			if (tick == 278 + i * 4) {
				ViewPosition = player.position.tile;
				StartStore(Menus[i]);
				RedrawEverything();
			}
			if (tick == 281 + i * 4)
				Capture("menu");
		}
		if (tick == 312) {
			ActiveStore = TalkID::None;
			InitQTextMsg(TEXT_VILE1);
		}
		if (tick == 440) {
			Capture("elder_quest");
			qtextflag = false;
			ViewPosition = { 79, 60 };
		}
		if (tick == 444) {
			Capture("town_fork");
			ViewPosition = { 25, 69 };
		}
		if (tick == 448) {
			Capture("town_bridge");
			ViewPosition = { 45, 95 };
		}
		if (tick == 452) {
			Capture("town_edge");
			ClrDiabloMsg();
			InitQTextMsg(TEXT_VILE13);
		}
		if (tick == 456) {
			if (!IsDiabloMsgAvailable() || qtextflag) {
				LogInfo("AUTOTEST FAIL boss caption");
				diablo_quit(1);
			}
			Capture("preacher");
			ClrDiabloMsg();
		}
		constexpr int GossipSince = 458;
		static int capsSince = -1;
		if (capsSince < 0 && tick >= GossipSince && AutotestGossip(tick - GossipSince))
			capsSince = tick;
		else if (capsSince >= 0 && AutotestCaps(player, tick - capsSince)) {
			LogInfo("AUTOTEST PASS town");
			diablo_quit(0);
		}
		return;
	}

	if (tick == 3) {
		int walkable = 0;
		for (int s = 16; s < 96; s++) {
			for (int t = 16; t < 96; t++)
				walkable += IsTileSolid({ s, t }) ? 0 : 1;
		}
		int counts[NUM_MAX_MTYPES] = {};
		int chiefs = 0;
		int aces = 0;
		int unexpected = 0;
		for (size_t i = 0; i < ActiveMonsterCount; i++) {
			const Monster &monster = Monsters[ActiveMonsters[i]];
			counts[monster.levelType]++;
			if (FalloutTempleCampaign && currlevel <= 4 && monster.uniqueType != UniqueMonsterType::Garbud) {
				const auto type = monster.type().type;
				if (IsGoat(type) || (type >= MT_FIEND && type <= MT_FAMILIAR))
					unexpected++;
			}
			if (leveltype == DTYPE_CATACOMBS && monster.type().type != MT_GOLEM && !IsGoat(monster.type().type) && monster.uniqueType != UniqueMonsterType::Zhar && monster.type().type != WaterlineGuardType())
				unexpected++;
			if (!monster.isUnique())
				continue;
			const auto &unique = UniqueMonstersData[static_cast<size_t>(monster.uniqueType)];
			chiefs += unique.mTrnName == "fochief";
			aces += unique.mTrnName == "foace";
			LogInfo("AUTOTEST unique '{}' tint={} hp={} pack={} at ({},{})", monster.name(), unique.mTrnName, monster.hitPoints.whole(), monster.packSize, monster.position.tile.x, monster.position.tile.y);
		}
		if (FalloutGangCampaign && !setlevel && currlevel >= 1 && currlevel <= 8) {
			const int expected = gbIsSpawn ? 0 : 1;
			const bool ok = chiefs == expected && aces == expected && unexpected == 0;
			LogInfo("AUTOTEST {} roster chiefs={} aces={} unexpected={}", ok ? "PASS" : "FAIL", chiefs, aces, unexpected);
			if (!ok)
				diablo_quit(1);
		}
		LogInfo("AUTOTEST census walkable={} monsters={} types={}", walkable, ActiveMonsterCount, LevelMonsterTypeCount);
		for (size_t i = 0; i < LevelMonsterTypeCount; i++)
			LogInfo("AUTOTEST census type {} '{}' count={}", i, LevelMonsterTypes[i].data().name, counts[i]);
	}
	static const bool ShowRanks = std::getenv("FALLOUT_AUTOTEST_RANKS") != nullptr;
	static const bool ShowStairs = std::getenv("FALLOUT_AUTOTEST_STAIRS") != nullptr;
	static const bool ShowDoors = std::getenv("FALLOUT_AUTOTEST_DOORS") != nullptr;
	// Item previews spawn on arbitrary nearby tiles and could obstruct the
	// threshold or be saved with the roster. Keep these profiles clean.
	if (tick == 5 && !ShowRanks && !ShowStairs && !ShowDoors && !ShowGround) {
		const Item &weapon = player.InvBody[INVLOC_HAND_LEFT];
		LogInfo("AUTOTEST start level={} leveltype={} class={} weapon='{}' dmg={}-{} gfx={:#x}", currlevel, static_cast<int>(leveltype), static_cast<int>(player._pClass), weapon._iName, weapon._iMinDam, weapon._iMaxDam, player._pgfxnum);
		LogInfo("AUTOTEST currency '{}' '{}' '{}' '{}' label='{}' affix='{}'", FormatRuntime(ngettext("{:s} gold piece", "{:s} gold pieces", 1), "1"),
		    FormatRuntime(ngettext("{:s} gold piece", "{:s} gold pieces", 250), "250"), FormatRuntime(_("Your gold: {:s}"), "250"), _("You do not have enough gold"), FalloutGoldLabel(), _("Gold"));
		// New guns: three in the inventory, and items of every size next to the hero, to check their pictures.
		int guns = 0;
		for (size_t i = IDI_NUM_DEFAULT_ITEMS; i < AllItemsList.size(); i++) {
			if (AllItemsList[i].itype != ItemType::Bow)
				continue;
			LogInfo("AUTOTEST gun '{}' dmg={}-{} curs={}", AllItemsList[i].iName, AllItemsList[i].iMinDam, AllItemsList[i].iMaxDam, static_cast<int>(AllItemsList[i].iCurs));
			if (++guns <= 9 && guns % 3 == 1) {
				Item gun;
				GetItemAttrs(gun, static_cast<_item_indexes>(i), 1);
				gun._iStatFlag = player.CanUseItem(gun);
				AutoPlaceItemInInventory(player, gun);
				ItemPack packed;
				PackItem(packed, gun, false);
				Item unpacked;
				UnPackItem(packed, player, unpacked, false);
				LogInfo("AUTOTEST gun pack roundtrip '{}' same={}", unpacked._iName, unpacked.IDidx == gun.IDidx);
			}
		}
		const Displacement spots[] = { { 1, 1 }, { 2, 0 }, { 0, 2 }, { 2, 2 }, { 3, 1 } };
		const _item_indexes shown[] = { IDI_GOLD, static_cast<_item_indexes>(IDI_NUM_DEFAULT_ITEMS + 1), IDI_HEAL, IDI_ROGUE, IDI_WARRIOR };
		for (int i = 0; i < 5; i++)
			SpawnQuestItem(shown[i], player.position.tile + spots[i], 0, SelectionRegion::None, false);
		player._pMaxHP = player._pHitPoints = player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(2000);
	}
	static const int Props = PropGroup();
	static bool propsPlaced = false;
	if (Props != 0 && tick == 6)
		MakeRoomForProps(player, PropList(Props).size());
	if (Props != 0 && tick == 8)
		propsPlaced = SpawnProps(player, Props);
	if (tick == 15)
		Capture("stand");
	// Check the actual saved roster and draw both ranks through the normal hover UI.
	if (ShowRanks && tick >= 16) {
		if (tick == 16)
			SaveGame();
		if (tick == 18)
			gamemenu_load_game(true);
		if (tick == 21 || tick == 25) {
			const bool chief = tick == 21;
			for (size_t i = 0; i < ActiveMonsterCount; ++i) {
				const auto id = ActiveMonsters[i];
				const Monster &monster = Monsters[id];
				if (!monster.isUnique() || UniqueMonstersData[static_cast<size_t>(monster.uniqueType)].mTrnName != (chief ? "fochief" : "foace"))
					continue;
				ViewPosition = monster.position.tile;
				memset(dLight, 0, sizeof(dLight));
				TransList.fill(false);
				for (auto &column : dFlags)
					for (auto &tile : column)
						tile |= DungeonFlag::Lit | DungeonFlag::Visible;
				pcursmonst = static_cast<int>(id);
				PlayerUnderCursor = nullptr;
				trigflag = false;
				RedrawEverything();
				Capture(chief ? "chief" : "ace");
				const bool ok = FalloutGangCampaign && FalloutWaterlineCampaign && CheckWaterline() && InfoColor == (chief ? UiFlags::ColorGold : UiFlags::ColorBlue);
				LogInfo("AUTOTEST {} rank '{}' after reload", ok ? "PASS" : "FAIL", monster.name());
				if (!ok || !chief)
					diablo_quit(ok ? 0 : 1);
				return;
			}
			LogInfo("AUTOTEST FAIL missing rank after reload");
			diablo_quit(1);
		}
		return;
	}
	// Inspect level transitions independently of enemy strength and regeneration.
	if (ShowStairs && tick >= 16) {
		TransList.fill(false);
		CaptureStairs(tick - 16);
		if (tick == 34) {
			const bool ok = CheckStairs();
			LogInfo(ok ? "AUTOTEST PASS stairs" : "AUTOTEST FAIL stairs: missing, blocked or invalid trigger");
			diablo_quit(ok ? 0 : 1);
		}
		return;
	}
	// FALLOUT_AUTOTEST_SETPIECE: the level's set piece (the Butcher's room on level 2, Leoric's tomb entrance, the banner room) in full light.
	static const bool ShowSetPiece = std::getenv("FALLOUT_AUTOTEST_SETPIECE") != nullptr;
	if (ShowSetPiece && Props == 0 && tick >= 16 && tick <= 19)
		memset(dLight, 0, sizeof(dLight));
	if (ShowSetPiece && Props == 0 && tick == 16) {
		LogInfo("AUTOTEST setpiece at ({},{}) size {}x{}", SetPiece.position.x, SetPiece.position.y, SetPiece.size.width, SetPiece.size.height);
		if (SetPiece.size.width > 0) {
			ViewPosition = Point { 16, 16 } + Displacement { SetPiece.position.x * 2 + SetPiece.size.width, SetPiece.position.y * 2 + SetPiece.size.height };
			RedrawEverything();
		}
	}
	if (ShowSetPiece && Props == 0 && tick == 18 && SetPiece.size.width > 0)
		Capture("setpiece");
	// FALLOUT_AUTOTEST_DOORS: the nearest door in each wall direction, closed and open, in full light.
	const int doorTick = tick - (ShowSetPiece ? 20 : 16);
	if (ShowDoors && Props == 0 && doorTick >= 0) {
		memset(dLight, 0, sizeof(dLight));
		TransList.fill(false); // No wall faded around the hero: the doorway stays in view.
		static Object *doors[2] = {};
		if (doorTick == 0) {
			// A nearby raider can immediately reopen a door or block the threshold.
			// Keep the room still while testing the player's door interactions.
			for (size_t i = 0; i < ActiveMonsterCount; ++i)
				Monsters[ActiveMonsters[i]].mode = MonsterMode::Petrified;
			for (int side = 0; side < 2; side++) {
				const Displacement front = side == 0 ? Displacement { 1, 0 } : Displacement { 0, 1 };
				int best = 1 << 30;
				for (int k = 0; k < ActiveObjectCount; k++) {
					Object &object = Objects[ActiveObjects[k]];
					if (object._otype != (side == 0 ? OBJ_L1LDOOR : OBJ_L1RDOOR) && object._otype != (side == 0 ? OBJ_L2LDOOR : OBJ_L2RDOOR))
						continue;
					const Point pos = object.position;
					if (object._oMissFlag || dMonster[pos.x][pos.y] != 0 || dItem[pos.x][pos.y] != 0 || dCorpse[pos.x][pos.y] != 0)
						continue;
					if (!PosOkPlayer(player, pos + front))
						continue;
					const int distance = player.position.tile.ManhattanDistance(object.position);
					if (distance < best) {
						best = distance;
						doors[side] = &object;
					}
				}
			}
			LogInfo("AUTOTEST doors left {} right {}", doors[0] != nullptr, doors[1] != nullptr);
		}
		// The hero stands in the room in front of the door (south-east of a door in a north-west wall, south-west of the
		// other), then, once it is open, in the doorway itself, where the overlay over an open door covers him.
		const auto place = [&player](Point target) {
			dPlayer[player.position.tile.x][player.position.tile.y] = 0;
			player.position.tile = target;
			dPlayer[target.x][target.y] = static_cast<int8_t>(player.getId() + 1);
			FixPlayerLocation(player, Direction::North);
			RedrawEverything();
		};
		for (int side = 0; side < 2; side++) {
			// Leave enough time between samples to avoid testing a duplicate audio channel.
			const int step = doorTick - (1 + side * 22);
			if (doors[side] == nullptr)
				continue;
			const Point door = doors[side]->position;
			const Displacement front = side == 0 ? Displacement { 1, 0 } : Displacement { 0, 1 };
			if (step == 0)
				place(PosOkPlayer(player, door + front * 2) ? door + front * 2 : door + front);
			const auto checkDoor = [&](bool open) {
				const bool catacombs = leveltype == DTYPE_CATACOMBS;
				const int piece = open ? (side == 0 ? 12 : 16) : (side == 0 ? 537 : 539);
				const int overlay = open ? 5 + side : 0;
				const bool correct = doors[side]->_oMissFlag == open && IsTileWalkable(door, false) == open
				    && (!catacombs || (dPiece[door.x][door.y] == piece && dSpecial[door.x][door.y] == overlay));
				if (!correct) {
					LogInfo("AUTOTEST FAIL door side {} expected open={} piece={} overlay={}", side, open, dPiece[door.x][door.y], dSpecial[door.x][door.y]);
					diablo_quit(1);
				}
			};
			if (step == 2) {
				checkDoor(false);
				Capture(side == 0 ? "door_left" : "door_right");
			}
			if (step == 3 || step == 12) {
				OperateObject(player, *doors[side]);
				checkDoor(step == 3);
				if (leveltype == DTYPE_CATACOMBS) {
					const bool playing = effect_is_playing(step == 3 ? SfxID::CryptDoorOpen : SfxID::CryptDoorClose);
					LogInfo("AUTOTEST metal door side={} open={} playing={}", side, step == 3, playing);
					if (!playing) {
						LogInfo("AUTOTEST FAIL missing metal door sound");
						diablo_quit(1);
					}
				}
			}
			if (step == 6) {
				checkDoor(true);
				Capture(side == 0 ? "door_left_open" : "door_right_open");
			}
			if (step == 7)
				place(door);
			if (step == 9)
				Capture(side == 0 ? "door_left_through" : "door_right_through");
			if (step == 10)
				place(door + front);
			if (step == 14)
				checkDoor(false);
		}
		if (doorTick == 39) {
			const bool found = doors[0] != nullptr && doors[1] != nullptr;
			LogInfo(found ? "AUTOTEST PASS doors" : "AUTOTEST FAIL doors: not both kinds on this level, run again");
			diablo_quit(found ? 0 : 1);
		}
		return;
	}
	// FALLOUT_AUTOTEST_GUNS: the hero takes each gun in turn (Diablo's Short Bow = 10mm pistol first) and shoots along the
	// longest free line, in full light; one screenshot per gun just after the shot. The attack button counts as held
	// (FalloutAimedSprite): after the shot the hero keeps the gun up, shoots once more without raising it (gun_N_held,
	// in the second shot's raise), and lowers it when the button is let go.
	static const bool ShowGuns = std::getenv("FALLOUT_AUTOTEST_GUNS") != nullptr;
	if (ShowGuns && Props == 0 && tick >= 16) {
		memset(dLight, 0, sizeof(dLight));
		constexpr int Cycle = 60;
		constexpr int Release = 50;
		const int gun = (tick - 16) / Cycle;
		const int at = (tick - 16) % Cycle;
		const int guns = 4 + FalloutGunCount();
		if (guns != 21) {
			LogError("AUTOTEST FAIL missing weapons, expected 21 cases, got {}", guns);
			diablo_quit(1);
			return;
		}
		static int failures = 0;
		static int shotAt = -1;
		static int ownTracers = 0;
		static bool soundPlayed = false;
		static Displacement aim;
		static int secondAt = -1;
		static int thirdAt = -1;
		static int heldChecks = 0;
		static int heldFailures = 0;
		if (gun >= guns) {
			LogInfo(failures == 0 ? "AUTOTEST PASS guns" : "AUTOTEST FAIL guns: {} problems", failures);
			diablo_quit(failures == 0 ? 0 : 1);
			return;
		}
		if (tick == 16) {
			int best = -1;
			for (const Displacement d : { Displacement { 1, 0 }, Displacement { 0, 1 }, Displacement { -1, 0 }, Displacement { 0, -1 }, Displacement { 1, 1 }, Displacement { -1, -1 }, Displacement { 1, -1 }, Displacement { -1, 1 } }) {
				int free = 0;
				while (free < 8 && PosOkPlayer(player, player.position.tile + d * (free + 1)))
					free++;
				if (free > best) {
					best = free;
					aim = d * 6;
				}
			}
			LogInfo("AUTOTEST guns aim ({},{}) free={}", aim.deltaX, aim.deltaY, best);
		}
		// FALLOUT_AUTOTEST_GUNS=edges: fire real shots, forcing wear on the last pellet.
		if (std::string_view(std::getenv("FALLOUT_AUTOTEST_GUNS")) == "edges") {
			static constexpr std::string_view Names[] = { "Sawed-Off Shotgun", "Combat Shotgun", "Rocket Launcher" };
			if (gun >= 3) {
				LogInfo("AUTOTEST {} gun edges failures={}", failures == 0 ? "PASS" : "FAIL", failures);
				diablo_quit(failures == 0 ? 0 : 1);
				return;
			}
			static int count;
			static int scaled;
			static Fixed26_6 life;
			Item &weapon = player.InvBody[INVLOC_HAND_LEFT];
			if (at == 0) {
				count = scaled = 0;
				player._pBaseStr = player._pStrength = 100;
				player._pBaseDex = player._pDexterity = 100;
				const auto it = std::find_if(AllItemsList.begin(), AllItemsList.end(), [gun](const ItemData &item) {
					return item.iName == Names[gun];
				});
				if (it == AllItemsList.end()) {
					LogError("AUTOTEST FAIL missing {}", Names[gun]);
					diablo_quit(1);
					return;
				}
				Item item;
				GetItemAttrs(item, static_cast<_item_indexes>(it - AllItemsList.begin()), 1);
				if (gun != 2) {
					item._iFlags |= gun == 0 ? ItemSpecialEffect::FireArrows : ItemSpecialEffect::LightningArrows;
					item._iDamAcFlags |= ItemSpecialEffectHf::Decay;
					item._iPLDam = -95; // WeaponDecay removes the weapon at -100.
				}
				weapon = item;
				player.InvBody[INVLOC_HAND_RIGHT].clear();
				CalcPlrInv(player, true);
				life = player._pHitPoints;
			}
			if (at == 2)
				NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + (gun == 2 ? Displacement { 1, 0 } : aim));
			if (count == 0) {
				for (const Missile &shot : Missiles) {
					if (shot._misource != MyPlayerId || shot._micaster != TARGET_MONSTERS)
						continue;
					if (gun == 2) {
						// Count only a completed point-blank detonation, not the launch.
						if (shot._mitype == MissileID::ChainBall && shot.var3 == 1 && shot.var7 > 0 && shot.var5 == 1)
							count++;
						continue;
					}
					if (shot._mitype != (gun == 0 ? MissileID::FireArrow : MissileID::LightningArrow))
						continue;
					count++;
					// Keep 25% and 27% distinguishable even with the -95% decay penalty.
					int damage = 10000;
					bool triple = false;
					if (FalloutShotBonuses(&shot, damage, triple)) {
						const int full = 10000 + 100 * shot.var4 + (shot.var5 >> 2);
						scaled += damage == std::max(1, full * (gun == 0 ? 27 : 25) / 100) ? 1 : 0;
					}
				}
			}
			if (at == Release) {
				const bool ok = gun == 2 ? count == 1 && life == player._pHitPoints : count == 8 && scaled == 8 && weapon.isEmpty();
				LogInfo("AUTOTEST gun edges {} count={} scaled={} broken={} life unchanged={} {}", Names[gun], count, scaled, weapon.isEmpty(), life == player._pHitPoints, ok ? "ok" : "FAIL");
				failures += ok ? 0 : 1;
			}
			return;
		}
		_item_indexes index = IDI_ROGUE;
		if (gun > FalloutGunCount()) {
			index = static_cast<_item_indexes>(FalloutSmithStockIndex(2) + gun - FalloutGunCount() - 1);
		} else if (gun > 0) {
			for (size_t i = IDI_NUM_DEFAULT_ITEMS; i < AllItemsList.size(); ++i) {
				if (AllItemsList[i].iCurs == ICURS_FALLOUT_FIRST + gun - 1)
					index = static_cast<_item_indexes>(i);
			}
		}
		const GunStyle *style = HeldGun(player);
		if (at == 0) {
			Item item;
			GetItemAttrs(item, index, 1);
			item._iStatFlag = true;
			player._pBaseStr = player._pStrength = 250; // Every gun usable: CanUseItem looks at strength and dexterity.
			player._pBaseDex = player._pDexterity = 250;
			player.InvBody[INVLOC_HAND_LEFT] = item;
			player.InvBody[INVLOC_HAND_RIGHT].clear();
			CalcPlrInv(player, true);
			shotAt = -1;
			ownTracers = 0;
			soundPlayed = false;
			secondAt = -1;
			thirdAt = -1;
			heldChecks = 0;
			heldFailures = 0;
			style = HeldGun(player);
			const char wanted = style != nullptr ? style->sprite : 'b';
			const std::string prefix { 'w', FalloutArmorChar(player, ArmourChar[player._pgfxnum >> 4], false), wanted };
			const std::string standing = "plrgfx\\warrior\\" + prefix + "\\" + prefix + "as.cl2";
			const bool loaded = !FalloutGunSpritesStale(player) && player.AnimationData[static_cast<size_t>(player_graphic::Stand)].sprites.has_value();
			const bool exists = FindAsset(standing.c_str()).size() > 0;
			LogInfo("AUTOTEST guns {} '{}' gfx={:#x} sprite='{}' file={} exists={} loaded={} effect={} tracer='{}'", gun, item._iName, player._pgfxnum, wanted, standing, exists, loaded,
			    style != nullptr ? style->effect : -1, style != nullptr ? style->tracer : "");
			if (!exists || !loaded || !player.UsesRangedWeapon() || (gun > 0 && (style == nullptr || style->effect < 0))) {
				LogInfo("AUTOTEST FAIL guns {}: sprites, ranged or style", gun);
				failures++;
			}
		}
		const auto mode = FalloutFireModeFor(player);
		if (at >= 1 && at < Release)
			cursPosition = player.position.tile + aim;
		if (at >= 1 && at < Release)
			pcursmonst = -1; // Whatever the real mouse rests on: RepeatPlayerAction must not shoot in between.
		if (at == 1) {
			sgbMouseDown = CLICK_LEFT; // No monster under the cursor: RepeatPlayerAction sends nothing, the test shoots itself.
			LastPlayerAction = mode.rate > 0 ? PlayerActionType::Attack : PlayerActionType::AttackMonsterTarget;
		}
		if (at == 2 && mode.rate == 0)
			NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + aim);
		const PlayerAnimationData &attackGfx = player.AnimationData[static_cast<size_t>(player_graphic::Attack)];
		const auto drawn = [&]() { return player.currentSprite().pixelData(); };
		const auto aimed = [&]() {
			const ClxSpriteList list = attackGfx.spritesForDirection(player._pdir);
			return list[list.numSprites() - 1].pixelData();
		};
		// Held: between the shots the gun stays up; the second shot starts raised.
		if (at > 2 && at < Release && shotAt >= 0 && attackGfx.sprites) {
			if (player._pmode == PM_STAND) {
				heldChecks++;
				heldFailures += drawn() != aimed() ? 1 : 0;
				if (secondAt < 0) {
					secondAt = at;
					NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + aim);
				}
			} else if (player._pmode == PM_RATTACK && secondAt >= 0 && thirdAt < 0 && player.CanChangeAction()) {
				// Third shot chained into the second, no stand between, as RepeatPlayerAction does on a monster under the cursor.
				thirdAt = at;
				NetSendCmdLoc(MyPlayerId, true, CMD_RATTACKXY, player.position.tile + aim);
			} else if (player._pmode == PM_RATTACK && secondAt >= 0 && player.AnimInfo.currentFrame <= 3) {
				heldChecks++;
				heldFailures += drawn() != aimed() ? 1 : 0;
				if (player.AnimInfo.currentFrame == 2)
					Capture(("gun_" + std::to_string(gun) + "_held").c_str());
			}
		}
		if (at == Release) {
			sgbMouseDown = CLICK_NONE;
			LastPlayerAction = PlayerActionType::None;
		}
		if (at == Release + 2 && attackGfx.sprites) {
			const bool lowered = player._pmode == PM_STAND && drawn() == player.AnimInfo.currentSprite().pixelData() && drawn() != aimed();
			LogInfo("AUTOTEST guns {} held second_shot_at={} third_shot_at={} held_checks={} held_failures={} lowered={}", gun, secondAt, thirdAt, heldChecks, heldFailures, lowered);
			if (mode.rate > 0) {
				const Item &weapon = player.InvBody[INVLOC_HAND_LEFT];
				const int rounds = weapon._iCharges;
				LogInfo("AUTOTEST guns automatic {} rounds={} rate={}", weapon._iName, rounds, mode.rate);
				if (!lowered || rounds < std::min(mode.rate, FalloutMagazineSize(weapon)))
					failures++;
			} else if (secondAt < 0 || thirdAt < 0 || heldChecks == 0 || heldFailures != 0 || !lowered) {
				failures++;
			}
		}
		// The shot: bullets in flight with the gun's own tracer, its sound playing.
		if (player._pmode == PM_RATTACK || (shotAt >= 0 && at < shotAt + 6)) {
			for (const Missile &missile : Missiles) {
				if (mode.flame || mode.rocket) {
					if (shotAt < 0 && missile._mitype == (mode.flame ? MissileID::InfernoControl : MissileID::ChainBall))
						shotAt = at;
					continue;
				}
				if (missile._mitype != MissileID::Arrow || !missile._miAnimData || missile._miAnimData->numSprites() == 0)
					continue;
				if (shotAt < 0)
					shotAt = at;
				if (style != nullptr && style->tracerSprites && (*missile._miAnimData)[0].pixelData() == ClxSpriteList { *style->tracerSprites }[0].pixelData())
					ownTracers++;
			}
			soundPlayed = soundPlayed || (style == nullptr ? effect_is_playing(SfxID::ShootBow) : style->effect >= 0 && effect_is_playing(static_cast<SfxID>(style->effect)));
		}
		if (shotAt >= 0 && at == shotAt + 1)
			Capture(("gun_" + std::to_string(gun)).c_str());
		if (at == Cycle - 1) {
			const bool tracerOk = style == nullptr || style->tracer.empty() || ownTracers > 0;
			const bool soundOk = soundPlayed || !gbSndInited || !gbSoundOn;
			if (!gbSndInited || !gbSoundOn)
				LogInfo("AUTOTEST guns {} sound check skipped: sound is off", gun);
			LogInfo("AUTOTEST guns {} shot_at={} sound_playing={} own_tracer_ticks={} ok={}", gun, shotAt, soundPlayed, ownTracers, shotAt >= 0 && tracerOk && soundOk);
			if (shotAt < 0 || !tracerOk || !soundOk)
				failures++;
		}
		return;
	}
	// The props once more in full light (light 0 everywhere), so dark corners show them too.
	if (Props != 0 && tick >= 16)
		memset(dLight, 0, sizeof(dLight));
	if (Props != 0 && tick == 18)
		Capture("props_lit");
	if (Props != 0 && tick == 20) {
		LogInfo(propsPlaced ? "AUTOTEST PASS props" : "AUTOTEST FAIL props: no room or the level's object table is full, run again");
		diablo_quit(propsPlaced ? 0 : 1);
	}
	if (tick == 20)
		NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, player.position.tile + Displacement { 2, 0 });
	if (tick == 25)
		Capture("walk");

	if (tick == 30) {
		// Finds a diagonal run of free tiles to walk along.
		for (int distance = 2; distance < 12 && !AutotestRunFound; distance++) {
			for (int dx = -distance; dx <= distance && !AutotestRunFound; dx++) {
				for (int dy = -distance; dy <= distance && !AutotestRunFound; dy++) {
					const Point start = player.position.tile + Displacement { dx, dy };
					bool free = true;
					for (int i = 0; i < 5; i++)
						free = free && PosOkPlayer(player, start + Displacement { i, i });
					if (free) {
						AutotestRunFound = true;
						AutotestRunStart = start;
					}
				}
			}
		}
		LogInfo("AUTOTEST run found={} start=({},{}) hero=({},{})", AutotestRunFound, AutotestRunStart.x, AutotestRunStart.y, player.position.tile.x, player.position.tile.y);
		if (AutotestRunFound)
			NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, AutotestRunStart);
	}
	if (tick == 130 && AutotestRunFound) {
		LogInfo("AUTOTEST at run start hero=({},{})", player.position.tile.x, player.position.tile.y);
		NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, AutotestRunStart + Displacement { 4, 4 });
	}

	if (tick == 190) {
		Monster *target = SpawnTarget(player);
		if (target == nullptr) {
			LogInfo("AUTOTEST FAIL no free tile for target");
			diablo_quit(1);
		}
		AutotestTargetId = static_cast<int>(target->getId());
		target->armorClass = 0; // Deeper levels' monsters dodge most shots of a fresh hero: the test would run out of time.
		target->maxHitPoints = target->hitPoints = Fixed26_6::fromInt(120);
		LogInfo("AUTOTEST target '{}' at ({},{}) hp={}", target->name(), target->position.tile.x, target->position.tile.y, target->hitPoints.whole());
	}
	if (AutotestTargetId < 0)
		return;

	Monster &target = Monsters[AutotestTargetId];
	if (tick > 195 && player._pmode != PM_RATTACK && (tick % 10) == 0 && target.hitPoints.raw() > 0) {
		NetSendCmdParam1(true, CMD_RATTACKID, static_cast<uint16_t>(AutotestTargetId));
	}

	const bool firing = player._pmode == PM_RATTACK;
	if (firing && !AutotestWasFiring) {
		AutotestShots++;
		LogInfo("AUTOTEST shot {} target_hp={} missiles={}", AutotestShots, target.hitPoints.whole(), Missiles.size());
	}
	AutotestWasFiring = firing;
	if (firing && player.AnimInfo.currentFrame == 11 && !AutotestFiringCaptured) {
		AutotestFiringCaptured = true;
		Capture("fire");
	}

	if (target.hitPoints.raw() <= 0 && AutotestDeadSince < 0) {
		AutotestDeadSince = tick;
		LogInfo("AUTOTEST KILL after {} shots, tick {}", AutotestShots, tick);
		invflag = true;
	}
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 12)
		Capture("inventory_and_corpse");
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 14)
		player.Say(HeroSpeech::ArghClang);
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 15)
		LogInfo("AUTOTEST sound hit playing={}", effect_is_playing(FalloutHeroSound(player, SfxID::Warrior69)) || effect_is_playing(FalloutHeroSound(player, SfxID::Warrior69b)));
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 16)
		player.Say(HeroSpeech::AuughUh);
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 17)
		LogInfo("AUTOTEST sound death playing={}", effect_is_playing(FalloutHeroSound(player, SfxID::WarriorDeath)));
	// Fallout's object, item and menu sounds (convert.py EFFECT_SOUNDS and STORE_SOUND): each must load and play.
	static constexpr SfxID ObjectSounds[] = {
		SfxID::DoorOpen, SfxID::DoorClose, SfxID::ChestOpen, SfxID::Sarcophagus, SfxID::OperateLever,
		SfxID::TriggerTrap, SfxID::BarrelBreak, SfxID::BarrelExpload, SfxID::OperateShrine, SfxID::OperateShrine1,
		SfxID::OperateGoatShrine, SfxID::OperateFountain, SfxID::GrabItem, SfxID::MenuMove, SfxID::MenuSelect,
		SfxID::ItemBow, SfxID::ItemArmor
	};
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 18) {
		for (const SfxID id : ObjectSounds)
			PlaySFX(id);
	}
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 19) {
		int playing = 0;
		for (const SfxID id : ObjectSounds) {
			// RndSFX plays OperateShrine or OperateShrine1 for OperateShrine.
			const bool shrine = id == SfxID::OperateShrine;
			if (effect_is_playing(id) || (shrine && (effect_is_playing(SfxID::OperateShrine) || effect_is_playing(SfxID::OperateShrine1))))
				playing++;
			else
				LogInfo("AUTOTEST sound {} not playing", static_cast<int>(id));
		}
		LogInfo("AUTOTEST object sounds playing {} of {}", playing, std::size(ObjectSounds));
		if (playing != static_cast<int>(std::size(ObjectSounds))) {
			LogInfo("AUTOTEST FAIL object sounds");
			diablo_quit(1);
		}
	}
	// Interface panels: character sheet and spell book with half full flasks, then the quest log.
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 21) {
		invflag = false;
		CharFlag = true;
		SpellbookFlag = true;
		player._pHitPoints = player._pMaxHP / 2;
		player._pMana = player._pMaxMana / 3;
		player.UpdateHitPointPercentage();
		player.UpdateManaPercentage();
		RedrawEverything();
	}
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 26)
		Capture("char_and_spells");
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 27) {
		CharFlag = false;
		SpellbookFlag = false;
		// A fresh hero knows no quest: list two for the picture, one open and one done (the test ends right after).
		Quests[Q_BUTCHER]._qactive = QUEST_ACTIVE;
		Quests[Q_BUTCHER]._qlog = true;
		Quests[Q_ROCK]._qactive = QUEST_DONE;
		StartQuestlog();
		RedrawEverything();
	}
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 32)
		Capture("quests");
	if (AutotestDeadSince >= 0 && tick >= AutotestDeadSince + 34)
		CaptureStairs(tick - AutotestDeadSince - 34);
	// The automap of the whole level, as if walked (explored by the hero: Pip-Boy green, not a shrine's gray).
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 54) {
		ViewPosition = player.position.tile;
		for (int x = 0; x < DMAXX; x++)
			for (int y = 0; y < DMAXY; y++)
				AutomapView[x][y] = MAP_EXP_SELF;
		StartAutomap();
		RedrawEverything();
	}
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 56) {
		LogInfo("AUTOTEST automap dim={} bright={}", FalloutAutomapColor(false, 0), FalloutAutomapColor(true, 0));
		Capture("automap");
	}
	if (AutotestDeadSince >= 0 && tick == AutotestDeadSince + 58) {
		LogInfo("AUTOTEST PASS hp={}", player._pHitPoints.whole());
		diablo_quit(0);
	}
	if (tick > 2400) { // About 120 s, under the 150 s alarm of the documented run.
		LogInfo("AUTOTEST FAIL timeout shots={} target_hp={}", AutotestShots, target.hitPoints.whole());
		diablo_quit(1);
	}
}

} // namespace devilution
