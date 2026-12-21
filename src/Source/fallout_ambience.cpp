/** Sparse environmental sounds. Never use the quest stream or the gameplay RNG. */
#include "fallout_ambience.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "data/file.hpp"
#include "data/record_reader.hpp"
#include "diablo.h"
#include "effects.h"
#include "engine/sound.h"
#include "engine/sound_position.hpp"
#include "fallout_mod.hpp"
#include "levels/dun_tile_data.hpp"
#include "minitext.h"
#include "options.h"
#include "player.h"
#include "utils/log.hpp"
#include "utils/timer.hpp"

namespace devilution {
namespace {

struct Playlist {
	std::vector<std::string> paths;
	size_t next = 0;
};

struct TownSource {
	Point position;
	int radius;
	std::string path;
};

struct Ambience {
	std::vector<TownSource> town;
	std::string lastLocal;
	bool outdoorNext = false;
	Playlist environment;
	Playlist radio;
	std::unique_ptr<TSnd> sound;
	uint32_t lastTick = 0;
	int quietMs = 0;
	int radioMs = 0;
	int floor = -1; // 0 is town.
	bool speech = false;
};

Ambience Room;

std::minstd_rand &Generator()
{
	static std::minstd_rand Rand(GetMillisecondsSinceStartup());
	return Rand;
}

int Between(int low, int high)
{
	return std::uniform_int_distribution<int>(low, high)(Generator());
}

void LoadTownSources()
{
	constexpr std::string_view Filename = "txtdata\\fallout\\townsounds.tsv";
	auto data = DataFile::load(Filename);
	if (!data)
		return;
	data->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *data) {
		RecordReader reader { record, Filename };
		TownSource source;
		reader.readInt("x", source.position.x);
		reader.readInt("y", source.position.y);
		reader.readInt("radius", source.radius);
		reader.readString("path", source.path);
		Room.town.push_back(std::move(source));
	}
}

// Weighted reservoir sampling favors nearby activity without allocating a list.
// A single isolated source skips a turn before it can repeat.
const TownSource *NearbySource(Point listener)
{
	const TownSource *selected = nullptr;
	int total = 0;
	for (const auto &source : Room.town) {
		const int distance = listener.ApproxDistance(source.position);
		if (distance > source.radius || source.path == Room.lastLocal)
			continue;
		const int weight = source.radius - distance + 1;
		total += weight;
		if (Between(1, total) <= weight)
			selected = &source;
	}
	return selected;
}

void Enter(uint32_t now)
{
	Room = {};
	Room.floor = currlevel;
	Room.lastTick = now;
	if (currlevel == 0)
		LoadTownSources();
	Room.quietMs = Between(5000, 10000);
	Room.radioMs = Between(45000, 80000);
	constexpr std::string_view Filename = "txtdata\\fallout\\ambience.tsv";
	auto data = DataFile::load(Filename);
	if (!data)
		return; // Older mod folder.
	data->skipHeaderOrDie(Filename);
	for (DataFileRecord record : *data) {
		RecordReader reader { record, Filename };
		int first, last, radio;
		std::string path;
		reader.readInt("first", first);
		reader.readInt("last", last);
		reader.readInt("radio", radio);
		reader.readString("path", path);
		if (first <= currlevel && currlevel <= last)
			(radio != 0 ? Room.radio : Room.environment).paths.push_back(std::move(path));
	}
}

void PlaySample(const std::string &path, int volume, int pan)
{
	auto sample = SoundFileLoadWithStatus(path.c_str());
	if (!sample) {
		LogError("Fallout ambience: {}", sample.error());
		return;
	}
	Room.sound = std::move(*sample);
	snd_play_snd(Room.sound.get(), volume, pan, *GetOptions().Audio.soundVolume);
	LogVerbose("Fallout ambience floor={} path={} pan={}", Room.floor, path, pan);
}

void Play(Playlist &list, bool radio)
{
	if (list.next == 0 || list.next == list.paths.size()) {
		// Only a completed cycle has a previous sound.
		const auto previous = list.next == 0 ? std::string {} : list.paths.back();
		std::shuffle(list.paths.begin(), list.paths.end(), Generator());
		if (list.paths.size() > 1 && list.paths.front() == previous)
			std::swap(list.paths.front(), list.paths.back());
		list.next = 0;
	}
	const auto &path = list.paths[list.next++];
	PlaySample(path, 0, radio ? Between(-250, 250) : Between(-1250, 1250));
}

bool InMine()
{
	return Room.floor >= 9 && Room.floor <= 12;
}

void Update(uint32_t now, bool speech)
{
	if (currlevel > 16 || setlevel || !gbSoundOn || !gbSndInited || !IsFalloutModActive()) {
		if (Room.floor != -1)
			FalloutAmbienceReset();
		return;
	}
	if (Room.floor != currlevel)
		Enter(now);
	// A paused game or long loading frame must not bring a transmission forward.
	const int elapsed = static_cast<int>(std::min<uint32_t>(now - Room.lastTick, 250));
	Room.lastTick = now;
	Room.speech = speech || qtextflag || sfxdelay > 0;
	if (Room.speech) {
		FalloutAmbienceHush();
		return;
	}
	Room.radioMs = std::max(0, Room.radioMs - elapsed);
	if (Room.sound != nullptr && Room.sound->isPlaying())
		return;
	Room.sound.reset();
	Room.quietMs = std::max(0, Room.quietMs - elapsed);
	if (Room.quietMs != 0 || Room.environment.paths.empty())
		return;
	const bool radio = Room.radioMs == 0 && !Room.radio.paths.empty();
	if (Room.floor == 0) {
		const TownSource *source = !Room.outdoorNext && MyPlayer != nullptr ? NearbySource(MyPlayer->position.tile) : nullptr;
		int volume, pan;
		if (source != nullptr && CalculateSoundPosition(source->position, &volume, &pan)) {
			PlaySample(source->path, volume, pan);
			Room.lastLocal = source->path;
			Room.outdoorNext = true;
		} else {
			if (!Room.outdoorNext)
				Room.lastLocal.clear();
			Room.outdoorNext = false;
			Play(Room.environment, false);
		}
		Room.quietMs = Between(5000, 11000);
		return;
	}
	Play(radio ? Room.radio : Room.environment, radio);
	Room.quietMs = InMine() ? Between(8000, 17000) : Between(11000, 23000);
	if (radio)
		Room.radioMs = Between(110000, 190000);
}

} // namespace

void FalloutAmbienceTick(bool speech)
{
	Update(GetMillisecondsSinceStartup(), speech);
}

void FalloutAmbienceHush()
{
	Room.sound.reset();
	Room.quietMs = std::max(Room.quietMs, 5000);
}

void FalloutAmbienceReset()
{
	Room = {};
}

void FalloutAmbienceTestTick(int tick)
{
	if (tick < 16)
		return;
	const bool enabled = currlevel <= 16 && !setlevel && gbSoundOn && IsFalloutModActive();
	bool ok = (Room.floor != -1) == enabled;
	if (enabled) {
		// Start only after the actual stream finishes. Use simulated elapsed time
		// for the quiet intervals, but start and stop real mixer samples.
		if (Room.speech && tick < 600)
			return;
		if (Room.speech) {
			LogInfo("AUTOTEST FAIL ambience: speech still active");
			diablo_quit(1);
		}
		FalloutAmbienceReset();
		Update(GetMillisecondsSinceStartup(), false);
		ok = ok && Room.quietMs >= 5000 && Room.quietMs <= 10000 && Room.radioMs >= 45000 && Room.radioMs <= 80000;
		ok = ok && !Room.environment.paths.empty() && (Room.radio.paths.empty() == (currlevel < 13));
		if (currlevel == 0) {
			for (const auto &source : Room.town) {
				ok = ok && NearbySource(source.position) != nullptr;
				PlaySample(source.path, 0, 0);
				ok = ok && Room.sound != nullptr && Room.sound->isPlaying();
				Update(Room.lastTick, true);
				ok = ok && Room.sound == nullptr;
			}
			ok = ok && NearbySource({ 0, 0 }) == nullptr;
			if (!Room.town.empty()) {
				const Point saved = MyPlayer->position.tile;
				MyPlayer->position.tile = Room.town.front().position;
				Room.quietMs = 0;
				Update(Room.lastTick, false);
				ok = ok && Room.outdoorNext && !Room.lastLocal.empty() && Room.sound != nullptr;
				Update(Room.lastTick, true);
				MyPlayer->position.tile = saved;
			}
		}
		for (auto *list : { &Room.environment, &Room.radio }) {
			for (size_t i = 0; i < list->paths.size(); ++i) {
				Room.outdoorNext = currlevel == 0;
				Room.radioMs = list == &Room.radio ? 0 : 60000;
				for (int step = 0; step < 92 && Room.quietMs > 250 && Room.sound == nullptr; ++step)
					Update(Room.lastTick + 250, false);
				ok = ok && Room.sound == nullptr;
				Update(Room.lastTick + 250, false);
				ok = ok && Room.sound != nullptr && Room.sound->isPlaying() && list->next == i + 1
				    && Room.quietMs >= (currlevel == 0 ? 5000 : InMine() ? 8000 : 11000)
				    && Room.quietMs <= (currlevel == 0 ? 11000 : InMine() ? 17000 : 23000);
				if (list == &Room.radio)
					ok = ok && Room.radioMs >= 110000 && Room.radioMs <= 190000;
				Update(Room.lastTick, true);
				ok = ok && Room.sound == nullptr && Room.quietMs >= 5000;
			}
		}
	}
	LogInfo("AUTOTEST {} ambience floor={} environment={} radio={} local={}", ok ? "PASS" : "FAIL", currlevel, Room.environment.paths.size(), Room.radio.paths.size(), Room.town.size());
	diablo_quit(ok ? 0 : 1);
}

} // namespace devilution
