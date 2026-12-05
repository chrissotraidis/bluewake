// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_PLACED_REPLICA_INDEX_H
#define BLUEWAKE_COOP_PLACED_REPLICA_INDEX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY 1023u
#define BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY 2048u

typedef struct BlueWakeCoopPlacedReplicaIdentity {
    uint64_t actor_id;
    uint32_t process_id;
    uint32_t guest_actor;
    uint16_t placement_set_id;
    bool valid;
} BlueWakeCoopPlacedReplicaIdentity;

typedef struct BlueWakeCoopPlacedReplicaGuestSlot {
    uint32_t guest_actor;
    uint16_t identity_index_plus_one;
} BlueWakeCoopPlacedReplicaGuestSlot;

typedef struct BlueWakeCoopPlacedReplicaIdSlot {
    uint64_t actor_id;
    uint16_t identity_index_plus_one;
} BlueWakeCoopPlacedReplicaIdSlot;

typedef struct BlueWakeCoopPlacedReplicaIndex {
    BlueWakeCoopPlacedReplicaGuestSlot
        by_guest_actor[BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY];
    BlueWakeCoopPlacedReplicaIdSlot
        by_actor_id[BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY];
    const BlueWakeCoopPlacedReplicaIdentity* identities;
    size_t identity_count;
    bool valid;
} BlueWakeCoopPlacedReplicaIndex;

// Build both indexes from the current sparse replica table. Duplicate or
// malformed keys fail closed so the caller can use its linear fallback.
bool bluewake_coop_placed_replica_index_build(
    BlueWakeCoopPlacedReplicaIndex* index,
    const BlueWakeCoopPlacedReplicaIdentity* identities,
    size_t identity_count);

const BlueWakeCoopPlacedReplicaIdentity*
bluewake_coop_placed_replica_index_find_guest(
    const BlueWakeCoopPlacedReplicaIndex* index, uint32_t guest_actor);

const BlueWakeCoopPlacedReplicaIdentity*
bluewake_coop_placed_replica_index_find_id(
    const BlueWakeCoopPlacedReplicaIndex* index, uint64_t actor_id);

#endif
