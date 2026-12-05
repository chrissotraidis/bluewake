// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pending_key_receipts.h"
#include "coop_save_progress.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

// The world-state test link needs the production classification symbol, but
// this queue regression exercises only chest receipts, not switch merging.
bool bluewake_coop_progress_switch_is_toggle(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch_id, uint8_t room) {
    (void)stage_name;
    (void)switch_id;
    (void)room;
    return false;
}

static BlueWakeCoopTboxRewardReceipt make_receipt(
    uint64_t chest_id, uint8_t key_count, uint64_t sequence) {
    BlueWakeCoopTboxRewardReceipt receipt = {0};
    receipt.chest_entity_id = chest_id;
    memcpy(receipt.stage_name, "DRC01", 6u);
    receipt.item_number = BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER;
    receipt.key_stage_slot = 0u;
    receipt.key_before_count = key_count;
    receipt.key_before_sequence = sequence;
    receipt.key_before_valid = true;
    return receipt;
}

static BlueWakeCoopProgress make_progress(uint8_t key_count,
                                           uint64_t sequence) {
    BlueWakeCoopProgress progress = {0};
    progress.ready = 1u;
    progress.switch_sample_ready = 1u;
    memcpy(progress.switch_stage_name, "DRC01", 6u);
    progress.switch_save_slot = 0u;
    progress.stage_key_dirty_mask = 1u;
    progress.stage_keys[0] = key_count;
    progress.inventory_key_sequence[0] = sequence;
    return progress;
}

static void test_coalesced_two_chest_rewards(void) {
    BlueWakeCoopPendingKeyReceipts queue;
    bluewake_coop_pending_key_receipts_reset(&queue);
    const BlueWakeCoopTboxRewardReceipt first = make_receipt(101u, 0u, 10u);
    const BlueWakeCoopTboxRewardReceipt second = make_receipt(202u, 0u, 10u);
    assert(bluewake_coop_pending_key_receipts_push(&queue, &first, 100u));
    assert(bluewake_coop_pending_key_receipts_push(&queue, &second, 100u));

    BlueWakeCoopPendingKeyPollResult result;
    BlueWakeCoopProgress progress = make_progress(2u, 11u);
    bluewake_coop_pending_key_receipts_poll(
        &queue, 20u, 0u, &progress, &result);
    assert(result.confirmed_count == 2u);
    assert(result.expired_count == 0u);
    assert(result.confirmed[0].chest_entity_id == 101u);
    assert(result.confirmed[1].chest_entity_id == 202u);
    assert(result.confirmed[0].key_after_count == 1u);
    assert(result.confirmed[1].key_after_count == 2u);
    assert(result.confirmed[0].key_after_valid &&
           result.confirmed[1].key_after_valid);

    // A repeated save sample cannot spend the same increments twice.
    bluewake_coop_pending_key_receipts_poll(
        &queue, 21u, 0u, &progress, &result);
    assert(result.confirmed_count == 0u);
}

static void test_delayed_samples_confirm_each_receipt_once(void) {
    BlueWakeCoopPendingKeyReceipts queue;
    bluewake_coop_pending_key_receipts_reset(&queue);
    const BlueWakeCoopTboxRewardReceipt first = make_receipt(301u, 0u, 20u);
    const BlueWakeCoopTboxRewardReceipt second = make_receipt(302u, 0u, 20u);
    assert(bluewake_coop_pending_key_receipts_push(&queue, &first, 100u));
    assert(bluewake_coop_pending_key_receipts_push(&queue, &second, 100u));

    BlueWakeCoopPendingKeyPollResult result;
    BlueWakeCoopProgress progress = make_progress(1u, 21u);
    bluewake_coop_pending_key_receipts_poll(
        &queue, 30u, 0u, &progress, &result);
    assert(result.confirmed_count == 1u);
    assert(result.confirmed[0].chest_entity_id == 301u);

    // A new sequence with unchanged count is not a second key award.
    progress = make_progress(1u, 22u);
    bluewake_coop_pending_key_receipts_poll(
        &queue, 31u, 0u, &progress, &result);
    assert(result.confirmed_count == 0u);

    progress = make_progress(2u, 23u);
    bluewake_coop_pending_key_receipts_poll(
        &queue, 32u, 0u, &progress, &result);
    assert(result.confirmed_count == 1u);
    assert(result.confirmed[0].chest_entity_id == 302u);
}

static void test_expiry_and_stage_checks(void) {
    BlueWakeCoopPendingKeyReceipts queue;
    bluewake_coop_pending_key_receipts_reset(&queue);
    const BlueWakeCoopTboxRewardReceipt expiring =
        make_receipt(401u, 0u, 30u);
    assert(bluewake_coop_pending_key_receipts_push(&queue, &expiring, 40u));

    BlueWakeCoopPendingKeyPollResult result;
    BlueWakeCoopProgress progress = make_progress(1u, 31u);
    memcpy(progress.switch_stage_name, "FW01", 5u);
    bluewake_coop_pending_key_receipts_poll(
        &queue, 35u, 0u, &progress, &result);
    assert(result.confirmed_count == 0u);

    progress = make_progress(0u, 31u);
    bluewake_coop_pending_key_receipts_poll(
        &queue, 41u, 0u, &progress, &result);
    assert(result.confirmed_count == 0u);
    assert(result.expired_count == 1u);
    assert(result.expired[0].chest_entity_id == 401u);
}

static void test_key_spend_retires_receipt_before_later_increase(void) {
    BlueWakeCoopPendingKeyReceipts queue;
    bluewake_coop_pending_key_receipts_reset(&queue);
    const BlueWakeCoopTboxRewardReceipt receipt =
        make_receipt(501u, 2u, 40u);
    assert(bluewake_coop_pending_key_receipts_push(&queue, &receipt, 100u));

    BlueWakeCoopPendingKeyPollResult result;
    BlueWakeCoopProgress progress = make_progress(1u, 41u);
    bluewake_coop_pending_key_receipts_poll(
        &queue, 50u, 0u, &progress, &result);
    assert(result.confirmed_count == 0u);
    assert(result.expired_count == 1u);
    assert(result.expired[0].chest_entity_id == 501u);

    // A later increase beyond the chest's original baseline is unrelated
    // evidence and must not resurrect the retired receipt.
    progress = make_progress(3u, 42u);
    bluewake_coop_pending_key_receipts_poll(
        &queue, 51u, 0u, &progress, &result);
    assert(result.confirmed_count == 0u);
    assert(result.expired_count == 0u);
}

static void test_new_receipt_rebases_after_unobserved_key_spend(void) {
    BlueWakeCoopPendingKeyReceipts queue;
    bluewake_coop_pending_key_receipts_reset(&queue);
    const BlueWakeCoopTboxRewardReceipt stale =
        make_receipt(601u, 3u, 50u);
    assert(bluewake_coop_pending_key_receipts_push(&queue, &stale, 100u));

    // The key was spent, then a new chest was opened before the next relay
    // progress poll could observe the lower count.
    const BlueWakeCoopTboxRewardReceipt after_spend =
        make_receipt(602u, 2u, 52u);
    assert(bluewake_coop_pending_key_receipts_push(
        &queue, &after_spend, 100u));

    BlueWakeCoopPendingKeyPollResult result;
    BlueWakeCoopProgress progress = make_progress(3u, 53u);
    bluewake_coop_pending_key_receipts_poll(
        &queue, 60u, 0u, &progress, &result);
    assert(result.expired_count == 1u);
    assert(result.expired[0].chest_entity_id == 601u);
    assert(result.confirmed_count == 1u);
    assert(result.confirmed[0].chest_entity_id == 602u);
    assert(result.confirmed[0].key_after_count == 3u);
}

int main(void) {
    test_coalesced_two_chest_rewards();
    test_delayed_samples_confirm_each_receipt_once();
    test_expiry_and_stage_checks();
    test_key_spend_retires_receipt_before_later_increase();
    test_new_receipt_rebases_after_unobserved_key_spend();
    puts("pending small-key receipt queue tests passed");
    return 0;
}
