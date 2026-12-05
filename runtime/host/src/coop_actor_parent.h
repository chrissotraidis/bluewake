// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_ACTOR_PARENT_H
#define BLUEWAKE_COOP_ACTOR_PARENT_H

#include <stdbool.h>
#include <stdint.h>

enum { BLUEWAKE_COOP_ACTOR_PARENT_CAPACITY = 512 };
enum { BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY = 1024 };
enum { BLUEWAKE_COOP_ACTOR_PENDING_CAPACITY = 255 };
enum { BLUEWAKE_COOP_ACTOR_PARENT_REJECT_CACHE_CAPACITY = 512 };
enum { BLUEWAKE_COOP_ACTOR_PARENT_REJECT_INDEX_CAPACITY = 1024 };

typedef struct BlueWakeCoopActorParentEntry {
    uint32_t process_id;
    uint32_t guest_actor;
    uint64_t actor_id;
} BlueWakeCoopActorParentEntry;

typedef struct BlueWakeCoopActorParentRejection {
    uint32_t process_id;
    uint32_t guest_actor;
    uint64_t actor_id;
    uint64_t retry_after_retrace;
} BlueWakeCoopActorParentRejection;

typedef struct BlueWakeCoopActorParentMap {
    BlueWakeCoopActorParentEntry entries[
        BLUEWAKE_COOP_ACTOR_PARENT_CAPACITY];
    uint16_t count;
    // Rebuilt only when the canonical entry set changes. The actor execute
    // hook performs these lookups repeatedly, so keep guest/process/network
    // identity resolution constant-time in the steady state.
    uint16_t process_index[BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY];
    uint16_t guest_index[BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY];
    uint16_t actor_index[BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY];
    uint16_t indexed_count;
    bool indexes_valid;
    // Actor execute hooks can retry the same contradictory mapping every
    // frame. Cache exact rejected tuples until the map changes, so that a
    // stable conflict does not rescan all live mappings indefinitely.
    BlueWakeCoopActorParentRejection rejected[
        BLUEWAKE_COOP_ACTOR_PARENT_REJECT_CACHE_CAPACITY];
    // Rejections can approach the number of actors in a scene. Keep lookup
    // constant-time so suppressing repeated failures does not itself become
    // a per-actor linear scan every frame.
    uint16_t rejected_index[BLUEWAKE_COOP_ACTOR_PARENT_REJECT_INDEX_CAPACITY];
    uint16_t rejected_count;
    uint16_t rejected_next;
} BlueWakeCoopActorParentMap;

typedef struct BlueWakeCoopPendingActor {
    uint32_t guest_actor;
    uint32_t parent_process_id;
} BlueWakeCoopPendingActor;

typedef struct BlueWakeCoopPendingActors {
    BlueWakeCoopPendingActor entries[BLUEWAKE_COOP_ACTOR_PENDING_CAPACITY];
    uint16_t count;
} BlueWakeCoopPendingActors;

// Record only validated, stable network identities. Process IDs and guest
// pointers stay in this per-game-instance map and are never serialized.
bool bluewake_coop_actor_parent_bind(BlueWakeCoopActorParentMap* map,
    uint32_t process_id, uint32_t guest_actor, uint64_t actor_id);
bool bluewake_coop_actor_parent_rejection_cached(
    const BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint32_t guest_actor, uint64_t actor_id);
bool bluewake_coop_actor_parent_rejection_retry_due(
    BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint32_t guest_actor, uint64_t actor_id, uint64_t retrace,
    uint64_t retry_interval);
bool bluewake_coop_actor_parent_rejection_forget(
    BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint32_t guest_actor, uint64_t actor_id);
bool bluewake_coop_actor_parent_id_for_process(
    const BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint64_t* actor_id_out);
// Resolve a process only when exactly one live binding names it. Both outputs
// are cleared on failure; callers must still validate the guest actor profile
// and current process field before using the stable ID.
bool bluewake_coop_actor_parent_resolve_process(
    const BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint32_t* guest_actor_out, uint64_t* actor_id_out);
bool bluewake_coop_actor_parent_process_for_id(
    const BlueWakeCoopActorParentMap* map, uint64_t actor_id,
    uint32_t* process_id_out);
bool bluewake_coop_actor_parent_forget(BlueWakeCoopActorParentMap* map,
    uint32_t guest_actor);
void bluewake_coop_actor_parent_reset(BlueWakeCoopActorParentMap* map);

// Keep actor registrations whose parent process has not acquired a network
// identity yet. Retry them in dependency order as parent mappings appear.
bool bluewake_coop_actor_pending_add(BlueWakeCoopPendingActors* pending,
    uint32_t guest_actor, uint32_t parent_process_id);
bool bluewake_coop_actor_pending_take_resolvable(
    BlueWakeCoopPendingActors* pending,
    const BlueWakeCoopActorParentMap* parents, uint32_t* guest_actor_out);
bool bluewake_coop_actor_pending_forget(BlueWakeCoopPendingActors* pending,
    uint32_t guest_actor);
void bluewake_coop_actor_pending_reset(BlueWakeCoopPendingActors* pending);

#endif
