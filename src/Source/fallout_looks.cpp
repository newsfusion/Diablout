#include "fallout_looks.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <functional>
#include <cstdint>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "capture.h"
#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "diablo.h"
#include "diablo_msg.hpp"
#include "engine/assets.hpp"
#include "effects.h"
#include "engine/random.hpp"
#include "engine/direction.hpp"
#include "engine/render/clx_render.hpp"
#include "engine/surface.hpp"
#include "fallout_mod.hpp"
#include "gamemenu.h"
#include "cursor.h"
#include "inv.h"
#include "spells.h"
#include "items.h"
#include "levels/gendung.h"
#include "lighting.h"
#include "loadsave.h"
#include "menu.h"
#include "monster.h"
#include "msg.h"
#include "pfile.h"
#include "player.h"
#include "tables/itemdat.h"
#include "utils/is_of.hpp"
#include "utils/log.hpp"

namespace devilution {

namespace {

constexpr char Jumpsuit = 'l';

struct ArmorLook {
	uint8_t cursor; // ICURS of the item picture.
	char look;      // Letter of the sprite set.
	char femaleLook;
};

const std::vector<ArmorLook> &ArmorLooks()
{
	static std::vector<ArmorLook> Looks;
	static bool Loaded = false;
	if (Loaded || !IsFalloutModActive())
		return Looks;
	Loaded = true;
	constexpr std::string_view Filename = "txtdata\\fallout\\armorlooks.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogError("Fallout looks: no {}, the hero wears the jumpsuit with any armor", Filename);
		return Looks;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		int cursor = -1;
		std::string look;
		std::string femaleLook;
		reader.readInt("cursor", cursor);
		reader.readString("look", look);
		reader.readString("femaleLook", femaleLook);
		if (cursor < 0 || cursor > 255 || look.size() != 1 || femaleLook.size() != 1) {
			LogError("Fallout looks: bad row in {}: {} '{}'", Filename, cursor, look);
			continue;
		}
		Looks.push_back({ static_cast<uint8_t>(cursor), look[0], femaleLook[0] });
	}
	return Looks;
}

/**
 * Players whose death animation is being set up for a death that drops the equipment: the jumpsuit, though the armor is worn
 * until it drops a moment later. Set and cleared around that setup only (FalloutStripForDeath, FalloutDeathDressed).
 */
std::array<bool, MAX_PLRS> Stripped {};

/**
 * Whether the player wears Fallout's hero: a Warrior, or a Barbarian drawn with the Warrior's files (no Barbarian assets), while
 * the mod is active. Such a player gets the mod's Warrior files, their widths and the feet shift together.
 */
bool FalloutHero(const Player &player)
{
	if (!IsFalloutModActive())
		return false;
	return player._pClass == HeroClass::Warrior || (player._pClass == HeroClass::Barbarian && !HaveBarbarianAssets());
}

/** The look of the body armor the player wears; armor he cannot use counts as none, as for Diablo's armor graphic. */
char LookOf(const Player &player)
{
	const Item &chest = player.InvBody[INVLOC_CHEST];
	const size_t id = player.getId();
	const char jumpsuit = player.falloutHeroModel == FalloutHeroModel::Female ? 'v' : Jumpsuit;
	if (id < Stripped.size() && Stripped[id])
		return jumpsuit;
	if (chest.isEmpty() || !player.CanUseItem(chest))
		return jumpsuit;
	for (const ArmorLook &row : ArmorLooks()) {
		if (row.cursor == chest._iCurs)
			return player.falloutHeroModel == FalloutHeroModel::Female ? row.femaleLook : row.look;
	}
	return jumpsuit;
}

// Diablo's stable palette has 16-step ramps from light to dark. Keep Fallout's
// original colors on the base pieces and vary the materials on shared models.
uint8_t ArmorTint(const Item &chest)
{
	constexpr int Rust = 160;
	constexpr int Steel = 176;
	constexpr int Sand = 192;
	constexpr int Grey = 240;
	switch (chest._iCurs) {
	case ICURS_CAPE: return Sand - 4;
	case ICURS_RAGS: return Grey;
	case ICURS_CLOAK: return Sand - 1;
	case ICURS_QUILTED_ARMOR: return Rust - 3;
	case ICURS_STUDDED_LEATHER_ARMOR: return Grey;
	case ICURS_RING_MAIL: return Sand - 2;
	case ICURS_SCALE_MAIL: return Steel - 2;
	case ICURS_SPLINT_MAIL: return Grey + 2;
	case ICURS_BREAST_PLATE: return Sand - 3;
	case ICURS_FIELD_PLATE:
		// Combat Armor Mk II shares its inventory picture with Combat Armor.
		return AllItemsList[chest.IDidx].iItemId == UITYPE_PLATEMAIL ? Steel - 3 : 0;
	case ICURS_GOTHIC_PLATE: return Grey - 3;
	case ICURS_TORN_FLESH_OF_SOULS: return Rust - 2;
	case ICURS_THE_RAINBOW_CLOAK: return Steel - 1;
	case ICURS_ARKAINES_VALOR: return Rust - 1;
	case ICURS_NAJS_LIGHT_PLATE: return Rust - 3;
	default: return 0;
	}
}

std::array<uint8_t, MAX_PLRS> LoadedTint {};

/** Armor letter each player's sprites were last loaded with, 0 before the first load. */
std::array<char, MAX_PLRS> LoadedLook {};

} // namespace

SfxID FalloutHeroSound(const Player &player, SfxID original, bool randomize)
{
	if (!FalloutHero(player) || player.falloutHeroModel != FalloutHeroModel::Female)
		return original;
	const bool hit = IsAnyOf(original, SfxID::Warrior68, SfxID::Warrior69, SfxID::Warrior69b, SfxID::Warrior70, SfxID::Warrior71);
	if (!hit && original != SfxID::WarriorDeath)
		return original;
	static std::array<SfxID, 2> sounds { SfxID::None, SfxID::None };
	if (sounds[0] == SfxID::None) {
		constexpr std::string_view Filename = "txtdata\\fallout\\herosounds.tsv";
		auto data = DataFile::load(Filename);
		if (!data)
			return original;
		data->skipHeaderOrDie(Filename);
		for (DataFileRecord record : *data) {
			RecordReader reader { record, Filename };
			std::string kind;
			int sound = -1;
			reader.readString("kind", kind);
			reader.readInt("sound", sound);
			if (sound >= 0 && static_cast<size_t>(sound) < GetSfxCount() && (kind == "hit" || kind == "death"))
				sounds[kind == "hit" ? 0 : 1] = static_cast<SfxID>(sound);
		}
	}
	const SfxID sound = sounds[hit ? 0 : 1];
	// Preserve the same gameplay RNG draw as RndSFX(Warrior69).
	if (sound != SfxID::None && randomize && original == SfxID::Warrior69)
		GenerateRnd(2);
	return sound == SfxID::None ? original : sound;
}

char FalloutArmorChar(const Player &player, char diabloChar, bool remember)
{
	const bool hero = FalloutHero(player);
	const char look = hero ? LookOf(player) : diabloChar;
	const size_t id = player.getId();
	if (remember && id < LoadedLook.size()) {
		LoadedTint[id] = hero && look != Jumpsuit && look != 'v' ? ArmorTint(player.InvBody[INVLOC_CHEST]) : 0;
		LoadedLook[id] = hero ? look : 0; // Another class (a reused slot, the mod off): nothing to track.
	}
	return look;
}

uint8_t FalloutArmorTint(const Player &player)
{
	return FalloutHero(player) && LookOf(player) != Jumpsuit && LookOf(player) != 'v' ? ArmorTint(player.InvBody[INVLOC_CHEST]) : 0;
}

void FalloutTintArmor(ClxSpriteSheet sheet, uint8_t tint)
{
	if (tint == 0)
		return;
	std::array<uint8_t, 256> table;
	const int ramp = (tint + 8) & ~15;
	for (int i = 0; i < 256; ++i) {
		// Leave skin, saturated highlights, black and white alone.
		const bool material = (i >= 160 && i < 208) || (i >= 240 && i < 255);
		const int shade = i & 15;
		const int shift = (tint - ramp) * std::min(5, 15 - shade) / 5;
		table[i] = material && shade < 15 ? std::clamp(ramp + shade + shift, ramp, ramp + 14) : i;
	}
	ClxApplyTrans(sheet, table.data());
}

bool FalloutLookSpritesStale(const Player &player)
{
	const size_t id = player.getId();
	if (!FalloutHero(player))
		return false;
	if (id >= LoadedLook.size() || LoadedLook[id] == 0)
		return false;
	const char look = LookOf(player);
	return LoadedLook[id] != look || (look != Jumpsuit && look != 'v' && LoadedTint[id] != ArmorTint(player.InvBody[INVLOC_CHEST]));
}

bool FalloutStripForDeath(const Player &player, bool dropsEquipment)
{
	const size_t id = player.getId();
	if (id >= Stripped.size() || !FalloutHero(player))
		return false;
	Stripped[id] = dropsEquipment && !player.InvBody[INVLOC_CHEST].isEmpty();
	return FalloutLookSpritesStale(player);
}

void FalloutDeathDressed(const Player &player)
{
	const size_t id = player.getId();
	if (id < Stripped.size())
		Stripped[id] = false;
}

void FalloutLooksForget(const Player &player)
{
	const size_t id = player.getId();
	if (id < LoadedLook.size())
		LoadedLook[id] = 0; // Not Stripped: StartPlayerKill resets the sprites between FalloutStripForDeath and FalloutDeathDressed.
}

namespace {

constexpr int DiabloFeetMargin = 8;

/** Rows below the feet in the Warrior's Fallout frames (looks.py), Diablo's 8 when the file is missing. */
int FeetMargin()
{
	static int Margin = -1;
	if (Margin >= 0 || !IsFalloutModActive())
		return Margin >= 0 ? Margin : DiabloFeetMargin;
	Margin = DiabloFeetMargin;
	constexpr std::string_view Filename = "txtdata\\fallout\\heroframes.tsv";
	auto dataFile = DataFile::load(Filename);
	if (!dataFile) {
		LogError("Fallout looks: no {}, the hero stands 8 rows above his frames' bottom", Filename);
		return Margin;
	}
	dataFile->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, Filename };
		std::string key;
		int value = 0;
		reader.readString("key", key);
		reader.readInt("value", value);
		if (key == "feetMargin" && value >= DiabloFeetMargin && value < 64)
			Margin = value;
	}
	return Margin;
}

} // namespace

int FalloutHeroFeetShift(const Player &player)
{
	return FalloutHero(player) ? FeetMargin() - DiabloFeetMargin : 0;
}

namespace {
std::optional<Point> MeasurePortrait(ClxSprite sprite, Size inner);
} // namespace

std::optional<Point> FalloutHeroPortraitPos(const Player &player, ClxSprite sprite, Size inner)
{
	if (!FalloutHero(player))
		return std::nullopt;
	// Measured once per portrait frame: the party panel asks every frame. A frame is known by its data, size and the inner size.
	struct Measured {
		const uint8_t *data = nullptr;
		uint32_t size = 0;
		int width = 0;
		int height = 0;
		Size inner;
		std::optional<Point> pos;
	};
	static std::array<Measured, MAX_PLRS> Cache {};
	const size_t id = player.getId();
	Measured *cached = id < Cache.size() ? &Cache[id] : nullptr;
	if (cached != nullptr && cached->data == sprite.pixelData() && cached->size == sprite.pixelDataSize() && cached->width == sprite.width()
	    && cached->height == sprite.height() && cached->inner == inner)
		return cached->pos;
	const std::optional<Point> pos = MeasurePortrait(sprite, inner);
	if (cached != nullptr)
		*cached = { sprite.pixelData(), sprite.pixelDataSize(), sprite.width(), sprite.height(), inner, pos };
	return pos;
}

namespace {

std::optional<Point> MeasurePortrait(ClxSprite sprite, Size inner)
{
	// Draw the frame into a buffer filled with index 1, which no hero art uses (only 0 and 128-255), and find its pixels.
	constexpr uint8_t Empty = 1;
	OwnedSurface buffer { sprite.width(), sprite.height() };
	for (int y = 0; y < buffer.h(); y++)
		std::memset(buffer.at(0, y), Empty, buffer.w());
	RenderClxSprite(buffer, sprite, { 0, 0 });
	int top = -1;
	int left = buffer.w();
	int right = -1;
	for (int y = 0; y < buffer.h(); y++) {
		if (top >= 0 && y >= top + inner.height)
			break; // Only what the portrait shows: the upper body.
		for (int x = 0; x < buffer.w(); x++) {
			if (*buffer.at(x, y) == Empty)
				continue;
			if (top < 0)
				top = y;
			left = std::min(left, x);
			right = std::max(right, x);
		}
	}
	if (top < 0)
		return std::nullopt;
	// The head two rows under the frame's top edge, the upper body centered.
	return Point { inner.width / 2 - (left + right + 1) / 2, 2 - top };
}

} // namespace

bool FalloutArmorAutotestActive()
{
	static const bool Active = std::getenv("FALLOUT_AUTOTEST_ARMOR") != nullptr;
	return Active;
}

namespace {

void Shot(const std::string &what, int tick)
{
	LogInfo("AUTOTEST screenshot {} at tick {}", what, tick);
	CaptureScreen();
}

/** The file of one of the Warrior's animations in a look, as LoadPlrGFX builds it. */
char TestModelLook(char look)
{
	if (MyPlayer->falloutHeroModel != FalloutHeroModel::Female)
		return look;
	switch (look) {
	case 'l': return 'v';
	case 'j': return 'k';
	case 'e': return 'f';
	case 'i': return 'n';
	case 'c': return 'o';
	default: return look;
	}
}

std::string SpriteFile(char look, char weapon, std::string_view anim)
{
	look = TestModelLook(look);
	const std::string prefix { 'w', look, weapon };
	return "plrgfx\\warrior\\" + prefix + "\\" + prefix + std::string(anim) + ".cl2";
}

bool Exists(const std::string &file)
{
	return FindAsset(file.c_str()).ok();
}

uint32_t SpriteFingerprint(ClxSprite first)
{
	uint32_t sum = first.width() * 7919U + first.height();
	const uint8_t *bytes = first.pixelData();
	for (uint32_t i = 0; i < first.pixelDataSize(); i++)
		sum = sum * 31U + bytes[i];
	return sum;
}

uint32_t Fingerprint(const PlayerAnimationData &data, Direction dir)
{
	if (!data.sprites)
		return 0;
	const ClxSpriteList list = data.spritesForDirection(dir);
	return list.numSprites() * 1000003U + SpriteFingerprint(list[0]);
}

struct WeaponCase {
	const char *name;
	int index;      // AllItemsList index, -1 for bare hands.
	bool ranged;
};

std::vector<WeaponCase> WeaponCases()
{
	std::vector<WeaponCase> cases { { "unarmed", -1, false }, { "sword", IDI_WARRIOR, false } };
	const auto first = [](ItemType type) {
		for (size_t i = 0; i < IDI_NUM_DEFAULT_ITEMS; i++) {
			const ItemData &data = AllItemsList[i];
			if (data.itype == type && data.iClass == ICLASS_WEAPON && data.dropRate > 0)
				return static_cast<int>(i);
		}
		return -1;
	};
	cases.push_back({ "axe", first(ItemType::Axe), false });
	cases.push_back({ "mace", first(ItemType::Mace), false });
	cases.push_back({ "staff", first(ItemType::Staff), false });
	cases.push_back({ "pistol", IDI_ROGUE, true });
	// One gun of each other set (rifle 'r', big gun 'g'): the first appended gun that loads it.
	for (const char wanted : { 'r', 'g' }) {
		for (size_t i = IDI_NUM_DEFAULT_ITEMS; i < AllItemsList.size(); i++) {
			if (AllItemsList[i].itype != ItemType::Bow)
				continue;
			Item gun;
			GetItemAttrs(gun, static_cast<_item_indexes>(i), 1);
			gun._iStatFlag = true;
			// Held for a moment to ask which set it loads, without CalcPlrInv: the caller equips the hero afterwards anyway.
			Player &probe = *MyPlayer;
			const Item left = probe.InvBody[INVLOC_HAND_LEFT];
			const Item right = probe.InvBody[INVLOC_HAND_RIGHT];
			probe.InvBody[INVLOC_HAND_LEFT] = gun;
			probe.InvBody[INVLOC_HAND_RIGHT].clear();
			const char sprite = FalloutWeaponChar(probe, PlayerWeaponGraphic::Bow, false);
			probe.InvBody[INVLOC_HAND_LEFT] = left;
			probe.InvBody[INVLOC_HAND_RIGHT] = right;
			if (sprite == wanted) {
				cases.push_back({ wanted == 'r' ? "rifle" : "big_gun", static_cast<int>(i), true });
				break;
			}
		}
	}
	return cases;
}

struct LookCase {
	char look;
	int index; // An item that wears it, -1 for none (the jumpsuit).
	std::string name;
};

std::vector<LookCase> LookCases()
{
	std::vector<LookCase> cases { { Jumpsuit, -1, "none" } };
	for (const ArmorLook &row : ArmorLooks()) {
		bool known = false;
		for (const LookCase &c : cases)
			known = known || c.look == row.look;
		if (known)
			continue;
		for (size_t i = 0; i < AllItemsList.size(); i++) {
			if (AllItemsList[i].iCurs == row.cursor && AllItemsList[i].iClass == ICLASS_ARMOR && AllItemsList[i].dropRate > 0) {
				cases.push_back({ row.look, static_cast<int>(i), AllItemsList[i].iName });
				break;
			}
		}
	}
	return cases;
}

void Equip(Player &player, inv_body_loc loc, int index)
{
	if (index < 0) {
		player.InvBody[loc].clear();
		return;
	}
	Item item;
	GetItemAttrs(item, static_cast<_item_indexes>(index), 1);
	item._iIdentified = true;
	item._iStatFlag = true;
	player.InvBody[loc] = item;
}

} // namespace

namespace {

/** How a Fallout hero's party portrait shows him (the inner frame of partypanel.cpp is 42 px square). */
struct PortraitFit {
	Point pos;
	int top = -1;   // Row of the inner frame his first pixel is drawn in.
	int shown = 0;  // Pixels inside the inner frame,
	int total = 0;  // of those in the rows the frame shows.
	int leftOut = 0;
	int rightOut = 0;
};

PortraitFit FitPortrait(const Player &player, ClxSprite sprite)
{
	constexpr int Inner = 42;
	PortraitFit fit;
	const std::optional<Point> pos = FalloutHeroPortraitPos(player, sprite, { Inner, Inner });
	if (!pos)
		return fit;
	fit.pos = *pos;
	OwnedSurface buffer { sprite.width(), sprite.height() };
	for (int y = 0; y < buffer.h(); y++)
		std::memset(buffer.at(0, y), 1, buffer.w());
	RenderClxSprite(buffer, sprite, { 0, 0 });
	for (int y = 0; y < buffer.h(); y++) {
		const int row = y + pos->y;
		for (int x = 0; x < buffer.w(); x++) {
			if (*buffer.at(x, y) == 1)
				continue;
			if (fit.top < 0)
				fit.top = row;
			if (row < 0 || row >= Inner)
				continue;
			const int column = x + pos->x;
			fit.total++;
			if (column < 0)
				fit.leftOut++;
			else if (column >= Inner)
				fit.rightOut++;
			else
				fit.shown++;
		}
	}
	return fit;
}

} // namespace

namespace {

constexpr int ChangesEnd = 136;

const LookCase *FindLook(const std::vector<LookCase> &looks, char letter)
{
	for (const LookCase &look : looks) {
		if (look.look == letter)
			return &look;
	}
	return nullptr;
}

/**
 * After the looks: save and load in Advanced Power Armor, taking it off, too little strength, armor breaking, a grenade throw,
 * a death that keeps the armor and one that drops it, each followed by a resurrection.
 */
void AutotestArmorChanges(Player &player, int after, int tick, const std::vector<LookCase> &looks, const std::vector<WeaponCase> &weapons,
    Point home, Displacement aim, const std::function<void(const std::string &)> &fail)
{
	static const FalloutHeroModel ExpectedModel = player.falloutHeroModel;
	static bool thrown = false;
	static bool worst = false;
	const LookCase *advanced = FindLook(looks, 'a');
	const LookCase *combat = FindLook(looks, 'c');
	if (advanced == nullptr || combat == nullptr) {
		if (after == 0)
			fail("no advanced power or combat armor");
		return;
	}
	const auto expect = [&](const char *what, char wanted) {
		Player &hero = *MyPlayer;
		const char look = FalloutArmorChar(hero, 'l', false);
		const bool fresh = !FalloutLookSpritesStale(hero) && hero.AnimInfo.sprites.has_value();
		LogInfo("AUTOTEST armor {} chest='{}' look={} expected={} sprites_fresh={}", what,
		    hero.InvBody[INVLOC_CHEST].isEmpty() ? "none" : static_cast<const char *>(hero.InvBody[INVLOC_CHEST]._iName), look, wanted, fresh);
		if (look != TestModelLook(wanted) || !fresh || hero.falloutHeroModel != ExpectedModel)
			fail(std::string(what) + ": wrong look");
	};
	switch (after) {
	case 0:
		Equip(player, INVLOC_CHEST, advanced->index);
		Equip(player, INVLOC_HAND_LEFT, weapons.back().index);
		player.InvBody[INVLOC_HAND_RIGHT].clear();
		CalcPlrInv(player, true);
		break;
	case 4:
		expect("before saving", 'a');
		SaveGame();
		gamemenu_load_game(true);
		break;
	case 10:
		memset(dLight, 0, sizeof(dLight));
		expect("reloaded", 'a');
		break;
	case 12:
		Shot("armor_reloaded", tick);
		break;
	case 14:
		player.InvBody[INVLOC_CHEST].clear();
		CalcPlrInv(player, true);
		expect("taken off", 'l');
		break;
	case 16:
		Equip(player, INVLOC_CHEST, advanced->index);
		player._pBaseStr = 10; // Advanced Power Armor needs 100.
		CalcPlrInv(player, true);
		expect("too weak", 'l');
		break;
	case 18:
		player._pBaseStr = 250;
		CalcPlrInv(player, true);
		expect("strong again", 'a');
		break;
	case 20:
		RemoveEquipment(player, INVLOC_CHEST, true); // What DamageArmor does when the durability runs out.
		CalcPlrInv(player, true);
		expect("broken", 'l');
		// The throw in Advanced Power Armor with bare hands: its frame 9 (wanfm) was cut most before the frames grew.
		Equip(player, INVLOC_CHEST, advanced->index);
		player.InvBody[INVLOC_HAND_LEFT].clear();
		player.InvBody[INVLOC_HAND_RIGHT].clear();
		CalcPlrInv(player, true);
		break;
	case 22: {
		expect("advanced again", 'a');
		thrown = false;
		worst = false;
		for (size_t i = 0; i < AllItemsList.size(); i++) {
			if (AllItemsList[i].iSpell != SpellID::Fireball || IsNoneOf(AllItemsList[i].iMiscId, IMISC_SCROLL, IMISC_SCROLLT))
				continue;
			Item grenade;
			InitializeItem(grenade, static_cast<_item_indexes>(i));
			GenerateNewSeed(grenade);
			grenade._iIdentified = true;
			grenade._iStatFlag = true;
			AutoPlaceItemInInventory(player, grenade);
			break;
		}
		player._pRSpell = SpellID::Fireball;
		player._pRSplType = SpellType::Scroll;
		cursPosition = home + aim * 3;
		pcursmonst = -1;
		PlayerUnderCursor = nullptr;
		CheckPlrSpell(true);
		break;
	}
	case 44:
		if (!thrown || !worst)
			fail("no grenade throw");
		break;
	case 46: {
		// Shields are removed from the Fallout mod: verify none drop, then ready combat armor for the death checks.
		for (const ItemData &data : AllItemsList) {
			if (data.itype == ItemType::Shield && data.dropRate > 0) {
				fail("droppable shield found: " + data.iName);
				break;
			}
		}
		Equip(player, INVLOC_CHEST, combat->index);
		player.InvBody[INVLOC_HAND_RIGHT].clear();
		Equip(player, INVLOC_HAND_LEFT, IDI_ROGUE);
		CalcPlrInv(player, true);
		break;
	}
	case 48:
		break;
	case 52:
		StartPlayerKill(player, DeathReason::Unknown); // Keeps the equipment.
		expect("dying, armor kept", 'c');
		{
			const SfxID death = FalloutHeroSound(player, SfxID::WarriorDeath);
			LogInfo("AUTOTEST armor voice death female={} sound={} playing={}", player.falloutHeroModel == FalloutHeroModel::Female, static_cast<int>(death), effect_is_playing(death));
			if ((gbSndInited && !effect_is_playing(death)) || (player.falloutHeroModel == FalloutHeroModel::Female && death == SfxID::WarriorDeath))
				fail("death sound model or playback");
		}
		break;
	case 72:
		Shot("armor_death_kept", tick);
		break;
	case 74:
		ApplyResurrect(player);
		expect("resurrected in armor", 'c');
		break;
	case 78:
		StartPlayerKill(player, DeathReason::MonsterOrTrap); // Drops the equipment around the body.
		expect("dying, armor dropped", 'l');
		if (!player.InvBody[INVLOC_CHEST].isEmpty())
			fail("the armor did not drop");
		break;
	case 98:
		Shot("armor_death_dropped", tick);
		break;
	case 100:
		ApplyResurrect(player);
		expect("resurrected without armor", 'l');
		// Then an armored death with a rifle (its own gun sprite set) and the save from before it loaded again.
		Equip(player, INVLOC_CHEST, combat->index);
		Equip(player, INVLOC_HAND_LEFT, weapons[weapons.size() - 2].index);
		player.InvBody[INVLOC_HAND_RIGHT].clear();
		CalcPlrInv(player, true);
		break;
	case 104:
		expect("rifle in armor", 'c');
		SaveGame();
		break;
	case 106:
		StartPlayerKill(player, DeathReason::MonsterOrTrap);
		expect("rifle death, armor dropped", 'l');
		break;
	case 126:
		Shot("armor_death_rifle", tick);
		gamemenu_load_game(true);
		break;
	case 132:
		memset(dLight, 0, sizeof(dLight));
		expect("reloaded after the death", 'c');
		if (MyPlayer->_pmode == PM_DEATH)
			fail("still dead after loading");
		break;
	case 134:
		Shot("armor_reloaded_after_death", tick);
		break;
	default:
		break;
	}
	if (after > 22 && after < 44 && player._pmode == PM_SPELL && player.getGraphic() == player_graphic::Fire) {
		const int frame = player.AnimInfo.currentFrame;
		if (!worst && frame >= 9) {
			worst = true;
			LogInfo("AUTOTEST armor throw worst frame look={} frame={}", FalloutArmorChar(player, 'l', false), frame);
			Shot("armor_throw_frame9", tick);
		} else if (!thrown && frame + 1 >= player._pSFNum) {
			thrown = true;
			LogInfo("AUTOTEST armor throw look={} frame={}", FalloutArmorChar(player, 'l', false), frame);
			Shot("armor_throw", tick);
		}
	}
}

} // namespace

void FalloutAutotestArmor(Player &player, int tick)
{
	static std::vector<LookCase> looks;
	static std::vector<WeaponCase> weapons;
	static int failures = 0;
	static Displacement aim;
	static Point home;
	static std::vector<uint32_t> fingerprints;
	static bool captured = false;
	constexpr int Step = 24;  // Ticks per weapon: equip, attack, screenshot.
	const auto fail = [&](const std::string &what) {
		LogInfo("AUTOTEST FAIL armor: {}", what);
		failures++;
	};
	static const bool LoadOnly = std::string_view(std::getenv("FALLOUT_AUTOTEST_ARMOR")) == "load";
	if (LoadOnly) {
		// FALLOUT_AUTOTEST_ARMOR=load: the hero of the second save slot (single_1.sv), e.g. one saved before the looks existed.
		if (tick == 16) {
			// A hero saved outside a game (no "game" in the archive) is read into this game, as a new game would start with him.
			const Point tile = player.position.tile;
			const uint8_t level = player.plrlevel;
			const bool setLevel = player.plrIsOnSetLevel;
			const uint32_t own = gSaveNumber;
			gSaveNumber = 1; // LoadHeroItems reads the slot of gSaveNumber.
			pfile_read_player_from_save(1, player);
			gSaveNumber = own;
			player.position.tile = player.position.future = player.position.old = tile;
			player.plrlevel = level;
			player.plrIsOnSetLevel = setLevel;
			ResetPlayerGFX(player);
			SetPlrAnims(player);
			CalcPlrInv(player, true);
			StartStand(player, player._pdir);
			LogInfo("AUTOTEST armor old hero read, the save holds a game: {}", gbValidSaveFile);
		}
		if (tick == 40) {
			Player &hero = *MyPlayer;
			memset(dLight, 0, sizeof(dLight));
			const Item &chest = hero.InvBody[INVLOC_CHEST];
			const char look = FalloutArmorChar(hero, 'l', false);
			const bool fresh = !FalloutLookSpritesStale(hero) && hero.AnimInfo.sprites.has_value();
			char expected = TestModelLook(Jumpsuit);
			if (!chest.isEmpty() && hero.CanUseItem(chest)) {
				for (const ArmorLook &row : ArmorLooks()) {
					if (row.cursor == chest._iCurs)
						expected = hero.falloutHeroModel == FalloutHeroModel::Female ? row.femaleLook : row.look;
				}
			}
			LogInfo("AUTOTEST armor loaded save '{}' level={} chest='{}' curs={} look={} expected={} sprites_fresh={}", hero._pName, hero.getCharacterLevel(),
			    chest.isEmpty() ? "none" : static_cast<const char *>(chest._iName), chest.isEmpty() ? -1 : static_cast<int>(chest._iCurs), look, expected, fresh);
			if (look != expected || !fresh)
				fail("the loaded hero's look");
		}
		if (tick == 44)
			Shot("armor_old_save", tick);
		if (tick == 48) {
			LogInfo(failures == 0 ? "AUTOTEST PASS armor load" : "AUTOTEST FAIL armor load: {} problems", failures);
			diablo_quit(failures == 0 ? 0 : 1);
		}
		return;
	}

	memset(dLight, 0, sizeof(dLight)); // Full light: the shots compare looks, not lighting.
	ClrDiabloMsg(); // Level messages would cover the hero.
	if (player._pmode != PM_DEATH && !player.hasNoLife())
		player._pHitPoints = player._pMaxHP;
	if (tick == 16) {
		const char *requested = std::getenv("FALLOUT_HERO_MODEL");
		const bool female = requested != nullptr && std::string_view(requested) == "female";
		if ((player.falloutHeroModel == FalloutHeroModel::Female) != female)
			fail("created hero has the wrong model");
		for (size_t i = 0; i < ActiveMonsterCount; i++)
			Monsters[ActiveMonsters[i]].mode = MonsterMode::Petrified; // Nobody else hits or blocks the hero.
		player._pMaxHP = player._pHitPoints = player._pMaxHPBase = player._pHPBase = Fixed26_6::fromInt(2000);
		player._pBaseStr = player._pStrength = 250; // Every armor and weapon usable: CanUseItem.
		player._pBaseDex = player._pDexterity = 250;
		looks = LookCases();
		weapons = WeaponCases();
		home = player.position.tile;
		int best = -1;
		for (const Displacement d : { Displacement { 1, 0 }, Displacement { 0, 1 }, Displacement { -1, 0 }, Displacement { 0, -1 }, Displacement { 1, 1 }, Displacement { -1, -1 }, Displacement { 1, -1 }, Displacement { -1, 1 } }) {
			int free = 0;
			while (free < 4 && PosOkPlayer(player, player.position.tile + d * (free + 1)))
				free++;
			if (free > best) {
				best = free;
				aim = d;
			}
		}
		LogInfo("AUTOTEST armor looks={} weapons={} table_rows={} aim=({},{}) free={}", looks.size(), weapons.size(), ArmorLooks().size(), aim.deltaX, aim.deltaY, best);
		if (looks.size() != 8 || weapons.size() != 8 || best < 2)
			fail("not every look or weapon set found, or no room to walk");
		// Every file the jumpsuit has, each look has too.
		int files = 0;
		int missing = 0;
		for (const char weapon : std::string_view("nusdbmhatrg")) {
			for (const std::string_view anim : { "as", "st", "aw", "wl", "at", "ht", "bl", "lm", "fm", "qm", "dt" }) {
				if (!Exists(SpriteFile(Jumpsuit, weapon, anim)))
					continue;
				for (const LookCase &look : looks) {
					files++;
					if (!Exists(SpriteFile(look.look, weapon, anim))) {
						missing++;
						LogInfo("AUTOTEST armor missing {}", SpriteFile(look.look, weapon, anim));
					}
				}
			}
		}
		LogInfo("AUTOTEST armor files={} missing={}", files, missing);
		if (missing != 0)
			fail("sprite files missing");
		// Hold the same weapon throughout, including swaps within one model.
		player.InvBody[INVLOC_HAND_RIGHT].clear();
		Equip(player, INVLOC_HAND_LEFT, IDI_ROGUE);
		std::vector<uint32_t> bodies;
		std::vector<uint32_t> portraits;
		for (size_t i = 0; i < AllItemsList.size(); ++i) {
			const ItemData &item = AllItemsList[i];
			if (item.iLoc != ILOC_ARMOR || item.dropRate == 0)
				continue;
			Equip(player, INVLOC_CHEST, static_cast<int>(i));
			CalcPlrInv(player, true);
			const auto body = Fingerprint(player.AnimationData[static_cast<size_t>(player_graphic::Stand)], Direction::South);
			const auto portrait = SpriteFingerprint(GetPlayerPortraitSprite(player));
			LogInfo("AUTOTEST armor variant '{}' body={} portrait={}", item.iName, body, portrait);
			if (body == 0 || FalloutLookSpritesStale(player) || LookOf(player) == TestModelLook(Jumpsuit)
			    || std::find(bodies.begin(), bodies.end(), body) != bodies.end()
			    || std::find(portraits.begin(), portraits.end(), portrait) != portraits.end())
				fail("missing or duplicate armor variant: " + item.iName);
			bodies.push_back(body);
			portraits.push_back(portrait);
		}
		fingerprints.assign(looks.size(), 0);
	}
	if (tick < 18)
		return;

	const int perLook = Step * static_cast<int>(weapons.size()) + 3 * Step; // The weapons, a walk there and back, a hit.
	const int at = tick - 18;
	const size_t lookIndex = static_cast<size_t>(at / perLook);
	const int inLook = at % perLook;

	if (lookIndex >= looks.size()) {
		AutotestArmorChanges(player, at - perLook * static_cast<int>(looks.size()), tick, looks, weapons, home, aim, fail);
		if (at - perLook * static_cast<int>(looks.size()) == ChangesEnd) {
			const FalloutHeroModel expectedModel = player.falloutHeroModel;
			SaveGame();
			pfile_read_player_from_save(gSaveNumber, player);
			if (player.falloutHeroModel != expectedModel)
				fail("hero-only load lost model");
			FalloutAutotestRemoveSaveMember(gSaveNumber, "falloutHeroModel");
			pfile_read_player_from_save(gSaveNumber, player);
			if (player.falloutHeroModel != FalloutHeroModel::Male)
				fail("legacy hero did not default to male");
			LogInfo("AUTOTEST armor model hero-only and legacy default checked");
			LogInfo(failures == 0 ? "AUTOTEST PASS armor models" : "AUTOTEST FAIL armor models");
			diablo_quit(failures == 0 ? 0 : 1);
		}
		return;
	}

	const LookCase &look = looks[lookIndex];
	const std::string prefix = std::string("armor_") + look.look + "_";
	if (inLook == 0) {
		// Armor change while standing: the new look must be loaded at once (no frame of the old one, no frame of nothing).
		player.InvBody[INVLOC_HAND_RIGHT].clear();
		Equip(player, INVLOC_HAND_LEFT, IDI_ROGUE);
		Equip(player, INVLOC_CHEST, look.index);
		CalcPlrInv(player, true);
		const char now = FalloutArmorChar(player, 'l', false);
		const auto &stand = player.AnimationData[static_cast<size_t>(player_graphic::Stand)];
		const bool drawn = player.AnimInfo.sprites.has_value() && stand.sprites.has_value() && player.AnimInfo.sprites->numSprites() == stand.spritesForDirection(player._pdir).numSprites();
		fingerprints[lookIndex] = Fingerprint(stand, Direction::South);
		int sameAs = -1;
		for (size_t i = 0; i < lookIndex; i++) {
			if (fingerprints[i] == fingerprints[lookIndex])
				sameAs = static_cast<int>(i);
		}
		LogInfo("AUTOTEST armor look {} '{}' gfx={:#x} letter={} stale={} drawn={} file={} same_as={}", look.look, look.name, player._pgfxnum, now,
		    FalloutLookSpritesStale(player), drawn, SpriteFile(look.look, 'b', "as"), sameAs);
		if (now != TestModelLook(look.look) || FalloutLookSpritesStale(player) || !drawn || fingerprints[lookIndex] == 0 || sameAs >= 0)
			fail(std::string("look ") + look.look + " not loaded at once or the same as another");
	}
	const int weaponIndex = inLook / Step;
	const int inStep = inLook % Step;
	if (weaponIndex < static_cast<int>(weapons.size())) {
		const WeaponCase &weapon = weapons[static_cast<size_t>(weaponIndex)];
		if (inStep == 1) {
			if (player.position.tile != home)
				fail("the hero is not home");
			Equip(player, INVLOC_HAND_LEFT, weapon.index);
			player.InvBody[INVLOC_HAND_RIGHT].clear();
			CalcPlrInv(player, true);
			captured = false;
			const char weaponChar = FalloutWeaponChar(player, static_cast<PlayerWeaponGraphic>(player._pgfxnum & 0xF), false);
			for (const player_graphic graphic : { player_graphic::Stand, player_graphic::Walk, player_graphic::Attack, player_graphic::Hit })
				LoadPlrGFX(player, graphic);
			bool loaded = !FalloutLookSpritesStale(player);
			for (const player_graphic graphic : { player_graphic::Stand, player_graphic::Walk, player_graphic::Attack, player_graphic::Hit })
				loaded = loaded && player.AnimationData[static_cast<size_t>(graphic)].sprites.has_value();
			const std::string file = SpriteFile(look.look, weaponChar, "at");
			const bool exists = Exists(file);
			LogInfo("AUTOTEST armor look {} weapon {} '{}' file={} exists={} loaded={}", look.look, weapon.name, weapon.index < 0 ? "bare hands" : static_cast<const char *>(player.InvBody[INVLOC_HAND_LEFT]._iName), file, exists, loaded);
			if (!exists || !loaded)
				fail(std::string("look ") + look.look + " weapon " + weapon.name);
			if (IsAnyOf(weaponChar, 'b', 'g')) {
				// The party portrait (pistol: Diablo's bow; big gun: the widest stand): head inside, upper body centered.
				const ClxSprite portrait = GetPlayerPortraitSprite(player);
				const PortraitFit fit = FitPortrait(player, portrait);
				LogInfo("AUTOTEST armor portrait look {} weapon {} pos=({},{}) top={} shown={}/{} left_out={} right_out={}", look.look, weaponChar,
				    fit.pos.x, fit.pos.y, fit.top, fit.shown, fit.total, fit.leftOut, fit.rightOut);
				if (fit.total == 0 || fit.top != 2 || fit.leftOut + fit.rightOut > fit.total / 2 || std::abs(fit.leftOut - fit.rightOut) > fit.total / 4)
					fail(std::string("look ") + look.look + ": portrait not framed");
			}
		}
		if (inStep == 2)
			NetSendCmdLoc(MyPlayerId, true, weapon.ranged ? CMD_RATTACKXY : CMD_SATTACKXY, player.position.tile + aim * (weapon.ranged ? 4 : 1));
		if (!captured && inStep > 2 && IsAnyOf(player._pmode, PM_ATTACK, PM_RATTACK) && player.AnimInfo.currentFrame + 1 >= player._pAFNum) {
			captured = true;
			Shot(prefix + weapon.name, tick);
		}
		if (inStep == Step - 1 && !captured)
			fail(std::string("look ") + look.look + " weapon " + weapon.name + ": no attack");
		return;
	}
	const int rest = inLook - Step * static_cast<int>(weapons.size());
	if (rest == 0) {
		Equip(player, INVLOC_HAND_LEFT, IDI_ROGUE);
		CalcPlrInv(player, true);
		NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, home + aim);
	}
	if (rest == 4)
		Shot(prefix + "walk", tick);
	if (rest == Step) {
		if (player.position.tile != home + aim)
			fail(std::string("look ") + look.look + ": the walk did not arrive");
		NetSendCmdLoc(MyPlayerId, true, CMD_WALKXY, home);
	}
	if (rest == 2 * Step) {
		if (player.position.tile != home)
			fail(std::string("look ") + look.look + ": the walk back did not arrive");
		StartPlrHit(player, Fixed26_6::fromInt(1), true);
		const SfxID hit = FalloutHeroSound(player, SfxID::Warrior69);
		const bool playing = effect_is_playing(hit) || effect_is_playing(FalloutHeroSound(player, SfxID::Warrior69b));
		LogInfo("AUTOTEST armor voice hit female={} sound={} playing={}", player.falloutHeroModel == FalloutHeroModel::Female, static_cast<int>(hit), playing);
		if ((gbSndInited && !playing) || (player.falloutHeroModel == FalloutHeroModel::Female && hit == SfxID::Warrior69))
			fail("hit sound model or playback");
	}
	if (rest == 2 * Step + 3) {
		LogInfo("AUTOTEST armor look {} hit mode={} frame={}", look.look, static_cast<int>(player._pmode), player.AnimInfo.currentFrame);
		if (player._pmode != PM_GOTHIT)
			fail(std::string("look ") + look.look + ": no hit");
		Shot(prefix + "hit", tick);
	}
}

} // namespace devilution
