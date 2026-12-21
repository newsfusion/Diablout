/**
 * @file fallout_shrines.hpp
 *
 * Fallout 2 mod: names, messages and sounds of the shrines, the goat shrine and the fountains, from
 * txtdata\fallout\shrines.tsv (tools/fallout/shrines.py). Everything applies only while the mod is active.
 */
#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "tables/objdat.h"
#include "sound_effect_enums.h"

namespace devilution {

struct Player;

/** @brief The mod's text for one of Diablo's English shrine messages or object names (the goat shrine, the fountains), for FalloutText. */
std::optional<std::string_view> FalloutShrineText(std::string_view key);

/** @brief Hover name of a shrine of the given type (shrine_type in objects.cpp). */
std::optional<std::string_view> FalloutShrineName(int shrineType);

/** @brief The sound a shrine of this type plays in place of Diablo's `sound` (only OperateShrine changes). */
SfxID FalloutShrineSound(int shrineType, SfxID sound);

/** @brief Show a specific outcome if available. Otherwise the caller displays the regular message. */
bool FalloutShrineResult(int shrineType, std::string_view outcome);

/** @brief Shows the mod's message for an object Diablo uses without one (the Fountain of Tears), by its Diablo name. */
void FalloutObjectUsed(std::string_view diabloName);

/** @brief FALLOUT_AUTOTEST_SHRINES is set (with FALLOUT_AUTOTEST). */
bool FalloutShrineAutotestActive();

/** @brief Objects whose files the shrine autotest needs on any level (FalloutAutotestObjectFiles). */
std::vector<_object_id> FalloutShrineAutotestObjects();

/** @brief One tick of the shrine autotest: every shrine type, the goat shrine and the fountains, operated in turn. */
void FalloutAutotestShrines(Player &player, int tick);

} // namespace devilution
