// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_ACTOR_CACHE_INDEX_H
#define BLUEWAKE_COOP_ACTOR_CACHE_INDEX_H

#include <stdbool.h>
#include <stdint.h>
#include "coop_protocol.h"

// The server retains up to 4,096 actors per simulator shard. An 8,192-slot
// table keeps the steady-state load at or below 50 percent.
#define BLUEWAKE_COOP_ACTOR_CACHE_INDEX_CAPACITY 8192u

typedef struct BlueWakeCoopActorCacheIndex {
    uint16_t buckets[BLUEWAKE_COOP_ACTOR_CACHE_INDEX_CAPACITY];
} BlueWakeCoopActorCacheIndex;

bool bluewake_coop_actor_cache_index_build(
    BlueWakeCoopActorCacheIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count);
// Inserts only when the key is not already present, preserving the former
// cache scan's first-match behavior for malformed duplicate identities.
bool bluewake_coop_actor_cache_index_insert(
    BlueWakeCoopActorCacheIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    uint64_t actor_id, uint16_t actor_index);
uint16_t bluewake_coop_actor_cache_index_find(
    const BlueWakeCoopActorCacheIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    uint64_t actor_id);

#endif
