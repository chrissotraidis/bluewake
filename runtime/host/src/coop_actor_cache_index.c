// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_cache_index.h"

#include <string.h>

enum { BLUEWAKE_COOP_ACTOR_CACHE_MAX_ENTRIES = 4096u };

static uint32_t actor_cache_bucket(uint64_t actor_id) {
    actor_id ^= actor_id >> 33u;
    actor_id *= UINT64_C(0xFF51AFD7ED558CCD);
    actor_id ^= actor_id >> 33u;
    actor_id *= UINT64_C(0xC4CEB9FE1A85EC53);
    actor_id ^= actor_id >> 33u;
    return (uint32_t)actor_id &
        (BLUEWAKE_COOP_ACTOR_CACHE_INDEX_CAPACITY - 1u);
}

uint16_t bluewake_coop_actor_cache_index_find(
    const BlueWakeCoopActorCacheIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    uint64_t actor_id) {
    if (index == NULL || actors == NULL || actor_id == 0u ||
        actor_count > BLUEWAKE_COOP_ACTOR_CACHE_MAX_ENTRIES)
        return UINT16_MAX;
    uint32_t bucket = actor_cache_bucket(actor_id);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_ACTOR_CACHE_INDEX_CAPACITY; ++probe) {
        const uint16_t encoded = index->buckets[bucket];
        if (encoded == 0u)
            return UINT16_MAX;
        const uint16_t actor_index = (uint16_t)(encoded - 1u);
        if (actor_index >= actor_count)
            return UINT16_MAX;
        if (actors[actor_index].actor_id == actor_id)
            return actor_index;
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_ACTOR_CACHE_INDEX_CAPACITY - 1u);
    }
    return UINT16_MAX;
}

bool bluewake_coop_actor_cache_index_insert(
    BlueWakeCoopActorCacheIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    uint64_t actor_id, uint16_t actor_index) {
    if (index == NULL || actors == NULL || actor_id == 0u ||
        actor_count > BLUEWAKE_COOP_ACTOR_CACHE_MAX_ENTRIES ||
        actor_index >= actor_count ||
        actors[actor_index].actor_id != actor_id)
        return false;
    uint32_t bucket = actor_cache_bucket(actor_id);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_ACTOR_CACHE_INDEX_CAPACITY; ++probe) {
        const uint16_t encoded = index->buckets[bucket];
        if (encoded == 0u) {
            index->buckets[bucket] = (uint16_t)(actor_index + 1u);
            return true;
        }
        const uint16_t existing_index = (uint16_t)(encoded - 1u);
        if (existing_index >= actor_count)
            return false;
        if (actors[existing_index].actor_id == actor_id)
            return true;
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_ACTOR_CACHE_INDEX_CAPACITY - 1u);
    }
    return false;
}

bool bluewake_coop_actor_cache_index_build(
    BlueWakeCoopActorCacheIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count) {
    if (index == NULL)
        return false;
    memset(index, 0, sizeof(*index));
    if (actor_count > BLUEWAKE_COOP_ACTOR_CACHE_MAX_ENTRIES ||
        (actor_count != 0u && actors == NULL))
        return false;
    for (uint16_t i = 0u; i < actor_count; ++i) {
        if (actors[i].actor_id != 0u &&
            !bluewake_coop_actor_cache_index_insert(
                index, actors, actor_count, actors[i].actor_id, i))
            return false;
    }
    return true;
}
