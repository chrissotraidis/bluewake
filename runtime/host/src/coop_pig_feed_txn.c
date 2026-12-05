// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pig_feed_txn.h"

#include <string.h>

enum { PIG_FEED_UNUSED = 0, PIG_FEED_ACTIVE = 1, PIG_FEED_COMPLETED = 2 };

static int valid_actor_id(uint64_t actor_id) {
    return actor_id != 0u && actor_id != UINT64_MAX;
}

static int valid_slot(uint8_t slot) { return slot >= 1u && slot <= 4u; }

static int authorized(uint8_t owner, uint8_t authenticated) {
    return valid_slot(owner) && valid_slot(authenticated) && owner == authenticated;
}

void bluewake_coop_pig_feed_txn_init(BlueWakeCoopPigFeedTxnStore* store) {
    if (store != NULL)
        memset(store, 0, sizeof(*store));
}

static BlueWakeCoopPigFeedRecord* find_pair(BlueWakeCoopPigFeedTxnStore* store,
                                             uint64_t pig_id, uint64_t bait_id) {
    for (uint32_t i = 0; i < store->count; ++i) {
        BlueWakeCoopPigFeedRecord* record = &store->records[i];
        if (record->pig_actor_id == pig_id && record->bait_actor_id == bait_id)
            return record;
    }
    return NULL;
}

static uint32_t latest_pig_revision(const BlueWakeCoopPigFeedTxnStore* store,
                                    uint64_t pig_id) {
    uint32_t latest = 0u;
    for (uint32_t i = 0; i < store->count; ++i) {
        const BlueWakeCoopPigFeedRecord* record = &store->records[i];
        if (record->pig_actor_id == pig_id && record->revision > latest)
            latest = record->revision;
    }
    return latest;
}

static int bait_was_used(const BlueWakeCoopPigFeedTxnStore* store,
                         uint64_t bait_id) {
    for (uint32_t i = 0; i < store->count; ++i) {
        if (store->records[i].bait_actor_id == bait_id)
            return 1;
    }
    return 0;
}

BlueWakeCoopPigFeedResult bluewake_coop_pig_feed_txn_start(
    BlueWakeCoopPigFeedTxnStore* store,
    const BlueWakeCoopPigFeedStartEvidence* evidence) {
    if (store == NULL || evidence == NULL ||
        store->count > BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY ||
        !valid_actor_id(evidence->pig_actor_id) ||
        !valid_actor_id(evidence->bait_actor_id) ||
        evidence->pig_actor_id == evidence->bait_actor_id ||
        !bluewake_coop_stage_name_valid(evidence->stage_name) ||
        evidence->revision == 0u ||
        evidence->room_id < 0 || evidence->pig_active != 1u ||
        evidence->bait_active != 1u || evidence->pig_feed_mode != 4u ||
        evidence->pig_feed_substate < 0x28u ||
        evidence->pig_feed_substate > 0x2Bu ||
        evidence->bait_is_esa != 1u)
        return BLUEWAKE_COOP_PIG_FEED_INVALID;
    if (!authorized(evidence->pig_authority_slot, evidence->authenticated_slot))
        return BLUEWAKE_COOP_PIG_FEED_UNAUTHORIZED;

    BlueWakeCoopPigFeedRecord* existing =
        find_pair(store, evidence->pig_actor_id, evidence->bait_actor_id);
    if (existing != NULL) {
        if (existing->state != PIG_FEED_ACTIVE ||
            existing->authority_slot != evidence->authenticated_slot)
            return evidence->revision <= existing->revision
                       ? BLUEWAKE_COOP_PIG_FEED_STALE
                       : BLUEWAKE_COOP_PIG_FEED_CONFLICT;
        if (memcmp(existing->stage_name, evidence->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            existing->room_id != evidence->room_id)
            return BLUEWAKE_COOP_PIG_FEED_CONTEXT_CHANGED;
        if (existing->feed_substate != 0u &&
            evidence->pig_feed_substate < existing->feed_substate)
            return BLUEWAKE_COOP_PIG_FEED_STALE;
        if (evidence->revision < existing->revision)
            return BLUEWAKE_COOP_PIG_FEED_STALE;
        if (evidence->revision == existing->revision) {
            if (existing->feed_substate == 0u) {
                existing->feed_substate = evidence->pig_feed_substate;
                return BLUEWAKE_COOP_PIG_FEED_ACCEPTED;
            }
            return evidence->pig_feed_substate == existing->feed_substate
                       ? BLUEWAKE_COOP_PIG_FEED_DUPLICATE
                       : BLUEWAKE_COOP_PIG_FEED_CONFLICT;
        }
        existing->revision = evidence->revision;
        existing->feed_substate = evidence->pig_feed_substate;
        return BLUEWAKE_COOP_PIG_FEED_ACCEPTED;
    }
    if (evidence->revision <= latest_pig_revision(store, evidence->pig_actor_id))
        return BLUEWAKE_COOP_PIG_FEED_STALE;
    for (uint32_t i = 0; i < store->count; ++i) {
        const BlueWakeCoopPigFeedRecord* record = &store->records[i];
        if (record->pig_actor_id != evidence->pig_actor_id ||
            record->state != PIG_FEED_ACTIVE)
            continue;
        if (memcmp(record->stage_name, evidence->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            record->room_id != evidence->room_id)
            return BLUEWAKE_COOP_PIG_FEED_CONTEXT_CHANGED;
        // Only one bait can be in flight for a pig. A later meal can start
        // after this pair has transitioned to its completion tombstone.
        return BLUEWAKE_COOP_PIG_FEED_CONFLICT;
    }
    if (bait_was_used(store, evidence->bait_actor_id))
        return BLUEWAKE_COOP_PIG_FEED_CONFLICT;
    if (store->count == BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY)
        return BLUEWAKE_COOP_PIG_FEED_CAPACITY;

    BlueWakeCoopPigFeedRecord* record = &store->records[store->count++];
    record->pig_actor_id = evidence->pig_actor_id;
    record->bait_actor_id = evidence->bait_actor_id;
    record->revision = evidence->revision;
    memcpy(record->stage_name, evidence->stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    record->room_id = evidence->room_id;
    record->state = PIG_FEED_ACTIVE;
    record->authority_slot = evidence->pig_authority_slot;
    record->feed_substate = evidence->pig_feed_substate;
    return BLUEWAKE_COOP_PIG_FEED_ACCEPTED;
}

bool bluewake_coop_pig_feed_txn_snapshot_authorized(
    const BlueWakeCoopPigFeedTxnStore* store, uint64_t pig_actor_id,
    uint64_t bait_actor_id, uint32_t revision,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int32_t room_id,
    uint8_t pig_mode, uint8_t authority_slot) {
    if (store == NULL || store->count > BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY ||
        !valid_actor_id(pig_actor_id) || revision == 0u ||
        !bluewake_coop_stage_name_valid(stage_name) || room_id < 0 ||
        (authority_slot != 0u && !valid_slot(authority_slot)) ||
        pig_mode < 0x28u || pig_mode > 0x31u)
        return false;

    const BlueWakeCoopPigFeedRecord* match = NULL;
    if (pig_mode <= 0x2Bu) {
        if (!valid_actor_id(bait_actor_id) || pig_actor_id == bait_actor_id)
            return false;
        for (uint32_t i = 0u; i < store->count; ++i) {
            const BlueWakeCoopPigFeedRecord* record = &store->records[i];
            if (record->pig_actor_id == pig_actor_id &&
                record->bait_actor_id == bait_actor_id &&
                record->state == PIG_FEED_ACTIVE &&
                record->feed_substate >= 0x28u &&
                pig_mode <= record->feed_substate) {
                match = record;
                break;
            }
        }
    } else {
        if (bait_actor_id != 0u)
            return false;
        for (uint32_t i = 0u; i < store->count; ++i) {
            const BlueWakeCoopPigFeedRecord* record = &store->records[i];
            if (record->pig_actor_id == pig_actor_id &&
                record->state == PIG_FEED_ACTIVE)
                return false;
            if (record->pig_actor_id == pig_actor_id &&
                record->state == PIG_FEED_COMPLETED &&
                (match == NULL || record->revision > match->revision))
                match = record;
        }
    }
    const bool revision_matches = pig_mode == 0x2Cu
        ? match != NULL && (authority_slot == 0u
                                ? revision >= match->revision
                                : match->revision == revision)
        : match != NULL && match->revision <= revision;
    return revision_matches &&
        (authority_slot == 0u || match->authority_slot == authority_slot) &&
        match->room_id == room_id &&
        memcmp(match->stage_name, stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
}

BlueWakeCoopPigFeedResult bluewake_coop_pig_feed_txn_complete(
    BlueWakeCoopPigFeedTxnStore* store,
    const BlueWakeCoopPigFeedCompleteEvidence* evidence) {
    if (store == NULL || evidence == NULL ||
        store->count > BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY ||
        !valid_actor_id(evidence->pig_actor_id) ||
        !valid_actor_id(evidence->bait_actor_id) ||
        evidence->pig_actor_id == evidence->bait_actor_id ||
        !bluewake_coop_stage_name_valid(evidence->stage_name) ||
        evidence->revision == 0u ||
        evidence->room_id < 0 || evidence->pig_active != 1u ||
        evidence->bait_active != 0u || evidence->pig_mode_before != 0x2Bu ||
        evidence->pig_mode_after != 0x2Cu)
        return BLUEWAKE_COOP_PIG_FEED_INVALID;
    if (!authorized(evidence->pig_authority_slot, evidence->authenticated_slot))
        return BLUEWAKE_COOP_PIG_FEED_UNAUTHORIZED;

    BlueWakeCoopPigFeedRecord* record =
        find_pair(store, evidence->pig_actor_id, evidence->bait_actor_id);
    if (record == NULL)
        return BLUEWAKE_COOP_PIG_FEED_NOT_FOUND;
    if (memcmp(record->stage_name, evidence->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
        record->room_id != evidence->room_id)
        return BLUEWAKE_COOP_PIG_FEED_CONTEXT_CHANGED;
    if (record->authority_slot != evidence->authenticated_slot)
        return BLUEWAKE_COOP_PIG_FEED_UNAUTHORIZED;
    if (record->state == PIG_FEED_COMPLETED) {
        if (record->revision == evidence->revision &&
            record->completion_mode_before == evidence->pig_mode_before &&
            record->completion_mode_after == evidence->pig_mode_after)
            return BLUEWAKE_COOP_PIG_FEED_DUPLICATE;
        return BLUEWAKE_COOP_PIG_FEED_STALE;
    }
    if (record->state != PIG_FEED_ACTIVE)
        return BLUEWAKE_COOP_PIG_FEED_INVALID;
    if (evidence->revision <= record->revision ||
        evidence->revision <= latest_pig_revision(store, evidence->pig_actor_id))
        return BLUEWAKE_COOP_PIG_FEED_STALE;

    record->revision = evidence->revision;
    record->state = PIG_FEED_COMPLETED;
    record->completion_mode_before = evidence->pig_mode_before;
    record->completion_mode_after = evidence->pig_mode_after;
    return BLUEWAKE_COOP_PIG_FEED_ACCEPTED;
}

static int pig_combat_evidence_equal(
    const BlueWakeCoopPigCombatEvidence* a,
    const BlueWakeCoopPigCombatEvidence* b) {
    return a->pig_actor_id == b->pig_actor_id &&
           a->target_player_actor_id == b->target_player_actor_id &&
           a->event_sequence == b->event_sequence &&
           memcmp(a->stage_name, b->stage_name,
                  BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
           a->room_id == b->room_id && a->outcome == b->outcome &&
           a->pig_authority_slot == b->pig_authority_slot &&
           a->target_player_slot == b->target_player_slot;
}

BlueWakeCoopPigCombatResult bluewake_coop_pig_combat_receipt_record(
    BlueWakeCoopPigFeedTxnStore* store,
    const BlueWakeCoopPigCombatEvidence* evidence,
    const BlueWakeCoopPigCombatAuthenticatedContext* authenticated) {
    if (store == NULL || evidence == NULL || authenticated == NULL ||
        store->count > BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY ||
        store->combat_receipt_count >
            BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY ||
        !valid_actor_id(evidence->pig_actor_id) ||
        !valid_actor_id(evidence->target_player_actor_id) ||
        evidence->pig_actor_id == evidence->target_player_actor_id ||
        evidence->event_sequence == 0u ||
        !bluewake_coop_stage_name_valid(evidence->stage_name) ||
        evidence->room_id < 0 ||
        (evidence->outcome != BLUEWAKE_COOP_PIG_COMBAT_HIT &&
         evidence->outcome != BLUEWAKE_COOP_PIG_COMBAT_BLOCK))
        return BLUEWAKE_COOP_PIG_COMBAT_INVALID;

    if (!valid_slot(evidence->pig_authority_slot) ||
        !valid_slot(authenticated->pig_authority_slot) ||
        evidence->pig_authority_slot != authenticated->pig_authority_slot ||
        !valid_actor_id(authenticated->pig_actor_id) ||
        evidence->pig_actor_id != authenticated->pig_actor_id ||
        !valid_slot(evidence->target_player_slot) ||
        !valid_slot(authenticated->target_player_slot) ||
        evidence->target_player_slot != authenticated->target_player_slot ||
        !valid_actor_id(authenticated->target_player_actor_id) ||
        evidence->target_player_actor_id !=
            authenticated->target_player_actor_id)
        return BLUEWAKE_COOP_PIG_COMBAT_UNAUTHORIZED;

    uint32_t latest_sequence = 0u;
    const BlueWakeCoopPigCombatEvidence* latest = NULL;
    for (uint32_t i = 0u; i < store->combat_receipt_count; ++i) {
        const BlueWakeCoopPigCombatEvidence* accepted =
            &store->combat_receipts[i].evidence;
        if (accepted->pig_actor_id != evidence->pig_actor_id)
            continue;
        if (accepted->event_sequence > latest_sequence) {
            latest_sequence = accepted->event_sequence;
            latest = accepted;
        }
    }
    if (evidence->event_sequence < latest_sequence)
        return BLUEWAKE_COOP_PIG_COMBAT_STALE;
    if (evidence->event_sequence == latest_sequence) {
        return latest != NULL && pig_combat_evidence_equal(latest, evidence)
                   ? BLUEWAKE_COOP_PIG_COMBAT_DUPLICATE
                   : BLUEWAKE_COOP_PIG_COMBAT_CONFLICT;
    }
    if (store->combat_receipt_count ==
        BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY)
        return BLUEWAKE_COOP_PIG_COMBAT_CAPACITY;

    BlueWakeCoopPigCombatReceiptRecord* receipt =
        &store->combat_receipts[store->combat_receipt_count++];
    receipt->evidence = *evidence;
    return BLUEWAKE_COOP_PIG_COMBAT_ACCEPTED;
}
