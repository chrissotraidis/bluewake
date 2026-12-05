// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_TBOX_REWARD_H
#define BLUEWAKE_COOP_TBOX_REWARD_H

#include "coop_protocol.h"

#define BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT 8u
#define BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER 0x15u
#define BLUEWAKE_COOP_DUNGEON_MAP_ITEM_NUMBER 0x4Cu
#define BLUEWAKE_COOP_DUNGEON_COMPASS_ITEM_NUMBER 0x4Du
#define BLUEWAKE_COOP_DUNGEON_BOSS_KEY_ITEM_NUMBER 0x4Eu

typedef struct BlueWakeCoopTboxRewardTicket {
    uint32_t chest_process_id;
    uint32_t chest_actor_address;
    uint32_t demo_item_process_id;
    uint32_t chest_parameters;
    uint32_t chest_revision;
    uint64_t chest_entity_id;
    uint64_t key_before_sequence;
    uint8_t key_stage_slot;
    uint8_t key_before_count;
    bool key_before_valid;
    uint64_t key_after_sequence;
    uint8_t key_after_count;
    bool key_after_valid;
    uint8_t item_number;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int8_t room;
    bool active;
    bool demo_item_created;
} BlueWakeCoopTboxRewardTicket;

typedef struct BlueWakeCoopTboxRewardTickets {
    BlueWakeCoopTboxRewardTicket entries[
        BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT];
} BlueWakeCoopTboxRewardTickets;

typedef struct BlueWakeCoopTboxRewardReceipt {
    uint32_t chest_parameters;
    uint32_t chest_revision;
    uint64_t chest_entity_id;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int8_t room;
    uint8_t item_number;
    uint64_t key_before_sequence;
    uint8_t key_stage_slot;
    uint8_t key_before_count;
    bool key_before_valid;
    uint64_t key_after_sequence;
    uint8_t key_after_count;
    bool key_after_valid;
} BlueWakeCoopTboxRewardReceipt;

bool bluewake_coop_tbox_reward_item_supported(uint8_t item_number);
bool bluewake_coop_tbox_reward_exact_receipt_supported(uint8_t item_number);

// A pending TBOX ticket is an exclusion guard for the generic placed-pickup
// callback. It catches a matching PID or an ambiguous same-scene/item reward.
bool bluewake_coop_tbox_reward_might_match(
    const BlueWakeCoopTboxRewardTickets* tickets,
    uint32_t demo_item_process_id, uint8_t item_number,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room);

void bluewake_coop_tbox_reward_tickets_reset(
    BlueWakeCoopTboxRewardTickets* tickets);

// Begin only after the server has authorized this exact supported chest item.
bool bluewake_coop_tbox_reward_begin(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t chest_process_id,
    uint32_t chest_actor_address, uint32_t chest_parameters,
    uint32_t chest_revision, uint64_t chest_entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t item_number);

bool bluewake_coop_tbox_reward_set_key_baseline(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t chest_process_id,
    uint64_t sequence, uint8_t stage_slot, uint8_t key_count);

void bluewake_coop_tbox_reward_cancel(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t chest_process_id);

// Bind the returned Demo_Item process ID to the same still-live TBOX actor.
// Invalid/error process IDs retire the ticket without producing a receipt.
bool bluewake_coop_tbox_reward_bind_demo_item(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t chest_process_id,
    uint32_t chest_actor_address, uint32_t demo_item_process_id);

// Fallback for builds where the chest factory return hook is not reached.
// Binds only when exactly one pending ticket matches item and stage. A global
// Demo_Item room of -1 may bind the unique ticket in any room of that stage.
bool bluewake_coop_tbox_reward_bind_demo_item_unique(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t demo_item_process_id,
    uint8_t item_number,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room);

// Called only from the verified Demo_Item Delete continuation immediately
// after execItemGet. It consumes a matching ticket on both success and
// fail-closed rejection, preventing stale actor IDs from being reused.
bool bluewake_coop_tbox_reward_complete(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t demo_item_process_id,
    bool award_skipped, uint8_t delivered_item_number,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    BlueWakeCoopTboxRewardReceipt* receipt_out);

#endif
