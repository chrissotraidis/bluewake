// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_world_state.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t* field_for_kind(BlueWakeCoopProgress* progress, uint8_t kind) {
    switch (kind) {
    case BLUEWAKE_COOP_PICKUP_RECEIPT_TRIFORCE:
        return &progress->triforce_flags;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_SYMBOL:
        return &progress->symbol_flags;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_TACT:
        return &progress->tact_flags;
    default:
        return NULL;
    }
}

static void assert_unique_receipt_mapping(uint8_t item_id, uint8_t kind,
                                          uint8_t expected_mask) {
    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[2] = 100u;

    assert(bluewake_coop_world_pickup_receipt_supported(item_id));
    assert(bluewake_coop_world_pickup_receipt_fail_closed(item_id));
    BlueWakeCoopPickupReceipt receipt;
    assert(bluewake_coop_world_pickup_receipt_begin(
        item_id, 2u, 0u, &baseline, &receipt));
    assert(receipt.active);
    assert(receipt.item_id == item_id);
    assert(receipt.owner_slot == 2u);
    assert(receipt.kind == kind);
    assert(receipt.flag_byte == 0u);
    assert(receipt.flag_mask == expected_mask);

    BlueWakeCoopProgress sample = baseline;
    sample.inventory_key_sequence[2] = 101u;
    // A newer sample without the expected reward bit is not proof.
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 2u));

    uint8_t* expected_field = field_for_kind(&sample, kind);
    assert(expected_field != NULL);
    *expected_field = expected_mask;
    assert(bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 2u));

    // The same bit in either other progression field is not proof.
    sample = baseline;
    sample.inventory_key_sequence[2] = 101u;
    for (uint8_t other_kind = BLUEWAKE_COOP_PICKUP_RECEIPT_TRIFORCE;
         other_kind <= BLUEWAKE_COOP_PICKUP_RECEIPT_TACT; ++other_kind) {
        if (other_kind == kind)
            continue;
        *field_for_kind(&sample, other_kind) = expected_mask;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 2u));
        *field_for_kind(&sample, other_kind) = 0u;
    }

    // A different bit in the right field is also insufficient.
    sample = baseline;
    sample.inventory_key_sequence[2] = 101u;
    *expected_field = expected_mask == 0x01u ? 0x02u : 0x01u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 2u));

    // Reject altered receipt metadata, even if the sample contains its bit.
    sample = baseline;
    sample.inventory_key_sequence[2] = 101u;
    *expected_field = expected_mask;
    BlueWakeCoopPickupReceipt altered = receipt;
    altered.flag_mask = expected_mask == 0x01u ? 0x02u : 0x01u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &altered, &sample, 2u));
    altered = receipt;
    altered.kind = kind == BLUEWAKE_COOP_PICKUP_RECEIPT_TRIFORCE
                       ? BLUEWAKE_COOP_PICKUP_RECEIPT_SYMBOL
                       : BLUEWAKE_COOP_PICKUP_RECEIPT_TRIFORCE;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &altered, &sample, 2u));
}

static void test_exact_unique_item_to_progress_mapping(void) {
    for (uint8_t item = 0x61u; item <= 0x68u; ++item)
        assert_unique_receipt_mapping(
            item, BLUEWAKE_COOP_PICKUP_RECEIPT_TRIFORCE,
            (uint8_t)(1u << (item - 0x61u)));
    for (uint8_t item = 0x69u; item <= 0x6Bu; ++item)
        assert_unique_receipt_mapping(
            item, BLUEWAKE_COOP_PICKUP_RECEIPT_SYMBOL,
            (uint8_t)(1u << (item - 0x69u)));
    for (uint8_t item = 0x6Du; item <= 0x72u; ++item)
        assert_unique_receipt_mapping(
            item, BLUEWAKE_COOP_PICKUP_RECEIPT_TACT,
            (uint8_t)(1u << (item - 0x6Du)));
}

static void test_strictly_newer_ready_sample_from_same_slot(void) {
    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[1] = 41u;
    BlueWakeCoopPickupReceipt receipt;
    assert(bluewake_coop_world_pickup_receipt_begin(
        0x64u, 1u, 0u, &baseline, &receipt));

    BlueWakeCoopProgress sample = baseline;
    sample.triforce_flags = 0x08u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // matching flag, stale sequence
    sample.inventory_key_sequence[1] = 42u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 0u)); // wrong authenticated slot
    sample.ready = 0u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // not a ready sample
    sample.ready = 1u;
    assert(bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u));
}

static void test_joy_pendant_requires_exact_saved_spoil_count_delta(void) {
    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[1] = 510u;
    baseline.bag_counts[7] = 18u;
    BlueWakeCoopPickupReceipt receipt;

    assert(bluewake_coop_world_pickup_receipt_supported(0x1Fu));
    assert(bluewake_coop_world_pickup_receipt_fail_closed(0x1Fu));
    assert(bluewake_coop_world_pickup_receipt_begin(
        0x1Fu, 1u, 0u, &baseline, &receipt));
    assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT);
    assert(receipt.flag_byte == 7u);
    assert(receipt.baseline_count == 18u);

    BlueWakeCoopProgress sample = baseline;
    sample.inventory_key_sequence[1] = 511u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // ready sample, but no Joy Pendant award

    sample.bag_counts[6] = 19u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // another spoil's count is irrelevant
    sample.bag_counts[6] = 0u;
    sample.bag_counts[7] = 19u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // exact count without dirty-slot proof is insufficient
    sample.bag_dirty_mask |= 1u << 7u;
    assert(bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // exact Joy Pendant +1

    sample.bag_counts[7] = 20u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // a +2 jump is ambiguous
    sample.bag_counts[7] = 19u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 0u)); // authenticated claimant must match
    sample.inventory_key_sequence[1] = receipt.baseline_sequence;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // pre-award/stale sample

    BlueWakeCoopProgress unavailable = baseline;
    unavailable.bag_counts[7] = UINT8_MAX;
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x1Fu, 1u, 0u, &unavailable, &receipt));
}

static void test_trade_goods_require_exact_reserve_flag_delta(void) {
    for (uint8_t item = 0x8Cu; item <= 0x93u; ++item) {
        const uint8_t reserve_index = (uint8_t)(item - 0x8Cu);
        const uint8_t flag_byte = (uint8_t)(reserve_index / 8u);
        const uint8_t flag_mask = (uint8_t)(1u << (reserve_index % 8u));
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[1] = 900u;
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported(item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            item, 1u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_RESERVE_FLAG);
        assert(receipt.flag_byte == flag_byte &&
               receipt.flag_mask == flag_mask);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[1] = 901u;
        sample.bag_ever_owned[flag_byte] =
            (uint8_t)(flag_mask == 0x01u ? 0x02u : 0x01u);
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u)); // another reserve flag is not proof
        sample.bag_ever_owned[flag_byte] |= flag_mask;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u)); // authenticated claimant must match

        sample.bag_ever_owned[flag_byte] = 0u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        baseline.bag_ever_owned[flag_byte] = flag_mask;
        assert(!bluewake_coop_world_pickup_receipt_begin(
            item, 1u, 0u, &baseline, &receipt)); // no new delta if already held
    }
}

static void test_reserve_story_rewards_require_exact_reserve_flag_delta(void) {
    // ZeldaRET GZLE01 item_func_fossil_head through
    // item_func_kaisen_present2 call onGetItemReserve(8..18), in item order.
    for (uint8_t item = 0x94u; item <= 0x9Eu; ++item) {
        const uint8_t reserve_index = (uint8_t)(item - 0x8Cu);
        const uint8_t flag_byte = (uint8_t)(reserve_index / 8u);
        const uint8_t flag_mask = (uint8_t)(1u << (reserve_index % 8u));
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[2] = 120u;
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported(item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            item, 2u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_RESERVE_FLAG);
        assert(receipt.flag_byte == flag_byte &&
               receipt.flag_mask == flag_mask);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[2] = 121u;
        sample.bag_ever_owned[flag_byte] = flag_mask;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 2u));

        sample.bag_ever_owned[flag_byte] = (uint8_t)(flag_mask << 1u);
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 2u)); // neighboring reserve bit is not proof
        sample.bag_ever_owned[flag_byte] = flag_mask;
        sample.inventory_key_sequence[2] = receipt.baseline_sequence;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 2u)); // stale claimant sample

        baseline.bag_ever_owned[flag_byte] = flag_mask;
        assert(!bluewake_coop_world_pickup_receipt_begin(
            item, 2u, 0u, &baseline, &receipt)); // already-pending reward
    }
}

static void test_lithograph_handlers_require_their_exact_event_flag(void) {
    static const uint8_t event_bytes[9] = {
        0x35u, 0x35u, 0x35u, 0x35u, 0x36u,
        0x36u, 0x36u, 0x36u, 0x36u,
    };
    static const uint8_t event_masks[9] = {
        0x08u, 0x04u, 0x02u, 0x01u, 0x80u,
        0x40u, 0x20u, 0x10u, 0x08u,
    };
    const uint32_t event_projection =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        BLUEWAKE_COOP_PROGRESS_STAGES * 33u;

    for (uint8_t index = 0u; index < 9u; ++index) {
        const uint8_t item = (uint8_t)(0xB9u + index);
        const uint32_t target = event_projection + event_bytes[index];
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[1] = 310u;
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported(item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            item, 1u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_EVENT_FLAG);
        assert(receipt.flag_byte == event_bytes[index]);
        assert(receipt.flag_mask == event_masks[index]);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[1] = 311u;
        sample.or_bytes[target] = (uint8_t)(event_masks[index] << 1u);
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u)); // a neighboring event bit is not proof
        sample.or_bytes[target] = event_masks[index];
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u)); // claimant must match

        baseline.or_bytes[target] = event_masks[index];
        assert(!bluewake_coop_world_pickup_receipt_begin(
            item, 1u, 0u, &baseline, &receipt)); // already owned
    }
}

static void test_spoils_require_their_exact_saved_count_delta(void) {
    for (uint8_t item = 0x45u; item <= 0x4Bu; ++item) {
        const uint8_t spoil_index = (uint8_t)(item - 0x45u);
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[1] = 700u;
        baseline.bag_counts[spoil_index] = 9u;
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported(item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            item, 1u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT);
        assert(receipt.flag_byte == spoil_index);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[1] = 701u;
        sample.bag_counts[spoil_index] = 10u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u)); // count alone without a dirty slot is insufficient
        sample.bag_dirty_mask |= 1u << spoil_index;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        sample.bag_counts[spoil_index] = 11u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u)); // ambiguous +2
        sample.bag_counts[spoil_index] = 9u;
        sample.bag_counts[(spoil_index + 1u) % 8u] = 10u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u)); // wrong spoil's counter
        sample.bag_counts[spoil_index] = UINT8_MAX;
        assert(!bluewake_coop_world_pickup_receipt_begin(
            item, 1u, 0u, &sample, &receipt)); // unavailable baseline
    }
}

static void test_heart_pickups_require_exact_max_health_delta(void) {
    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[2] = 70u;
    baseline.maximum_health = 36u;

    BlueWakeCoopProgress sample = baseline;
    sample.inventory_key_sequence[2] = 71u;
    sample.maximum_health = 37u;
    assert(!bluewake_coop_world_heart_receipt_matches(
        0x07u, baseline.maximum_health, 0u, &sample, 2u));
    assert(bluewake_coop_world_heart_receipt_matches(
        0x07u, baseline.maximum_health, 70u, &sample, 2u));
    assert(bluewake_coop_world_heart_receipt_matches(
        0x3Fu, baseline.maximum_health, 70u, &sample, 2u));
    assert(!bluewake_coop_world_heart_receipt_matches(
        0x07u, baseline.maximum_health, 70u, &sample, 1u));
    sample.inventory_key_sequence[2] = 70u;
    assert(!bluewake_coop_world_heart_receipt_matches(
        0x07u, baseline.maximum_health, 70u, &sample, 2u));
    sample.inventory_key_sequence[2] = 71u;
    sample.maximum_health = 38u;
    assert(!bluewake_coop_world_heart_receipt_matches(
        0x07u, baseline.maximum_health, 70u, &sample, 2u));

    sample.maximum_health = 40u;
    assert(bluewake_coop_world_heart_receipt_matches(
        0x08u, baseline.maximum_health, 70u, &sample, 2u));
    sample.maximum_health = 41u;
    assert(!bluewake_coop_world_heart_receipt_matches(
        0x08u, baseline.maximum_health, 70u, &sample, 2u));
    assert(!bluewake_coop_world_heart_receipt_matches(
        0x08u, UINT16_MAX - 1u, 70u, &sample, 2u));
    sample.maximum_health = 39u;
    assert(!bluewake_coop_world_heart_receipt_matches(
        0x08u, baseline.maximum_health, 70u, &sample, 2u));
    sample.ready = 0u;
    sample.maximum_health = 40u;
    assert(!bluewake_coop_world_heart_receipt_matches(
        0x08u, baseline.maximum_health, 70u, &sample, 2u));
    assert(!bluewake_coop_world_heart_receipt_matches(
        0x09u, baseline.maximum_health, 70u, &sample, 2u));

    BlueWakeCoopWorldEvent award = {0};
    award.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
    award.value = 0x08u;
    award.award_before_sequence = 70u;
    award.award_after_sequence = 71u;
    award.award_before_maximum_health = 36u;
    award.award_after_maximum_health = 40u;
    assert(bluewake_coop_world_heart_award_event_matches(
        &award, 0x08u, 36u, 70u));
    award.award_before_sequence = 69u;
    award.award_after_sequence = 71u;
    assert(bluewake_coop_world_heart_award_event_matches(
        &award, 0x08u, 36u, 70u));
    award.award_before_sequence = 70u;
    award.award_after_sequence = 71u;
    award.award_before_maximum_health = 35u;
    assert(!bluewake_coop_world_heart_award_event_matches(
        &award, 0x08u, 36u, 70u));
    award.award_before_maximum_health = 36u;
    award.award_after_maximum_health = 39u;
    assert(!bluewake_coop_world_heart_award_event_matches(
        &award, 0x08u, 36u, 70u));
    award.award_after_maximum_health = 40u;
    award.award_after_sequence = 70u;
    assert(!bluewake_coop_world_heart_award_event_matches(
        &award, 0x08u, 36u, 70u));
}


static void test_unique_baseline_must_be_missing_and_valid(void) {
    BlueWakeCoopProgress baseline = {0};
    BlueWakeCoopPickupReceipt receipt;
    baseline.ready = 1u;
    baseline.inventory_key_sequence[0] = 5u;

    static const uint8_t unique_ids[] = {
        0x61u, 0x68u, 0x69u, 0x6Bu, 0x6Du, 0x72u,
    };
    for (size_t i = 0u; i < sizeof(unique_ids); ++i) {
        const uint8_t item = unique_ids[i];
        uint8_t kind = 0u;
        uint8_t mask = 0u;
        if (item <= 0x68u) {
            kind = BLUEWAKE_COOP_PICKUP_RECEIPT_TRIFORCE;
            mask = (uint8_t)(1u << (item - 0x61u));
        } else if (item <= 0x6Bu) {
            kind = BLUEWAKE_COOP_PICKUP_RECEIPT_SYMBOL;
            mask = (uint8_t)(1u << (item - 0x69u));
        } else {
            kind = BLUEWAKE_COOP_PICKUP_RECEIPT_TACT;
            mask = (uint8_t)(1u << (item - 0x6Du));
        }
        uint8_t* field = field_for_kind(&baseline, kind);
        assert(field != NULL);
        *field = 0u;
        assert(bluewake_coop_world_pickup_receipt_begin(
            item, 0u, 0u, &baseline, &receipt));
        *field = mask;
        assert(!bluewake_coop_world_pickup_receipt_begin(
            item, 0u, 0u, &baseline, &receipt)); // already set before reservation
        assert(!receipt.active);
        *field = 0u;
    }

    baseline.inventory_key_sequence[0] = 0u;
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x61u, 0u, 0u, &baseline, &receipt)); // missing baseline sequence
    baseline.inventory_key_sequence[0] = 5u;
    baseline.ready = 0u;
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x61u, 0u, 0u, &baseline, &receipt)); // baseline not ready
    baseline.ready = 1u;
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x61u, BLUEWAKE_COOP_PLAYERS, 0u, &baseline, &receipt)); // invalid slot
}

static void test_fail_closed_classification(void) {
    for (uint8_t item = 0x61u; item <= 0x68u; ++item)
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
    for (uint8_t item = 0x69u; item <= 0x6Bu; ++item)
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
    for (uint8_t item = 0x6Du; item <= 0x72u; ++item)
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
    static const uint8_t equipment_items[] = {
        0x28u, 0x38u, 0x39u, 0x3Au, 0x3Bu, 0x3Cu, 0x3Du, 0x3Eu,
        0x42u, 0x43u,
    };
    for (size_t i = 0u; i < sizeof(equipment_items); ++i) {
        assert(bluewake_coop_world_pickup_receipt_supported(
            equipment_items[i]));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(
            equipment_items[i]));
    }

    for (uint8_t item = 0x50u; item <= 0x59u; ++item) {
        assert(bluewake_coop_world_pickup_receipt_supported(item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
    }
    assert(!bluewake_coop_world_pickup_receipt_fail_closed(0x60u));
    assert(!bluewake_coop_world_pickup_receipt_fail_closed(0x6Cu));
    assert(!bluewake_coop_world_pickup_receipt_fail_closed(0x73u));
}

static void test_bottle_history_behavior_is_preserved(void) {
    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[1] = 100u;
    BlueWakeCoopPickupReceipt receipt;
    assert(bluewake_coop_world_pickup_receipt_begin(
        0x50u, 1u, 0u, &baseline, &receipt));
    assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_HISTORY);
    assert(receipt.flag_byte == 0u && receipt.flag_mask == 0x04u);

    BlueWakeCoopProgress sample = baseline;
    sample.item_ownership_flags[0] |= 0x04u;
    sample.inventory_key_sequence[1] = 100u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // must be newer
    sample.inventory_key_sequence[1] = 101u;
    assert(bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u));

    baseline.item_ownership_flags[0] = 0x04u;
    assert(bluewake_coop_world_pickup_receipt_begin(
        0x50u, 1u, 0u, &baseline, &receipt));
    assert(receipt.active &&
           receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT);
}

static void test_inventory_pickups_require_exact_dirty_slot_transition(void) {
    static const struct {
        uint8_t item;
        uint8_t slot;
    } awards[] = {
        {0x20u, 0u}, {0x78u, 1u}, {0x21u, 7u}, {0x22u, 2u}, {0x23u, 8u},
        {0x24u, 4u}, {0x25u, 3u}, {0x26u, 8u}, {0x27u, 12u},
        {0x29u, 9u}, {0x2Au, 10u}, {0x2Cu, 11u}, {0x2Du, 5u},
        {0x2Fu, 19u}, {0x30u, 18u}, {0x31u, 13u}, {0x33u, 20u},
        {0x34u, 6u}, {0x35u, 12u}, {0x36u, 12u},
    };
    for (size_t i = 0u; i < sizeof(awards) / sizeof(awards[0]); ++i) {
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[0] = 300u;
        memset(baseline.item_slots, 0xFF, sizeof(baseline.item_slots));
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported(awards[i].item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(awards[i].item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            awards[i].item, 0u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT);
        assert(receipt.flag_byte == awards[i].slot);
        assert(receipt.baseline_item_slot == 0xFFu);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[0] = 301u;
        sample.item_slots[awards[i].slot] = awards[i].item;
        sample.item_slot_dirty_mask = 1u << awards[i].slot;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u));

        sample.item_slots[awards[i].slot] ^= 1u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u)); // wrong award in the right slot
        sample.item_slots[awards[i].slot] = awards[i].item;
        sample.item_slot_dirty_mask = 1u << (awards[i].slot == 20u ? 19u : 20u);
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u)); // right item, wrong dirty slot
        sample.item_slot_dirty_mask = 1u << awards[i].slot;
        sample.inventory_key_sequence[0] = receipt.baseline_sequence;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u)); // stale award sample
    }

    BlueWakeCoopProgress already_owned = {0};
    already_owned.ready = 1u;
    already_owned.inventory_key_sequence[0] = 1u;
    already_owned.item_slots[0] = 0x20u;
    BlueWakeCoopPickupReceipt receipt;
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x20u, 0u, 0u, &already_owned, &receipt));
}

static void test_equipment_collectibles_require_exact_progress_flag(void) {
    static const struct {
        uint8_t item;
        uint8_t byte;
        uint8_t mask;
    } awards[] = {
        {0x28u, 2u, 0x01u}, {0x38u, 0u, 0x01u},
        {0x39u, 0u, 0x02u},
        {0x3Au, 0u, 0x04u}, {0x3Bu, 1u, 0x01u},
        {0x3Cu, 1u, 0x02u}, {0x3Du, 0u, 0x01u},
        {0x3Eu, 0u, 0x08u},
        {0x42u, 3u, 0x01u}, {0x43u, 4u, 0x01u},
    };
    for (size_t i = 0u; i < sizeof(awards) / sizeof(awards[0]); ++i) {
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[2] = 700u;
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_begin(
            awards[i].item, 2u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_COLLECT_FLAG);
        assert(receipt.flag_byte == awards[i].byte &&
               receipt.flag_mask == awards[i].mask);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[2] = 701u;
        sample.collectible_flags[awards[i].byte] = awards[i].mask;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 2u));

        sample.collectible_flags[awards[i].byte] =
            awards[i].mask == 0x01u ? 0x02u : 0x01u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 2u)); // wrong bit in the right field
        sample = baseline;
        sample.inventory_key_sequence[2] = 701u;
        const uint8_t wrong_byte = (uint8_t)(
            (awards[i].byte + 1u) % BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES);
        sample.collectible_flags[wrong_byte] = awards[i].mask;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 2u)); // right bit in the wrong field
        sample.collectible_flags[wrong_byte] = 0u;
        sample.collectible_flags[awards[i].byte] = awards[i].mask;
        sample.inventory_key_sequence[2] = receipt.baseline_sequence;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 2u)); // stale sample
    }
}

static void test_bait_pickups_require_exact_ever_owned_bit(void) {
    static const struct { uint8_t item; uint8_t mask; } awards[] = {
        {0x82u, 0x01u}, // Bird Bait
        {0x83u, 0x02u}, // Hyoi Pear
    };
    for (size_t i = 0u; i < sizeof(awards) / sizeof(awards[0]); ++i) {
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[0] = 50u;
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported(awards[i].item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(awards[i].item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            awards[i].item, 0u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_BAG_EVER &&
               receipt.flag_byte == 0u && receipt.flag_mask == awards[i].mask);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[0] = 51u;
        sample.bag_ever_owned[5] = awards[i].mask;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u));
        sample.bag_ever_owned[5] = awards[i].mask == 1u ? 2u : 1u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u));
        sample.bag_ever_owned[5] = awards[i].mask;
        sample.inventory_key_sequence[0] = 50u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u));
        assert(!bluewake_coop_world_pickup_receipt_begin(
            awards[i].item, 0u, 0u, &sample, &receipt));
    }
}

static void test_chart_pickups_require_exact_acquired_map_bit(void) {
    uint8_t seen[16] = {0};
    for (uint16_t item = 0xC2u; item <= 0xFEu; ++item) {
        const uint8_t chart = (uint8_t)(0xFFu - item);
        const uint8_t byte = (uint8_t)((chart >> 5u) * 4u + 3u -
            ((chart & 31u) >> 3u));
        const uint8_t mask = (uint8_t)(1u << (chart & 7u));
        assert(byte < sizeof(seen));
        assert((seen[byte] & mask) == 0u); // no two charts alias one save bit
        seen[byte] |= mask;
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[1] = 90u;
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported((uint8_t)item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed((uint8_t)item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            (uint8_t)item, 1u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_ACQUIRED_MAP &&
               receipt.flag_byte == byte && receipt.flag_mask == mask);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[1] = 91u;
        sample.or_bytes[byte] = mask;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        sample.or_bytes[byte] = (uint8_t)(mask == 1u ? 2u : 1u);
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        sample.or_bytes[byte] = mask;
        sample.inventory_key_sequence[1] = 90u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        assert(!bluewake_coop_world_pickup_receipt_begin(
            (uint8_t)item, 1u, 0u, &sample, &receipt));
    }
    assert(seen[3] == 0xFEu); // charts 1-7; bit 0 is reserved for chart 0
    assert(seen[2] == 0xFFu); // charts 8-15
    assert(seen[1] == 0xFFu); // charts 16-23
    assert(seen[0] == 0xFFu); // charts 24-31
    assert(seen[7] == 0xFFu); // charts 32-39
    assert(seen[6] == 0xFFu); // charts 40-47
    assert(seen[5] == 0xFFu); // charts 48-55
    assert(seen[4] == 0x3Fu); // charts 56-61; chart 62+ use event flags
    assert(seen[11] == 0x00u);
}

static void test_unused_high_map_ids_use_lithograph_event_flags(void) {
    static const uint8_t masks[] = {0x20u, 0x10u, 0x08u};
    static const uint8_t items[] = {0xBFu, 0xC0u, 0xC1u};
    const uint32_t event_projection =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        BLUEWAKE_COOP_PROGRESS_STAGES * 33u;
    for (uint8_t i = 0u; i < 3u; ++i) {
        const uint8_t item = items[i];
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[0] = 10u;
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported(item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            item, 0u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_EVENT_FLAG);
        assert(receipt.flag_byte == 0x36u);
        assert(receipt.flag_mask == masks[i]);
        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[0] = 11u;
        sample.or_bytes[event_projection + 0x36u] = masks[i];
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u));
    }
}

static void test_repeated_bottle_item_requires_exact_content_transition(void) {
    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[1] = 200u;
    baseline.item_ownership_flags[0] = 0x04u; // item 0x50 history exists
    baseline.item_slots[14] = 0x50u;
    baseline.item_slots[15] = 0xFFu;
    baseline.item_slots[16] = 0xFFu;
    baseline.item_slots[17] = 0xFFu;

    BlueWakeCoopPickupReceipt receipt;
    assert(bluewake_coop_world_pickup_receipt_begin(
        0x50u, 1u, 0u, &baseline, &receipt));
    assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT);

    BlueWakeCoopProgress sample = baseline;
    sample.inventory_key_sequence[1] = 201u;
    sample.item_slots[15] = 0x50u;
    sample.item_slot_dirty_mask = 1u << 15u;
    assert(bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u));

    sample.item_slots[15] = 0x51u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // wrong item contents
    sample.item_slots[15] = 0x50u;
    sample.item_slot_dirty_mask = 1u << 14u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // changed slot is not marked dirty
    sample.item_slot_dirty_mask = 1u << 15u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 0u)); // authenticated claimant must match
    sample.inventory_key_sequence[1] = receipt.baseline_sequence;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u)); // stale sample
}

static void test_empty_bship_uses_exact_bottle_history_receipt(void) {
    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[1] = 880u;

    BlueWakeCoopPickupReceipt receipt;
    assert(bluewake_coop_world_pickup_receipt_supported(0x4Fu));
    assert(bluewake_coop_world_pickup_receipt_fail_closed(0x4Fu));
    assert(bluewake_coop_world_pickup_receipt_begin(
        0x4Fu, 1u, 0u, &baseline, &receipt));
    assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_HISTORY);
    assert(receipt.flag_byte == 0u && receipt.flag_mask == 0x02u);

    BlueWakeCoopProgress sample = baseline;
    sample.inventory_key_sequence[1] = 881u;
    sample.item_ownership_flags[0] = 0x04u; // empty bottle, not Empty Bship
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u));
    sample.item_ownership_flags[0] |= 0x02u;
    assert(bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 1u));
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &receipt, &sample, 0u));

    baseline.item_ownership_flags[0] = 0x02u;
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x4Fu, 1u, 0u, &baseline, &receipt));
}

static void test_dungeon_map_and_compass_receipts_are_stage_scoped(void) {
    const uint8_t stage = 5u;
    const uint32_t stage_item_index =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        (uint32_t)stage * 33u + 32u;
    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[1] = 30u;
    BlueWakeCoopPickupReceipt receipt;

    for (uint8_t item = 0x4Cu; item <= 0x4Eu; ++item) {
        const uint8_t item_mask = (uint8_t)(1u << (item - 0x4Cu));
        assert(bluewake_coop_world_pickup_receipt_supported(item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            item, 1u, stage, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_DUNGEON_ITEM);
        assert(receipt.flag_byte == stage && receipt.flag_mask == item_mask);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[1] = 31u;
        sample.or_bytes[stage_item_index] = item_mask;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        const uint8_t wrong_item_mask =
            (uint8_t)(1u << ((item - 0x4Cu + 1u) % 3u));
        sample.or_bytes[stage_item_index] = wrong_item_mask;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u));
        const uint32_t other_stage_index = stage_item_index + 33u;
        sample.or_bytes[stage_item_index] = 0u;
        sample.or_bytes[other_stage_index] = item_mask;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        sample.or_bytes[other_stage_index] = 0u;
        sample.or_bytes[stage_item_index] = item_mask;
        sample.inventory_key_sequence[1] = 30u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));

        baseline.or_bytes[stage_item_index] = item_mask;
        assert(!bluewake_coop_world_pickup_receipt_begin(
            item, 1u, stage, &baseline, &receipt));
        baseline.or_bytes[stage_item_index] = 0u;
    }

    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x4Cu, 1u, UINT8_MAX, &baseline, &receipt));
}

static void test_unsupported_items(void) {
    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[0] = 5u;
    BlueWakeCoopPickupReceipt receipt;
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x01u, 0u, 0u, &baseline, &receipt));
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x5Au, 0u, 0u, &baseline, &receipt));
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x15u, 0u, 0u, &baseline, &receipt));
    assert(!bluewake_coop_world_pickup_receipt_supported(0x5Au));
    assert(!bluewake_coop_world_pickup_receipt_supported(0x6Cu));
    assert(bluewake_coop_world_pickup_receipt_supported(0x4Eu));
    assert(bluewake_coop_world_pickup_receipt_fail_closed(0x4Eu));
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x50u, 0u, 0u, &baseline, NULL));
}

static void test_rupee_receipt_requires_exact_denomination_delta(void) {
    assert(bluewake_coop_world_rupee_pickup_amount(0x01u, NULL));
    assert(bluewake_coop_world_rupee_pickup_amount(0x02u, NULL));
    assert(bluewake_coop_world_rupee_pickup_amount(0x03u, NULL));
    assert(bluewake_coop_world_rupee_pickup_amount(0x04u, NULL));
    assert(bluewake_coop_world_rupee_pickup_amount(0x05u, NULL));
    assert(bluewake_coop_world_rupee_pickup_amount(0x06u, NULL));
    assert(bluewake_coop_world_rupee_pickup_amount(0x0Fu, NULL));
    uint16_t subdungeon_rupee_amount = 0u;
    assert(bluewake_coop_world_rupee_pickup_amount(
        0x1Au, &subdungeon_rupee_amount));
    assert(subdungeon_rupee_amount == 10u);
    static const uint8_t tingle_rupee_items[] = {
        0xB3u, 0xB4u, 0xB5u, 0xB6u, 0xB7u, 0xB8u
    };
    static const uint16_t tingle_rupee_amounts[] = {
        50u, 100u, 150u, 200u, 250u, 500u
    };
    for (size_t i = 0u; i < sizeof(tingle_rupee_items); ++i) {
        uint16_t amount = 0u;
        assert(bluewake_coop_world_rupee_pickup_amount(
            tingle_rupee_items[i], &amount));
        assert(amount == tingle_rupee_amounts[i]);
    }
    assert(!bluewake_coop_world_rupee_pickup_amount(0x09u, NULL));
    BlueWakeCoopProgress sample = {0};
    sample.ready = 1u;
    sample.rupees_dirty = 1u;
    sample.inventory_key_sequence[1] = 42u;
    sample.rupees = 101u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x01u, 100u, 1000u, 41u, &sample, 1u));

    sample.rupees = 100u;
    assert(!bluewake_coop_world_rupee_receipt_matches(
        0x01u, 100u, 1000u, 41u, &sample, 1u)); // no reward below cap
    sample.rupees = 102u;
    assert(!bluewake_coop_world_rupee_receipt_matches(
        0x01u, 100u, 1000u, 41u, &sample, 1u)); // ambiguous/unrelated delta
    sample.rupees = 101u;
    sample.inventory_key_sequence[1] = 41u;
    assert(!bluewake_coop_world_rupee_receipt_matches(
        0x01u, 100u, 1000u, 41u, &sample, 1u)); // stale sample
    sample.inventory_key_sequence[1] = 42u;
    assert(!bluewake_coop_world_rupee_receipt_matches(
        0x01u, 100u, 1000u, 41u, &sample, 0u)); // wrong claimant
    sample.rupees_dirty = 0u;
    assert(!bluewake_coop_world_rupee_receipt_matches(
        0x01u, 100u, 1000u, 41u, &sample, 1u)); // no rupee update reported

    sample.rupees_dirty = 1u;
    sample.rupees = 105u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x02u, 100u, 1000u, 41u, &sample, 1u));
    sample.rupees = 110u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x03u, 100u, 1000u, 41u, &sample, 1u));
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x1Au, 100u, 1000u, 41u, &sample, 1u));
    sample.rupees = 120u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x04u, 100u, 1000u, 41u, &sample, 1u));
    sample.rupees = 150u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x05u, 100u, 1000u, 41u, &sample, 1u));
    sample.rupees = 200u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x06u, 100u, 1000u, 41u, &sample, 1u));
    sample.rupees = 300u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x0Fu, 100u, 1000u, 41u, &sample, 1u));
    sample.rupees = 600u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0xB8u, 100u, 1000u, 41u, &sample, 1u));
    sample.rupees = 599u;
    assert(!bluewake_coop_world_rupee_receipt_matches(
        0xB8u, 100u, 1000u, 41u, &sample, 1u));
    sample.rupees = 149u;
    assert(!bluewake_coop_world_rupee_receipt_matches(
        0x05u, 100u, 1000u, 41u, &sample, 1u));
    sample.rupees = 200u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x02u, 198u, 200u, 41u, &sample, 1u)); // capped at wallet limit
    sample.rupees = 1000u;
    sample.rupees_dirty = 0u;
    assert(bluewake_coop_world_rupee_receipt_matches(
        0x01u, 1000u, 1000u, 41u, &sample, 1u)); // full wallet, unchanged
    sample.rupees = 1001u;
    assert(!bluewake_coop_world_rupee_receipt_matches(
        0x01u, 1000u, 1000u, 41u, &sample, 1u)); // impossible over-cap state
    assert(!bluewake_coop_world_rupee_receipt_matches(
        0x01u, 100u, 0u, 41u, &sample, 1u)); // unknown wallet capacity
}

static void test_resource_pickup_receipt_requires_exact_resource_delta(void) {
    uint8_t resource_index = UINT8_MAX;
    uint16_t amount = 0u;
    assert(bluewake_coop_world_resource_pickup_amount(
        0x10u, &resource_index, &amount));
    assert(resource_index == 0u && amount == 10u);
    assert(bluewake_coop_world_resource_pickup_amount(
        0x11u, &resource_index, &amount));
    assert(resource_index == 0u && amount == 20u);
    assert(bluewake_coop_world_resource_pickup_amount(
        0x12u, &resource_index, &amount));
    assert(resource_index == 0u && amount == 30u);
    assert(bluewake_coop_world_resource_pickup_amount(
        0x0Bu, &resource_index, &amount));
    assert(resource_index == 1u && amount == 5u);
    assert(bluewake_coop_world_resource_pickup_amount(
        0x0Eu, &resource_index, &amount));
    assert(resource_index == 1u && amount == 30u);
    assert(bluewake_coop_world_resource_pickup_amount(
        0x09u, &resource_index, &amount));
    assert(resource_index == 2u && amount == 4u);
    assert(bluewake_coop_world_resource_pickup_amount(
        0x0Au, &resource_index, &amount));
    assert(resource_index == 2u && amount == 8u);
    assert(!bluewake_coop_world_resource_pickup_amount(
        0x13u, &resource_index, &amount));

    BlueWakeCoopProgress sample = {0};
    sample.ready = 1u;
    sample.resource_dirty_mask = 1u;
    sample.inventory_key_sequence[1] = 42u;
    sample.resources[0] = 25u;
    assert(bluewake_coop_world_resource_receipt_matches(
        0x10u, 15u, 60u, 41u, &sample, 1u));

    sample.resources[0] = 24u;
    assert(!bluewake_coop_world_resource_receipt_matches(
        0x10u, 15u, 60u, 41u, &sample, 1u)); // wrong delta
    sample.resources[0] = 25u;
    sample.resource_dirty_mask = 0u;
    assert(!bluewake_coop_world_resource_receipt_matches(
        0x10u, 15u, 60u, 41u, &sample, 1u)); // no resource change receipt
    sample.resource_dirty_mask = 1u;
    sample.inventory_key_sequence[1] = 41u;
    assert(!bluewake_coop_world_resource_receipt_matches(
        0x10u, 15u, 60u, 41u, &sample, 1u)); // stale
    sample.inventory_key_sequence[1] = 42u;
    assert(!bluewake_coop_world_resource_receipt_matches(
        0x10u, 15u, 60u, 41u, &sample, 0u)); // wrong claimant

    sample.resources[0] = 60u;
    assert(bluewake_coop_world_resource_receipt_matches(
        0x12u, 55u, 60u, 41u, &sample, 1u)); // capped at capacity
    sample.resource_dirty_mask = 0u;
    assert(bluewake_coop_world_resource_receipt_matches(
        0x12u, 60u, 60u, 41u, &sample, 1u)); // already full without dirty bit
    sample.resources[0] = 59u;
    assert(!bluewake_coop_world_resource_receipt_matches(
        0x10u, 60u, 60u, 41u, &sample, 1u)); // full-wallet mismatch
    assert(!bluewake_coop_world_resource_receipt_matches(
        0x10u, 10u, 0u, 41u, &sample, 1u)); // unknown capacity
}

static void test_resource_item_ids_use_exact_generic_pickup_receipts(void) {
    static const struct {
        uint8_t item;
        uint8_t resource;
        uint8_t amount;
        uint8_t capacity_index;
        uint8_t before;
        uint8_t after;
    } awards[] = {
        {0x09u, 2u, 4u, 1u, 10u, 14u}, // small magic
        {0x0Au, 2u, 8u, 1u, 10u, 18u}, // large magic
        {0x0Bu, 1u, 5u, 3u, 10u, 15u}, // bombs 5
        {0x0Cu, 1u, 10u, 3u, 10u, 20u},
        {0x0Du, 1u, 20u, 3u, 10u, 30u},
        {0x0Eu, 1u, 30u, 3u, 10u, 40u},
        {0x10u, 0u, 10u, 2u, 10u, 20u}, // arrows 10
        {0x11u, 0u, 20u, 2u, 10u, 30u},
        {0x12u, 0u, 30u, 2u, 55u, 60u}, // exact capped result
    };
    for (size_t i = 0u; i < sizeof(awards) / sizeof(awards[0]); ++i) {
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[1] = 80u;
        baseline.capacities[1] = 32u;
        baseline.capacities[2] = 60u;
        baseline.capacities[3] = 99u;
        baseline.resources[awards[i].resource] = awards[i].before;

        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported(awards[i].item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(awards[i].item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            awards[i].item, 1u, 0u, &baseline, &receipt));
        assert(receipt.active &&
               receipt.kind == 15u); // private RESOURCE_DELTA receipt kind
        assert(receipt.flag_byte == awards[i].resource);
        assert(receipt.flag_mask == awards[i].amount);
        assert(receipt.baseline_count == awards[i].before);
        assert(receipt.baseline_capacity ==
               baseline.capacities[awards[i].capacity_index]);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[1] = 81u;
        sample.resource_dirty_mask = (uint8_t)(1u << awards[i].resource);
        sample.resources[awards[i].resource] = (uint8_t)(awards[i].after - 1u);
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u)); // one short is not proof
        sample.resources[awards[i].resource] = awards[i].after;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u)); // exact capped or uncapped award
        sample.capacities[awards[i].capacity_index]++;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u)); // capacity changed mid-receipt
        sample.capacities[awards[i].capacity_index]--;
        BlueWakeCoopPickupReceipt altered = receipt;
        altered.flag_mask = (uint8_t)(receipt.flag_mask + 1u);
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &altered, &sample, 1u)); // altered denomination is rejected

        sample.resource_dirty_mask = 0u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u)); // no sampled resource write
        sample.resource_dirty_mask = (uint8_t)(1u << awards[i].resource);
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 0u)); // claimant identity remains bound

        BlueWakeCoopProgress full = baseline;
        full.resources[awards[i].resource] =
            full.capacities[awards[i].capacity_index];
        assert(!bluewake_coop_world_pickup_receipt_begin(
            awards[i].item, 1u, 0u, &full, &receipt));
    }
}

static void test_capacity_upgrade_receipts_require_exact_capacity(void) {
    static const struct {
        uint8_t item;
        uint8_t capacity_index;
        uint8_t target;
    } upgrades[] = {
        {0xABu, 0u, 1u}, {0xACu, 0u, 2u},
        {0xADu, 3u, 60u}, {0xAEu, 3u, 99u},
        {0xAFu, 2u, 60u}, {0xB0u, 2u, 99u},
        {0xB2u, 1u, 32u},
    };
    for (size_t i = 0u; i < sizeof(upgrades) / sizeof(upgrades[0]); ++i) {
        BlueWakeCoopProgress baseline = {0};
        baseline.ready = 1u;
        baseline.inventory_key_sequence[1] = 40u;
        BlueWakeCoopPickupReceipt receipt;
        assert(bluewake_coop_world_pickup_receipt_supported(upgrades[i].item));
        assert(bluewake_coop_world_pickup_receipt_fail_closed(upgrades[i].item));
        assert(bluewake_coop_world_pickup_receipt_begin(
            upgrades[i].item, 1u, 0u, &baseline, &receipt));
        assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_CAPACITY);
        assert(receipt.flag_byte == upgrades[i].capacity_index);
        assert(receipt.flag_mask == upgrades[i].target);

        BlueWakeCoopProgress sample = baseline;
        sample.inventory_key_sequence[1] = 41u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        sample.capacities[upgrades[i].capacity_index] = upgrades[i].target;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));

        // A capacity change in a different field, a wrong target tier, or a
        // stale sample cannot finalize this particular pickup.
        sample.capacities[upgrades[i].capacity_index] =
            (uint8_t)(upgrades[i].target - 1u);
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        sample.capacities[upgrades[i].capacity_index] = upgrades[i].target;
        sample.inventory_key_sequence[1] = 40u;
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &receipt, &sample, 1u));
        if (upgrades[i].capacity_index != 0u) {
            sample.inventory_key_sequence[1] = 41u;
            sample.capacities[upgrades[i].capacity_index] = 0u;
            sample.capacities[0] = upgrades[i].target;
            assert(!bluewake_coop_world_pickup_receipt_matches(
                &receipt, &sample, 1u));
        }
    }

    BlueWakeCoopProgress already_upgraded = {0};
    already_upgraded.ready = 1u;
    already_upgraded.inventory_key_sequence[1] = 40u;
    already_upgraded.capacities[0] = 1u;
    BlueWakeCoopPickupReceipt receipt;
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0xABu, 1u, 0u, &already_upgraded, &receipt));
    assert(!bluewake_coop_world_pickup_receipt_supported(0xB1u));
}

static void test_heart_award_receipt_is_bound_to_reserved_pickup(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 11u);
    bluewake_coop_world_state_set_connection_generation(&state, 1u, 12u);

    BlueWakeCoopWorldEvent event = {0};
    BlueWakeCoopWorldEvent applied = {0};
    event.event_id = 1u;
    event.entity_id = UINT64_C(0x1020304050607080);
    event.origin_slot = 0u;
    event.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(event.stage_name, "Cave02", 6u);
    event.room = 3;
    // ZeldaRET's retail 0x3F alternate heart piece uses the same +1
    // maximum-health award as 0x07 and must enter the exact server receipt path.
    event.value = 0x3Fu;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 11u, &event, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(applied.observed_revision == 1u);

    BlueWakeCoopWorldEvent pending_claim = event;
    pending_claim.event_id = 2u;
    pending_claim.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    pending_claim.observed_revision = 1u;

    BlueWakeCoopWorldEvent receipt = {0};
    receipt.event_id = 1u;
    receipt.entity_id = event.entity_id;
    receipt.origin_slot = 1u;
    receipt.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
    memcpy(receipt.stage_name, event.stage_name, sizeof(receipt.stage_name));
    receipt.room = event.room;
    receipt.observed_revision = 1u;
    receipt.value = 0x3Fu;
    assert(bluewake_coop_world_state_apply(
        &state, 1u, 12u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_INVALID);

    receipt.origin_slot = 0u;
    receipt.event_id = 3u;
    receipt.value = 0x08u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 11u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_INVALID);
    receipt.value = 0x3Fu;
    receipt.observed_revision = 2u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 11u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_CONFLICT);
    receipt.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 11u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(applied.observed_revision == 1u);

    receipt.event_id = 4u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 11u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_DUPLICATE);

    // The receipt came after the staged claim in the client's event stream.
    // Server-side finalization must still apply the pending transition without
    // trying to re-consume that now-stale client event ID.
    assert(bluewake_coop_world_state_commit_pickup_claim(
        &state, 0u, &pending_claim, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    const BlueWakeCoopWorldObject* object =
        bluewake_coop_world_state_object(&state, 0u);
    assert(object != NULL && object->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
           object->pickup_award_receipt_committed);
}

static void test_bottle_pickup_reservations_serialize_shared_slots(void) {
    BlueWakeCoopWorldState state;
    BlueWakeCoopWorldEvent event = {0};
    BlueWakeCoopWorldEvent applied = {0};
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 21u);
    bluewake_coop_world_state_set_connection_generation(&state, 1u, 22u);

    event.event_id = 1u;
    event.entity_id = UINT64_C(0xB0771E0000000001);
    event.origin_slot = 0u;
    event.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(event.stage_name, "Outset", 6u);
    event.room = 0;
    event.value = 0x52u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 21u, &event, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

    // Ordinary pickups do not wait behind the bottle-slot transaction.
    BlueWakeCoopWorldEvent ordinary = event;
    ordinary.event_id = 1u;
    ordinary.entity_id = UINT64_C(0xB0771E0000000010);
    ordinary.origin_slot = 1u;
    ordinary.value = 0x01u;
    assert(bluewake_coop_world_state_apply(
        &state, 1u, 22u, &ordinary, &applied) ==
        BLUEWAKE_COOP_WORLD_APPLIED);

    // A second PC's bottle replacement must remain queued until the first
    // reservation's exact receipt/claim is committed, preventing two awards
    // from racing against the same full canonical bottle baseline.
    BlueWakeCoopWorldEvent competing = event;
    competing.event_id = 2u;
    competing.entity_id = UINT64_C(0xB0771E0000000002);
    competing.origin_slot = 1u;
    competing.value = 0x55u;
    assert(bluewake_coop_world_state_apply(
        &state, 1u, 22u, &competing, &applied) ==
        BLUEWAKE_COOP_WORLD_CONFLICT);

    BlueWakeCoopWorldEvent claim = event;
    claim.event_id = 2u;
    claim.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    claim.observed_revision = 1u;
    assert(bluewake_coop_world_state_commit_pickup_claim(
        &state, 0u, &claim, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

    // The rejected request was not acknowledged. Retrying its same event ID
    // succeeds once the first pickup leaves RESERVED state.
    assert(bluewake_coop_world_state_apply(
        &state, 1u, 22u, &competing, &applied) ==
        BLUEWAKE_COOP_WORLD_APPLIED);
    assert(applied.kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
           BLUEWAKE_COOP_PICKUP_ITEM_VALUE(applied.value) == 0x55u);
}

static void test_fairy_heal_receipt_is_claimant_bound_and_one_shot(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 31u);
    bluewake_coop_world_state_set_connection_generation(&state, 1u, 32u);

    BlueWakeCoopWorldEvent event = {0};
    BlueWakeCoopWorldEvent applied = {0};
    event.event_id = 1u;
    event.entity_id = UINT64_C(0xFA1FA1F000000001);
    event.origin_slot = 0u;
    event.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(event.stage_name, "Outset  ", BLUEWAKE_COOP_STAGE_NAME_SIZE);
    event.room = 0;
    event.value = 0x16u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 31u, &event, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(applied.observed_revision == 1u);

    BlueWakeCoopWorldEvent receipt = {0};
    receipt.event_id = 1u;
    receipt.entity_id = event.entity_id;
    receipt.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
    memcpy(receipt.stage_name, event.stage_name, sizeof(receipt.stage_name));
    receipt.room = event.room;
    receipt.observed_revision = 1u;
    receipt.value = 0x16u;
    receipt.origin_slot = 1u;
    assert(bluewake_coop_world_state_apply(
        &state, 1u, 32u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_INVALID);

    receipt.origin_slot = 0u;
    receipt.event_id = 2u;
    receipt.observed_revision = 2u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 31u, &receipt, &applied) ==
        BLUEWAKE_COOP_WORLD_CONFLICT);

    receipt.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 31u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(applied.observed_revision == 1u);
    receipt.event_id = 3u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 31u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_DUPLICATE);

    event.event_id = 2u;
    event.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    event.observed_revision = 1u;
    assert(bluewake_coop_world_state_commit_pickup_claim(
        &state, 0u, &event, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    const BlueWakeCoopWorldObject* object =
        bluewake_coop_world_state_object(&state, 0u);
    assert(object != NULL && object->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
           object->pickup_award_receipt_committed);
}

static void test_dungeon_item_award_receipt_is_bound_to_reservation(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 21u);
    static const uint8_t items[] = {0x4Cu, 0x4Du, 0x4Eu};
    for (size_t i = 0u; i < sizeof(items); ++i) {
        BlueWakeCoopWorldEvent pickup = {0};
        BlueWakeCoopWorldEvent applied = {0};
        pickup.event_id = 1u + (uint64_t)i * 3u;
        pickup.entity_id = UINT64_C(0x123456789ABCDEF0) + i;
        pickup.origin_slot = 0u;
        pickup.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
        memcpy(pickup.stage_name, "M_NewD2", 7u);
        pickup.room = 0;
        pickup.value = items[i];
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 21u, &pickup, &applied) ==
            BLUEWAKE_COOP_WORLD_APPLIED);

        BlueWakeCoopWorldEvent award = pickup;
        award.event_id++;
        award.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
        award.observed_revision = 1u;
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 21u, &award, &applied) ==
            BLUEWAKE_COOP_WORLD_APPLIED);
        assert(applied.observed_revision == 1u);

        award.event_id++;
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 21u, &award, &applied) ==
            BLUEWAKE_COOP_WORLD_DUPLICATE);
    }
}

static void test_inventory_item_cannot_use_consumable_award_receipt(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 1u, 41u);

    BlueWakeCoopWorldEvent pickup = {0};
    BlueWakeCoopWorldEvent applied = {0};
    pickup.event_id = 1u;
    pickup.entity_id = UINT64_C(0xB0B0000000000001);
    pickup.origin_slot = 1u;
    pickup.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(pickup.stage_name, "M_NewD2", 7u);
    pickup.room = 0;
    pickup.value = 0x2Au; // Magic Armor: exact inventory-slot proof follows.
    assert(bluewake_coop_world_state_apply(
        &state, 1u, 41u, &pickup, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

    BlueWakeCoopWorldEvent award = pickup;
    award.event_id = 2u;
    award.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
    award.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(
        &state, 1u, 41u, &award, &applied) == BLUEWAKE_COOP_WORLD_INVALID);
    const BlueWakeCoopWorldObject* object =
        bluewake_coop_world_state_object(&state, 0u);
    assert(object != NULL && object->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
           !object->pickup_award_receipt_committed);
}

static void test_disconnect_release_preserves_awarded_placed_pickup(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 51u);
    bluewake_coop_world_state_set_connection_generation(&state, 1u, 52u);

    BlueWakeCoopWorldEvent pickup = {0};
    BlueWakeCoopWorldEvent applied = {0};
    pickup.event_id = 1u;
    pickup.entity_id = UINT64_C(0xA11CE00000000001);
    pickup.origin_slot = 0u;
    pickup.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(pickup.stage_name, "sea", 4u);
    pickup.room = 0;
    pickup.value = 0x01u; // Green rupee requires a post-award receipt.
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 51u, &pickup, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

    BlueWakeCoopWorldEvent award = pickup;
    award.event_id = 2u;
    award.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
    award.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 51u, &award, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

    bluewake_coop_world_state_release_pickup_reservations(&state, 0u);
    const BlueWakeCoopWorldObject* object =
        bluewake_coop_world_state_object(&state, 0u);
    assert(object != NULL &&
           object->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
           object->pickup_award_receipt_committed &&
           object->value ==
               (0x01u | BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(0u)));

    BlueWakeCoopWorldEvent competing = pickup;
    competing.event_id = 1u;
    competing.origin_slot = 1u;
    assert(bluewake_coop_world_state_apply(
        &state, 1u, 52u, &competing, &applied) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);

    // Once the original claimant reports its claim, the acknowledged award
    // becomes the canonical consumed pickup for every peer snapshot.
    BlueWakeCoopWorldEvent claim = pickup;
    claim.event_id = 3u;
    claim.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    claim.observed_revision = 1u;
    assert(bluewake_coop_world_state_commit_pickup_claim(
        &state, 0u, &claim, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    object = bluewake_coop_world_state_object(&state, 0u);
    assert(object != NULL &&
           object->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
           object->revision == 2u &&
           object->pickup_award_receipt_committed &&
           applied.kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
           applied.observed_revision == 2u &&
           applied.value ==
               (0x01u | BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(0u)));

    // Reservations with no proof of a game award remain safe to release.
    pickup.entity_id++;
    pickup.event_id = 4u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 51u, &pickup, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    bluewake_coop_world_state_release_pickup_reservations(&state, 0u);
    assert(bluewake_coop_world_state_object(&state, 1u) == NULL);
}

static void test_carried_actor_cancels_only_uncommitted_reservation(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 61u);
    BlueWakeCoopWorldEvent pickup = {0};
    BlueWakeCoopWorldEvent applied = {0};
    pickup.event_id = 1u;
    pickup.entity_id = UINT64_C(0xCA221E0000000001);
    pickup.origin_slot = 0u;
    pickup.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(pickup.stage_name, "sea", 4u);
    pickup.room = 0;
    pickup.value = 0x01u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 61u, &pickup, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    BlueWakeCoopWorldEvent other_pickup = pickup;
    other_pickup.event_id = 2u;
    other_pickup.entity_id++;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 61u, &other_pickup, &applied) ==
        BLUEWAKE_COOP_WORLD_APPLIED);
    // Pending records use an independent first-free table. This unrelated
    // reward occupies slot 0 even though its world object is at index 1.
    state.pending_pickup_commits[0].active = true;
    state.pending_pickup_commits[0].event = other_pickup;
    state.pending_pickup_commits[17].active = true;
    state.pending_pickup_commits[17].event = pickup;
    assert(bluewake_coop_world_state_cancel_carried_pickup(
        &state, pickup.entity_id, pickup.stage_name));
    assert(state.object_count == 1u &&
           state.objects[0].entity_id == other_pickup.entity_id &&
           state.pending_pickup_commits[0].active &&
           state.pending_pickup_commits[0].event.entity_id ==
               other_pickup.entity_id &&
           !state.pending_pickup_commits[17].active);
    memset(&state.pending_pickup_commits[0], 0,
           sizeof(state.pending_pickup_commits[0]));

    BlueWakeCoopWorldEvent award = other_pickup;
    award.event_id = 3u;
    award.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
    award.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 61u, &award, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(!bluewake_coop_world_state_cancel_carried_pickup(
        &state, other_pickup.entity_id, other_pickup.stage_name));
    const BlueWakeCoopWorldObject* object =
        bluewake_coop_world_state_object(&state, 0u);
    assert(object != NULL &&
           object->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
           object->pickup_award_receipt_committed);

    // The held actor may enter room 2 while the pending pickup is still
    // reserved in room 1. Cancellation follows the unique actor/stage
    // reservation and clears the pending commit from its original room.
    BlueWakeCoopWorldState changed_room_state;
    bluewake_coop_world_state_init(&changed_room_state);
    bluewake_coop_world_state_set_connection_generation(
        &changed_room_state, 0u, 62u);
    BlueWakeCoopWorldEvent old_room_pickup = pickup;
    old_room_pickup.event_id = 1u;
    old_room_pickup.room = 1;
    assert(bluewake_coop_world_state_apply(
        &changed_room_state, 0u, 62u, &old_room_pickup, &applied) ==
        BLUEWAKE_COOP_WORLD_APPLIED);
    changed_room_state.pending_pickup_commits[9].active = true;
    changed_room_state.pending_pickup_commits[9].event = old_room_pickup;
    BlueWakeCoopWorldEvent unrelated_reservation = other_pickup;
    unrelated_reservation.event_id = 2u;
    assert(bluewake_coop_world_state_apply(
        &changed_room_state, 0u, 62u, &unrelated_reservation, &applied) ==
        BLUEWAKE_COOP_WORLD_APPLIED);
    BlueWakeCoopWorldEvent unrelated_receipt = unrelated_reservation;
    unrelated_receipt.event_id = 3u;
    unrelated_receipt.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
    unrelated_receipt.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(
        &changed_room_state, 0u, 62u, &unrelated_receipt, &applied) ==
        BLUEWAKE_COOP_WORLD_APPLIED);
    assert(bluewake_coop_world_state_cancel_carried_pickup(
        &changed_room_state, old_room_pickup.entity_id,
        old_room_pickup.stage_name));
    assert(changed_room_state.object_count == 1u &&
           changed_room_state.objects[0].entity_id == unrelated_receipt.entity_id &&
           changed_room_state.objects[0].pickup_award_receipt_committed &&
           !changed_room_state.pending_pickup_commits[9].active);

    // If identity is ambiguous across two rooms, fail closed and preserve
    // both reservations and both independent pending commits.
    old_room_pickup.event_id = 4u;
    assert(bluewake_coop_world_state_apply(
        &changed_room_state, 0u, 62u, &old_room_pickup, &applied) ==
        BLUEWAKE_COOP_WORLD_APPLIED);
    changed_room_state.pending_pickup_commits[9].active = true;
    changed_room_state.pending_pickup_commits[9].event = old_room_pickup;
    BlueWakeCoopWorldEvent duplicate_room_pickup = old_room_pickup;
    duplicate_room_pickup.event_id = 5u;
    duplicate_room_pickup.room = 2;
    assert(bluewake_coop_world_state_apply(
        &changed_room_state, 0u, 62u, &duplicate_room_pickup, &applied) ==
        BLUEWAKE_COOP_WORLD_APPLIED);
    changed_room_state.pending_pickup_commits[10].active = true;
    changed_room_state.pending_pickup_commits[10].event = duplicate_room_pickup;
    assert(!bluewake_coop_world_state_cancel_carried_pickup(
        &changed_room_state, old_room_pickup.entity_id,
        old_room_pickup.stage_name));
    assert(changed_room_state.object_count == 3u &&
           changed_room_state.pending_pickup_commits[9].active &&
           changed_room_state.pending_pickup_commits[10].active);
}

static void test_tbox_boss_key_receipt_is_bound_to_exact_chest(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 22u);
    state.object_count = 1u;
    BlueWakeCoopWorldObject* chest = &state.objects[0];
    chest->entity_id = UINT64_C(0xB055000000000001);
    chest->revision = 7u;
    chest->value = 0x4Eu | BLUEWAKE_COOP_TBOX_CLAIMANT_ENCODE(0u);
    chest->kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    chest->room = 0;
    memcpy(chest->stage_name, "M_NewD2", 7u);
    chest->source_parameters = 0xFF200600u;
    chest->tbox_dungeon_item_baseline_valid = true;
    chest->tbox_dungeon_item_baseline_save_slot = 5u;

    BlueWakeCoopWorldEvent receipt = {0};
    BlueWakeCoopWorldEvent applied = {0};
    receipt.event_id = 1u;
    receipt.entity_id = chest->entity_id;
    receipt.observed_revision = chest->revision;
    receipt.origin_slot = 0u;
    receipt.kind = BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT;
    memcpy(receipt.stage_name, chest->stage_name, sizeof(receipt.stage_name));
    receipt.room = chest->room;
    receipt.value = 0x4Eu;
    receipt.source_parameters = chest->source_parameters;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 22u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(chest->tbox_dungeon_item_receipt_pending);

    receipt.event_id++;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 22u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_DUPLICATE);
}

static void test_tbox_small_key_receipt_is_bound_to_claimant_and_chest(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 22u);
    bluewake_coop_world_state_set_connection_generation(&state, 1u, 23u);
    state.object_count = 1u;
    BlueWakeCoopWorldObject* chest = &state.objects[0];
    chest->entity_id = UINT64_C(0x5A11000000000001);
    chest->revision = 7u;
    chest->value = 0x15u | BLUEWAKE_COOP_TBOX_CLAIMANT_ENCODE(0u);
    chest->kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    chest->room = 0;
    memcpy(chest->stage_name, "M_NewD2", 7u);
    chest->source_parameters = 0xFF200601u;

    BlueWakeCoopWorldEvent receipt = {0};
    BlueWakeCoopWorldEvent applied = {0};
    receipt.event_id = 1u;
    receipt.entity_id = chest->entity_id;
    receipt.observed_revision = chest->revision;
    receipt.origin_slot = 1u;
    receipt.kind = BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT;
    memcpy(receipt.stage_name, chest->stage_name, sizeof(receipt.stage_name));
    receipt.room = chest->room;
    receipt.value = 0x15u;
    receipt.source_parameters = chest->source_parameters;
    assert(bluewake_coop_world_state_apply(
        &state, 1u, 23u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_INVALID);
    assert(!chest->tbox_small_key_receipt_committed);

    receipt.origin_slot = 0u;
    receipt.source_parameters++;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 22u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_INVALID);
    receipt.source_parameters = chest->source_parameters;

    receipt.value = 0x16u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 22u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_INVALID);
    receipt.value = 0x15u;

    receipt.observed_revision--;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 22u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_CONFLICT);
    assert(!chest->tbox_small_key_receipt_committed);
    receipt.observed_revision = chest->revision;

    assert(bluewake_coop_world_state_apply(
        &state, 0u, 22u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(chest->tbox_small_key_receipt_committed);
    assert(applied.entity_id == chest->entity_id);
    assert(applied.observed_revision == chest->revision);

    receipt.event_id++;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 22u, &receipt, &applied) == BLUEWAKE_COOP_WORLD_DUPLICATE);
}

static void test_tbox_heart_receipt_requires_exact_progress(void) {
    static const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'D', 'r', 'a', 'g', 'o', 'n', 0, 0};
    const uint8_t owner = 1u;
    static const uint8_t heart_items[] = {0x07u, 0x08u, 0x3Fu};
    for (size_t heart_index = 0u;
         heart_index < sizeof(heart_items) / sizeof(heart_items[0]);
         ++heart_index) {
        const uint8_t item = heart_items[heart_index];
        BlueWakeCoopWorldState state;
        bluewake_coop_world_state_init(&state);
        bluewake_coop_world_state_set_connection_generation(
            &state, owner, 5u);
        bluewake_coop_world_state_set_connection_generation(
            &state, (uint8_t)(owner + 1u), 7u);
        BlueWakeCoopWorldEvent open = {0};
        open.event_id = 1u;
        open.entity_id = UINT64_C(0xABCDEF0102030400) + item;
        open.origin_slot = owner;
        open.kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
        memcpy(open.stage_name, stage, sizeof(stage));
        open.room = 3;
        open.value = item;
        open.source_parameters = 0x31415926u + item;
        BlueWakeCoopWorldEvent applied = {0};
        assert(bluewake_coop_world_state_apply(
            &state, owner, 5u, &open, &applied) ==
            BLUEWAKE_COOP_WORLD_APPLIED);
        BlueWakeCoopWorldObject* chest = &state.objects[0];
        chest->tbox_heart_item_number = item;
        chest->tbox_heart_baseline_valid = true;
        chest->tbox_heart_baseline_sequence = 10u;
        chest->tbox_heart_baseline_maximum_health = 20u;

        BlueWakeCoopWorldEvent receipt = open;
        receipt.event_id = 2u;
        receipt.kind = BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT;
        receipt.observed_revision = 1u;
        assert(bluewake_coop_world_state_apply(
            &state, (uint8_t)(owner + 1u), 7u, &receipt, &applied) ==
            BLUEWAKE_COOP_WORLD_INVALID);
        BlueWakeCoopWorldEvent wrong_item = receipt;
        wrong_item.value = item == 0x07u ? 0x08u : 0x07u;
        assert(bluewake_coop_world_state_apply(
            &state, owner, 5u, &wrong_item, &applied) ==
            BLUEWAKE_COOP_WORLD_INVALID);
        assert(bluewake_coop_world_state_apply(
            &state, owner, 5u, &receipt, &applied) ==
            BLUEWAKE_COOP_WORLD_APPLIED);
        assert(chest->tbox_heart_receipt_pending &&
               !chest->tbox_heart_receipt_committed);
        assert(bluewake_coop_world_state_apply(
            &state, owner, 5u, &receipt, &applied) ==
            BLUEWAKE_COOP_WORLD_DUPLICATE);

        BlueWakeCoopProgress sample = {0};
        sample.ready = 1u;
        sample.inventory_key_sequence[owner] = 11u;
        sample.maximum_health = 20u;
        assert(!bluewake_coop_world_tbox_heart_receipt_observe(
            chest, &sample, owner));
        sample.maximum_health = item == 0x08u ? 21u : 24u;
        assert(!bluewake_coop_world_tbox_heart_receipt_observe(
            chest, &sample, owner));
        sample.maximum_health = item == 0x08u ? 24u : 21u;
        assert(bluewake_coop_world_tbox_heart_receipt_observe(
            chest, &sample, owner));
        assert(!chest->tbox_heart_receipt_pending &&
               chest->tbox_heart_receipt_committed);
        assert(!bluewake_coop_world_tbox_heart_receipt_observe(
            chest, &sample, owner));
    }
}

static void test_tbox_exact_inventory_and_event_receipts(void) {
    static const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'O', 'u', 't', 's', 'e', 't', 0, 0};
    static const uint8_t items[] = {0x20u, 0xB9u};
    for (size_t n = 0u; n < sizeof(items); ++n) {
        const uint8_t item = items[n];
        BlueWakeCoopWorldState state;
        bluewake_coop_world_state_init(&state);
        bluewake_coop_world_state_set_connection_generation(&state, 0u, 41u);
        BlueWakeCoopWorldEvent open = {0};
        BlueWakeCoopWorldEvent applied = {0};
        open.event_id = 1u;
        open.entity_id = UINT64_C(0x7100000000000000) + item;
        open.origin_slot = 0u;
        open.kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
        memcpy(open.stage_name, stage, sizeof(stage));
        open.room = 0;
        open.value = item;
        open.source_parameters = 0xFF200600u + item;
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 41u, &open, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

        BlueWakeCoopWorldObject* chest = &state.objects[0];
        chest->tbox_exact_item_number = item;
        chest->tbox_exact_baseline_valid = true;
        chest->tbox_exact_baseline_sequence = 100u;
        if (item == 0x20u) {
            chest->tbox_exact_kind = BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT;
            chest->tbox_exact_flag_byte = 0u;
            chest->tbox_exact_baseline_item_slot = 0xFFu;
        } else {
            chest->tbox_exact_kind = BLUEWAKE_COOP_PICKUP_RECEIPT_EVENT_FLAG;
            chest->tbox_exact_flag_byte = 0x35u;
            chest->tbox_exact_flag_mask = 0x08u;
        }
        assert(!chest->tbox_exact_receipt_pending &&
               !chest->tbox_exact_receipt_committed);

        BlueWakeCoopWorldEvent receipt = open;
        receipt.event_id = 2u;
        receipt.observed_revision = 1u;
        receipt.kind = BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT;
        assert(bluewake_coop_world_state_apply(
            &state, 1u, 0u, &receipt, &applied) ==
            BLUEWAKE_COOP_WORLD_INVALID); // wrong claimant

        BlueWakeCoopWorldEvent wrong_item = receipt;
        wrong_item.value = item == 0x20u ? 0xB9u : 0x20u;
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 41u, &wrong_item, &applied) ==
            BLUEWAKE_COOP_WORLD_INVALID); // wrong reward for this chest
        BlueWakeCoopWorldEvent unsupported = receipt;
        unsupported.value = 0x37u;
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 41u, &unsupported, &applied) ==
            BLUEWAKE_COOP_WORLD_INVALID); // fail closed

        assert(bluewake_coop_world_state_apply(
            &state, 0u, 41u, &receipt, &applied) ==
            BLUEWAKE_COOP_WORLD_APPLIED);
        assert(chest->tbox_exact_receipt_pending &&
               !chest->tbox_exact_receipt_committed);
        receipt.event_id++;
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 41u, &receipt, &applied) ==
            BLUEWAKE_COOP_WORLD_DUPLICATE); // one-shot receipt replay

        BlueWakeCoopPickupReceipt proof = {0};
        proof.baseline_sequence = 100u;
        proof.item_id = item;
        proof.owner_slot = 0u;
        proof.flag_byte = chest->tbox_exact_flag_byte;
        proof.flag_mask = chest->tbox_exact_flag_mask;
        proof.kind = chest->tbox_exact_kind;
        proof.baseline_item_slot = chest->tbox_exact_baseline_item_slot;
        proof.active = true;
        BlueWakeCoopProgress sample = {0};
        sample.ready = 1u;
        sample.inventory_key_sequence[0] = 100u;
        if (item == 0x20u) {
            sample.item_slot_dirty_mask = 1u;
            sample.item_slots[0] = item;
        } else {
            const uint32_t flag_index =
                BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
                BLUEWAKE_COOP_PROGRESS_STAGES * 33u + 0x35u;
            sample.or_bytes[flag_index] = 0x08u;
        }
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &proof, &sample, 0u)); // stale despite the changed reward field
        sample.inventory_key_sequence[0] = 101u;
        assert(bluewake_coop_world_pickup_receipt_matches(
            &proof, &sample, 0u)); // exact post-award state
        assert(!bluewake_coop_world_pickup_receipt_matches(
            &proof, &sample, 1u)); // wrong claimant's sample
    }

    BlueWakeCoopProgress baseline = {0};
    baseline.ready = 1u;
    baseline.inventory_key_sequence[0] = 1u;
    BlueWakeCoopPickupReceipt unsupported_proof = {0};
    assert(!bluewake_coop_world_pickup_receipt_begin(
        0x37u, 0u, 0u, &baseline, &unsupported_proof));
}

static void test_consumable_award_receipt_is_bound_to_reservation(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 31u);

    BlueWakeCoopWorldEvent pickup = {0};
    BlueWakeCoopWorldEvent applied = {0};
    pickup.event_id = 1u;
    pickup.entity_id = UINT64_C(0xA23456789ABCDEF0);
    pickup.origin_slot = 0u;
    pickup.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(pickup.stage_name, "sea", 4u);
    pickup.room = 0;
    static const uint8_t rupee_items[] = {
        0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x06u, 0x0Fu,
        0x10u, 0x11u, 0x12u
    };
    uint64_t next_event_id = 1u;
    for (size_t i = 0u; i < sizeof(rupee_items); ++i) {
        pickup.event_id = next_event_id++;
        pickup.entity_id = UINT64_C(0xA23456789ABCDEF0) + i;
        pickup.origin_slot = 0u;
        pickup.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
        pickup.value = rupee_items[i];
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 31u, &pickup, &applied) ==
            BLUEWAKE_COOP_WORLD_APPLIED);

        BlueWakeCoopWorldEvent award = pickup;
        award.event_id = next_event_id++;
        award.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
        award.observed_revision = 1u;
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 31u, &award, &applied) ==
            BLUEWAKE_COOP_WORLD_APPLIED);

        BlueWakeCoopWorldEvent pending_claim = pickup;
        pending_claim.event_id = next_event_id++;
        pending_claim.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
        pending_claim.observed_revision = 1u;
        assert(bluewake_coop_world_state_commit_pickup_claim(
            &state, 0u, &pending_claim, &applied) ==
            BLUEWAKE_COOP_WORLD_APPLIED);
        const BlueWakeCoopWorldObject* object =
            bluewake_coop_world_state_object(&state, (uint16_t)i);
        assert(object != NULL &&
               object->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
               object->pickup_award_receipt_committed);
    }
}

static void test_fresh_same_player_door_spend_is_refunded(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 17u);

    BlueWakeCoopWorldEvent unlock = {0};
    unlock.event_id = 1u;
    unlock.entity_id = UINT64_C(0xD00D0001);
    unlock.origin_slot = 0u;
    unlock.kind = BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
    memcpy(unlock.stage_name, "Cave02", 6u);
    unlock.room = 0;
    unlock.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(0u, 1u);
    unlock.source_parameters =
        BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(7u, 0u);
    BlueWakeCoopWorldEvent applied;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 17u, &unlock, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

    // A transport replay of the committed event is not a second local spend.
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 17u, &unlock, &applied) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    bool refund = true;
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &unlock, &refund) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(!refund);

    // Advance this player's committed event watermark on another door. The
    // subsequent spend has a lower, previously unseen event ID: this models
    // an out-of-order stale-local-door report, not a transport replay.
    BlueWakeCoopWorldEvent later_unlock = unlock;
    later_unlock.event_id = 3u;
    later_unlock.entity_id = UINT64_C(0xD00D0002);
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 17u, &later_unlock, &applied) ==
        BLUEWAKE_COOP_WORLD_APPLIED);

    // The same player can still have a stale local locked-door copy. A fresh
    // event means retail consumed another key even though the canonical door
    // was already unlocked, so that spend must be returned exactly once.
    BlueWakeCoopWorldEvent stale_local_spend = unlock;
    stale_local_spend.event_id = 2u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 17u, &stale_local_spend, &applied) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    refund = false;
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &stale_local_spend, &refund) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(refund);

    // Replaying that refund-triggering event cannot award another key.
    refund = true;
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &stale_local_spend, &refund) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(!refund);

    // The generic replay ring is bounded. Advance it beyond the stale event
    // while keeping this same canonical door, then prove its refund cannot be
    // minted again after the ring forgets the event ID.
    for (uint64_t event_id = 4u;
         event_id < 2u * BLUEWAKE_COOP_WORLD_DEDUP_WINDOW + 8u;
         event_id += 2u) {
        BlueWakeCoopWorldEvent later_duplicate = unlock;
        later_duplicate.event_id = event_id;
        refund = true;
        assert(bluewake_coop_world_state_note_door_spend(
            &state, 0u, &later_duplicate, &refund) ==
            BLUEWAKE_COOP_WORLD_DUPLICATE);
        assert(refund);
    }
    refund = true;
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &stale_local_spend, &refund) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(!refund);

    // An unseen out-of-order stale spend inside the 128-ID sliding window
    // still receives its one legitimate refund.
    BlueWakeCoopWorldEvent delayed_spend = unlock;
    delayed_spend.event_id =
        2u * BLUEWAKE_COOP_WORLD_DEDUP_WINDOW + 5u;
    refund = false;
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &delayed_spend, &refund) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(refund);
    refund = true;
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &delayed_spend, &refund) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(!refund);

    const BlueWakeCoopWorldObject* door =
        bluewake_coop_world_state_object(&state, 0u);
    assert(door != NULL && door->revision == 1u &&
           BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(door->value) == 1u);
}

static void test_malformed_stale_door_spend_cannot_be_refunded(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 19u);

    BlueWakeCoopWorldEvent unlock = {0};
    unlock.event_id = 1u;
    unlock.entity_id = UINT64_C(0xD00D0003);
    unlock.origin_slot = 0u;
    unlock.kind = BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
    memcpy(unlock.stage_name, "Cave02", 6u);
    unlock.room = 0;
    unlock.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(2u, 1u);
    unlock.source_parameters =
        BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(7u, 0u);
    BlueWakeCoopWorldEvent applied;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 19u, &unlock, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

    // Advance the event watermark so both reports take the stale refund path
    // unless their door/key evidence is validated first.
    BlueWakeCoopWorldEvent later = unlock;
    later.event_id = 3u;
    later.entity_id++;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 19u, &later, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

    bool refund = true;
    BlueWakeCoopWorldEvent wrong_stage = unlock;
    wrong_stage.event_id = 2u;
    wrong_stage.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(1u, 1u);
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &wrong_stage, &refund) == BLUEWAKE_COOP_WORLD_INVALID);
    assert(!refund);

    BlueWakeCoopWorldEvent zero_spends = unlock;
    zero_spends.event_id = 2u;
    zero_spends.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(2u, 0u);
    refund = true;
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &zero_spends, &refund) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(!refund);
    const BlueWakeCoopWorldObject* door =
        bluewake_coop_world_state_object(&state, 0u);
    assert(door != NULL && door->revision == 1u &&
           BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(door->value) == 1u);
}

static void test_door_spend_revision_conflict_does_not_consume_event(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 20u);

    BlueWakeCoopWorldEvent unlock = {0};
    unlock.event_id = 1u;
    unlock.entity_id = UINT64_C(0xD00D0004);
    unlock.origin_slot = 0u;
    unlock.kind = BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
    memcpy(unlock.stage_name, "Cave02", 6u);
    unlock.room = 0;
    unlock.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(2u, 0u);
    unlock.source_parameters =
        BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(7u, 0u);
    BlueWakeCoopWorldEvent applied;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 20u, &unlock, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);

    BlueWakeCoopWorldObject* door = &state.objects[0];
    door->revision = UINT32_MAX;
    BlueWakeCoopWorldEvent spend = unlock;
    spend.event_id = 2u;
    spend.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(2u, 1u);

    bool refund = true;
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &spend, &refund) == BLUEWAKE_COOP_WORLD_CONFLICT);
    assert(!refund);
    assert(state.last_committed_event_id[0] == 1u);
    assert(state.committed_event_count[0] == 1u);

    // Once the revision can advance, the identical event must still commit;
    // the failed attempt must not have entered the replay window.
    door->revision = UINT32_MAX - 1u;
    assert(bluewake_coop_world_state_note_door_spend(
        &state, 0u, &spend, &refund) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(!refund);
    assert(state.last_committed_event_id[0] == 2u);
    assert(state.committed_event_count[0] == 2u);
    assert(door->revision == UINT32_MAX);
    assert(BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(door->value) == 1u);
}

static void test_released_transient_switches_are_reclaimed_after_room_unloads(void) {
    BlueWakeCoopWorldState state;
    bluewake_coop_world_state_init(&state);
    bluewake_coop_world_state_set_connection_generation(&state, 0u, 1u);
    bluewake_coop_world_state_set_connection_generation(&state, 1u, 1u);

    BlueWakeCoopWorldEvent event = {0};
    BlueWakeCoopWorldEvent applied;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS - 1u; ++i) {
        event.event_id = (uint64_t)i + 1u;
        event.entity_id = UINT64_C(0x5100000000000000) + i;
        event.origin_slot = 0u;
        event.kind = BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH;
        memcpy(event.stage_name, "OldStage", 8u);
        event.room = 0;
        event.value = 1u;
        assert(bluewake_coop_world_state_apply(
            &state, 0u, 1u, &event, &applied) ==
            BLUEWAKE_COOP_WORLD_APPLIED);
    }
    event.event_id = BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS;
    event.entity_id = UINT64_C(0x5100000000001000);
    memcpy(event.stage_name, "HoldRoom", 8u);
    event.room = 1;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 1u, &event, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(state.object_count == BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS);

    bluewake_coop_world_state_release_transient_switches(
        &state, 0u, NULL, 0);
    BlueWakeCoopTransform transforms[BLUEWAKE_COOP_PLAYERS] = {0};
    transforms[0].active = 1u;
    memcpy(transforms[0].stage_name, "Live", 4u);
    transforms[0].room = 0;
    transforms[1].active = 1u;
    memcpy(transforms[1].stage_name, "HoldRoom", 8u);
    transforms[1].room = 1;

    // The zero revision remains canonical while another client still has the
    // room loaded, so that client can observe the released switch.
    bluewake_coop_world_state_reclaim_unoccupied_transient_switches(
        &state, 0x03u, transforms);
    assert(state.object_count == 1u);
    const BlueWakeCoopWorldObject* held_room_switch =
        bluewake_coop_world_state_object(&state, 0u);
    assert(held_room_switch != NULL &&
           held_room_switch->kind ==
               BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH &&
           held_room_switch->value == 0u &&
           held_room_switch->revision == 2u);

    // Once every connected player has left, the room will be reinitialized
    // locally on its next load, so its released record can be discarded.
    memcpy(transforms[1].stage_name, "Live", 4u);
    transforms[1].room = 0;
    bluewake_coop_world_state_reclaim_unoccupied_transient_switches(
        &state, 0x03u, transforms);
    assert(state.object_count == 0u);

    event.event_id++;
    event.entity_id++;
    memcpy(event.stage_name, "Live", 4u);
    event.room = 0;
    event.value = 1u;
    assert(bluewake_coop_world_state_apply(
        &state, 0u, 1u, &event, &applied) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(state.object_count == 1u);
}

int main(void) {
    test_exact_unique_item_to_progress_mapping();
    test_strictly_newer_ready_sample_from_same_slot();
    test_joy_pendant_requires_exact_saved_spoil_count_delta();
    test_trade_goods_require_exact_reserve_flag_delta();
    test_reserve_story_rewards_require_exact_reserve_flag_delta();
    test_lithograph_handlers_require_their_exact_event_flag();
    test_spoils_require_their_exact_saved_count_delta();
    test_heart_pickups_require_exact_max_health_delta();
    test_unique_baseline_must_be_missing_and_valid();
    test_fail_closed_classification();
    test_bottle_history_behavior_is_preserved();
    test_inventory_pickups_require_exact_dirty_slot_transition();
    test_equipment_collectibles_require_exact_progress_flag();
    test_bait_pickups_require_exact_ever_owned_bit();
    test_chart_pickups_require_exact_acquired_map_bit();
    test_unused_high_map_ids_use_lithograph_event_flags();
    test_repeated_bottle_item_requires_exact_content_transition();
    test_dungeon_map_and_compass_receipts_are_stage_scoped();
    test_empty_bship_uses_exact_bottle_history_receipt();
    test_unsupported_items();
    test_rupee_receipt_requires_exact_denomination_delta();
    test_resource_pickup_receipt_requires_exact_resource_delta();
    test_resource_item_ids_use_exact_generic_pickup_receipts();
    test_capacity_upgrade_receipts_require_exact_capacity();
    test_heart_award_receipt_is_bound_to_reserved_pickup();
    test_bottle_pickup_reservations_serialize_shared_slots();
    test_fairy_heal_receipt_is_claimant_bound_and_one_shot();
    test_dungeon_item_award_receipt_is_bound_to_reservation();
    test_inventory_item_cannot_use_consumable_award_receipt();
    test_disconnect_release_preserves_awarded_placed_pickup();
    test_carried_actor_cancels_only_uncommitted_reservation();
    test_tbox_boss_key_receipt_is_bound_to_exact_chest();
    test_tbox_small_key_receipt_is_bound_to_claimant_and_chest();
    test_tbox_heart_receipt_requires_exact_progress();
    test_tbox_exact_inventory_and_event_receipts();
    test_consumable_award_receipt_is_bound_to_reservation();
    test_fresh_same_player_door_spend_is_refunded();
    test_malformed_stale_door_spend_cannot_be_refunded();
    test_door_spend_revision_conflict_does_not_consume_event();
    test_released_transient_switches_are_reclaimed_after_room_unloads();
    puts("Typed pickups and post-award reward receipt binding: PASS");
    return 0;
}
