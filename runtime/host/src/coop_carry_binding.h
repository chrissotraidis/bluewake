// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_CARRY_BINDING_H
#define BLUEWAKE_COOP_CARRY_BINDING_H

#include <stdbool.h>
#include <stdint.h>

// A held-process ID alone can alias Link during actor snapshots. Confirm both
// the process and actor pointer, and never classify Link itself as the prop.
bool bluewake_coop_carry_binding_matches(
    uint32_t held_process_id, uint32_t actor_process_id,
    uint32_t held_actor, uint32_t actor, uint32_t local_link);

// True only when the actor pointer matches but the process ID does not yet
// match. Process IDs are shared by actor instances and cannot establish
// identity alone; callers may use this pointer-backed result as a transition
// hint, never as a stable identity.
bool bluewake_coop_carry_binding_has_partial_match(
    uint32_t held_process_id, uint32_t actor_process_id,
    uint32_t held_actor, uint32_t actor, uint32_t local_link);

// Select a carried actor from a per-frame actor scan. Process IDs may be
// invalid during actor transitions or shared by many rocks; only the exact
// actor pointer stored in Link's held slot may be tagged.
bool bluewake_coop_carry_binding_is_candidate(
    uint32_t held_process_id, uint32_t actor_process_id,
    uint32_t held_actor, uint32_t actor, uint32_t local_link);

// During grab startup the replicated snapshot can still describe a prop as
// loose. The local Link held-actor pointer is authoritative for this process
// and must suppress synthetic remote pickup handling during that window.
bool bluewake_coop_carry_binding_is_locally_held(
    uint32_t local_link, uint32_t held_actor, uint32_t actor);

// Match a cached room-correction entry to the same live actor incarnation.
// Guest pointers are reused, so process and stable network identity must also
// agree before applying carry state captured for an earlier actor.
bool bluewake_coop_carry_binding_identity_matches(
    uint32_t cached_process_id, uint32_t process_id,
    uint64_t cached_actor_id, uint64_t actor_id);

// Permit the retail Link grab unwind only for a local player's exact held
// actor when its unique canonical snapshot is active and names another player.
bool bluewake_coop_local_carry_unwind_may_run(
    bool coop_enabled, bool simulator_mode, bool live_local_link,
    bool exact_actor_identity, bool carry_profile, bool canonical_active,
    uint8_t canonical_carrier, uint8_t local_player);

#endif
