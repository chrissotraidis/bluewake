// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_runtime_birth_authority.h"
#include "coop_actor_lifecycle.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static BlueWakeCoopRuntimeIdentityLedger ledger_with(uint64_t signature,
                                                      uint16_t ordinal) {
    BlueWakeCoopRuntimeIdentityLedger ledger = {0};
    ledger.count = 1u;
    ledger.records[0].signature_id = signature;
    ledger.records[0].spawn_ordinal = ordinal;
    ledger.records[0].actor_id =
        bluewake_coop_runtime_actor_instance_id(signature, ordinal);
    return ledger;
}

static BlueWakeCoopRuntimeBirthResult grant(
    BlueWakeCoopRuntimeBirthAuthority* authority, uint16_t slot,
    uint32_t generation, uint64_t token, uint64_t signature,
    uint16_t* ordinal, uint64_t* actor_id) {
    *ordinal = UINT16_MAX;
    *actor_id = UINT64_MAX;
    return bluewake_coop_runtime_birth_authority_grant(
        authority, slot, generation, token, signature, ordinal, actor_id);
}

static void test_repeated_signatures_and_replay(void) {
    static BlueWakeCoopRuntimeBirthAuthority authority;
    memset(&authority, 0, sizeof(authority));
    assert(bluewake_coop_runtime_birth_authority_init(&authority, NULL));
    uint16_t ordinal;
    uint64_t id;
    assert(grant(&authority, 0u, 1u, 11u, 900u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED);
    assert(ordinal == 0u && id ==
           bluewake_coop_runtime_actor_instance_id(900u, 0u));
    uint16_t replay_ordinal;
    uint64_t replay_id;
    assert(grant(&authority, 0u, 1u, 11u, 900u,
                 &replay_ordinal, &replay_id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_REPLAYED);
    assert(replay_ordinal == ordinal && replay_id == id);
    assert(grant(&authority, 0u, 1u, 12u, 900u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED);
    assert(ordinal == 1u);
    assert(grant(&authority, 0u, 2u, 1u, 900u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED);
    assert(ordinal == 2u);
}

static void test_cross_slot_tokens_and_signature_conflict(void) {
    static BlueWakeCoopRuntimeBirthAuthority authority;
    memset(&authority, 0, sizeof(authority));
    assert(bluewake_coop_runtime_birth_authority_init(&authority, NULL));
    uint16_t ordinal;
    uint64_t id;
    assert(grant(&authority, 0u, 8u, 55u, 901u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED);
    assert(grant(&authority, 1u, 8u, 55u, 901u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED);
    assert(ordinal == 1u);
    assert(grant(&authority, 0u, 8u, 55u, 902u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CONFLICT);
    assert(ordinal == 0u && id == 0u);
}

static void test_server_and_simulator_restart_never_reuse_identity(void) {
    static BlueWakeCoopRuntimeIdentityLedger restored;
    static BlueWakeCoopRuntimeBirthAuthority authority;
    static BlueWakeCoopRuntimeIdentityLedger full;
    restored = ledger_with(903u, 7u);
    memset(&authority, 0, sizeof(authority));
    assert(bluewake_coop_runtime_birth_authority_init(&authority, &restored));
    uint16_t ordinal;
    uint64_t id;
    assert(grant(&authority, 2u, 4u, 1u, 903u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED);
    assert(ordinal == 8u);
    assert(id == bluewake_coop_runtime_actor_instance_id(903u, 8u));
    assert(id != restored.records[0].actor_id);

    // A simulator restart resets its local token counter. The new token value
    // can therefore equal the previous boot's first token, but it must not
    // replay that actor identity across the new connection generation. The
    // restored server ledger remains the authority for the next ordinal.
    const uint64_t first_boot_id = id;
    assert(grant(&authority, 2u, 5u, 1u, 903u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED);
    assert(ordinal == 9u);
    assert(id == bluewake_coop_runtime_actor_instance_id(903u, 9u));
    assert(id != first_boot_id);

    memset(&full, 0, sizeof(full));
    full.count = BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY;
    for (uint16_t i = 0u; i < full.count; ++i) {
        full.records[i].signature_id = (uint64_t)i + 10000u;
        full.records[i].spawn_ordinal = 0u;
        full.records[i].actor_id = bluewake_coop_runtime_actor_instance_id(
            full.records[i].signature_id, 0u);
    }
    assert(bluewake_coop_runtime_birth_authority_init(&authority, &full));
    assert(grant(&authority, 0u, 1u, 2u, 903u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_CAPACITY_EXHAUSTED);
    assert(ordinal == 0u && id == 0u);
}

static void test_validation_exhaustion_and_collisions(void) {
    static BlueWakeCoopRuntimeBirthAuthority authority;
    static BlueWakeCoopRuntimeIdentityLedger exhausted;
    static BlueWakeCoopRuntimeIdentityLedger duplicate;
    static BlueWakeCoopRuntimeBirthAuthority before;
    static BlueWakeCoopRuntimeIdentityLedger collision;
    memset(&authority, 0, sizeof(authority));
    assert(bluewake_coop_runtime_birth_authority_init(&authority, NULL));
    uint16_t ordinal;
    uint64_t id;
    assert(grant(&authority, 4u, 1u, 1u, 1u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_INVALID);
    assert(grant(&authority, 0u, 0u, 1u, 1u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_INVALID);
    assert(grant(&authority, 0u, 1u, 0u, 1u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_INVALID);
    assert(grant(&authority, 0u, 1u, 1u, 0u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_INVALID);

    exhausted = ledger_with(904u, UINT16_MAX);
    assert(bluewake_coop_runtime_birth_authority_init(&authority, &exhausted));
    assert(grant(&authority, 0u, 1u, 1u, 904u, &ordinal, &id) ==
           BLUEWAKE_COOP_RUNTIME_BIRTH_ORDINAL_EXHAUSTED);

    memset(&duplicate, 0, sizeof(duplicate));
    duplicate.count = 2u;
    duplicate.records[0] = ledger_with(905u, 0u).records[0];
    duplicate.records[1] = duplicate.records[0];
    memset(&authority, 0xA5, sizeof(authority));
    before = authority;
    assert(!bluewake_coop_runtime_birth_authority_init(&authority, &duplicate));
    assert(memcmp(&authority, &before, sizeof(authority)) == 0);

    // Corrupt a valid distinct row to force an actor-ID collision; init rejects
    // malformed restored ledgers before any grant can be issued.
    memset(&collision, 0, sizeof(collision));
    collision.count = 2u;
    collision.records[0] = ledger_with(906u, 0u).records[0];
    collision.records[1].signature_id = 907u;
    collision.records[1].spawn_ordinal = 0u;
    collision.records[1].actor_id = collision.records[0].actor_id;
    assert(!bluewake_coop_runtime_birth_authority_init(&authority, &collision));
}

int main(void) {
    test_repeated_signatures_and_replay();
    test_cross_slot_tokens_and_signature_conflict();
    test_server_and_simulator_restart_never_reuse_identity();
    test_validation_exhaustion_and_collisions();
    puts("coop runtime birth authority tests passed");
    return 0;
}
