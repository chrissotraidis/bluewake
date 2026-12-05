// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_tbox_reward.h"
#include "coop_world_state.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

static void begin_ticket(BlueWakeCoopTboxRewardTickets* tickets) {
    static const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'C', 'a', 'v', 'e', '1', '0', 0, 0};
    assert(bluewake_coop_tbox_reward_begin(
        tickets, 0x101u, 0x80001000u, 0xFF200600u, 1u,
        UINT64_C(0xC4E510), stage, 20, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER));
    assert(bluewake_coop_tbox_reward_set_key_baseline(
        tickets, 0x101u, 20u, 12u, 3u));
    assert(!bluewake_coop_tbox_reward_set_key_baseline(
        tickets, 0x999u, 20u, 12u, 3u));
}

static bool reviewed_exact_tbox_id(uint8_t item) {
    return item == 0x1Fu || (item >= 0x20u && item <= 0x2Au) ||
        (item >= 0x2Cu && item <= 0x31u) ||
        (item >= 0x33u && item <= 0x36u) ||
        (item >= 0x39u && item <= 0x3Cu) || item == 0x3Eu ||
        (item >= 0x42u && item <= 0x43u) ||
        (item >= 0x45u && item <= 0x4Bu) ||
        (item >= 0x4Fu && item <= 0x59u) ||
        (item >= 0x61u && item <= 0x6Bu) ||
        (item >= 0x6Du && item <= 0x72u) || item == 0x78u ||
        item == 0x82u || item == 0x83u ||
        (item >= 0x8Cu && item <= 0x9Eu) ||
        (item >= 0xABu && item <= 0xB0u) || item == 0xB2u ||
        (item >= 0xB9u && item <= 0xBEu) ||
        (item >= 0xC2u && item <= 0xFEu);
}

int main(void) {
    static const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'C', 'a', 'v', 'e', '1', '0', 0, 0};
    static const uint8_t other_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'C', 'a', 'v', 'e', '0', '2', 0, 0};
    BlueWakeCoopTboxRewardTickets tickets = {0};
    BlueWakeCoopTboxRewardReceipt receipt = {0};

    // The TBOX exact-receipt allowlist must stay exactly aligned with the
    // world reducer's persisted proof map, excluding receipt classes with
    // dedicated validators. This guards against broad/ambiguous admission.
    for (unsigned raw_item = 0u; raw_item <= UINT8_MAX; ++raw_item) {
        const uint8_t item = (uint8_t)raw_item;
        const bool dedicated = item == BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER ||
            (item >= BLUEWAKE_COOP_DUNGEON_MAP_ITEM_NUMBER &&
             item <= BLUEWAKE_COOP_DUNGEON_BOSS_KEY_ITEM_NUMBER) ||
            bluewake_coop_world_heart_pickup_item_supported(item);
        const bool exact = !dedicated && reviewed_exact_tbox_id(item) &&
            bluewake_coop_world_pickup_receipt_supported(item);
        assert(bluewake_coop_tbox_reward_exact_receipt_supported(item) ==
               exact);
        assert(bluewake_coop_tbox_reward_item_supported(item) ==
               (dedicated || exact));
    }

    assert(!bluewake_coop_tbox_reward_begin(
        &tickets, 0x101u, 0x80001000u, 0xFF200600u, 1u,
        UINT64_C(0xC4E510), stage, 20, 0x01u));
    assert(bluewake_coop_tbox_reward_item_supported(0x15u));
    assert(bluewake_coop_tbox_reward_item_supported(0x4Cu));
    assert(bluewake_coop_tbox_reward_item_supported(0x4Du));
    assert(bluewake_coop_tbox_reward_item_supported(0x4Eu));
    assert(bluewake_coop_tbox_reward_item_supported(0x07u));
    assert(bluewake_coop_tbox_reward_item_supported(0x08u));
    assert(bluewake_coop_tbox_reward_item_supported(0x3Fu));
    assert(bluewake_coop_tbox_reward_item_supported(0x20u)); // telescope slot
    assert(bluewake_coop_tbox_reward_item_supported(0xB9u)); // event flag 3508
    assert(!bluewake_coop_tbox_reward_item_supported(0x3Du));

    // Process IDs can be reused after a scene transition. A stale chest
    // ticket must not classify a different scene/item's pickup as its reward
    // and suppress that pickup's normal shared receipt.
    begin_ticket(&tickets);
    assert(bluewake_coop_tbox_reward_bind_demo_item(
        &tickets, 0x101u, 0x80001000u, 0x202u));
    assert(bluewake_coop_tbox_reward_might_match(
        &tickets, 0x202u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER, stage, 20));
    assert(!bluewake_coop_tbox_reward_might_match(
        &tickets, 0x202u, 0x20u, stage, 20));
    assert(!bluewake_coop_tbox_reward_might_match(
        &tickets, 0x202u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        other_stage, 20));
    assert(!bluewake_coop_tbox_reward_might_match(
        &tickets, 0x202u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER, stage, 19));
    // Demo_Item may be a global stage actor and report room -1.
    assert(bluewake_coop_tbox_reward_might_match(
        &tickets, 0x202u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER, stage, -1));
    bluewake_coop_tbox_reward_cancel(&tickets, 0x101u);

    begin_ticket(&tickets);
    assert(!bluewake_coop_tbox_reward_bind_demo_item(
        &tickets, 0x101u, 0x80002000u, 0x202u));
    assert(!bluewake_coop_tbox_reward_bind_demo_item(
        &tickets, 0x101u, 0x80001000u, UINT32_MAX));
    assert(!bluewake_coop_tbox_reward_complete(
        &tickets, 0x202u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 20, &receipt));

    // Runtime actor registration can recover the Demo_Item PID when the
    // generated chest-factory return callback is not reached. It must use
    // the exact item/stage/room tuple and fail closed on ambiguity.
    begin_ticket(&tickets);
    assert(!bluewake_coop_tbox_reward_bind_demo_item_unique(
        &tickets, 0x302u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        other_stage, 20));
    assert(!bluewake_coop_tbox_reward_bind_demo_item_unique(
        &tickets, 0x302u, 0x14u, stage, 20));
    assert(bluewake_coop_tbox_reward_bind_demo_item_unique(
        &tickets, 0x302u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, -1));
    assert(bluewake_coop_tbox_reward_complete(
        &tickets, 0x302u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, -1, &receipt));
    assert(receipt.room == 20);

    begin_ticket(&tickets);
    assert(bluewake_coop_tbox_reward_begin(
        &tickets, 0x303u, 0x80003000u, 0xFF200600u, 2u,
        UINT64_C(0xC4E511), stage, 20,
        BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER));
    assert(!bluewake_coop_tbox_reward_bind_demo_item_unique(
        &tickets, 0x304u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 20));
    bluewake_coop_tbox_reward_cancel(&tickets, 0x303u);
    assert(bluewake_coop_tbox_reward_bind_demo_item_unique(
        &tickets, 0x304u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 20));
    assert(bluewake_coop_tbox_reward_complete(
        &tickets, 0x304u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 20, &receipt));

    begin_ticket(&tickets);
    assert(bluewake_coop_tbox_reward_begin(
        &tickets, 0x305u, 0x80004000u, 0xFF200600u, 3u,
        UINT64_C(0xC4E512), stage, 21,
        BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER));
    assert(!bluewake_coop_tbox_reward_bind_demo_item_unique(
        &tickets, 0x306u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, -1));
    assert(bluewake_coop_tbox_reward_bind_demo_item_unique(
        &tickets, 0x306u, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 21));
    assert(bluewake_coop_tbox_reward_complete(
        &tickets, 0x306u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, -1, &receipt));
    assert(receipt.room == 21);
    bluewake_coop_tbox_reward_cancel(&tickets, 0x101u);

    begin_ticket(&tickets);
    assert(bluewake_coop_tbox_reward_bind_demo_item(
        &tickets, 0x101u, 0x80001000u, 0x202u));
    assert(!bluewake_coop_tbox_reward_complete(
        &tickets, 0x203u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 20, &receipt));
    assert(!bluewake_coop_tbox_reward_complete(
        &tickets, 0x202u, true, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 20, &receipt));
    assert(!bluewake_coop_tbox_reward_complete(
        &tickets, 0x202u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 20, &receipt));

    begin_ticket(&tickets);
    assert(bluewake_coop_tbox_reward_bind_demo_item(
        &tickets, 0x101u, 0x80001000u, 0x202u));
    assert(!bluewake_coop_tbox_reward_complete(
        &tickets, 0x202u, false, 0x01u, stage, 20, &receipt));

    begin_ticket(&tickets);
    assert(bluewake_coop_tbox_reward_bind_demo_item(
        &tickets, 0x101u, 0x80001000u, 0x202u));
    assert(!bluewake_coop_tbox_reward_complete(
        &tickets, 0x202u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        other_stage, 20, &receipt));

    begin_ticket(&tickets);
    assert(bluewake_coop_tbox_reward_bind_demo_item(
        &tickets, 0x101u, 0x80001000u, 0x202u));
    assert(!bluewake_coop_tbox_reward_complete(
        &tickets, 0x202u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 19, &receipt));

    begin_ticket(&tickets);
    assert(bluewake_coop_tbox_reward_bind_demo_item(
        &tickets, 0x101u, 0x80001000u, 0x202u));
    assert(bluewake_coop_tbox_reward_complete(
        &tickets, 0x202u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 20, &receipt));
    assert(receipt.chest_entity_id == UINT64_C(0xC4E510));
    assert(receipt.chest_parameters == 0xFF200600u);
    assert(receipt.chest_revision == 1u && receipt.room == 20);
    assert(receipt.item_number == BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER);
    assert(receipt.key_before_valid && receipt.key_before_sequence == 20u &&
           receipt.key_stage_slot == 12u && receipt.key_before_count == 3u);
    assert(memcmp(receipt.stage_name, stage, sizeof(stage)) == 0);
    assert(!bluewake_coop_tbox_reward_complete(
        &tickets, 0x202u, false, BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER,
        stage, 20, &receipt));

    bluewake_coop_tbox_reward_tickets_reset(&tickets);
    for (size_t i = 0u; i < BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT; ++i)
        assert(!tickets.entries[i].active);

    begin_ticket(&tickets);
    bluewake_coop_tbox_reward_cancel(&tickets, 0x101u);
    assert(!tickets.entries[0].active);

    // Dungeon maps and compasses use the same exact chest/PID/stage/room
    // binding as keys, rather than falling through to a same-scene placed-item
    // reservation when their Demo_Item callback runs.
    for (uint8_t item = BLUEWAKE_COOP_DUNGEON_MAP_ITEM_NUMBER;
         item <= BLUEWAKE_COOP_DUNGEON_BOSS_KEY_ITEM_NUMBER; ++item) {
        assert(bluewake_coop_tbox_reward_begin(
            &tickets, 0x301u + item, 0x80004000u, 0x12340000u + item,
            7u, UINT64_C(0xC4E600) + item, stage, 20, item));
        assert(bluewake_coop_tbox_reward_bind_demo_item(
            &tickets, 0x301u + item, 0x80004000u, 0x501u + item));
        assert(bluewake_coop_tbox_reward_might_match(
            &tickets, 0x501u + item, item, stage, 20));
        assert(bluewake_coop_tbox_reward_might_match(
            &tickets, 0xDEADu, item, stage, 20));
        assert(bluewake_coop_tbox_reward_complete(
            &tickets, 0x501u + item, false, item, stage, 20, &receipt));
        assert(receipt.item_number == item && receipt.chest_revision == 7u &&
               receipt.chest_entity_id == UINT64_C(0xC4E600) + item &&
               receipt.chest_parameters == 0x12340000u + item);
        assert(!bluewake_coop_tbox_reward_might_match(
            &tickets, 0x501u + item, item, stage, 20));
    }
    static const uint8_t heart_items[] = {0x07u, 0x08u, 0x3Fu};
    for (size_t i = 0u; i < sizeof(heart_items); ++i) {
        const uint8_t item = heart_items[i];
        assert(bluewake_coop_tbox_reward_begin(
            &tickets, 0x601u + item, 0x80005000u, 0x43210000u + item,
            9u, UINT64_C(0xC4E700) + item, stage, 20, item));
        assert(bluewake_coop_tbox_reward_bind_demo_item(
            &tickets, 0x601u + item, 0x80005000u, 0x701u + item));
        assert(bluewake_coop_tbox_reward_complete(
            &tickets, 0x701u + item, false, item, stage, 20, &receipt));
        assert(receipt.item_number == item && receipt.chest_revision == 9u &&
               receipt.chest_entity_id == UINT64_C(0xC4E700) + item &&
               receipt.chest_parameters == 0x43210000u + item);
    }

    // Exact-mapped ordinary inventory and progression rewards use the same
    // chest/PID/stage/room one-shot binding as existing TBOX reward classes.
    const uint8_t exact_tbox_items[] = {0x20u, 0xB9u};
    for (size_t i = 0u; i < sizeof(exact_tbox_items); ++i) {
        const uint8_t item = exact_tbox_items[i];
        const uint32_t chest_pid = 0xA01u + (uint32_t)i;
        const uint32_t demo_pid = 0xA11u + (uint32_t)i;
        assert(bluewake_coop_tbox_reward_begin(
            &tickets, chest_pid, 0x80007000u, 0x76540000u + item,
            3u, UINT64_C(0xC4EA00) + item, stage, 20, item));
        assert(bluewake_coop_tbox_reward_bind_demo_item(
            &tickets, chest_pid, 0x80007000u, demo_pid));
        assert(!bluewake_coop_tbox_reward_complete(
            &tickets, demo_pid + 1u, false, item, stage, 20, &receipt));
        assert(!bluewake_coop_tbox_reward_complete(
            &tickets, demo_pid, false, (uint8_t)(item ^ 1u), stage, 20,
            &receipt)); // wrong reward consumes and rejects ticket
        assert(!bluewake_coop_tbox_reward_complete(
            &tickets, demo_pid, false, item, stage, 20, &receipt)); // replay

        assert(bluewake_coop_tbox_reward_begin(
            &tickets, chest_pid + 0x20u, 0x80007000u,
            0x76600000u + item, 4u, UINT64_C(0xC4EB00) + item,
            stage, 20, item));
        assert(bluewake_coop_tbox_reward_bind_demo_item(
            &tickets, chest_pid + 0x20u, 0x80007000u, demo_pid + 0x20u));
        assert(bluewake_coop_tbox_reward_complete(
            &tickets, demo_pid + 0x20u, false, item, stage, 20, &receipt));
        assert(receipt.item_number == item && receipt.chest_revision == 4u &&
               receipt.chest_entity_id == UINT64_C(0xC4EB00) + item);
        assert(!bluewake_coop_tbox_reward_begin(
            &tickets, chest_pid + 0x40u, 0x80007000u, 0xFFFFFFFFu,
            5u, UINT64_C(0xC4EC00) + item, stage, 20, 0x3Du));
    }

    // Exercise ticket creation/completion for each distinct persisted-proof
    // family currently admitted by the shared receipt map.
    static const uint8_t exact_proof_family_items[] = {
        0x4Fu, // first Empty Bship: item ownership history bit
        0x50u, // bottle contents: changed exact bottle slot (baseline stored)
        0x28u, // collectible/equipment flag
        0x1Fu, // spoil bag count exact +1
        0x82u, // monotonic bait ownership bit
        0x8Cu, // reserve/trade flag
        0xC2u, // acquired chart bit
        0xABu, // exact capacity maximum
        0x61u, // Triforce piece bit
        0xB9u, // persistent lithograph event bit
    };
    for (size_t i = 0u; i < sizeof(exact_proof_family_items); ++i) {
        const uint8_t item = exact_proof_family_items[i];
        const uint32_t chest_pid = 0xB01u + (uint32_t)i;
        const uint32_t demo_pid = 0xB21u + (uint32_t)i;
        assert(bluewake_coop_tbox_reward_exact_receipt_supported(item));
        assert(bluewake_coop_tbox_reward_begin(
            &tickets, chest_pid, 0x80008000u, 0x87650000u + item,
            6u, UINT64_C(0xC4F000) + item, stage, 20, item));
        assert(bluewake_coop_tbox_reward_bind_demo_item(
            &tickets, chest_pid, 0x80008000u, demo_pid));
        assert(bluewake_coop_tbox_reward_complete(
            &tickets, demo_pid, false, item, stage, 20, &receipt));
        assert(receipt.item_number == item &&
               receipt.chest_entity_id == UINT64_C(0xC4F000) + item);
    }

    return 0;
}
