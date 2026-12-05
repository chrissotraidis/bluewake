// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_index.h"

#include <string.h>

static uint32_t actor_id_bucket(uint64_t actor_id) {
    actor_id ^= actor_id >> 33;
    actor_id *= UINT64_C(0xff51afd7ed558ccd);
    actor_id ^= actor_id >> 33;
    actor_id *= UINT64_C(0xc4ceb9fe1a85ec53);
    actor_id ^= actor_id >> 33;
    return (uint32_t)actor_id &
        (BLUEWAKE_COOP_ACTOR_INDEX_CAPACITY - 1u);
}

bool bluewake_coop_actor_index_build(
    BlueWakeCoopActorIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count) {
    if (index == NULL)
        return false;
    memset(index, 0, sizeof(*index));
    // A failed frame build must invalidate the previous frame's authority
    // lookups too. Callers may continue through a fail-closed path after
    // rejecting malformed input; leaving old entries here could resolve an
    // actor against a frame that was not accepted.
    if (actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
        (actor_count != 0u && actors == NULL))
        return false;
    for (uint16_t actor_index = 0u; actor_index < actor_count; ++actor_index) {
        const BlueWakeCoopActorSnapshot* actor = &actors[actor_index];
        if (actor->active != 0u && actor->carrier_player >= 1u &&
            actor->carrier_player <= BLUEWAKE_COOP_PLAYERS) {
            if (index->carried_actor_count < BLUEWAKE_COOP_PLAYERS) {
                index->carried_actor_indices[index->carried_actor_count++] =
                    actor_index;
            } else {
                // Preserve the old full scan as a correctness fallback for
                // unexpected snapshots with more than one carried prop per
                // player.
                index->carried_actor_overflow = true;
            }
        }
        const uint64_t actor_id = actors[actor_index].actor_id;
        if (actor_id == 0u)
            continue;
        uint32_t bucket = actor_id_bucket(actor_id);
        bool inserted = false;
        for (uint32_t probe = 0u;
             probe < BLUEWAKE_COOP_ACTOR_INDEX_CAPACITY; ++probe) {
            BlueWakeCoopActorIndexEntry* entry = &index->entries[bucket];
            if (entry->actor_index_plus_one == 0u) {
                entry->actor_id = actor_id;
                entry->actor_index_plus_one = (uint16_t)(actor_index + 1u);
                inserted = true;
                break;
            }
            if (entry->actor_id == actor_id) {
                // A duplicate network identity is not a hash-table
                // collision: it makes actor lookup ambiguous. Keep the index
                // usable for other actors, but never select one duplicate.
                entry->ambiguous = true;
                inserted = true;
                break;
            }
            bucket = (bucket + 1u) &
                (BLUEWAKE_COOP_ACTOR_INDEX_CAPACITY - 1u);
        }
        if (!inserted)
            return false;
    }
    return true;
}

const BlueWakeCoopActorSnapshot* bluewake_coop_actor_index_find(
    const BlueWakeCoopActorIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    uint64_t actor_id) {
    if (index == NULL || actors == NULL || actor_id == 0u ||
        actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
        return NULL;
    uint32_t bucket = actor_id_bucket(actor_id);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_ACTOR_INDEX_CAPACITY; ++probe) {
        const BlueWakeCoopActorIndexEntry* entry = &index->entries[bucket];
        if (entry->actor_index_plus_one == 0u)
            return NULL;
        if (entry->actor_id == actor_id) {
            if (entry->ambiguous)
                return NULL;
            const uint16_t actor_index =
                (uint16_t)(entry->actor_index_plus_one - 1u);
            if (actor_index >= actor_count ||
                actors[actor_index].actor_id != actor_id)
                return NULL;
            return &actors[actor_index];
        }
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_ACTOR_INDEX_CAPACITY - 1u);
    }
    return NULL;
}

const BlueWakeCoopActorSnapshot* bluewake_coop_actor_index_find_owned_ship(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t spawn_room, uint32_t parameters,
    const uint32_t spawn_position_bits[3], uint8_t owner_player) {
    if (actors == NULL || stage_name == NULL || spawn_position_bits == NULL ||
        actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES || owner_player == 0u ||
        owner_player > BLUEWAKE_COOP_PLAYERS)
        return NULL;

    const BlueWakeCoopActorSnapshot* match = NULL;
    for (uint16_t i = 0u; i < actor_count; ++i) {
        const BlueWakeCoopActorSnapshot* candidate = &actors[i];
        if (candidate->active == 0u || candidate->actor_id == 0u ||
            candidate->runtime_created == 0u ||
            candidate->profile_name != BLUEWAKE_COOP_SHIP_PROFILE ||
            candidate->owner_player != owner_player ||
            candidate->parent_is_root == 0u ||
            memcmp(candidate->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            candidate->spawn_room != spawn_room ||
            candidate->parameters != parameters)
            continue;
        if (match != NULL)
            return NULL;
        match = candidate;
    }
    return match;
}

const BlueWakeCoopActorSnapshot* bluewake_coop_actor_index_find_bound_ship(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    uint64_t actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t spawn_room, uint32_t parameters, uint8_t owner_player) {
    if (actors == NULL || actor_id == 0u || stage_name == NULL ||
        actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES || owner_player == 0u ||
        owner_player > BLUEWAKE_COOP_PLAYERS)
        return NULL;

    const BlueWakeCoopActorSnapshot* match = NULL;
    for (uint16_t i = 0u; i < actor_count; ++i) {
        const BlueWakeCoopActorSnapshot* candidate = &actors[i];
        if (candidate->actor_id != actor_id || candidate->active == 0u ||
            candidate->runtime_created == 0u ||
            candidate->profile_name != BLUEWAKE_COOP_SHIP_PROFILE ||
            candidate->owner_player != owner_player ||
            candidate->parent_is_root == 0u ||
            memcmp(candidate->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            candidate->spawn_room != spawn_room ||
            candidate->parameters != parameters)
            continue;
        if (match != NULL)
            return NULL;
        match = candidate;
    }
    return match;
}

bool bluewake_coop_ship_snapshot_is_locally_owned(
    const BlueWakeCoopActorSnapshot* actor, uint8_t local_slot) {
    return actor != NULL && local_slot < BLUEWAKE_COOP_PLAYERS &&
           actor->active != 0u &&
           actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
           actor->owner_player == (uint8_t)(local_slot + 1u);
}

bool bluewake_coop_actor_snapshot_is_owned_by_other_slot(
    const BlueWakeCoopActorSnapshot* actor, uint8_t local_slot) {
    return actor != NULL && local_slot < BLUEWAKE_COOP_PLAYERS &&
           (actor->owner_slot == BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR ||
            (actor->owner_slot < BLUEWAKE_COOP_PLAYERS &&
             actor->owner_slot != local_slot));
}

bool bluewake_coop_ship_actor_matches_local_process(
    uint32_t actor, uint32_t process_id,
    uint32_t local_actor, uint32_t local_process_id) {
    return actor != 0u && process_id != 0u && actor == local_actor &&
        process_id == local_process_id;
}

uint32_t bluewake_coop_ship_global_pointer_after_remote_create(
    uint32_t local_ship_actor, bool local_ship_process_valid) {
    // The retail singleton is process-global, but in co-op it may only point
    // at this client's own Red Lions. A remote actor's asynchronous Create
    // path can write its address here; if the local boat is not yet available
    // (or its process has expired), restore null instead of preserving that
    // remote pointer as the apparent local ship.
    return local_ship_actor != 0u && local_ship_process_valid
        ? local_ship_actor : 0u;
}
