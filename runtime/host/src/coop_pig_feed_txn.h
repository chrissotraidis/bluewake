// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_PIG_FEED_TXN_H
#define BLUEWAKE_COOP_PIG_FEED_TXN_H

#include "coop_protocol.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Deliberately fixed: transaction and consumed-bait history are never evicted.
#define BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY 1024u
#define BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY 1024u

typedef enum BlueWakeCoopPigFeedResult {
    BLUEWAKE_COOP_PIG_FEED_ACCEPTED = 0,
    BLUEWAKE_COOP_PIG_FEED_DUPLICATE,
    BLUEWAKE_COOP_PIG_FEED_INVALID,
    BLUEWAKE_COOP_PIG_FEED_UNAUTHORIZED,
    BLUEWAKE_COOP_PIG_FEED_STALE,
    BLUEWAKE_COOP_PIG_FEED_CONFLICT,
    BLUEWAKE_COOP_PIG_FEED_CONTEXT_CHANGED,
    BLUEWAKE_COOP_PIG_FEED_NOT_FOUND,
    BLUEWAKE_COOP_PIG_FEED_CAPACITY
} BlueWakeCoopPigFeedResult;

typedef struct BlueWakeCoopPigFeedStartEvidence {
    uint64_t pig_actor_id;
    uint64_t bait_actor_id;
    uint32_t revision;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int32_t room_id;
    uint8_t pig_active;
    uint8_t bait_active;
    uint8_t pig_feed_mode; // Retail ESA demo state m41E == 4.
    uint8_t pig_feed_substate; // Retail m420; accepted range is 0x28..0x2B.
    uint8_t bait_is_esa;
    uint8_t pig_authority_slot; // Authenticated slot numbers are 1..4.
    uint8_t authenticated_slot;
} BlueWakeCoopPigFeedStartEvidence;

typedef struct BlueWakeCoopPigFeedCompleteEvidence {
    uint64_t pig_actor_id;
    uint64_t bait_actor_id;
    uint32_t revision;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int32_t room_id;
    uint8_t pig_active;
    uint8_t bait_active; // Must be false: the linked bait identity disappeared.
    uint8_t pig_mode_before; // Retail m420 == 0x2B.
    uint8_t pig_mode_after;  // Retail m420 == 0x2C.
    uint8_t pig_authority_slot;
    uint8_t authenticated_slot;
} BlueWakeCoopPigFeedCompleteEvidence;

typedef struct BlueWakeCoopPigFeedRecord {
    uint64_t pig_actor_id;
    uint64_t bait_actor_id;
    uint32_t revision;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int32_t room_id;
    uint8_t state; // 0 unused, 1 active, 2 completed tombstone.
    uint8_t authority_slot;
    uint8_t completion_mode_before;
    uint8_t completion_mode_after;
    // Latest authenticated active feed phase. Older persisted records restore
    // this as zero and must be refreshed by start evidence before snapshots pass.
    uint8_t feed_substate;
} BlueWakeCoopPigFeedRecord;

typedef enum BlueWakeCoopPigCombatOutcome {
    BLUEWAKE_COOP_PIG_COMBAT_HIT = 1,
    BLUEWAKE_COOP_PIG_COMBAT_BLOCK = 2
} BlueWakeCoopPigCombatOutcome;

typedef enum BlueWakeCoopPigCombatResult {
    BLUEWAKE_COOP_PIG_COMBAT_ACCEPTED = 0,
    BLUEWAKE_COOP_PIG_COMBAT_DUPLICATE,
    BLUEWAKE_COOP_PIG_COMBAT_INVALID,
    BLUEWAKE_COOP_PIG_COMBAT_UNAUTHORIZED,
    BLUEWAKE_COOP_PIG_COMBAT_STALE,
    BLUEWAKE_COOP_PIG_COMBAT_CONFLICT,
    BLUEWAKE_COOP_PIG_COMBAT_CAPACITY
} BlueWakeCoopPigCombatResult;

typedef struct BlueWakeCoopPigCombatEvidence {
    uint64_t pig_actor_id;
    uint64_t target_player_actor_id;
    uint32_t event_sequence; // Strictly increasing per pig authority.
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int32_t room_id;
    uint8_t outcome;
    uint8_t pig_authority_slot;
    uint8_t target_player_slot;
} BlueWakeCoopPigCombatEvidence;

typedef struct BlueWakeCoopPigCombatReceiptRecord {
    BlueWakeCoopPigCombatEvidence evidence;
} BlueWakeCoopPigCombatReceiptRecord;

typedef struct BlueWakeCoopPigFeedTxnStore {
    uint32_t count;
    BlueWakeCoopPigFeedRecord records[BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY];
    uint32_t combat_receipt_count;
    BlueWakeCoopPigCombatReceiptRecord
        combat_receipts[BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY];
} BlueWakeCoopPigFeedTxnStore;

typedef struct BlueWakeCoopPigCombatAuthenticatedContext {
    uint64_t pig_actor_id; // Resolved from authenticated actor ownership.
    uint8_t pig_authority_slot; // Derived from authenticated pig-owner connection.
    uint64_t target_player_actor_id; // Resolved from server-owned player registry.
    uint8_t target_player_slot; // Independently resolved from server actor ownership.
} BlueWakeCoopPigCombatAuthenticatedContext;

void bluewake_coop_pig_feed_txn_init(BlueWakeCoopPigFeedTxnStore* store);

BlueWakeCoopPigFeedResult bluewake_coop_pig_feed_txn_start(
    BlueWakeCoopPigFeedTxnStore* store,
    const BlueWakeCoopPigFeedStartEvidence* evidence);

// Completes only the exact active (pig,bait) pair, recording a permanent
// tombstone in this bounded store. Replaying the same completion is idempotent.
BlueWakeCoopPigFeedResult bluewake_coop_pig_feed_txn_complete(
    BlueWakeCoopPigFeedTxnStore* store,
    const BlueWakeCoopPigFeedCompleteEvidence* evidence);

// Returns true only when a visual pig-feed snapshot is backed by the
// authenticated active/completed (pig,bait) receipt for the same scene. A
// zero authority_slot checks a replica observation against that existing
// receipt without allowing the observer to create or complete the transaction.
bool bluewake_coop_pig_feed_txn_snapshot_authorized(
    const BlueWakeCoopPigFeedTxnStore* store, uint64_t pig_actor_id,
    uint64_t bait_actor_id, uint32_t revision,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int32_t room_id,
    uint8_t pig_mode, uint8_t authority_slot);

// Records a server-validated pig-to-player outcome. The authenticated context
// must be populated from server connection/actor ownership, never packet data.
// Exact replays are idempotent; conflicting sequence reuse and wrong-target
// claims fail closed. The bounded receipt ledger never evicts accepted rows.
BlueWakeCoopPigCombatResult bluewake_coop_pig_combat_receipt_record(
    BlueWakeCoopPigFeedTxnStore* store,
    const BlueWakeCoopPigCombatEvidence* evidence,
    const BlueWakeCoopPigCombatAuthenticatedContext* authenticated);

#ifdef __cplusplus
}
#endif

#endif
