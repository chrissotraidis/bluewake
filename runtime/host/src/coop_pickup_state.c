// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pickup_state.h"

#include <string.h>

enum { BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER = 0x15u };

static bool award_evidence_required(const BlueWakeCoopPickupTxn* txn) {
    return txn != NULL &&
        txn->item_number == BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER;
}

static bool same_entity(const BlueWakeCoopPickupTxn* txn,
                        uint64_t entity_id,
                        const uint8_t stage_name[
                            BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room) {
    return txn->valid && txn->entity_id == entity_id && txn->room == room &&
        memcmp(txn->stage_name, stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
}

static BlueWakeCoopPickupAction request_reservation(
    BlueWakeCoopPickupTxn* txn, uint64_t retrace) {
    if (txn->reservation_requested && retrace >= txn->last_reservation_retrace &&
        retrace - txn->last_reservation_retrace < 60u)
        return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;
    txn->reservation_requested = true;
    txn->last_reservation_retrace = retrace;
    return BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION;
}

BlueWakeCoopPickupAction bluewake_coop_pickup_begin(
    BlueWakeCoopPickupTxn* txn, uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t item_number, uint8_t canonical_kind, uint32_t canonical_value,
    uint8_t local_slot, uint64_t retrace) {
    if (txn == NULL || entity_id == 0u || stage_name == NULL ||
        local_slot >= BLUEWAKE_COOP_PLAYERS)
        return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;

    if (!same_entity(txn, entity_id, stage_name, room)) {
        // Never evict a transaction after the game has already granted the
        // item. Doing so could reopen the duplicate-reward window.
        if (txn->valid && txn->phase != BLUEWAKE_COOP_PICKUP_PHASE_WAITING &&
            txn->phase != BLUEWAKE_COOP_PICKUP_PHASE_COMMITTED &&
            txn->phase != BLUEWAKE_COOP_PICKUP_PHASE_CANCELLED)
            return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;
        memset(txn, 0, sizeof(*txn));
        txn->entity_id = entity_id;
        txn->room = room;
        txn->item_number = item_number;
        memcpy(txn->stage_name, stage_name, sizeof(txn->stage_name));
        txn->valid = true;
    }

    if (canonical_kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM) {
        // The actor identity alone is not enough to identify the reward: a
        // delayed/replayed receipt for a different item must not consume this
        // transaction or suppress its still-valid reservation response.
        if (BLUEWAKE_COOP_PICKUP_ITEM_VALUE(canonical_value) !=
            txn->item_number)
            return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;
        txn->phase = BLUEWAKE_COOP_PICKUP_PHASE_COMMITTED;
        txn->reward_depth = 0u;
        return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;
    }

    if (txn->phase == BLUEWAKE_COOP_PICKUP_PHASE_COMMITTED)
        return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;

    // Cancellation means actor evidence identified a physical prop rather
    // than a retail reward. A delayed reservation response for this same
    // actor must not revive the reward path.
    if (txn->phase == BLUEWAKE_COOP_PICKUP_PHASE_CANCELLED)
        return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;

    if (txn->phase == BLUEWAKE_COOP_PICKUP_PHASE_REWARDING) {
        // itemGetExecute marks this actor's item status before dispatching the
        // reward and returns immediately if recursively called on that actor.
        // Paired rewards call itemGetExecute on another ITEM actor and require
        // their own identity and reservation. Re-entry here is a duplicate or
        // mismatched callback, never another grant under this transaction.
        return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;
    }

    if (canonical_kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED) {
        const uint32_t claimant = (canonical_value >> 8) & 0xFFu;
        if (claimant != (uint32_t)local_slot + 1u ||
            BLUEWAKE_COOP_PICKUP_ITEM_VALUE(canonical_value) !=
                txn->item_number)
            return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;
        txn->reservation_requested = false;
        if (txn->phase == BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING)
            return !award_evidence_required(txn) || txn->award_evidence_valid
                ? BLUEWAKE_COOP_PICKUP_ACTION_FINALIZE_CLAIM
                : BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;
        // The reservation belongs to the item captured when the pickup first
        // requested authority. A reordered callback for a different item
        // must not turn that reservation into a grant for the wrong reward.
        if (item_number != txn->item_number)
            return BLUEWAKE_COOP_PICKUP_ACTION_BLOCK;
        txn->phase = BLUEWAKE_COOP_PICKUP_PHASE_REWARDING;
        txn->reward_depth = 1u;
        return BLUEWAKE_COOP_PICKUP_ACTION_GRANT_REWARD;
    }

    // If the game reward already ran but its claim event was lost or the
    // reservation was released, reacquire authority without granting again.
    if (txn->phase == BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING)
        return request_reservation(txn, retrace);

    return request_reservation(txn, retrace);
}

bool bluewake_coop_pickup_complete(BlueWakeCoopPickupTxn* txn,
    uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room) {
    if (!same_entity(txn, entity_id, stage_name, room) ||
        txn->phase != BLUEWAKE_COOP_PICKUP_PHASE_REWARDING ||
        txn->reward_depth == 0u)
        return false;
    --txn->reward_depth;
    if (txn->reward_depth != 0u)
        return false;
    txn->phase = BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING;
    return true;
}

void bluewake_coop_pickup_mark_committed(BlueWakeCoopPickupTxn* txn) {
    if (txn == NULL || !txn->valid)
        return;
    txn->phase = BLUEWAKE_COOP_PICKUP_PHASE_COMMITTED;
    txn->reward_depth = 0u;
}

bool bluewake_coop_pickup_cancel_before_reward(BlueWakeCoopPickupTxn* txn,
                                               uint64_t entity_id) {
    if (txn == NULL || !txn->valid || txn->entity_id != entity_id ||
        txn->phase != BLUEWAKE_COOP_PICKUP_PHASE_REWARDING ||
        txn->reward_depth != 1u)
        return false;
    txn->phase = BLUEWAKE_COOP_PICKUP_PHASE_CANCELLED;
    txn->reward_depth = 0u;
    txn->reservation_requested = false;
    txn->finalization_submitted = false;
    txn->award_evidence_valid = false;
    return true;
}

bool bluewake_coop_pickup_note_award_evidence(
    BlueWakeCoopPickupTxn* txn, uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t item_number, uint8_t stage_slot, uint64_t before_sequence,
    uint64_t after_sequence, uint8_t before_stage_keys,
    uint8_t after_stage_keys) {
    if (!same_entity(txn, entity_id, stage_name, room) ||
        !award_evidence_required(txn) ||
        item_number != txn->item_number ||
        txn->phase != BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING ||
        !txn->reward_before_stage_key_valid ||
        stage_slot != txn->reward_before_stage_slot ||
        before_sequence != txn->reward_before_sequence ||
        before_stage_keys != txn->reward_before_stage_keys ||
        after_sequence <= before_sequence || before_stage_keys == UINT8_MAX ||
        after_stage_keys != (uint8_t)(before_stage_keys + 1u))
        return false;
    txn->award_evidence_valid = true;
    return true;
}

bool bluewake_coop_pickup_finalization_due(
    const BlueWakeCoopPickupTxn* txn, uint64_t retrace) {
    return txn != NULL && txn->valid &&
        txn->phase == BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING &&
        (!award_evidence_required(txn) || txn->award_evidence_valid) &&
        (!txn->finalization_submitted ||
         retrace < txn->last_finalization_retrace ||
         retrace - txn->last_finalization_retrace >= 60u);
}

void bluewake_coop_pickup_note_finalization(
    BlueWakeCoopPickupTxn* txn, uint64_t retrace) {
    if (txn == NULL || txn->phase != BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING)
        return;
    txn->last_finalization_retrace = retrace;
    txn->finalization_submitted = true;
}

BlueWakeCoopPickupTxn* bluewake_coop_pickup_find_finalizing(
    BlueWakeCoopPickupTxn* transactions, size_t transaction_count,
    uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t item_number) {
    if (transactions == NULL || stage_name == NULL || item_number == 0u)
        return NULL;
    BlueWakeCoopPickupTxn* match = NULL;
    for (size_t i = 0u; i < transaction_count; ++i) {
        BlueWakeCoopPickupTxn* txn = &transactions[i];
        if (!txn->valid || txn->phase != BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING ||
            txn->item_number != item_number || txn->room != room ||
            (entity_id != 0u && txn->entity_id != entity_id) ||
            memcmp(txn->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        if (match != NULL)
            return NULL;
        match = txn;
    }
    return match;
}
