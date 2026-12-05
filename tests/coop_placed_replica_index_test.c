// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_placed_replica_index.h"

#include <assert.h>
#include <string.h>

int main(void) {
    BlueWakeCoopPlacedReplicaIdentity identities[
        BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY] = {0};
    BlueWakeCoopPlacedReplicaIndex index;

    identities[0] = (BlueWakeCoopPlacedReplicaIdentity){
        .actor_id = UINT64_C(0x1122334455667788),
        .process_id = 0x123u,
        .guest_actor = 0x80A01000u,
        .placement_set_id = 7u,
        .valid = true,
    };
    identities[19] = (BlueWakeCoopPlacedReplicaIdentity){
        .actor_id = UINT64_C(0x8877665544332211),
        .process_id = 0x456u,
        .guest_actor = 0x80B02000u,
        .placement_set_id = 19u,
        .valid = true,
    };

    assert(bluewake_coop_placed_replica_index_build(
        &index, identities, BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY));
    assert(bluewake_coop_placed_replica_index_find_guest(
               &index, identities[0].guest_actor) == &identities[0]);
    assert(bluewake_coop_placed_replica_index_find_id(
               &index, identities[19].actor_id) == &identities[19]);
    assert(bluewake_coop_placed_replica_index_find_guest(
               &index, 0x80C03000u) == NULL);
    assert(bluewake_coop_placed_replica_index_find_id(
               &index, UINT64_C(0xFFFFFFFFFFFFFFFF)) == NULL);

    // Sparse identity removals are filtered even before the caller rebuilds.
    identities[0].valid = false;
    assert(bluewake_coop_placed_replica_index_find_guest(
               &index, identities[0].guest_actor) == NULL);
    assert(bluewake_coop_placed_replica_index_find_id(
               &index, identities[0].actor_id) == NULL);

    // Open addressing must preserve every mapping under a dense collision load.
    memset(identities, 0, sizeof(identities));
    for (uint16_t i = 0u; i < 768u; ++i) {
        identities[i] = (BlueWakeCoopPlacedReplicaIdentity){
            .actor_id = UINT64_C(0x100000000) + (uint64_t)i * 0x10001u,
            .process_id = (uint32_t)i + 1u,
            .guest_actor = 0x80001000u + (uint32_t)i * 0x20u,
            .placement_set_id = i,
            .valid = true,
        };
    }
    assert(bluewake_coop_placed_replica_index_build(
        &index, identities, BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY));
    for (uint16_t i = 0u; i < 768u; ++i) {
        assert(bluewake_coop_placed_replica_index_find_guest(
                   &index, identities[i].guest_actor) == &identities[i]);
        assert(bluewake_coop_placed_replica_index_find_id(
                   &index, identities[i].actor_id) == &identities[i]);
    }

    identities[768] = identities[7];
    identities[768].guest_actor += 0x10u;
    assert(!bluewake_coop_placed_replica_index_build(
        &index, identities, BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY));
    assert(!index.valid);

    identities[768] = (BlueWakeCoopPlacedReplicaIdentity){
        .actor_id = identities[7].actor_id + 0x10u,
        .process_id = 900u,
        .guest_actor = identities[7].guest_actor,
        .placement_set_id = 900u,
        .valid = true,
    };
    assert(!bluewake_coop_placed_replica_index_build(
        &index, identities, BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY));

    identities[768] = (BlueWakeCoopPlacedReplicaIdentity){
        .actor_id = UINT64_C(0xAABBCCDD),
        .process_id = 900u,
        .guest_actor = 0u,
        .placement_set_id = 900u,
        .valid = true,
    };
    assert(!bluewake_coop_placed_replica_index_build(
        &index, identities, BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY));
    assert(!bluewake_coop_placed_replica_index_build(
        &index, identities, BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY + 1u));

    assert(!bluewake_coop_placed_replica_index_build(NULL, identities, 0u));
    assert(bluewake_coop_placed_replica_index_build(&index, NULL, 0u));
    assert(bluewake_coop_placed_replica_index_find_guest(&index, 0x80A01000u)
           == NULL);
    return 0;
}
