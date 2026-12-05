// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_H
#define BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_H

#include <stdbool.h>
#include <stdint.h>

#include "coop_actor_lifecycle.h"

// Keep the table below half full at the tracker's maximum entry count.
#define BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY 1024u

#if (BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY & \
     (BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY - 1u)) != 0
#error "Co-op runtime identity index capacity must be a power of two"
#endif

typedef struct BlueWakeCoopRuntimeIdentityIndexSlot {
    uint32_t guest_actor;
    uint16_t entry_index_plus_one;
} BlueWakeCoopRuntimeIdentityIndexSlot;

typedef struct BlueWakeCoopRuntimeIdentityActorIdSlot {
    uint64_t actor_id;
    uint16_t entry_index_plus_one;
    bool ambiguous;
} BlueWakeCoopRuntimeIdentityActorIdSlot;

typedef struct BlueWakeCoopRuntimeIdentityIndex {
    const BlueWakeCoopRuntimeIdentityEntry* entries;
    uint16_t count;
    bool valid;
    BlueWakeCoopRuntimeIdentityIndexSlot slots[
        BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY];
    // Runtime actor IDs are canonical network identities. Duplicate IDs are
    // retained as ambiguous buckets so a lookup fails closed without
    // disabling the independent guest-pointer index.
    BlueWakeCoopRuntimeIdentityActorIdSlot by_actor_id[
        BLUEWAKE_COOP_RUNTIME_IDENTITY_INDEX_CAPACITY];
} BlueWakeCoopRuntimeIdentityIndex;

// Build an index over the tracker's live entry array. Empty input is valid;
// non-empty input must have a backing array and every guest_actor must be
// nonzero and unique. Any malformed input invalidates the index.
bool bluewake_coop_runtime_identity_index_build(
    BlueWakeCoopRuntimeIdentityIndex* index,
    const BlueWakeCoopRuntimeIdentityEntry* entries, uint16_t count);

// Return the matching entry, or NULL for invalid indexes, zero/missing guest
// pointers, malformed bounds, or a slot that no longer matches its entry.
const BlueWakeCoopRuntimeIdentityEntry*
bluewake_coop_runtime_identity_index_find(
    const BlueWakeCoopRuntimeIdentityIndex* index, uint32_t guest_actor);

// Resolve a canonical runtime actor ID to its unique local guest actor.
// Pending identities with actor_id zero are omitted; duplicate IDs fail closed.
const BlueWakeCoopRuntimeIdentityEntry*
bluewake_coop_runtime_identity_index_find_actor_id(
    const BlueWakeCoopRuntimeIdentityIndex* index, uint64_t actor_id);

#endif
