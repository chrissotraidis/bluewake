// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_PICKUP_STATE_H
#define BLUEWAKE_COOP_PICKUP_STATE_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "coop_protocol.h"

typedef enum BlueWakeCoopPickupPhase {
    BLUEWAKE_COOP_PICKUP_PHASE_WAITING = 0,
    BLUEWAKE_COOP_PICKUP_PHASE_REWARDING = 1,
    BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING = 2,
    BLUEWAKE_COOP_PICKUP_PHASE_COMMITTED = 3,
    BLUEWAKE_COOP_PICKUP_PHASE_CANCELLED = 4,
} BlueWakeCoopPickupPhase;

typedef enum BlueWakeCoopPickupAction {
    BLUEWAKE_COOP_PICKUP_ACTION_BLOCK = 0,
    BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION = 1,
    BLUEWAKE_COOP_PICKUP_ACTION_GRANT_REWARD = 2,
    BLUEWAKE_COOP_PICKUP_ACTION_FINALIZE_CLAIM = 3,
} BlueWakeCoopPickupAction;

typedef struct BlueWakeCoopPickupTxn {
    uint64_t entity_id;
    uint64_t last_reservation_retrace;
    uint64_t last_finalization_retrace;
    uint64_t last_award_receipt_retrace;
    uint64_t reward_before_sequence;
    uint16_t reward_before_rupees;
    uint16_t reward_before_maximum_health;
    uint8_t reward_before_resources[BLUEWAKE_COOP_PROGRESS_RESOURCES];
    uint8_t reward_before_stage_slot;
    uint8_t reward_before_stage_keys;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int8_t room;
    uint8_t item_number;
    uint8_t phase;
    uint8_t reward_depth;
    bool valid;
    bool reservation_requested;
    bool finalization_submitted;
    bool reward_before_snapshot_valid;
    bool reward_before_stage_key_valid;
    bool award_evidence_valid;
} BlueWakeCoopPickupTxn;

// Resolve the local itemGetExecute gate against the latest canonical object.
// Repeated calls for the same actor are blocked while a reward is underway;
// paired rewards on separate ITEM actors must reserve their own identities.
BlueWakeCoopPickupAction bluewake_coop_pickup_begin(
    BlueWakeCoopPickupTxn* txn, uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t item_number, uint8_t canonical_kind, uint32_t canonical_value,
    uint8_t local_slot, uint64_t retrace);

// Returns true exactly once, when the outermost itemGetExecute call returns.
bool bluewake_coop_pickup_complete(BlueWakeCoopPickupTxn* txn,
    uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room);

void bluewake_coop_pickup_mark_committed(BlueWakeCoopPickupTxn* txn);
// Cancel an in-flight reservation before retail reward execution when a newer
// actor snapshot proves that the item was picked up as a physical prop.
bool bluewake_coop_pickup_cancel_before_reward(BlueWakeCoopPickupTxn* txn,
                                               uint64_t entity_id);
// Small Key itemGetExecute only starts the get-demo. Permit its pickup claim
// to finalize only after the caller proves the exact delayed award transition.
bool bluewake_coop_pickup_note_award_evidence(
    BlueWakeCoopPickupTxn* txn, uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t item_number, uint8_t stage_slot, uint64_t before_sequence,
    uint64_t after_sequence, uint8_t before_stage_keys,
    uint8_t after_stage_keys);
bool bluewake_coop_pickup_finalization_due(
    const BlueWakeCoopPickupTxn* txn, uint64_t retrace);
void bluewake_coop_pickup_note_finalization(
    BlueWakeCoopPickupTxn* txn, uint64_t retrace);

// Select a finalizing reward transaction. A nonzero entity ID binds the
// lookup to the exact placed pickup; zero is reserved for deferred callbacks
// that have no actor identity and therefore require a unique scene/item match.
// Ambiguous or malformed matches fail closed.
BlueWakeCoopPickupTxn* bluewake_coop_pickup_find_finalizing(
    BlueWakeCoopPickupTxn* transactions, size_t transaction_count,
    uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t item_number);

#endif
