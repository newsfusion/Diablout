/**
 * @file fallout_combat_test.hpp
 *
 * Fallout 2 mod: autotests of critical hits and special deaths (fallout_combat_test.cpp).
 */
#pragma once

namespace devilution {

struct Player;

/** @brief FALLOUT_AUTOTEST_CRITS or FALLOUT_AUTOTEST_DEATHS is set. */
bool FalloutCombatAutotestActive();

/** @brief One tick of the combat autotest (from tick 16 of FALLOUT_AUTOTEST). */
void FalloutAutotestCombat(Player &player, int tick);

} // namespace devilution
