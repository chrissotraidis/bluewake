// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_birth.h"

#include <string.h>

bool bluewake_coop_actor_birth_record(
    BlueWakeCoopActorBirthTickets* tickets,
    const BlueWakeCoopActorBirthTicket* ticket) {
    if (tickets == NULL || ticket == NULL || ticket->process_id == 0u ||
        ticket->process_id == UINT32_MAX || ticket->profile_name == 0u ||
        tickets->count > BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY)
        return false;

    for (uint16_t i = 0u; i < tickets->count; ++i)
        if (tickets->entries[i].process_id == ticket->process_id)
            return false;

    if (tickets->count == BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY)
        return false;

    tickets->entries[tickets->count++] = *ticket;
    return true;
}

bool bluewake_coop_actor_birth_peek(
    const BlueWakeCoopActorBirthTickets* tickets, uint32_t process_id,
    BlueWakeCoopActorBirthTicket* ticket_out) {
    if (tickets == NULL || process_id == 0u || process_id == UINT32_MAX ||
        ticket_out == NULL ||
        tickets->count > BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY)
        return false;

    for (uint16_t i = 0u; i < tickets->count; ++i) {
        if (tickets->entries[i].process_id != process_id)
            continue;
        *ticket_out = tickets->entries[i];
        return true;
    }
    return false;
}

bool bluewake_coop_actor_birth_resolve_parent(
    const BlueWakeCoopActorBirthTicket* ticket, uint32_t process_id,
    uint32_t parent_process_id, uint16_t profile_name,
    uint64_t* parent_actor_id_out) {
    if (parent_actor_id_out != NULL)
        *parent_actor_id_out = 0u;
    if (ticket == NULL || parent_actor_id_out == NULL ||
        process_id == 0u || process_id == UINT32_MAX ||
        parent_process_id == 0u || parent_process_id == UINT32_MAX ||
        profile_name == 0u || ticket->process_id != process_id ||
        ticket->parent_process_id != parent_process_id ||
        ticket->profile_name != profile_name ||
        ticket->parent_actor_id == 0u)
        return false;

    *parent_actor_id_out = ticket->parent_actor_id;
    return true;
}

bool bluewake_coop_actor_birth_consume(
    BlueWakeCoopActorBirthTickets* tickets, uint32_t process_id,
    BlueWakeCoopActorBirthTicket* ticket_out) {
    if (tickets == NULL || process_id == 0u || process_id == UINT32_MAX ||
        ticket_out == NULL ||
        tickets->count > BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY)
        return false;

    uint16_t index = 0u;
    while (index < tickets->count &&
           tickets->entries[index].process_id != process_id)
        ++index;
    if (index == tickets->count)
        return false;

    const BlueWakeCoopActorBirthTicket consumed = tickets->entries[index];
    --tickets->count;
    if (index < tickets->count)
        memmove(&tickets->entries[index], &tickets->entries[index + 1u],
                (size_t)(tickets->count - index) * sizeof(tickets->entries[0]));
    memset(&tickets->entries[tickets->count], 0,
           sizeof(tickets->entries[tickets->count]));
    *ticket_out = consumed;
    return true;
}

bool bluewake_coop_actor_birth_matches(
    const BlueWakeCoopActorBirthTicket* ticket, uint32_t process_id,
    uint32_t parent_process_id, uint16_t profile_name,
    uint64_t signature_id, uint64_t parent_actor_id,
    uint32_t actor_pointer) {
    // Registration metadata crosses a guest-hook boundary. Root factories
    // use parent process ID zero, so validate process/profile identities
    // without treating that root marker as malformed.
    if (ticket == NULL || process_id == 0u || process_id == UINT32_MAX ||
        ticket->process_id == 0u || ticket->process_id == UINT32_MAX ||
        profile_name == 0u || ticket->profile_name == 0u ||
        ticket->process_id != process_id ||
        ticket->parent_process_id != parent_process_id ||
        ticket->profile_name != profile_name)
        return false;

    if (ticket->fast_create_actor_pointer != 0u) {
        if (ticket->fast_create_actor_pointer != actor_pointer)
            return false;
    } else if (ticket->signature_id != 0u &&
               ticket->signature_id != signature_id) {
        return false;
    }

    if (ticket->parent_actor_id == parent_actor_id)
        return true;
    return ticket->signature_id == 0u &&
        ticket->parent_actor_id == 0u;
}

void bluewake_coop_actor_birth_expire(
    BlueWakeCoopActorBirthTickets* tickets, uint64_t current_retrace,
    uint64_t max_age_retraces) {
    if (tickets == NULL ||
        tickets->count > BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY)
        return;

    uint16_t index = 0u;
    while (index < tickets->count) {
        const uint64_t created = tickets->entries[index].created_retrace;
        const bool expired = current_retrace >= created &&
            current_retrace - created > max_age_retraces;
        if (!expired) {
            ++index;
            continue;
        }
        --tickets->count;
        if (index < tickets->count)
            memmove(&tickets->entries[index], &tickets->entries[index + 1u],
                    (size_t)(tickets->count - index) *
                        sizeof(tickets->entries[0]));
        memset(&tickets->entries[tickets->count], 0,
               sizeof(tickets->entries[tickets->count]));
    }
}

void bluewake_coop_actor_birth_clear(BlueWakeCoopActorBirthTickets* tickets) {
    if (tickets != NULL)
        memset(tickets, 0, sizeof(*tickets));
}
