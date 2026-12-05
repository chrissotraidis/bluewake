// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_VISUAL_REFRESH_CACHE_H
#define BLUEWAKE_COOP_VISUAL_REFRESH_CACHE_H

#include <stdbool.h>
#include <stdint.h>

enum { BLUEWAKE_COOP_VISUAL_REFRESH_CACHE_CAPACITY = 1024u };

typedef struct BlueWakeCoopVisualPose {
    uint32_t actor;
    uint32_t process_id;
    uint32_t model;
    uint64_t actor_id;
    uint32_t position_bits[3];
    uint32_t scale_bits[3];
    int16_t shape_angles[3];
} BlueWakeCoopVisualPose;

typedef struct BlueWakeCoopVisualRefreshCacheEntry {
    BlueWakeCoopVisualPose pose;
    bool valid;
} BlueWakeCoopVisualRefreshCacheEntry;

typedef struct BlueWakeCoopVisualRefreshCache {
    BlueWakeCoopVisualRefreshCacheEntry
        entries[BLUEWAKE_COOP_VISUAL_REFRESH_CACHE_CAPACITY];
} BlueWakeCoopVisualRefreshCache;

// True only when the exact actor/model binding and every input to its base
// matrix already match a successful earlier refresh.
bool bluewake_coop_visual_refresh_cache_contains(
    const BlueWakeCoopVisualRefreshCache* cache,
    const BlueWakeCoopVisualPose* pose);

// Store after the guest model matrix was refreshed successfully.
void bluewake_coop_visual_refresh_cache_store(
    BlueWakeCoopVisualRefreshCache* cache,
    const BlueWakeCoopVisualPose* pose);

// Actor deletion can recycle both its address and its model allocation.
void bluewake_coop_visual_refresh_cache_forget_actor(
    BlueWakeCoopVisualRefreshCache* cache, uint32_t actor);

#endif
