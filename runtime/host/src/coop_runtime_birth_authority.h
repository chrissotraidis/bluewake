// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_RUNTIME_BIRTH_AUTHORITY_H
#define BLUEWAKE_COOP_RUNTIME_BIRTH_AUTHORITY_H

#include "coop_session_store.h"

#include <stdbool.h>
#include <stdint.h>

// Tokens are scoped to (slot, connection generation); slots may independently
// use the same token value. Retaining issued tokens for the authority lifetime
// makes a retry idempotent; the bounded table matches the persisted identity
// history capacity so both limits fail together.
#define BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CAPACITY \
    BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY

typedef struct BlueWakeCoopRuntimeBirthToken {
    uint64_t token;
    uint64_t signature_id;
    uint64_t actor_id;
    uint64_t connection_generation;
    uint16_t slot;
    uint16_t spawn_ordinal;
    bool occupied;
} BlueWakeCoopRuntimeBirthToken;

typedef struct BlueWakeCoopRuntimeBirthAuthority {
    BlueWakeCoopRuntimeIdentityLedger identities;
    uint16_t token_count;
    BlueWakeCoopRuntimeBirthToken tokens[
        BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CAPACITY];
} BlueWakeCoopRuntimeBirthAuthority;

typedef enum BlueWakeCoopRuntimeBirthResult {
    BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED = 0,
    BLUEWAKE_COOP_RUNTIME_BIRTH_REPLAYED,
    BLUEWAKE_COOP_RUNTIME_BIRTH_INVALID,
    BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CONFLICT,
    BLUEWAKE_COOP_RUNTIME_BIRTH_ORDINAL_EXHAUSTED,
    BLUEWAKE_COOP_RUNTIME_BIRTH_CAPACITY_EXHAUSTED,
    BLUEWAKE_COOP_RUNTIME_BIRTH_ID_COLLISION,
} BlueWakeCoopRuntimeBirthResult;

// A NULL ledger initializes an empty authority. A malformed persisted ledger
// fails without changing authority_out.
bool bluewake_coop_runtime_birth_authority_init(
    BlueWakeCoopRuntimeBirthAuthority* authority_out,
    const BlueWakeCoopRuntimeIdentityLedger* restored_ledger);

// Allocates the next ordinal for signature_id. On success, outputs are set;
// on failure they are zeroed. Repeating the same scoped token and signature
// returns the original grant without consuming another ordinal.
BlueWakeCoopRuntimeBirthResult bluewake_coop_runtime_birth_authority_grant(
    BlueWakeCoopRuntimeBirthAuthority* authority,
    uint16_t slot, uint64_t connection_generation, uint64_t token,
    uint64_t signature_id, uint16_t* spawn_ordinal_out,
    uint64_t* actor_id_out);

// Copies the current identity rows for persistence.
bool bluewake_coop_runtime_birth_authority_export_ledger(
    const BlueWakeCoopRuntimeBirthAuthority* authority,
    BlueWakeCoopRuntimeIdentityLedger* ledger_out);

#endif
