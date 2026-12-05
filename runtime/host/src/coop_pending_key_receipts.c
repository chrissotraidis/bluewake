// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pending_key_receipts.h"

#include <string.h>

void bluewake_coop_pending_key_receipts_reset(
    BlueWakeCoopPendingKeyReceipts* queue) {
    if (queue != NULL)
        memset(queue, 0, sizeof(*queue));
}

bool bluewake_coop_pending_key_receipts_push(
    BlueWakeCoopPendingKeyReceipts* queue,
    const BlueWakeCoopTboxRewardReceipt* receipt,
    uint64_t expiry_retrace) {
    if (queue == NULL || receipt == NULL || !receipt->key_before_valid ||
        receipt->key_stage_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return false;

    BlueWakeCoopPendingKeyReceiptEntry* free_entry = NULL;
    bool stage_has_entry = false;
    for (size_t i = 0u; i < BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT; ++i) {
        BlueWakeCoopPendingKeyReceiptEntry* entry = &queue->entries[i];
        if (!entry->valid) {
            if (free_entry == NULL)
                free_entry = entry;
            continue;
        }
        if (entry->valid && !entry->retired &&
            entry->receipt.key_stage_slot == receipt->key_stage_slot &&
            memcmp(entry->receipt.stage_name, receipt->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            stage_has_entry = true;
    }
    if (free_entry == NULL)
        return false;

    BlueWakeCoopPendingKeyStageWatermark* watermark =
        &queue->stages[receipt->key_stage_slot];
    const bool watermark_matches_stage = watermark->valid &&
        memcmp(watermark->stage_name, receipt->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
    if (stage_has_entry && watermark_matches_stage &&
        receipt->key_before_sequence > watermark->sequence &&
        receipt->key_before_count < watermark->key_count) {
        // A newer chest sample below the current watermark proves that a
        // key was spent before this receipt was queued. Retain old receipts
        // long enough to report their retirement to the server on poll, but
        // prevent them from consuming this receipt's later key increase.
        for (size_t i = 0u; i < BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT; ++i) {
            BlueWakeCoopPendingKeyReceiptEntry* entry = &queue->entries[i];
            if (!entry->valid || entry->retired ||
                entry->receipt.key_stage_slot != receipt->key_stage_slot ||
                memcmp(entry->receipt.stage_name, receipt->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
                continue;
            entry->retired = true;
        }
        stage_has_entry = false;
    }
    if (!stage_has_entry &&
        (!watermark->valid ||
         memcmp(watermark->stage_name, receipt->stage_name,
                BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
         receipt->key_before_sequence > watermark->sequence)) {
        // With no outstanding receipt for this stage, its newest exact
        // pre-award sample is the correct baseline. Do not move an existing
        // receipt's shared watermark backward when receipts coalesce.
        memset(watermark, 0, sizeof(*watermark));
        memcpy(watermark->stage_name, receipt->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        watermark->stage_slot = receipt->key_stage_slot;
        watermark->key_count = receipt->key_before_count;
        watermark->sequence = receipt->key_before_sequence;
        watermark->valid = true;
    }

    free_entry->receipt = *receipt;
    free_entry->expiry_retrace = expiry_retrace;
    free_entry->enqueue_order = queue->next_order++;
    free_entry->valid = true;
    free_entry->retired = false;
    return true;
}

static BlueWakeCoopPendingKeyReceiptEntry* earliest_confirmable(
    BlueWakeCoopPendingKeyReceipts* queue, const uint8_t stage_name[8],
    uint8_t stage_slot, uint8_t awarded_count, uint64_t sequence) {
    BlueWakeCoopPendingKeyReceiptEntry* earliest = NULL;
    for (size_t i = 0u; i < BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT; ++i) {
        BlueWakeCoopPendingKeyReceiptEntry* entry = &queue->entries[i];
        if (!entry->valid ||
            entry->retired ||
            entry->receipt.key_stage_slot != stage_slot ||
            memcmp(entry->receipt.stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            entry->receipt.key_before_sequence >= sequence ||
            entry->receipt.key_before_count >= awarded_count)
            continue;
        if (earliest == NULL ||
            entry->enqueue_order < earliest->enqueue_order)
            earliest = entry;
    }
    return earliest;
}

void bluewake_coop_pending_key_receipts_poll(
    BlueWakeCoopPendingKeyReceipts* queue, uint64_t host_retrace,
    uint8_t player_slot, const BlueWakeCoopProgress* progress,
    BlueWakeCoopPendingKeyPollResult* result) {
    if (result != NULL)
        memset(result, 0, sizeof(*result));
    if (queue == NULL || result == NULL)
        return;

    for (size_t i = 0u; i < BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT; ++i) {
        BlueWakeCoopPendingKeyReceiptEntry* entry = &queue->entries[i];
        if (!entry->valid ||
            (!entry->retired && host_retrace <= entry->expiry_retrace))
            continue;
        result->expired[result->expired_count++] = entry->receipt;
        entry->valid = false;
    }

    if (player_slot >= BLUEWAKE_COOP_PLAYERS || progress == NULL ||
        progress->ready != 1u || progress->switch_sample_ready != 1u ||
        progress->switch_save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES ||
        (progress->stage_key_dirty_mask &
         (uint16_t)(1u << progress->switch_save_slot)) == 0u)
        return;

    const uint8_t stage_slot = progress->switch_save_slot;
    const uint64_t sequence =
        progress->inventory_key_sequence[player_slot];
    BlueWakeCoopPendingKeyStageWatermark* watermark =
        &queue->stages[stage_slot];
    if (!watermark->valid ||
        memcmp(watermark->stage_name, progress->switch_stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0) {
        for (size_t i = 0u; i < BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT; ++i) {
            const BlueWakeCoopPendingKeyReceiptEntry* entry =
                &queue->entries[i];
            if (!entry->valid || entry->retired ||
                entry->receipt.key_stage_slot != stage_slot ||
                memcmp(entry->receipt.stage_name, progress->switch_stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
                continue;
            memset(watermark, 0, sizeof(*watermark));
            memcpy(watermark->stage_name, entry->receipt.stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE);
            watermark->stage_slot = stage_slot;
            watermark->key_count = entry->receipt.key_before_count;
            watermark->sequence = entry->receipt.key_before_sequence;
            watermark->valid = true;
            break;
        }
    }
    if (!watermark->valid ||
        memcmp(watermark->stage_name, progress->switch_stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
        sequence <= watermark->sequence)
        return;

    uint8_t awarded_count = watermark->key_count;
    const uint8_t observed_count = progress->stage_keys[stage_slot];
    if (observed_count < awarded_count) {
        // A spend between the chest baseline and the next sampled award means
        // the pending receipt no longer has a continuous count transition to
        // prove. Retire it now so a later unrelated key pickup cannot be
        // replayed as this chest's reward.
        for (size_t i = 0u; i < BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT; ++i) {
            BlueWakeCoopPendingKeyReceiptEntry* entry = &queue->entries[i];
            if (!entry->valid ||
                entry->receipt.key_stage_slot != stage_slot ||
                memcmp(entry->receipt.stage_name,
                       progress->switch_stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
                continue;
            result->expired[result->expired_count++] = entry->receipt;
            entry->valid = false;
        }
        watermark->key_count = observed_count;
        watermark->sequence = sequence;
        return;
    }
    if (observed_count > awarded_count) {
        while (awarded_count < observed_count &&
               result->confirmed_count <
                   BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT) {
            ++awarded_count;
            BlueWakeCoopPendingKeyReceiptEntry* entry =
                earliest_confirmable(queue, progress->switch_stage_name,
                                     stage_slot, awarded_count, sequence);
            if (entry == NULL)
                continue;
            BlueWakeCoopTboxRewardReceipt* receipt = &entry->receipt;
            receipt->key_after_count = awarded_count;
            receipt->key_after_sequence = sequence;
            receipt->key_after_valid = true;
            result->confirmed[result->confirmed_count++] = *receipt;
            entry->valid = false;
        }
    }
    watermark->key_count = observed_count;
    watermark->sequence = sequence;
}
