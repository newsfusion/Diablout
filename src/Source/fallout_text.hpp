/**
 * @file fallout_text.hpp
 *
 * Fallout 2 mod: interface texts that name the currency say caps instead of gold.
 * Kept apart from fallout_mod.hpp so the translation code does not pull in game headers.
 */
#pragma once

#include <optional>
#include <string_view>

namespace devilution {

/**
 * @brief Replacement for an untranslated interface text while the Fallout mod is active.
 * @param plural selects the plural form of an ngettext pair keyed by its singular text.
 * Only whole texts are listed: affix names ("Gold"), monster names and spoken dialogue stay as they are.
 */
std::optional<std::string_view> FalloutText(std::string_view key, bool plural = false);

/** @brief Label of the character panel's gold field. */
std::string_view FalloutGoldLabel();

} // namespace devilution
