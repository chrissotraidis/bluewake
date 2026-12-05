// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_placed_replica_index.h"

#include <string.h>

static uint32_t placed_guest_bucket(uint32_t key) {
    key ^= key >> 16;
    key *= UINT32_C(0x7feb352d);
    key ^= key >> 15;
    key *= UINT32_C(0x846ca68b);
    key ^= key >> 16;
    return key & (BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY - 1u);
}

static uint32_t placed_id_bucket(uint64_t key) {
    key ^= key >> 30;
    key *= UINT64_C(0xbf58476d1ce4e5b9);
    key ^= key >> 27;
    key *= UINT64_C(0x94d049bb133111eb);
    key ^= key >> 31;
    return (uint32_t)key &
        (BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY - 1u);
}

bool bluewake_coop_placed_replica_index_build(
    BlueWakeCoopPlacedReplicaIndex* index,
    const BlueWakeCoopPlacedReplicaIdentity* identities,
    size_t identity_count) {
    if (index == NULL)
        return false;
    memset(index, 0, sizeof(*index));
    if ((identity_count != 0u && identities == NULL) ||
        identity_count > BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY ||
        identity_count >= UINT16_MAX)
        return false;

    index->identities = identities;
    index->identity_count = identity_count;
    for (size_t i = 0u; i < identity_count; ++i) {
        const BlueWakeCoopPlacedReplicaIdentity* identity = &identities[i];
        if (!identity->valid)
            continue;
        if (identity->actor_id == 0u || identity->guest_actor == 0u)
            goto invalid;

        uint32_t bucket = placed_guest_bucket(identity->guest_actor);
        bool guest_inserted = false;
        for (uint32_t probe = 0u;
             probe < BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY; ++probe) {
            BlueWakeCoopPlacedReplicaGuestSlot* slot =
                &index->by_guest_actor[bucket];
            if (slot->identity_index_plus_one == 0u) {
                slot->guest_actor = identity->guest_actor;
                slot->identity_index_plus_one = (uint16_t)(i + 1u);
                guest_inserted = true;
                break;
            }
            if (slot->guest_actor == identity->guest_actor)
                goto invalid;
            bucket = (bucket + 1u) &
                (BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY - 1u);
        }
        if (!guest_inserted)
            goto invalid;

        bucket = placed_id_bucket(identity->actor_id);
        bool id_inserted = false;
        for (uint32_t probe = 0u;
             probe < BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY; ++probe) {
            BlueWakeCoopPlacedReplicaIdSlot* slot =
                &index->by_actor_id[bucket];
            if (slot->identity_index_plus_one == 0u) {
                slot->actor_id = identity->actor_id;
                slot->identity_index_plus_one = (uint16_t)(i + 1u);
                id_inserted = true;
                break;
            }
            if (slot->actor_id == identity->actor_id)
                goto invalid;
            bucket = (bucket + 1u) &
                (BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY - 1u);
        }
        if (!id_inserted)
            goto invalid;
    }

    index->valid = true;
    return true;

invalid:
    memset(index, 0, sizeof(*index));
    return false;
}

const BlueWakeCoopPlacedReplicaIdentity*
bluewake_coop_placed_replica_index_find_guest(
    const BlueWakeCoopPlacedReplicaIndex* index, uint32_t guest_actor) {
    if (index == NULL || !index->valid || guest_actor == 0u ||
        index->identity_count > BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY)
        return NULL;

    uint32_t bucket = placed_guest_bucket(guest_actor);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY; ++probe) {
        const BlueWakeCoopPlacedReplicaGuestSlot* slot =
            &index->by_guest_actor[bucket];
        if (slot->identity_index_plus_one == 0u)
            return NULL;
        if (slot->guest_actor == guest_actor) {
            const size_t identity_index =
                (size_t)(slot->identity_index_plus_one - 1u);
            if (identity_index >= index->identity_count)
                return NULL;
            const BlueWakeCoopPlacedReplicaIdentity* identity =
                &index->identities[identity_index];
            return identity->valid && identity->guest_actor == guest_actor
                ? identity : NULL;
        }
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY - 1u);
    }
    return NULL;
}

const BlueWakeCoopPlacedReplicaIdentity*
bluewake_coop_placed_replica_index_find_id(
    const BlueWakeCoopPlacedReplicaIndex* index, uint64_t actor_id) {
    if (index == NULL || !index->valid || actor_id == 0u ||
        index->identity_count > BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY)
        return NULL;

    uint32_t bucket = placed_id_bucket(actor_id);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY; ++probe) {
        const BlueWakeCoopPlacedReplicaIdSlot* slot =
            &index->by_actor_id[bucket];
        if (slot->identity_index_plus_one == 0u)
            return NULL;
        if (slot->actor_id == actor_id) {
            const size_t identity_index =
                (size_t)(slot->identity_index_plus_one - 1u);
            if (identity_index >= index->identity_count)
                return NULL;
            const BlueWakeCoopPlacedReplicaIdentity* identity =
                &index->identities[identity_index];
            return identity->valid && identity->actor_id == actor_id
                ? identity : NULL;
        }
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY - 1u);
    }
    return NULL;
}
