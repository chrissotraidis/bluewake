// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_ACTOR_BIRTH_H
#define BLUEWAKE_COOP_ACTOR_BIRTH_H

#include <stdbool.h>
#include <stdint.h>

enum {
    BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY = 128,
};

// Correlates a returned game process ID with the creation metadata needed
// when that process later registers an actor pointer. UINT32_MAX as
// parent_process_id denotes a root actor; parent_actor_id is zero for roots.
// signature_id may be zero when an offset-based child factory computes its
// final home position internally or its parent's network identity is not yet
// mapped. Exact process/profile/parent-process correlation still identifies
// that request.
typedef struct BlueWakeCoopActorBirthTicket {
    uint32_t process_id;
    // Exact actor pointer returned by fastCreate; nonzero tickets may tolerate
    // initialization-time changes to signature fields, but only for this actor.
    uint32_t fast_create_actor_pointer;
    uint32_t parent_process_id;
    uint32_t runtime_birth_token;
    uint64_t created_retrace;
    uint64_t signature_id;
    uint16_t profile_name;
    uint64_t parent_actor_id;
    // Intended player owner for ship births; zero means not a ship or unknown.
    uint8_t owner_player;
} BlueWakeCoopActorBirthTicket;

typedef struct BlueWakeCoopActorBirthTickets {
    BlueWakeCoopActorBirthTicket entries[
        BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY];
    uint16_t count;
} BlueWakeCoopActorBirthTickets;

// Record a ticket if all required fields are valid, the process ID is unused,
// and capacity remains. Duplicate process IDs are rejected, never replaced.
bool bluewake_coop_actor_birth_record(
    BlueWakeCoopActorBirthTickets* tickets,
    const BlueWakeCoopActorBirthTicket* ticket);

// Copy a queued ticket without consuming it. This lets snapshot eligibility
// account for an exact just-created actor even before it is near a player.
bool bluewake_coop_actor_birth_peek(
    const BlueWakeCoopActorBirthTickets* tickets, uint32_t process_id,
    BlueWakeCoopActorBirthTicket* ticket_out);

// Recover a runtime child's already-verified network parent from its exact
// returned-process ticket when the parent's live process mapping has retired.
// This is only a candidate identity: callers must still validate the complete
// ticket against the child's final creation signature before binding it.
bool bluewake_coop_actor_birth_resolve_parent(
    const BlueWakeCoopActorBirthTicket* ticket, uint32_t process_id,
    uint32_t parent_process_id, uint16_t profile_name,
    uint64_t* parent_actor_id_out);

// Consume and remove exactly one ticket by process ID. On failure, ticket_out
// is left unchanged. Zero and UINT32_MAX are invalid process IDs.
bool bluewake_coop_actor_birth_consume(
    BlueWakeCoopActorBirthTickets* tickets, uint32_t process_id,
    BlueWakeCoopActorBirthTicket* ticket_out);

// Check a consumed ticket against registration metadata. An unresolved parent
// is accepted only for a signature-less ticket and only after its exact parent
// process ID has been verified by the caller.
bool bluewake_coop_actor_birth_matches(
    const BlueWakeCoopActorBirthTicket* ticket, uint32_t process_id,
    uint32_t parent_process_id, uint16_t profile_name,
    uint64_t signature_id, uint64_t parent_actor_id,
    uint32_t actor_pointer);

// Remove tickets older than max_age_retraces. The caller's retrace counter
// and ticket timestamp must use the same monotonic clock.
void bluewake_coop_actor_birth_expire(
    BlueWakeCoopActorBirthTickets* tickets, uint64_t current_retrace,
    uint64_t max_age_retraces);

// Empty the table. A cleared table can be reused immediately.
void bluewake_coop_actor_birth_clear(BlueWakeCoopActorBirthTickets* tickets);

#endif
