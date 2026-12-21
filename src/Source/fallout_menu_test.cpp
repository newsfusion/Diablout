// Menu test (FALLOUT_MENU_TEST=1): drives the front end with key presses as a player would (main menu, settings, new
// hero, difficulty), then in game the game menu with its sliders, saving and a level up (button and character panel),
// back to the main menu, the hero list and the load dialog. Each screen is written as menu_<name>.png to the config
// folder. Works with and without the mod, so both runs can be compared.
#include "fallout_menu.hpp"

#include <cstdlib>
#include <string>
#include <string_view>

#ifdef USE_SDL3
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_iostream.h>
#else
#include <SDL.h>

#include "utils/sdl_compat.h"
#endif

#include "DiabloUI/diabloui.h"
#include "control/control.hpp"
#include "diablo.h"
#include "effects.h"
#include "engine/assets.hpp"
#include "engine/backbuffer_state.hpp"
#include "engine/dx.h"
#include "engine/palette.h"
#include "engine/render/scrollrt.h"
#include "fallout_mod.hpp"
#include "gamemenu.h"
#include "gmenu.h"
#include "player.h"
#include "utils/log.hpp"
#include "utils/paths.h"
#include "utils/str_cat.hpp"
#include "utils/surface_to_png.hpp"

namespace devilution {
namespace {

enum class Act : uint8_t {
	Shot,
	Key,
	Text,
	Click, // A left click at (key >> 16, key & 0xffff): the mouse selects a list entry.
	Quit,  // End of the toggle tour.
};

struct Step {
	int wait; // Frames after the previous step.
	Act act;
	SDL_Keycode key;
	const char *name;
};

// Before the first game: main menu, settings, a new hero. After it: the hero list and the load dialog.
constexpr Step FrontSteps[] = {
	{ 90, Act::Shot, 0, "main" },
	{ 5, Act::Key, SDLK_DOWN, "down" },
	{ 5, Act::Key, SDLK_DOWN, "down" },
	{ 20, Act::Shot, 0, "main_settings" },
	{ 5, Act::Key, SDLK_RETURN, "select" },
	{ 60, Act::Key, SDLK_DOWN, "down" },
	{ 5, Act::Key, SDLK_DOWN, "down" },
	{ 5, Act::Key, SDLK_DOWN, "down" },
	{ 5, Act::Key, SDLK_DOWN, "down" },
	{ 20, Act::Shot, 0, "settings" },
	{ 5, Act::Key, SDLK_RETURN, "select" }, // Graphics: a long list.
	{ 45, Act::Shot, 0, "settings_list" },
	{ 5, Act::Key, SDLK_PAGEDOWN, "page down" },
	{ 20, Act::Shot, 0, "settings_list_down" },
	{ 5, Act::Key, SDLK_ESCAPE, "back" },
	{ 30, Act::Key, SDLK_DOWN, "down" }, // Audio: the volumes.
	{ 5, Act::Key, SDLK_RETURN, "select" },
	{ 45, Act::Shot, 0, "settings_audio" },
	{ 5, Act::Key, SDLK_ESCAPE, "back" },
	{ 30, Act::Key, SDLK_ESCAPE, "back" },
	{ 60, Act::Key, SDLK_RETURN, "select" },
	{ 60, Act::Shot, 0, "hero_class" },
	{ 5, Act::Key, SDLK_RETURN, "select" },
	{ 30, Act::Text, 0, "Vault" },
	{ 20, Act::Shot, 0, "hero_name" },
	{ 5, Act::Key, SDLK_RETURN, "select" },
	{ 45, Act::Shot, 0, "difficulty" },
	{ 5, Act::Key, SDLK_RETURN, "select" },
	// The first game runs here (FalloutMenuTestTick), then it returns to the hero list.
	{ 90, Act::Shot, 0, "hero_select" },
	{ 5, Act::Click, (740 << 16) | 471, "click" }, // New Hero: the mouse moves the selection.
	{ 20, Act::Shot, 0, "hero_select_mouse" },
	{ 5, Act::Key, SDLK_UP, "up" },
	{ 10, Act::Key, SDLK_RETURN, "select" },
	{ 45, Act::Shot, 0, "load" },
	{ 5, Act::Key, SDLK_RETURN, "select" },
};
constexpr size_t FirstGameStep = 28;

// FALLOUT_MENU_TEST=toggle, started without the mod: Settings > Mods, switch the first mod (the only one: fallout) on,
// look at the menus that follow (they must show the mod's colors at once, not raw palette slots).
constexpr Step ToggleSteps[] = {
	{ 90, Act::Shot, 0, "main" },
	{ 5, Act::Key, SDLK_DOWN, "down" },
	{ 5, Act::Key, SDLK_DOWN, "down" },
	{ 5, Act::Key, SDLK_RETURN, "select" },
	{ 60, Act::Key, SDLK_DOWN, "down" },
	{ 5, Act::Key, SDLK_RETURN, "select" }, // Mods.
	{ 45, Act::Shot, 0, "mods" },
	{ 5, Act::Key, SDLK_RETURN, "select" }, // Switch it.
	{ 45, Act::Shot, 0, "mods_toggled" },
	{ 5, Act::Key, SDLK_ESCAPE, "back" },
	{ 45, Act::Shot, 0, "settings_toggled" },
	{ 5, Act::Key, SDLK_ESCAPE, "back" },
	{ 60, Act::Shot, 0, "main_toggled" },
	{ 5, Act::Quit, 0, "quit" },
};

bool ToggleTour()
{
	static const bool Toggle = std::string_view(std::getenv("FALLOUT_MENU_TEST")) == "toggle";
	return Toggle;
}

size_t NextStep = 0;
int Frames = 0;
int Games = 0;
int GameTicks = 0;
const char *PendingSound = nullptr; // A key whose sound is checked in the next frame.

size_t AssetBytes(std::string_view path)
{
	const AssetRef ref = FindAsset(path);
	return ref.ok() ? ref.size() : 0;
}

void WritePng(const char *name)
{
	const std::string path = StrCat(paths::PrefPath(), "menu_", name, ".png");
	SDL_IOStream *out = SDL_IOFromFile(path.c_str(), "wb");
	if (out == nullptr || !WriteSurfaceToFilePng(GlobalBackBuffer(), out).has_value())
		LogInfo("AUTOTEST FAIL menus could not write {}", path);
	else
		LogInfo("AUTOTEST menus screenshot {}", name);
}

void ShotGame(const char *name)
{
	RedrawEverything();
	DrawAndBlit();
	WritePng(name);
}

void PushClick(int x, int y)
{
	for (const bool down : { true, false }) {
		SDL_Event event {};
#ifdef USE_SDL3
		event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
		event.button.down = down;
		event.button.x = static_cast<float>(x);
		event.button.y = static_cast<float>(y);
#else
		event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
		event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
		event.button.x = x;
		event.button.y = y;
#endif
		event.button.button = SDL_BUTTON_LEFT;
		event.button.clicks = 1;
		SDL_PushEvent(&event);
	}
}

void PushKey(SDL_Keycode key)
{
	SDL_Event event {};
	event.type = SDL_EVENT_KEY_DOWN;
#ifdef USE_SDL3
	event.key.key = key;
	event.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
	event.key.down = true;
#else
	event.key.keysym.sym = key;
	event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
	event.key.state = SDL_PRESSED;
#endif
	SDL_PushEvent(&event);
}

/** Which menu sound plays: Diablo's move and select clicks or the mod's back click. */
std::string PlayingMenuSounds()
{
	std::string playing;
	if (effect_is_playing(SfxID::MenuMove))
		playing += " move";
	if (effect_is_playing(SfxID::MenuSelect))
		playing += " select";
	if (const int back = FalloutMenuSound(FalloutMenuSoundId::Back); back >= 0 && effect_is_playing(static_cast<SfxID>(back)))
		playing += " back";
	if (const int levelUp = FalloutMenuSound(FalloutMenuSoundId::LevelUp); levelUp >= 0 && effect_is_playing(static_cast<SfxID>(levelUp)))
		playing += " levelup";
	return playing.empty() ? " none" : playing;
}

void LogFiles()
{
	for (const int size : { 12, 22, 24, 30, 42, 46 }) {
		const std::string font = StrCat("fonts\\fallout\\menu\\", size, "-00.clx");
		LogInfo("AUTOTEST menus font {} bytes={}", font, AssetBytes(font));
	}
	for (const SfxID id : { SfxID::MenuMove, SfxID::MenuSelect }) {
		const std::string_view path = GetSFXPath(id);
		LogInfo("AUTOTEST menus sound {} {} bytes={}", static_cast<int>(id), path, AssetBytes(path));
	}
	for (const FalloutMenuSoundId id : { FalloutMenuSoundId::Back, FalloutMenuSoundId::LevelUp }) {
		const int row = FalloutMenuSound(id);
		const std::string_view path = row >= 0 ? GetSFXPath(static_cast<SfxID>(row)) : std::string_view("(Diablo's)");
		LogInfo("AUTOTEST menus sound row {} {} bytes={}", row, path, row >= 0 ? AssetBytes(path) : 0);
	}
	LogInfo("AUTOTEST menus mod={} {}", IsFalloutModActive(), FalloutMenuColorsText());
}

} // namespace

bool FalloutMenuTestActive()
{
	static const bool Active = std::getenv("FALLOUT_MENU_TEST") != nullptr;
	return Active;
}

void FalloutMenuTestFrame()
{
	if (!FalloutMenuTestActive())
		return;
	GameTicks = 0;
	if (PendingSound != nullptr) {
		LogInfo("AUTOTEST menus key {} sound{}", PendingSound, PlayingMenuSounds());
		PendingSound = nullptr;
	}
	if (NextStep == 0 && Frames == 0)
		LogFiles();
	const Step *steps = ToggleTour() ? ToggleSteps : FrontSteps;
	const size_t count = ToggleTour() ? std::size(ToggleSteps) : std::size(FrontSteps);
	if (NextStep >= count || (!ToggleTour() && NextStep == FirstGameStep && Games == 0))
		return;
	const Step &step = steps[NextStep];
	if (++Frames < step.wait)
		return;
	Frames = 0;
	NextStep++;
	if (step.act == Act::Shot) {
		if (IsFalloutModActive() && std::string_view(step.name) == "hero_class") {
			const char *model = std::getenv("FALLOUT_HERO_MODEL");
			if (model != nullptr && std::string_view(model) == "female") {
				static bool selected = false;
				if (!selected) {
					selected = true;
					PushKey(SDLK_DOWN);
					NextStep--;
					return;
				}
			}
		}
		WritePng(step.name);
		return;
	}
	if (step.act == Act::Quit) {
		LogInfo("AUTOTEST menus toggled mod={} {}", IsFalloutModActive(), FalloutMenuColorsText());
		LogInfo(IsFalloutModActive() ? "AUTOTEST PASS menus toggle" : "AUTOTEST FAIL menus: the mod did not switch on");
		diablo_quit(IsFalloutModActive() ? 0 : 1);
	}
	if (step.act == Act::Text) {
		UiTypeText(step.name);
		return;
	}
	if (step.act == Act::Click)
		PushClick(static_cast<int>(step.key >> 16), static_cast<int>(step.key & 0xffff));
	else
		PushKey(step.key);
	PendingSound = step.name;
}

void FalloutMenuTestTick()
{
	if (!FalloutMenuTestActive())
		return;
	const int tick = ++GameTicks;
	if (tick == 1)
		Games++;
	Player &player = *MyPlayer;
	if (IsFalloutModActive() && tick == 1) {
		const char *model = std::getenv("FALLOUT_HERO_MODEL");
		const bool female = model != nullptr && std::string_view(model) == "female";
		if (player._pClass != HeroClass::Warrior || (player.falloutHeroModel == FalloutHeroModel::Female) != female) {
			LogInfo("AUTOTEST FAIL menus: wrong class or character model");
			diablo_quit(1);
		}
	}
	if (Games >= 2) {
		// The saved game loaded from the load dialog: done.
		if (tick == 10) {
			LogInfo("AUTOTEST menus loaded level={} hero_level={} points={}", currlevel, player.getCharacterLevel(), player._pStatPts);
			LogInfo(player._pStatPts > 0 ? "AUTOTEST PASS menus" : "AUTOTEST FAIL menus: the saved hero lost his points");
			diablo_quit(player._pStatPts > 0 ? 0 : 1);
		}
		return;
	}
	if (tick == 20) {
		// The game menu pauses the game (no more ticks): everything in this one tick, keys as gmenu_presskeys gets them.
		gamemenu_on();
		ShotGame("game_menu");
		gmenu_presskeys(SDLK_DOWN);
		LogInfo("AUTOTEST menus game key down sound{}", PlayingMenuSounds());
		ShotGame("game_menu_down");
		gmenu_presskeys(SDLK_UP);
		gmenu_presskeys(SDLK_RETURN); // Options: the sliders.
		LogInfo("AUTOTEST menus game key select sound{}", PlayingMenuSounds());
		ShotGame("game_options");
		gmenu_presskeys(SDLK_ESCAPE);
		LogInfo("AUTOTEST menus game key back sound{} open={}", PlayingMenuSounds(), gmenu_is_active());
	}
	if (tick == 24)
		gamemenu_save_game(true);
	if (tick == 26)
		ShotGame("game_saved");
	if (tick == 70) {
		player.addExperience(player.getNextExperienceThreshold() - player._pExperience); // As from a kill: NextPlrLevel.
		LogInfo("AUTOTEST menus level up level={} points={} sound{}", player.getCharacterLevel(), player._pStatPts, PlayingMenuSounds());
	}
	if (tick == 72) {
		ShotGame("level_up");
	}
	if (tick == 73) {
		LevelButtonDown = true;
		ShotGame("level_up_pressed");
		LevelButtonDown = false;
		OpenCharPanel();
	}
	if (tick == 76)
		ShotGame("char_points");
	if (tick == 78) {
		CharFlag = false;
		gamemenu_save_game(true); // The load dialog needs a save; it keeps the points.
	}
	if (tick == 82)
		gamemenu_exit_game(true);
}

} // namespace devilution
