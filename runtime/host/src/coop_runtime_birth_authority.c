// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_runtime_birth_authority.h"

#include "coop_actor_lifecycle.h"

#include <string.h>

static bool ledger_is_valid(const BlueWakeCoopRuntimeIdentityLedger* ledger) {
    if (ledger == NULL ||
        ledger->count > BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY)
        return false;
    for (uint16_t i = 0u; i < ledger->count; ++i) {
        const BlueWakeCoopRuntimeIdentityRecord* row = &ledger->records[i];
        if (row->signature_id == 0u ||
            row->actor_id != bluewake_coop_runtime_actor_instance_id(
                row->signature_id, row->spawn_ordinal))
            return false;
        for (uint16_t j = 0u; j < i; ++j) {
            const BlueWakeCoopRuntimeIdentityRecord* prior =
                &ledger->records[j];
            if ((prior->signature_id == row->signature_id &&
                 prior->spawn_ordinal == row->spawn_ordinal) ||
                prior->actor_id == row->actor_id)
                return false;
        }
    }
    return true;
}

bool bluewake_coop_runtime_birth_authority_init(
    BlueWakeCoopRuntimeBirthAuthority* authority_out,
    const BlueWakeCoopRuntimeIdentityLedger* restored_ledger) {
    if (authority_out == NULL) return false;
    BlueWakeCoopRuntimeIdentityLedger empty = {0};
    const BlueWakeCoopRuntimeIdentityLedger* ledger =
        restored_ledger != NULL ? restored_ledger : &empty;
    if (!ledger_is_valid(ledger)) return false;

    if (restored_ledger == &authority_out->identities) {
        // Preserve an aliased ledger input while clearing connection-scoped
        // replay tokens from the previous authority lifetime.
        authority_out->token_count = 0u;
        memset(authority_out->tokens, 0, sizeof(authority_out->tokens));
    } else {
        memset(authority_out, 0, sizeof(*authority_out));
        authority_out->identities = *ledger;
    }
    return true;
}

BlueWakeCoopRuntimeBirthResult bluewake_coop_runtime_birth_authority_grant(
    BlueWakeCoopRuntimeBirthAuthority* authority,
    uint16_t slot, uint64_t connection_generation, uint64_t token,
    uint64_t signature_id, uint16_t* spawn_ordinal_out,
    uint64_t* actor_id_out) {
    if (spawn_ordinal_out != NULL) *spawn_ordinal_out = 0u;
    if (actor_id_out != NULL) *actor_id_out = 0u;
    if (authority == NULL || spawn_ordinal_out == NULL || actor_id_out == NULL ||
        slot >= BLUEWAKE_COOP_PLAYERS || connection_generation == 0u ||
        token == 0u || signature_id == 0u ||
        !ledger_is_valid(&authority->identities) ||
        authority->token_count > BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CAPACITY)
        return BLUEWAKE_COOP_RUNTIME_BIRTH_INVALID;

    for (uint16_t i = 0u; i < authority->token_count; ++i) {
        const BlueWakeCoopRuntimeBirthToken* prior = &authority->tokens[i];
        if (prior->occupied && prior->slot == slot &&
            prior->connection_generation == connection_generation &&
            prior->token == token) {
            if (prior->signature_id != signature_id)
                return BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CONFLICT;
            *spawn_ordinal_out = prior->spawn_ordinal;
            *actor_id_out = prior->actor_id;
            return BLUEWAKE_COOP_RUNTIME_BIRTH_REPLAYED;
        }
    }

    if (authority->identities.count >=
            BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY ||
        authority->token_count >= BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CAPACITY)
        return BLUEWAKE_COOP_RUNTIME_BIRTH_CAPACITY_EXHAUSTED;

    uint32_t next_ordinal = 0u;
    for (uint16_t i = 0u; i < authority->identities.count; ++i) {
        const BlueWakeCoopRuntimeIdentityRecord* row =
            &authority->identities.records[i];
        if (row->signature_id == signature_id) {
            const uint32_t candidate = (uint32_t)row->spawn_ordinal + 1u;
            if (candidate > next_ordinal) next_ordinal = candidate;
        }
    }
    if (next_ordinal > UINT16_MAX)
        return BLUEWAKE_COOP_RUNTIME_BIRTH_ORDINAL_EXHAUSTED;

    const uint16_t ordinal = (uint16_t)next_ordinal;
    const uint64_t actor_id = bluewake_coop_runtime_actor_instance_id(
        signature_id, ordinal);
    for (uint16_t i = 0u; i < authority->identities.count; ++i) {
        const BlueWakeCoopRuntimeIdentityRecord* row =
            &authority->identities.records[i];
        if ((row->signature_id == signature_id &&
             row->spawn_ordinal == ordinal) || row->actor_id == actor_id)
            return BLUEWAKE_COOP_RUNTIME_BIRTH_ID_COLLISION;
    }

    const uint16_t identity_index = authority->identities.count++;
    authority->identities.records[identity_index] =
        (BlueWakeCoopRuntimeIdentityRecord){
            .signature_id = signature_id,
            .actor_id = actor_id,
            .spawn_ordinal = ordinal,
        };
    authority->tokens[authority->token_count++] =
        (BlueWakeCoopRuntimeBirthToken){
            .token = token,
            .signature_id = signature_id,
            .actor_id = actor_id,
            .connection_generation = connection_generation,
            .slot = slot,
            .spawn_ordinal = ordinal,
            .occupied = true,
        };
    *spawn_ordinal_out = ordinal;
    *actor_id_out = actor_id;
    return BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED;
}

bool bluewake_coop_runtime_birth_authority_export_ledger(
    const BlueWakeCoopRuntimeBirthAuthority* authority,
    BlueWakeCoopRuntimeIdentityLedger* ledger_out) {
    if (authority == NULL || ledger_out == NULL ||
        !ledger_is_valid(&authority->identities))
        return false;
    *ledger_out = authority->identities;
    return true;
}
