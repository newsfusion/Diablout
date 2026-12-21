#pragma once
#include <cstdint>
#include <map>

namespace devilution {
struct Monster;
void FalloutBalanceDamage(const Monster &monster, int raw, bool ranged);
bool FalloutBalanceActive();
bool FalloutBalanceFast();
void FalloutBalanceTick();
void FalloutBalanceSeed(uint32_t seed);
struct BalanceCounters {
	int found = 0, packs = 0, bags = 0;
	int melee = 0, swaps = 0, grenades = 0, casts = 0, trapKinds[3] = {};
	std::map<int, int> gunShots;
	int automatic = 0, projectiles = 0, energySpent = 0;
	int shots = 0, rounds = 0, hits = 0, crits = 0, meleeHits = 0;
	int trapDamage = 0, triggered = 0, placed = 0, robots = 0, shieldHits = 0;
};
extern BalanceCounters *Balance;
}
