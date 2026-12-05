// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_runtime_identity_index.h"

#include <stddef.h>
#include <string.h>

static uint32_t guest_actor_bucket(uint32_t guest_actor) {
    // Fixed integer mixing and power-of-two masking make placement stable
    // across platforms and independent of pointer-width or library hashing.
    guest_actor ^= guest_actor >> 16;
    guest_actor *= UINT32_C(0x7feb352d);
    guest_actor ^= guest_actor >> 15;
    guest_actor *= UINT32_C(0x846ca68b);
    guest_actor ^= guest_actor >> 16;
    return guest_actor &
        (BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY - 1u);
}

static uint32_t actor_id_bucket(uint64_t actor_id) {
    actor_id ^= actor_id >> 33;
    actor_id *= UINT64_C(0xff51afd7ed558ccd);
    actor_id ^= actor_id >> 33;
    actor_id *= UINT64_C(0xc4ceb9fe1a85ec53);
    actor_id ^= actor_id >> 33;
    return (uint32_t)actor_id &
        (BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY - 1u);
}

static void invalidate_index(BlueWakeCoopRuntimeIdentityIndex* index) {
    memset(index, 0, sizeof(*index));
}

bool bluewake_coop_runtime_identity_index_build(
    BlueWakeCoopRuntimeIdentityIndex* index,
    const BlueWakeCoopRuntimeIdentityEntry* entries, uint16_t count) {
    if (index == NULL)
        return false;
    invalidate_index(index);
    if (count > BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY ||
        (count != 0u && entries == NULL))
        return false;

    index->entries = entries;
    index->count = count;
    for (uint16_t entry_index = 0u; entry_index < count; ++entry_index) {
        const uint32_t guest_actor = entries[entry_index].guest_actor;
        if (guest_actor == 0u) {
            invalidate_index(index);
            return false;
        }

        uint32_t bucket = guest_actor_bucket(guest_actor);
        bool inserted = false;
        for (uint32_t probe = 0u;
             probe < BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY;
             ++probe) {
            BlueWakeCoopRuntimeIdentityIndexSlot* slot =
                &index->slots[bucket];
            if (slot->entry_index_plus_one == 0u) {
                slot->guest_actor = guest_actor;
                slot->entry_index_plus_one =
                    (uint16_t)(entry_index + 1u);
                inserted = true;
                break;
            }
            if (slot->guest_actor == guest_actor) {
                invalidate_index(index);
                return false;
            }
            bucket = (bucket + 1u) &
                (BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY - 1u);
        }
        if (!inserted) {
            invalidate_index(index);
            return false;
        }

        const uint64_t actor_id = entries[entry_index].actor_id;
        if (actor_id == 0u)
            continue;
        bucket = actor_id_bucket(actor_id);
        inserted = false;
        for (uint32_t probe = 0u;
             probe < BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY;
             ++probe) {
            BlueWakeCoopRuntimeIdentityActorIdSlot* slot =
                &index->by_actor_id[bucket];
            if (slot->entry_index_plus_one == 0u) {
                slot->actor_id = actor_id;
                slot->entry_index_plus_one =
                    (uint16_t)(entry_index + 1u);
                inserted = true;
                break;
            }
            if (slot->actor_id == actor_id) {
                slot->ambiguous = true;
                inserted = true;
                break;
            }
            bucket = (bucket + 1u) &
                (BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY - 1u);
        }
        if (!inserted) {
            invalidate_index(index);
            return false;
        }
    }
    index->valid = true;
    return true;
}

const BlueWakeCoopRuntimeIdentityEntry*
bluewake_coop_runtime_identity_index_find_actor_id(
    const BlueWakeCoopRuntimeIdentityIndex* index, uint64_t actor_id) {
    if (index == NULL || !index->valid || actor_id == 0u ||
        index->count > BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY ||
        (index->count != 0u && index->entries == NULL))
        return NULL;

    uint32_t bucket = actor_id_bucket(actor_id);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY;
         ++probe) {
        const BlueWakeCoopRuntimeIdentityActorIdSlot* slot =
            &index->by_actor_id[bucket];
        if (slot->entry_index_plus_one == 0u)
            return NULL;
        if (slot->actor_id == actor_id) {
            if (slot->ambiguous)
                return NULL;
            const size_t entry_index =
                (size_t)(slot->entry_index_plus_one - 1u);
            if (entry_index >= index->count ||
                index->entries[entry_index].actor_id != actor_id)
                return NULL;
            return &index->entries[entry_index];
        }
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY - 1u);
    }
    return NULL;
}

const BlueWakeCoopRuntimeIdentityEntry*
bluewake_coop_runtime_identity_index_find(
    const BlueWakeCoopRuntimeIdentityIndex* index, uint32_t guest_actor) {
    if (index == NULL || !index->valid || guest_actor == 0u ||
        index->count > BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY ||
        (index->count != 0u && index->entries == NULL))
        return NULL;

    uint32_t bucket = guest_actor_bucket(guest_actor);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY; ++probe) {
        const BlueWakeCoopRuntimeIdentityIndexSlot* slot =
            &index->slots[bucket];
        if (slot->entry_index_plus_one == 0u)
            return NULL;
        if (slot->guest_actor == guest_actor) {
            const size_t entry_index =
                (size_t)(slot->entry_index_plus_one - 1u);
            if (entry_index >= index->count ||
                index->entries[entry_index].guest_actor != guest_actor)
                return NULL;
            return &index->entries[entry_index];
        }
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY - 1u);
    }
    return NULL;
}
