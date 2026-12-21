/**
 * @file fallout_ground.cpp
 *
 * Fallout 2 mod: pictures of items on the ground (see fallout_ground.hpp).
 */
#include "fallout_ground.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <numeric>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "appfat.h"
#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "engine/load_cel.hpp"
#include "engine/rectangle.hpp"
#include "engine/render/scrollrt.h"
#include "fallout_gear.hpp"
#include "fallout_mod.hpp"
#include "fallout_trap_art.hpp"
#include "items.h"
#include "lighting.h"
#include "levels/gendung.h"
#include "options.h"
#include "utils/str_cat.hpp"

namespace devilution {

namespace {

std::unordered_map<std::string_view, OwnedClxSpriteList> GroundSprites;

/** File per inventory picture (ICURS value), empty without the mod. */
std::vector<std::string> Pictures;

/** Per level type, the light level for items at each light level of a tile. */
std::vector<std::array<uint8_t, LightsMax + 1>> ItemLights;

bool DiabloDropTest()
{
	const char *ground = std::getenv("FALLOUT_AUTOTEST_GROUND");
	return FalloutAutotestActive() && ground != nullptr && std::string_view(ground) == "diablo";
}

} // namespace

void FalloutLoadGroundData()
{
	FalloutLoadTrapArt();
	GroundSprites.clear();
	Pictures.clear();
	ItemLights.clear();
	if (!FalloutGearActive() || DiabloDropTest())
		return;
	// Without these files the mod's items have no picture on the ground: the mod folder is older than the engine.
	const auto load = [](std::string_view filename) {
		auto file = DataFile::load(filename);
		if (!file)
			app_fatal(StrCat("The Fallout mod folder is older than the game (", filename, " is missing).\nRun ./play.sh or python3 tools/fallout/convert.py to convert it again."));
		return std::move(*file);
	};
	constexpr std::string_view Filename = "txtdata\\fallout\\ground.tsv";
	DataFile dataFile = load(Filename);
	dataFile.skipHeaderOrDie(Filename);
	for (DataFileRecord record : dataFile) {
		RecordReader reader { record, Filename };
		uint8_t cursor;
		std::string picture;
		reader.readInt("cursor", cursor);
		reader.readString("picture", picture);
		if (Pictures.size() <= cursor)
			Pictures.resize(cursor + 1);
		Pictures[cursor] = std::move(picture);
	}
	constexpr std::string_view LightFile = "txtdata\\fallout\\groundlight.tsv";
	DataFile lightFile = load(LightFile);
	lightFile.skipHeaderOrDie(LightFile);
	for (DataFileRecord record : lightFile) {
		RecordReader reader { record, LightFile };
		uint8_t type;
		uint8_t light;
		uint8_t item;
		reader.readInt("type", type);
		reader.readInt("light", light);
		reader.readInt("item", item);
		while (ItemLights.size() <= type) {
			ItemLights.emplace_back();
			std::iota(ItemLights.back().begin(), ItemLights.back().end(), uint8_t { 0 });
		}
		if (light <= LightsMax)
			ItemLights[type][light] = std::min<uint8_t>(item, LightsMax);
	}
}

bool FalloutAllDropTypes()
{
	return FalloutGearActive() && DiabloDropTest();
}

std::string_view FalloutGroundPicture(int cursorGraphic)
{
	if (!FalloutGearActive() || cursorGraphic < 0 || static_cast<size_t>(cursorGraphic) >= Pictures.size())
		return {};
	return Pictures[cursorGraphic];
}

OptionalClxSpriteList FalloutGroundSprites(int cursorGraphic)
{
	const std::string_view picture = FalloutGroundPicture(cursorGraphic);
	if (picture.empty())
		return std::nullopt;
	auto it = GroundSprites.find(picture);
	if (it == GroundSprites.end())
		it = GroundSprites.emplace(picture, LoadCel(StrCat("items\\ground\\", picture).c_str(), ItemAnimWidth)).first;
	return ClxSpriteList { it->second };
}

void FalloutFreeGroundSprites()
{
	GroundSprites.clear();
}

int FalloutGroundLight(int lightTableIndex)
{
	// The mod's floors darken more slowly than the shared colors of sprites, and each is brighter or darker than the items (ground.py, light_rows).
	const size_t type = static_cast<size_t>(leveltype);
	if (type >= ItemLights.size() || lightTableIndex < 0 || lightTableIndex > LightsMax)
		return lightTableIndex;
	return ItemLights[type][lightTableIndex];
}

int FalloutItemNear(Point tile, Point mouse)
{
	// Pixels from the lower corner of the tile: the tile's diamond (the engine's tile test) and a little above it, where Diablo's
	// upright drop pictures were and the flat ones are not.
	constexpr Rectangle Reach { { -10, -34 }, { 20, 12 } };
	const int zoom = *GetOptions().Graphics.zoom ? 2 : 1;
	int found = -1;
	for (int dx = 0; dx <= 2; dx++) {
		for (int dy = 0; dy <= 2; dy++) {
			const Point position = tile + Displacement { dx, dy };
			if (!InDungeonBounds(position) || dItem[position.x][position.y] <= 0)
				continue;
			const int id = dItem[position.x][position.y] - 1;
			if (Items[id].selectionRegion == SelectionRegion::None || FalloutGroundPicture(Items[id]._iCurs).empty())
				continue;
			const Point corner = GetScreenPosition(position) + Displacement { TILE_WIDTH / 2, 0 } + Displacement { Reach.position.x, Reach.position.y };
			if (!Rectangle { { corner.x * zoom, corner.y * zoom }, { Reach.size.width * zoom, Reach.size.height * zoom } }.contains(mouse))
				continue;
			// The one in front: drawn last, as the engine draws tiles by x + y.
			if (found < 0 || position.x + position.y > Items[found].position.x + Items[found].position.y)
				found = id;
		}
	}
	return found;
}

} // namespace devilution
