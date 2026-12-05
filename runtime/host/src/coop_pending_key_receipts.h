// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_PENDING_KEY_RECEIPTS_H
#define BLUEWAKE_COOP_PENDING_KEY_RECEIPTS_H

#include "coop_tbox_reward.h"

#define BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT 8u

typedef struct BlueWakeCoopPendingKeyReceiptEntry {
    BlueWakeCoopTboxRewardReceipt receipt;
    uint64_t expiry_retrace;
    uint64_t enqueue_order;
    bool valid;
    bool retired;
} BlueWakeCoopPendingKeyReceiptEntry;

typedef struct BlueWakeCoopPendingKeyStageWatermark {
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    uint8_t stage_slot;
    uint8_t key_count;
    uint64_t sequence;
    bool valid;
} BlueWakeCoopPendingKeyStageWatermark;

typedef struct BlueWakeCoopPendingKeyReceipts {
    BlueWakeCoopPendingKeyReceiptEntry entries[
        BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT];
    BlueWakeCoopPendingKeyStageWatermark stages[
        BLUEWAKE_COOP_PROGRESS_STAGES];
    uint64_t next_order;
} BlueWakeCoopPendingKeyReceipts;

typedef struct BlueWakeCoopPendingKeyPollResult {
    size_t confirmed_count;
    size_t expired_count;
    BlueWakeCoopTboxRewardReceipt confirmed[
        BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT];
    BlueWakeCoopTboxRewardReceipt expired[
        BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT];
} BlueWakeCoopPendingKeyPollResult;

void bluewake_coop_pending_key_receipts_reset(
    BlueWakeCoopPendingKeyReceipts* queue);

bool bluewake_coop_pending_key_receipts_push(
    BlueWakeCoopPendingKeyReceipts* queue,
    const BlueWakeCoopTboxRewardReceipt* receipt,
    uint64_t expiry_retrace);

void bluewake_coop_pending_key_receipts_poll(
    BlueWakeCoopPendingKeyReceipts* queue, uint64_t host_retrace,
    uint8_t player_slot, const BlueWakeCoopProgress* progress,
    BlueWakeCoopPendingKeyPollResult* result);

#endif
