// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_visual_refresh_cache.h"

#include <assert.h>
#include <string.h>

int main(void) {
    BlueWakeCoopVisualRefreshCache cache = {0};
    BlueWakeCoopVisualPose pose = {
        .actor = 0x80A01000u,
        .process_id = 0x123u,
        .model = 0x80B02000u,
        .actor_id = UINT64_C(0xAABBCCDDEEFF0011),
        .position_bits = {0x43C40000u, 0x42A00000u, 0xC4400000u},
        .scale_bits = {0x3F800000u, 0x3F800000u, 0x3F800000u},
        .shape_angles = {0x1000, 0, (int16_t)0xC000},
    };

    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &pose));
    bluewake_coop_visual_refresh_cache_store(&cache, &pose);
    assert(bluewake_coop_visual_refresh_cache_contains(&cache, &pose));

    BlueWakeCoopVisualPose changed = pose;
    changed.position_bits[0]++;
    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &changed));
    changed = pose;
    changed.shape_angles[1]++;
    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &changed));
    changed = pose;
    changed.scale_bits[2]++;
    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &changed));
    changed = pose;
    changed.model++;
    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &changed));
    changed = pose;
    changed.process_id++;
    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &changed));
    changed = pose;
    changed.actor_id++;
    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &changed));

    // Same-address actor recreation must not inherit the old visual-ready bit.
    bluewake_coop_visual_refresh_cache_forget_actor(&cache, pose.actor);
    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &pose));

    // A direct-map collision replaces the old entry; it can cost an extra
    // refresh, but must never report an unrelated actor as already drawn.
    // Deliberately walk distinct pointers until the base slot is displaced.
    bluewake_coop_visual_refresh_cache_store(&cache, &pose);
    for (uint32_t i = 1u;
         i <= BLUEWAKE_COOP_VISUAL_REFRESH_CACHE_CAPACITY * 64u &&
             bluewake_coop_visual_refresh_cache_contains(&cache, &pose);
         ++i) {
        changed = pose;
        changed.actor += i * 16u;
        changed.actor_id += i;
        bluewake_coop_visual_refresh_cache_store(&cache, &changed);
    }
    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &pose));
    assert(bluewake_coop_visual_refresh_cache_contains(&cache, &changed));

    memset(&cache, 0, sizeof(cache));
    assert(!bluewake_coop_visual_refresh_cache_contains(&cache, &changed));
    return 0;
}
