// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pig_feed_txn.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

static BlueWakeCoopPigFeedStartEvidence start_evidence(uint64_t pig, uint64_t bait,
                                                        uint32_t revision) {
    BlueWakeCoopPigFeedStartEvidence e;
    memset(&e, 0, sizeof(e));
    e.pig_actor_id = pig;
    e.bait_actor_id = bait;
    e.revision = revision;
    memcpy(e.stage_name, "M_NewD2", 7u);
    e.room_id = 2;
    e.pig_active = e.bait_active = e.bait_is_esa = 1u;
    e.pig_feed_mode = 4u;
    e.pig_feed_substate = 0x28u;
    e.pig_authority_slot = e.authenticated_slot = 3u;
    return e;
}

static BlueWakeCoopPigFeedCompleteEvidence complete_evidence(
    uint64_t pig, uint64_t bait, uint32_t revision) {
    BlueWakeCoopPigFeedCompleteEvidence e;
    memset(&e, 0, sizeof(e));
    e.pig_actor_id = pig;
    e.bait_actor_id = bait;
    e.revision = revision;
    memcpy(e.stage_name, "M_NewD2", 7u);
    e.room_id = 2;
    e.pig_active = 1u;
    e.bait_active = 0u;
    e.pig_mode_before = 0x2Bu;
    e.pig_mode_after = 0x2Cu;
    e.pig_authority_slot = e.authenticated_slot = 3u;
    return e;
}

static void test_start_validation_and_authority(void) {
    BlueWakeCoopPigFeedTxnStore store;
    bluewake_coop_pig_feed_txn_init(&store);
    BlueWakeCoopPigFeedStartEvidence e = start_evidence(10u, 20u, 1u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_DUPLICATE);
    e = start_evidence(0u, 21u, 2u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, UINT64_MAX, 2u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 10u, 2u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 22u, 2u); e.pig_active = 0u;
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 22u, 2u); e.bait_active = 0u;
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 22u, 2u); e.bait_is_esa = 0u;
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 22u, 2u); e.pig_feed_mode = 3u;
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 22u, 2u); e.pig_feed_substate = 0x27u;
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 22u, 2u); e.pig_feed_substate = 0x2Cu;
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 22u, 2u); e.pig_authority_slot = 2u;
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_UNAUTHORIZED);
    e = start_evidence(10u, 22u, 2u); e.authenticated_slot = 0u;
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_UNAUTHORIZED);
    e = start_evidence(10u, 22u, 2u); memset(e.stage_name, 0, sizeof(e.stage_name));
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 22u, 2u); e.room_id = -1;
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    e = start_evidence(10u, 22u, 0u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &e) == BLUEWAKE_COOP_PIG_FEED_INVALID);
}

static void test_completion_tombstone_and_replay(void) {
    BlueWakeCoopPigFeedTxnStore store;
    bluewake_coop_pig_feed_txn_init(&store);
    BlueWakeCoopPigFeedStartEvidence s = start_evidence(100u, 200u, 5u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    BlueWakeCoopPigFeedCompleteEvidence c = complete_evidence(100u, 200u, 6u);
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_DUPLICATE);
    c.revision = 7u;
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_STALE);
    c = complete_evidence(100u, 201u, 7u);
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_NOT_FOUND);
    c = complete_evidence(100u, 200u, 7u); c.stage_name[0] = 'X';
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_CONTEXT_CHANGED);
    c = complete_evidence(100u, 200u, 7u); c.room_id++;
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_CONTEXT_CHANGED);
    c = complete_evidence(100u, 200u, 7u); c.bait_active = 1u;
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    c = complete_evidence(100u, 200u, 7u); c.pig_active = 0u;
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    c = complete_evidence(100u, 200u, 7u); c.pig_mode_before = 0x2Au;
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    c = complete_evidence(100u, 200u, 7u); c.pig_mode_after = 0x2Bu;
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_INVALID);
    c = complete_evidence(100u, 200u, 7u); c.authenticated_slot = 4u;
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_UNAUTHORIZED);
    c = complete_evidence(100u, 200u, 7u);
    c.pig_authority_slot = c.authenticated_slot = 4u;
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_UNAUTHORIZED);
    c = complete_evidence(100u, 200u, 4u);
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_STALE);
}

static void test_active_feed_substate_is_monotonic_and_receipt_bound(void) {
    BlueWakeCoopPigFeedTxnStore store;
    bluewake_coop_pig_feed_txn_init(&store);
    BlueWakeCoopPigFeedStartEvidence start = start_evidence(150u, 250u, 10u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &start) ==
           BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 150u, 250u, 10u, start.stage_name, start.room_id, 0x28u, 3u));
    assert(!bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 150u, 250u, 10u, start.stage_name, start.room_id, 0x29u, 3u));

    // A phase change cannot be hidden behind a duplicate revision.
    start.pig_feed_substate = 0x2Bu;
    assert(bluewake_coop_pig_feed_txn_start(&store, &start) ==
           BLUEWAKE_COOP_PIG_FEED_CONFLICT);
    assert(!bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 150u, 250u, 10u, start.stage_name, start.room_id, 0x2Bu, 3u));

    start.revision = 11u;
    assert(bluewake_coop_pig_feed_txn_start(&store, &start) ==
           BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 150u, 250u, 11u, start.stage_name, start.room_id, 0x2Bu, 3u));
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 150u, 250u, 12u, start.stage_name, start.room_id, 0x2Au, 0u));

    // A newer revision must not roll the pig's witnessed phase backward.
    start.revision = 12u;
    start.pig_feed_substate = 0x2Au;
    assert(bluewake_coop_pig_feed_txn_start(&store, &start) ==
           BLUEWAKE_COOP_PIG_FEED_STALE);
    assert(store.records[0].revision == 11u);
    assert(store.records[0].feed_substate == 0x2Bu);

    // An older persisted active row has no phase byte; keep snapshots closed
    // until authenticated evidence refreshes it, even at the same revision.
    store.records[0].feed_substate = 0u;
    assert(!bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 150u, 250u, 11u, start.stage_name, start.room_id, 0x2Bu, 3u));
    start.revision = 11u;
    start.pig_feed_substate = 0x2Bu;
    assert(bluewake_coop_pig_feed_txn_start(&store, &start) ==
           BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 150u, 250u, 11u, start.stage_name, start.room_id, 0x2Bu, 3u));
}

static void test_new_bait_and_one_time_bait_identity(void) {
    BlueWakeCoopPigFeedTxnStore store;
    bluewake_coop_pig_feed_txn_init(&store);
    BlueWakeCoopPigFeedStartEvidence s = start_evidence(300u, 400u, 10u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    BlueWakeCoopPigFeedCompleteEvidence c = complete_evidence(300u, 400u, 11u);
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    s = start_evidence(300u, 401u, 12u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    s = start_evidence(301u, 400u, 1u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_CONFLICT);
}

static void test_stale_revisions_context_and_capacity(void) {
    BlueWakeCoopPigFeedTxnStore store;
    bluewake_coop_pig_feed_txn_init(&store);
    BlueWakeCoopPigFeedStartEvidence s = start_evidence(500u, 600u, 30u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    s = start_evidence(500u, 601u, 29u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_STALE);
    s = start_evidence(500u, 600u, 29u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_STALE);
    s = start_evidence(500u, 601u, 31u); s.stage_name[0] = 'X';
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_CONTEXT_CHANGED);
    BlueWakeCoopPigFeedCompleteEvidence c = complete_evidence(500u, 600u, 31u);
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    s = start_evidence(500u, 601u, 32u); s.stage_name[0] = 'X';
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    s = start_evidence(500u, 602u, 33u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_CONTEXT_CHANGED);
    c = complete_evidence(500u, 601u, 33u);
    assert(bluewake_coop_pig_feed_txn_complete(&store, &c) == BLUEWAKE_COOP_PIG_FEED_CONTEXT_CHANGED);

    bluewake_coop_pig_feed_txn_init(&store);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY; ++i) {
        s = start_evidence(1000u + i, 2000u + i, 1u);
        assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    }
    s = start_evidence(9000u, 9001u, 1u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_CAPACITY);
    assert(store.count == BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY);
    // The final representable ledger slot succeeds; the next transaction
    // fails closed without overwriting any receipt/tombstone.
    bluewake_coop_pig_feed_txn_init(&store);
    for (uint32_t i = 0; i + 1u < BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY; ++i) {
        s = start_evidence(10000u + i, 20000u + i, 1u);
        assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    }
    s = start_evidence(50000u, 60000u, 1u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &s) == BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(store.count == BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY);
}

static void test_snapshot_authorization_tracks_feed_receipt(void) {
    BlueWakeCoopPigFeedTxnStore store;
    bluewake_coop_pig_feed_txn_init(&store);

    BlueWakeCoopPigFeedStartEvidence start = start_evidence(700u, 800u, 40u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &start) ==
           BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 800u, 40u, start.stage_name, start.room_id, 0x28u, 3u));

    start.revision = 41u;
    start.pig_feed_substate = 0x2Bu;
    assert(bluewake_coop_pig_feed_txn_start(&store, &start) ==
           BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(bluewake_coop_pig_feed_txn_start(&store, &start) ==
           BLUEWAKE_COOP_PIG_FEED_DUPLICATE);
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 800u, 41u, start.stage_name, start.room_id, 0x2Bu, 3u));
    // A second scene shard may publish a newer copy of the same authorized
    // pig/bait pose. It may consult the receipt, but cannot replace its owner.
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 800u, 43u, start.stage_name, start.room_id, 0x2Bu, 0u));
    assert(!bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 800u, 40u, start.stage_name, start.room_id, 0x2Bu, 3u));
    assert(!bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 801u, 41u, start.stage_name, start.room_id, 0x2Bu, 3u));
    assert(!bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 800u, 41u, start.stage_name, start.room_id, 0x2Bu, 2u));
    assert(!bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 0u, 41u, start.stage_name, start.room_id, 0x2Cu, 3u));

    BlueWakeCoopPigFeedCompleteEvidence complete =
        complete_evidence(700u, 800u, 42u);
    assert(bluewake_coop_pig_feed_txn_complete(&store, &complete) ==
           BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 0u, 42u, complete.stage_name, complete.room_id,
        0x2Cu, 3u));
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 0u, 43u, complete.stage_name, complete.room_id,
        0x2Cu, 0u));
    assert(!bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 0u, 43u, complete.stage_name, complete.room_id,
        0x2Cu, 3u));
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 0u, 43u, complete.stage_name, complete.room_id,
        0x2Du, 3u));

    start = start_evidence(700u, 801u, 44u);
    assert(bluewake_coop_pig_feed_txn_start(&store, &start) ==
           BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    assert(bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 801u, 44u, start.stage_name, start.room_id, 0x28u, 3u));
    assert(!bluewake_coop_pig_feed_txn_snapshot_authorized(
        &store, 700u, 0u, 45u, complete.stage_name, complete.room_id,
        0x2Du, 3u));
}

static BlueWakeCoopPigCombatEvidence combat_evidence(uint64_t pig,
                                                      uint64_t target,
                                                      uint32_t sequence,
                                                      uint8_t outcome) {
    BlueWakeCoopPigCombatEvidence e;
    memset(&e, 0, sizeof(e));
    e.pig_actor_id = pig;
    e.target_player_actor_id = target;
    e.event_sequence = sequence;
    memcpy(e.stage_name, "M_NewD2", 7u);
    e.room_id = 2;
    e.outcome = outcome;
    e.pig_authority_slot = 1u;
    e.target_player_slot = 2u;
    return e;
}

static void test_pig_combat_receipts_authenticate_target_and_replay(void) {
    BlueWakeCoopPigFeedTxnStore store;
    bluewake_coop_pig_feed_txn_init(&store);
    BlueWakeCoopPigCombatEvidence hit = combat_evidence(
        0x100u, 0x200u, 1u, BLUEWAKE_COOP_PIG_COMBAT_HIT);
    BlueWakeCoopPigCombatAuthenticatedContext auth = {0x100u, 1u, 0x200u, 2u};
    assert(bluewake_coop_pig_combat_receipt_record(&store, &hit, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_ACCEPTED);
    assert(store.combat_receipt_count == 1u);
    assert(bluewake_coop_pig_combat_receipt_record(&store, &hit, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_DUPLICATE);
    assert(store.combat_receipt_count == 1u);

    // Sequence reuse cannot turn a hit into a block or retarget its receipt.
    BlueWakeCoopPigCombatEvidence conflict = hit;
    conflict.outcome = BLUEWAKE_COOP_PIG_COMBAT_BLOCK;
    assert(bluewake_coop_pig_combat_receipt_record(&store, &conflict, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_CONFLICT);
    conflict = hit;
    conflict.target_player_actor_id++;
    assert(bluewake_coop_pig_combat_receipt_record(&store, &conflict, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_UNAUTHORIZED);
    conflict = hit;
    conflict.pig_actor_id++;
    assert(bluewake_coop_pig_combat_receipt_record(&store, &conflict, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_UNAUTHORIZED);

    // Claimed target slot must match the independently authenticated target.
    conflict = combat_evidence(0x100u, 0x200u, 2u,
                               BLUEWAKE_COOP_PIG_COMBAT_BLOCK);
    conflict.target_player_slot = 3u;
    assert(bluewake_coop_pig_combat_receipt_record(&store, &conflict, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_UNAUTHORIZED);
    auth.target_player_slot = 3u;
    conflict.target_player_slot = 2u;
    assert(bluewake_coop_pig_combat_receipt_record(&store, &conflict, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_UNAUTHORIZED);

    auth.target_player_slot = 2u;
    conflict = combat_evidence(0x100u, 0x200u, 2u,
                               BLUEWAKE_COOP_PIG_COMBAT_BLOCK);
    assert(bluewake_coop_pig_combat_receipt_record(&store, &conflict, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_ACCEPTED);
    assert(bluewake_coop_pig_combat_receipt_record(&store, &hit, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_STALE);
    conflict.event_sequence = 3u;
    conflict.room_id = 3;
    assert(bluewake_coop_pig_combat_receipt_record(&store, &conflict, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_ACCEPTED);

    BlueWakeCoopPigCombatEvidence invalid = conflict;
    invalid.outcome = 0u;
    assert(bluewake_coop_pig_combat_receipt_record(&store, &invalid, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_INVALID);
    invalid = conflict;
    invalid.event_sequence = 0u;
    assert(bluewake_coop_pig_combat_receipt_record(&store, &invalid, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_INVALID);
}

static void test_pig_combat_receipts_fail_closed_at_capacity(void) {
    BlueWakeCoopPigFeedTxnStore store;
    bluewake_coop_pig_feed_txn_init(&store);
    for (uint32_t i = 0u; i < BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY; ++i) {
        BlueWakeCoopPigCombatEvidence e = combat_evidence(
            10000u + i, 20000u + i, 1u, BLUEWAKE_COOP_PIG_COMBAT_HIT);
        BlueWakeCoopPigCombatAuthenticatedContext auth = {
            e.pig_actor_id, 1u, e.target_player_actor_id, 2u};
        assert(bluewake_coop_pig_combat_receipt_record(&store, &e, &auth) ==
               BLUEWAKE_COOP_PIG_COMBAT_ACCEPTED);
    }
    BlueWakeCoopPigCombatEvidence full = combat_evidence(
        90000u, 90001u, 1u, BLUEWAKE_COOP_PIG_COMBAT_BLOCK);
    BlueWakeCoopPigCombatAuthenticatedContext auth = {90000u, 1u, 90001u, 2u};
    assert(bluewake_coop_pig_combat_receipt_record(&store, &full, &auth) ==
           BLUEWAKE_COOP_PIG_COMBAT_CAPACITY);
    assert(store.combat_receipt_count ==
           BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY);
}

int main(void) {
    test_start_validation_and_authority();
    test_completion_tombstone_and_replay();
    test_active_feed_substate_is_monotonic_and_receipt_bound();
    test_new_bait_and_one_time_bait_identity();
    test_stale_revisions_context_and_capacity();
    test_snapshot_authorization_tracks_feed_receipt();
    test_pig_combat_receipts_authenticate_target_and_replay();
    test_pig_combat_receipts_fail_closed_at_capacity();
    return 0;
}
