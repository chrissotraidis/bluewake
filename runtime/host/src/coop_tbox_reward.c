// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_tbox_reward.h"
#include "coop_world_state.h"

#include <string.h>

static bool process_id_valid(uint32_t process_id) {
    return process_id != 0u && process_id != UINT32_MAX;
}

bool bluewake_coop_tbox_reward_exact_receipt_supported(uint8_t item_number) {
    if (item_number == BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER ||
        (item_number >= BLUEWAKE_COOP_DUNGEON_MAP_ITEM_NUMBER &&
         item_number <= BLUEWAKE_COOP_DUNGEON_BOSS_KEY_ITEM_NUMBER) ||
        bluewake_coop_world_heart_pickup_item_supported(item_number))
        return false;
    // Pin the chest reward surface to reviewed GZLE01 mappings. This avoids
    // silently admitting a future world-pickup mapping whose proof may not be
    // suitable for a TBOX. The reducer remains the authority on whether the
    // pinned ID still has an exact persisted proof. Repeated bottle contents
    // retain all four pre-award bottle slots with the pending receipt.
    const bool reviewed_id = item_number == 0x1Fu ||
        (item_number >= 0x20u && item_number <= 0x2Au) ||
        (item_number >= 0x2Cu && item_number <= 0x31u) ||
        (item_number >= 0x33u && item_number <= 0x36u) ||
        (item_number >= 0x39u && item_number <= 0x3Cu) ||
        item_number == 0x3Eu ||
        (item_number >= 0x42u && item_number <= 0x43u) ||
        (item_number >= 0x45u && item_number <= 0x4Bu) ||
        (item_number >= 0x4Fu && item_number <= 0x59u) ||
        (item_number >= 0x61u && item_number <= 0x6Bu) ||
        (item_number >= 0x6Du && item_number <= 0x72u) ||
        item_number == 0x78u || item_number == 0x82u ||
        item_number == 0x83u ||
        (item_number >= 0x8Cu && item_number <= 0x9Eu) ||
        (item_number >= 0xABu && item_number <= 0xB0u) ||
        item_number == 0xB2u ||
        (item_number >= 0xB9u && item_number <= 0xBEu) ||
        (item_number >= 0xC2u && item_number <= 0xFEu);
    return reviewed_id &&
        bluewake_coop_world_pickup_receipt_supported(item_number);
}

bool bluewake_coop_tbox_reward_item_supported(uint8_t item_number) {
    return item_number == BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER ||
           item_number == BLUEWAKE_COOP_DUNGEON_MAP_ITEM_NUMBER ||
           item_number == BLUEWAKE_COOP_DUNGEON_COMPASS_ITEM_NUMBER ||
           item_number == BLUEWAKE_COOP_DUNGEON_BOSS_KEY_ITEM_NUMBER ||
           item_number == 0x07u || item_number == 0x08u ||
           item_number == 0x3Fu ||
           bluewake_coop_tbox_reward_exact_receipt_supported(item_number);
}

bool bluewake_coop_tbox_reward_might_match(
    const BlueWakeCoopTboxRewardTickets* tickets,
    uint32_t demo_item_process_id, uint8_t item_number,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room) {
    if (tickets == NULL || stage_name == NULL ||
        !bluewake_coop_stage_name_valid(stage_name))
        return false;
    for (size_t i = 0u; i < BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT; ++i) {
        const BlueWakeCoopTboxRewardTicket* ticket = &tickets->entries[i];
        if (!ticket->active || !ticket->demo_item_created)
            continue;
        const bool same_reward = ticket->item_number == item_number &&
            (ticket->room == room || room == -1) &&
            memcmp(ticket->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
        if (same_reward && process_id_valid(demo_item_process_id) &&
            ticket->demo_item_process_id == demo_item_process_id)
            return true;
        if (same_reward &&
            (!process_id_valid(demo_item_process_id) ||
             ticket->demo_item_process_id != demo_item_process_id))
            return true;
    }
    return false;
}

void bluewake_coop_tbox_reward_tickets_reset(
    BlueWakeCoopTboxRewardTickets* tickets) {
    if (tickets != NULL)
        memset(tickets, 0, sizeof(*tickets));
}

bool bluewake_coop_tbox_reward_begin(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t chest_process_id,
    uint32_t chest_actor_address, uint32_t chest_parameters,
    uint32_t chest_revision, uint64_t chest_entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t item_number) {
    if (tickets == NULL || !process_id_valid(chest_process_id) ||
        chest_actor_address == 0u || chest_revision == 0u ||
        chest_entity_id == 0u || stage_name == NULL ||
        !bluewake_coop_stage_name_valid(stage_name) ||
        !bluewake_coop_tbox_reward_item_supported(item_number))
        return false;

    BlueWakeCoopTboxRewardTicket* free_ticket = NULL;
    for (size_t i = 0u; i < BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT; ++i) {
        BlueWakeCoopTboxRewardTicket* ticket = &tickets->entries[i];
        if (ticket->active && ticket->chest_process_id == chest_process_id)
            return false;
        if (!ticket->active && free_ticket == NULL)
            free_ticket = ticket;
    }
    if (free_ticket == NULL)
        return false;

    free_ticket->chest_process_id = chest_process_id;
    free_ticket->chest_actor_address = chest_actor_address;
    free_ticket->chest_parameters = chest_parameters;
    free_ticket->chest_revision = chest_revision;
    free_ticket->chest_entity_id = chest_entity_id;
    free_ticket->item_number = item_number;
    memcpy(free_ticket->stage_name, stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    free_ticket->room = room;
    free_ticket->active = true;
    return true;
}

bool bluewake_coop_tbox_reward_set_key_baseline(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t chest_process_id,
    uint64_t sequence, uint8_t stage_slot, uint8_t key_count) {
    if (tickets == NULL || !process_id_valid(chest_process_id) ||
        sequence == 0u || stage_slot >= BLUEWAKE_COOP_PROGRESS_STAGES ||
        key_count == UINT8_MAX)
        return false;
    for (size_t i = 0u; i < BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT; ++i) {
        BlueWakeCoopTboxRewardTicket* ticket = &tickets->entries[i];
        if (!ticket->active || ticket->chest_process_id != chest_process_id ||
            ticket->item_number != BLUEWAKE_COOP_SMALL_KEY_ITEM_NUMBER ||
            ticket->demo_item_created)
            continue;
        ticket->key_before_sequence = sequence;
        ticket->key_stage_slot = stage_slot;
        ticket->key_before_count = key_count;
        ticket->key_before_valid = true;
        return true;
    }
    return false;
}

void bluewake_coop_tbox_reward_cancel(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t chest_process_id) {
    if (tickets == NULL || !process_id_valid(chest_process_id))
        return;
    for (size_t i = 0u; i < BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT; ++i) {
        BlueWakeCoopTboxRewardTicket* ticket = &tickets->entries[i];
        if (ticket->active && ticket->chest_process_id == chest_process_id) {
            memset(ticket, 0, sizeof(*ticket));
            return;
        }
    }
}

bool bluewake_coop_tbox_reward_bind_demo_item(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t chest_process_id,
    uint32_t chest_actor_address, uint32_t demo_item_process_id) {
    if (tickets == NULL)
        return false;
    for (size_t i = 0u; i < BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT; ++i) {
        BlueWakeCoopTboxRewardTicket* ticket = &tickets->entries[i];
        if (!ticket->active || ticket->demo_item_created ||
            ticket->chest_process_id != chest_process_id ||
            ticket->chest_actor_address != chest_actor_address)
            continue;
        if (!process_id_valid(demo_item_process_id)) {
            memset(ticket, 0, sizeof(*ticket));
            return false;
        }
        for (size_t other = 0u;
             other < BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT; ++other) {
            const BlueWakeCoopTboxRewardTicket* existing =
                &tickets->entries[other];
            if (other != i && existing->active &&
                existing->demo_item_created &&
                existing->demo_item_process_id == demo_item_process_id) {
                memset(ticket, 0, sizeof(*ticket));
                return false;
            }
        }
        ticket->demo_item_process_id = demo_item_process_id;
        ticket->demo_item_created = true;
        return true;
    }
    return false;
}

bool bluewake_coop_tbox_reward_bind_demo_item_unique(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t demo_item_process_id,
    uint8_t item_number,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room) {
    if (tickets == NULL || !process_id_valid(demo_item_process_id) ||
        stage_name == NULL || !bluewake_coop_stage_name_valid(stage_name) ||
        !bluewake_coop_tbox_reward_item_supported(item_number))
        return false;

    BlueWakeCoopTboxRewardTicket* match = NULL;
    for (size_t i = 0u; i < BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT; ++i) {
        BlueWakeCoopTboxRewardTicket* ticket = &tickets->entries[i];
        if (!ticket->active || ticket->demo_item_created ||
            ticket->item_number != item_number ||
            (ticket->room != room && room != -1) ||
            memcmp(ticket->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        if (match != NULL)
            return false;
        match = ticket;
    }
    return match != NULL && bluewake_coop_tbox_reward_bind_demo_item(
        tickets, match->chest_process_id, match->chest_actor_address,
        demo_item_process_id);
}

bool bluewake_coop_tbox_reward_complete(
    BlueWakeCoopTboxRewardTickets* tickets, uint32_t demo_item_process_id,
    bool award_skipped, uint8_t delivered_item_number,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    BlueWakeCoopTboxRewardReceipt* receipt_out) {
    if (receipt_out != NULL)
        memset(receipt_out, 0, sizeof(*receipt_out));
    if (tickets == NULL || receipt_out == NULL ||
        !process_id_valid(demo_item_process_id))
        return false;

    for (size_t i = 0u; i < BLUEWAKE_COOP_TBOX_REWARD_TICKET_COUNT; ++i) {
        BlueWakeCoopTboxRewardTicket* ticket = &tickets->entries[i];
        if (!ticket->active || !ticket->demo_item_created ||
            ticket->demo_item_process_id != demo_item_process_id)
            continue;

        const bool stage_matches = stage_name != NULL &&
            bluewake_coop_stage_name_valid(stage_name) &&
            memcmp(ticket->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
        // Demo_Item is a global stage actor and may report room -1 even when
        // its exact PID was bound to a room-local chest ticket. The PID plus
        // stage and delivered item identify the award; keep the chest room in
        // the receipt for server validation.
        const bool award_matches = !award_skipped && stage_matches &&
            (ticket->room == room || room == -1) &&
            delivered_item_number == ticket->item_number;
        if (award_matches) {
            receipt_out->chest_parameters = ticket->chest_parameters;
            receipt_out->chest_revision = ticket->chest_revision;
            receipt_out->chest_entity_id = ticket->chest_entity_id;
            memcpy(receipt_out->stage_name, ticket->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE);
            receipt_out->room = ticket->room;
            receipt_out->item_number = ticket->item_number;
            receipt_out->key_before_sequence = ticket->key_before_sequence;
            receipt_out->key_stage_slot = ticket->key_stage_slot;
            receipt_out->key_before_count = ticket->key_before_count;
            receipt_out->key_before_valid = ticket->key_before_valid;
        }
        memset(ticket, 0, sizeof(*ticket));
        return award_matches;
    }
    return false;
}
