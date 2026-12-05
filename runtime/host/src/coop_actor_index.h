// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_ACTOR_INDEX_H
#define BLUEWAKE_COOP_ACTOR_INDEX_H

#include <stdbool.h>
#include <stdint.h>
#include "coop_protocol.h"

// actor_id_bucket() and linear probing use a bit mask for wraparound, so the
// table size must be a power of two. Keep it above twice the maximum actor
// count so the index remains below 50% load even for the largest legal frame.
#define BLUEWAKE_COOP_ACTOR_INDEX_CAPACITY 2048u

#if (BLUEWAKE_COOP_ACTOR_INDEX_CAPACITY & \
     (BLUEWAKE_COOP_ACTOR_INDEX_CAPACITY - 1u)) != 0
#error "Co-op actor index capacity must be a power of two"
#endif

typedef struct BlueWakeCoopActorIndexEntry {
    uint64_t actor_id;
    uint16_t actor_index_plus_one;
    bool ambiguous;
} BlueWakeCoopActorIndexEntry;

typedef struct BlueWakeCoopActorIndex {
    BlueWakeCoopActorIndexEntry entries[
        BLUEWAKE_COOP_ACTOR_INDEX_CAPACITY];
    // A player can hold only one native prop at a time. Keep the usual case
    // (zero to four active carriers) available without rescanning every actor
    // snapshot during each local Link execute. If malformed/stale data has
    // more entries, callers can fall back to the full actor list.
    uint16_t carried_actor_indices[BLUEWAKE_COOP_PLAYERS];
    uint8_t carried_actor_count;
    bool carried_actor_overflow;
} BlueWakeCoopActorIndex;

// Build once after receiving a frame. Duplicate nonzero IDs are marked
// ambiguous so lookup cannot silently choose one actor. Inactive snapshots
// are indexed too, since their tombstones must reach the actor-delete path.
bool bluewake_coop_actor_index_build(
    BlueWakeCoopActorIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count);
const BlueWakeCoopActorSnapshot* bluewake_coop_actor_index_find(
    const BlueWakeCoopActorIndex* index,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    uint64_t actor_id);

// Resolve a native Red Lions replica by server-authenticated owner and stable
// stage/room/parameters identity. Moving home coordinates are intentionally
// excluded. Returns NULL if no unique owner match exists; callers must not
// fall back to a generic duplicate ordinal.
const BlueWakeCoopActorSnapshot* bluewake_coop_actor_index_find_owned_ship(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t spawn_room, uint32_t parameters,
    const uint32_t spawn_position_bits[3], uint8_t owner_player);
// Resolve an already-bound native Red Lions identity from its exact server
// actor ID. This remains stable when its mutable home/position fields change.
const BlueWakeCoopActorSnapshot* bluewake_coop_actor_index_find_bound_ship(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    uint64_t actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t spawn_room, uint32_t parameters, uint8_t owner_player);

// A remote ship may be drawn and have its world transform updated, but it
// must not become the local game's singleton ship/camera/controller owner.
bool bluewake_coop_ship_snapshot_is_locally_owned(
    const BlueWakeCoopActorSnapshot* actor, uint8_t local_slot);
// Generic world actors use the zero-based owner_slot field. Simulator-owned
// actors are remote to every rendered player and must receive process-local
// visual and interaction refreshes too. owner_player is reserved for ship
// identities and is often zero for item actors.
bool bluewake_coop_actor_snapshot_is_owned_by_other_slot(
    const BlueWakeCoopActorSnapshot* actor, uint8_t local_slot);
// Simulator shards may publish their followed player's native ship as that
// player's authoritative boat. Require both the actor pointer and process ID
// to match; a same-profile remote replica is not sufficient.
bool bluewake_coop_ship_actor_matches_local_process(
    uint32_t actor, uint32_t process_id,
    uint32_t local_actor, uint32_t local_process_id);
/* After remote async creation, restore only a process-verified local ship;
 * return null if no local ship is currently valid. */
uint32_t bluewake_coop_ship_global_pointer_after_remote_create(
    uint32_t local_ship_actor, bool local_ship_process_valid);

#endif
