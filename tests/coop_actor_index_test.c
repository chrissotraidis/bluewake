// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_index.h"

#include <stdio.h>
#include <string.h>

#define assert(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "actor index assertion failed at line %d: %s\n", \
                __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static int test_duplicate_red_lions_bind_by_authenticated_owner(void) {
    BlueWakeCoopActorSnapshot ships[2] = {0};
    const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] =
        {'M', '_', 'N', 'e', 'w', 'D', '2', 0};
    const uint32_t spawn[3] = {0x3F800000u, 0u, 0x40000000u};
    for (size_t i = 0u; i < 2u; ++i) {
        ships[i].actor_id = UINT64_C(0xABCD0000) + i;
        ships[i].active = 1u;
        ships[i].runtime_created = 1u;
        ships[i].profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
        ships[i].owner_player = (uint8_t)(i + 1u);
        ships[i].parent_is_root = 1u;
        ships[i].spawn_room = -1;
        ships[i].parameters = 0x12345678u;
        memcpy(ships[i].stage_name, stage, sizeof(stage));
        memcpy(ships[i].spawn_position_bits, spawn, sizeof(spawn));
        // Creation signature is deliberately identical; ordinal is not the
        // authority for choosing a player's own ship.
        ships[i].runtime_spawn_ordinal = (uint16_t)(i + 7u);
    }

    const BlueWakeCoopActorSnapshot* player1 =
        bluewake_coop_actor_index_find_owned_ship(
            ships, 2u, stage, -1, 0x12345678u, spawn, 1u);
    const BlueWakeCoopActorSnapshot* player2 =
        bluewake_coop_actor_index_find_owned_ship(
            ships, 2u, stage, -1, 0x12345678u, spawn, 2u);
    assert(player1 == &ships[0] && player1->actor_id == ships[0].actor_id);
    assert(player2 == &ships[1] && player2->actor_id == ships[1].actor_id);
    assert(player1->runtime_spawn_ordinal != player2->runtime_spawn_ordinal);

    // Red Lions home coordinates are mutable. Owner lookup remains stable
    // when the published replica position changes after sailing.
    const uint32_t moved_home[3] = {0x43FA0000u, 0x42A00000u,
                                    0xC47A0000u};
    memcpy(ships[1].spawn_position_bits, moved_home, sizeof(moved_home));
    player2 = bluewake_coop_actor_index_find_owned_ship(
        ships, 2u, stage, -1, 0x12345678u, spawn, 2u);
    assert(player2 == &ships[1] && player2->actor_id == ships[1].actor_id);
    memcpy(ships[1].spawn_position_bits, spawn, sizeof(spawn));

    // Once a native ship is bound to its exact server identity, mutable home
    // coordinates cannot make a repeated identity lookup choose another boat.
    memcpy(ships[0].spawn_position_bits, moved_home, sizeof(moved_home));
    assert(bluewake_coop_actor_index_find_bound_ship(
               ships, 2u, ships[0].actor_id, stage, -1, 0x12345678u,
               1u) == &ships[0]);
    assert(bluewake_coop_actor_index_find_bound_ship(
               ships, 2u, ships[0].actor_id, stage, -1, 0x12345678u,
               2u) == NULL);
    ships[1] = ships[0];
    assert(bluewake_coop_actor_index_find_bound_ship(
               ships, 2u, ships[0].actor_id, stage, -1, 0x12345678u,
               1u) == NULL);
    ships[1].actor_id = UINT64_C(0xABCD0001);
    ships[1].owner_player = 2u;
    memcpy(ships[0].spawn_position_bits, spawn, sizeof(spawn));

    // Ambiguous ownership must fail closed rather than fall back to the first
    // same-signature ordinal. Invalid/unowned identities also cannot bind.
    ships[1].owner_player = 1u;
    assert(bluewake_coop_actor_index_find_owned_ship(
               ships, 2u, stage, -1, 0x12345678u, spawn, 1u) == NULL);
    ships[1].owner_player = 0u;
    assert(bluewake_coop_actor_index_find_owned_ship(
               ships, 2u, stage, -1, 0x12345678u, spawn, 0u) == NULL);
    ships[1].owner_player = 2u;

    // The local boat remains this process's singleton even if a remote
    // replica's asynchronous create path most recently wrote the pointer.
    // Without a valid local boat, restore null instead of adopting the remote.
    const uint32_t local_actor = 0x81001000u;
    const uint32_t remote_actor = 0x82002000u;
    assert(bluewake_coop_ship_global_pointer_after_remote_create(
               local_actor, true) == local_actor);
    assert(bluewake_coop_ship_global_pointer_after_remote_create(
               0u, false) == 0u);
    assert(bluewake_coop_ship_global_pointer_after_remote_create(
               local_actor, false) == 0u);
    assert(bluewake_coop_ship_global_pointer_after_remote_create(
               local_actor, true) == local_actor);
    assert(bluewake_coop_ship_actor_matches_local_process(
        local_actor, 0x1234u, local_actor, 0x1234u));
    assert(!bluewake_coop_ship_actor_matches_local_process(
        remote_actor, 0x1234u, local_actor, 0x1234u));
    assert(!bluewake_coop_ship_actor_matches_local_process(
        local_actor, 0x5678u, local_actor, 0x1234u));
    assert(!bluewake_coop_ship_actor_matches_local_process(
        0u, 0u, local_actor, 0x1234u));

    // Remote ship state may update its visual/world replica but cannot enter
    // the local-owner path that controls boarding/camera/controller/collision.
    assert(bluewake_coop_ship_snapshot_is_locally_owned(&ships[0], 0u));
    assert(!bluewake_coop_ship_snapshot_is_locally_owned(&ships[1], 0u));
    assert(bluewake_coop_ship_snapshot_is_locally_owned(&ships[1], 1u));

    // Generic actors use zero-based owner_slot. owner_player remains zero for
    // carried ITEM snapshots, so it cannot identify the remote visual owner.
    BlueWakeCoopActorSnapshot carried_item = {0};
    carried_item.active = 1u;
    carried_item.owner_slot = 0u;
    assert(bluewake_coop_actor_snapshot_is_owned_by_other_slot(
        &carried_item, 1u));
    assert(!bluewake_coop_actor_snapshot_is_owned_by_other_slot(
        &carried_item, 0u));
    carried_item.owner_slot = BLUEWAKE_COOP_PLAYERS;
    assert(!bluewake_coop_actor_snapshot_is_owned_by_other_slot(
        &carried_item, 1u));
    carried_item.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR;
    assert(bluewake_coop_actor_snapshot_is_owned_by_other_slot(
        &carried_item, 0u));
    assert(bluewake_coop_actor_snapshot_is_owned_by_other_slot(
        &carried_item, 3u));
    assert(!bluewake_coop_actor_snapshot_is_owned_by_other_slot(
        &carried_item, BLUEWAKE_COOP_PLAYERS));
    return 0;
}

int main(void) {
    assert(test_duplicate_red_lions_bind_by_authenticated_owner() == 0);
    BlueWakeCoopActorSnapshot actors[4] = {0};
    actors[0].actor_id = UINT64_C(0x101);
    actors[0].revision = 3u;
    actors[1].actor_id = UINT64_C(0x202);
    actors[1].active = 0u;
    actors[2].actor_id = UINT64_C(0x303);
    actors[2].revision = 9u;
    actors[3].actor_id = 0u;

    BlueWakeCoopActorIndex index;
    assert(bluewake_coop_actor_index_build(&index, actors, 4u));
    assert(index.carried_actor_count == 0u);
    assert(!index.carried_actor_overflow);
    const BlueWakeCoopActorSnapshot* found =
        bluewake_coop_actor_index_find(&index, actors, 4u,
                                       UINT64_C(0x101));
    assert(found == &actors[0]);
    assert(found->revision == 3u);
    found = bluewake_coop_actor_index_find(&index, actors, 4u,
                                           UINT64_C(0x303));
    assert(found == &actors[2] && found->revision == 9u);
    found = bluewake_coop_actor_index_find(&index, actors, 4u,
                                           UINT64_C(0x202));
    assert(found == &actors[1] && found->active == 0u);
    assert(bluewake_coop_actor_index_find(&index, actors, 4u,
                                          UINT64_C(0x404)) == NULL);
    assert(!bluewake_coop_actor_index_build(
        &index, actors, BLUEWAKE_COOP_ACTOR_MAX_ENTITIES + 1u));
    // Rejected input must invalidate the previous frame's entries, not leave
    // stale actor authority usable by a caller handling the failure.
    assert(bluewake_coop_actor_index_find(&index, actors, 4u,
                                          UINT64_C(0x101)) == NULL);
    assert(!bluewake_coop_actor_index_build(&index, NULL, 1u));
    assert(bluewake_coop_actor_index_find(&index, actors, 4u,
                                          UINT64_C(0x101)) == NULL);
    assert(bluewake_coop_actor_index_find(&index, actors, 4u, 0u) == NULL);

    // A frame slot can be replaced or the array reordered after the index is
    // built. Never return the new occupant as though it had the old identity.
    actors[0].actor_id = UINT64_C(0x505);
    assert(bluewake_coop_actor_index_find(&index, actors, 4u,
                                          UINT64_C(0x101)) == NULL);
    assert(bluewake_coop_actor_index_find(&index, actors, 4u,
                                          UINT64_C(0x505)) == NULL);
    assert(bluewake_coop_actor_index_build(&index, actors, 4u));
    assert(bluewake_coop_actor_index_find(&index, actors, 4u,
                                          UINT64_C(0x505)) == &actors[0]);
    actors[0].actor_id = UINT64_C(0x101);
    assert(bluewake_coop_actor_index_build(&index, actors, 4u));

    // Duplicate stable identities must not silently collapse owner-local
    // replicas or independently spawned enemies to the first snapshot.
    actors[1].actor_id = actors[0].actor_id;
    assert(bluewake_coop_actor_index_build(&index, actors, 4u));
    assert(bluewake_coop_actor_index_find(&index, actors, 4u,
                                          UINT64_C(0x101)) == NULL);
    assert(bluewake_coop_actor_index_find(&index, actors, 4u,
                                          UINT64_C(0x303)) == &actors[2]);
    actors[1].actor_id = UINT64_C(0x202);

    // A rebuild must remove records from the previously indexed frame.
    memset(actors, 0, sizeof(actors));
    actors[0].actor_id = UINT64_C(0x404);
    assert(bluewake_coop_actor_index_build(&index, actors, 1u));
    assert(bluewake_coop_actor_index_find(&index, actors, 1u,
                                          UINT64_C(0x101)) == NULL);
    assert(bluewake_coop_actor_index_find(&index, actors, 1u,
                                          UINT64_C(0x404)) == &actors[0]);

    // The index also provides a compact per-frame candidate list for the
    // Link-execute carried-prop attention pass. Inactive and uncarried actors
    // must not make the common no-carrier case scan the complete actor list.
    BlueWakeCoopActorSnapshot carry_frame[BLUEWAKE_COOP_PLAYERS + 2u] = {0};
    carry_frame[0].active = 1u;
    carry_frame[0].carrier_player = 2u;
    carry_frame[1].active = 1u;
    carry_frame[1].carrier_player = 4u;
    carry_frame[2].active = 0u;
    carry_frame[2].carrier_player = 1u;
    carry_frame[3].active = 1u;
    carry_frame[3].carrier_player = 0u;
    assert(bluewake_coop_actor_index_build(&index, carry_frame, 4u));
    assert(index.carried_actor_count == 2u);
    assert(index.carried_actor_indices[0] == 0u);
    assert(index.carried_actor_indices[1] == 1u);
    assert(!index.carried_actor_overflow);

    // More carried snapshots than player slots is unusual/stale data. Mark it
    // explicitly so runtime code can retain its full-scan correctness path.
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_PLAYERS + 1u; ++i) {
        carry_frame[i].active = 1u;
        carry_frame[i].carrier_player =
            (uint8_t)(i % BLUEWAKE_COOP_PLAYERS + 1u);
    }
    assert(bluewake_coop_actor_index_build(
        &index, carry_frame, BLUEWAKE_COOP_PLAYERS + 1u));
    assert(index.carried_actor_count == BLUEWAKE_COOP_PLAYERS);
    assert(index.carried_actor_overflow);

    // Exercise worst-case legal frame size with diverse IDs. This ensures
    // masked probing can visit enough distinct buckets for the full protocol
    // actor capacity, rather than failing partway through a live session.
    BlueWakeCoopActorSnapshot full_frame[
        BLUEWAKE_COOP_ACTOR_MAX_ENTITIES] = {0};
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_ACTOR_MAX_ENTITIES; ++i)
        full_frame[i].actor_id =
            ((uint64_t)i + 1u) * UINT64_C(0x9E3779B97F4A7C15);
    assert(bluewake_coop_actor_index_build(
        &index, full_frame, BLUEWAKE_COOP_ACTOR_MAX_ENTITIES));
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_ACTOR_MAX_ENTITIES; ++i) {
        assert(bluewake_coop_actor_index_find(
                   &index, full_frame, BLUEWAKE_COOP_ACTOR_MAX_ENTITIES,
                   full_frame[i].actor_id) == &full_frame[i]);
    }
    return 0;
}
