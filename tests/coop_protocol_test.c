// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_protocol.h"
#include "coop_actor_lifecycle.h"
#include "coop_tbox_reward.h"
#include "coop_world_state.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static size_t find_frame_tag(const uint8_t* packet, size_t size,
                             const char tag[4]) {
    if (packet == NULL || tag == NULL || size < 4u)
        return size;
    for (size_t i = 0u; i <= size - 4u; ++i)
        if (memcmp(packet + i, tag, 4u) == 0)
            return i;
    return size;
}

static size_t frame_world_object_count_offset(const BlueWakeCoopFrame* frame) {
    size_t offset = 8u + 16u + BLUEWAKE_COOP_PLAYERS * 10u +
                    BLUEWAKE_COOP_PLAYERS * BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE +
                    BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE +
                    BLUEWAKE_COOP_PLAYERS * 8u;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        offset += 2u + (size_t)frame->poses[slot].joint_count *
                          BLUEWAKE_COOP_MATRIX_BYTES;
    return offset + BLUEWAKE_COOP_PROGRESS_WIRE_SIZE;
}

static size_t frame_actor_snapshots_offset(const BlueWakeCoopFrame* frame) {
    return frame_world_object_count_offset(frame) + 8u +
        (size_t)frame->world_object_count *
            BLUEWAKE_COOP_WORLD_OBJECT_WIRE_SIZE +
        3u + 10u +
        BLUEWAKE_COOP_PLAYERS *
            BLUEWAKE_COOP_INPUT_EVENT_BATCH_WIRE_SIZE +
        BLUEWAKE_COOP_PLAYERS * 16u +
        BLUEWAKE_COOP_PLAYERS * 9u +
        BLUEWAKE_COOP_INPUT_EVENT_EXTENSION_TAG_SIZE +
        2u * BLUEWAKE_COOP_PLAYERS +
        BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_TAG_SIZE + 1u +
        (size_t)frame->runtime_birth_grant_count *
            BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_WIRE_SIZE +
        BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE + 1u +
        (size_t)frame->pig_hit_command_count *
            BLUEWAKE_COOP_PIG_HIT_COMMAND_WIRE_SIZE;
}

static void set_wire_u16(uint8_t* bytes, size_t offset, uint16_t value) {
    bytes[offset] = (uint8_t)(value >> 8u);
    bytes[offset + 1u] = (uint8_t)value;
}

static void set_wire_u64(uint8_t* bytes, size_t offset, uint64_t value) {
    for (unsigned i = 0u; i < 8u; ++i)
        bytes[offset + i] = (uint8_t)(value >> (56u - i * 8u));
}

int main(void) {
    assert(BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE <= UINT16_MAX);
    uint32_t movebox_pair_value = UINT32_MAX;
    // Retail path_save calls switch1's native setter before switch2. The pair
    // is emitted on the switch2 callback, with the callback bit overriding
    // the separately sampled peer bit. These IDs share one memory byte.
    assert(bluewake_coop_movebox_path_value_from_callback(
        0x15u, 0x16u, true, 0x15u, true, false,
        &movebox_pair_value));
    assert(movebox_pair_value == BLUEWAKE_COOP_MOVEBOX_PATH_PACK(1u, 0u, 1));
    assert(bluewake_coop_movebox_path_value_from_callback(
        0x15u, 0x16u, true, 0x15u, false, true,
        &movebox_pair_value));
    assert(movebox_pair_value == BLUEWAKE_COOP_MOVEBOX_PATH_PACK(0u, 1u, 1));
    assert(bluewake_coop_movebox_path_value_from_callback(
        0x15u, 0x16u, true, 0x16u, true, false,
        &movebox_pair_value));
    assert(movebox_pair_value == BLUEWAKE_COOP_MOVEBOX_PATH_PACK(0u, 1u, 1));
    assert(bluewake_coop_movebox_path_value_from_callback(
        0x15u, 0x16u, true, 0x16u, false, true,
        &movebox_pair_value));
    assert(movebox_pair_value == BLUEWAKE_COOP_MOVEBOX_PATH_PACK(1u, 0u, 1));
    assert(bluewake_coop_movebox_path_value_from_callback(
        0x15u, 0xD2u, true, 0xD2u, true, true,
        &movebox_pair_value));
    assert(movebox_pair_value == BLUEWAKE_COOP_MOVEBOX_PATH_PACK(1u, 1u, 1));
    assert(!bluewake_coop_movebox_path_value_from_callback(
        0x15u, 0x16u, true, 0x17u, true, false,
        &movebox_pair_value));
    BlueWakeCoopWorldEvent world_event = {0};
    world_event.event_id = UINT64_C(0x0102030405060708);
    world_event.entity_id = UINT64_C(0x1112131415161718);
    world_event.observed_revision = 0x21222324u;
    world_event.origin_slot = 2u;
    world_event.kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
    memcpy(world_event.stage_name, "sea", 3u);
    world_event.room = -3;
    world_event.value = 0xA1A2A3A4u;
    world_event.award_before_sequence = UINT64_C(0x3132333435363738);
    world_event.award_after_sequence = UINT64_C(0x4142434445464748);
    world_event.award_before_rupees = 0x5152u;
    world_event.award_after_rupees = 0x6162u;
    world_event.award_before_resources[0] = 0x71u;
    world_event.award_before_resources[1] = 0x72u;
    world_event.award_before_resources[2] = 0x73u;
    world_event.award_after_resources[0] = 0x81u;
    world_event.award_after_resources[1] = 0x82u;
    world_event.award_after_resources[2] = 0x83u;
    world_event.award_stage_slot = 12u;
    world_event.award_before_stage_keys = 3u;
    world_event.award_after_stage_keys = 4u;
    uint8_t world_event_packet[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
    assert(bluewake_coop_encode_world_event(
               world_event_packet, sizeof(world_event_packet), &world_event) ==
           BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    BlueWakeCoopWorldEvent decoded_world_event = {0};
    assert(bluewake_coop_decode_world_event(
        world_event_packet, sizeof(world_event_packet), &decoded_world_event));
    assert(memcmp(&world_event, &decoded_world_event, sizeof(world_event)) == 0);
    assert(bluewake_coop_encode_world_event(
               world_event_packet, sizeof(world_event_packet) - 1u,
               &world_event) == 0u);
    world_event_packet[4] = (uint8_t)(BLUEWAKE_COOP_PROTOCOL_VERSION - 1u);
    assert(!bluewake_coop_decode_world_event(
        world_event_packet, sizeof(world_event_packet), &decoded_world_event));
    world_event_packet[4] = BLUEWAKE_COOP_PROTOCOL_VERSION;
    world_event_packet[28] = BLUEWAKE_COOP_PLAYERS;
    assert(!bluewake_coop_decode_world_event(
        world_event_packet, sizeof(world_event_packet), &decoded_world_event));
    world_event.origin_slot = 2u;

    BlueWakeCoopWorldEvent bomb_event = {0};
    bomb_event.event_id = 0x9001u;
    bomb_event.entity_id = UINT64_C(0x100000002);
    bomb_event.origin_slot = 1u;
    bomb_event.kind = BLUEWAKE_COOP_WORLD_BOMB_RESERVE;
    memcpy(bomb_event.stage_name, "BOMB", 4u);
    bomb_event.award_before_sequence = UINT64_C(0x100000021);
    bomb_event.award_before_resources[1] = 4u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &bomb_event) ==
        BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    assert(bluewake_coop_decode_world_event(world_event_packet,
        sizeof(world_event_packet), &decoded_world_event));
    assert(decoded_world_event.kind == BLUEWAKE_COOP_WORLD_BOMB_RESERVE &&
           decoded_world_event.entity_id == bomb_event.entity_id &&
           decoded_world_event.award_before_sequence ==
               bomb_event.award_before_sequence &&
           decoded_world_event.award_before_resources[1] == 4u);
    bomb_event.kind = BLUEWAKE_COOP_WORLD_BOMB_FINISH;
    bomb_event.value = 1u;
    bomb_event.award_after_sequence = UINT64_C(0x100000022);
    bomb_event.award_after_resources[1] = 3u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &bomb_event) ==
        BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    assert(bluewake_coop_decode_world_event(world_event_packet,
        sizeof(world_event_packet), &decoded_world_event));
    bomb_event.award_after_resources[1] = 2u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &bomb_event) == 0u);

    BlueWakeCoopWorldEvent chest_packet_event = {0};
    chest_packet_event.event_id = 0x303u;
    chest_packet_event.entity_id = UINT64_C(0xAABBCCDDEEFF1020);
    chest_packet_event.origin_slot = 1u;
    chest_packet_event.kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    memcpy(chest_packet_event.stage_name, "Cave10", 6u);
    chest_packet_event.room = 20;
    chest_packet_event.value = 7u;
    chest_packet_event.source_parameters = 0xFF200600u;
    uint8_t chest_packet[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
    BlueWakeCoopWorldEvent decoded_chest_packet = {0};
    assert(bluewake_coop_encode_world_event(
               chest_packet, sizeof(chest_packet), &chest_packet_event) ==
           BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    assert(bluewake_coop_decode_world_event(
        chest_packet, sizeof(chest_packet), &decoded_chest_packet));
    assert(memcmp(&chest_packet_event, &decoded_chest_packet,
                  sizeof(chest_packet_event)) == 0);

    BlueWakeCoopWorldEvent pig_hit_event = {0};
    pig_hit_event.event_id = 0x401u;
    pig_hit_event.entity_id = UINT64_C(0xAABBCCDDEEFF4020);
    pig_hit_event.observed_revision = 9u;
    pig_hit_event.origin_slot = 1u;
    pig_hit_event.kind = BLUEWAKE_COOP_WORLD_PIG_HIT;
    memcpy(pig_hit_event.stage_name, "sea", 3u);
    pig_hit_event.room = 0;
    // Pig-hit packets are authenticated, transient observations only. The
    // server requires value == 0; this must not carry a damage command.
    pig_hit_event.value = 0u;
    pig_hit_event.source_parameters = 2u;
    assert(bluewake_coop_encode_world_event(
               world_event_packet, sizeof(world_event_packet),
               &pig_hit_event) == BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    assert(bluewake_coop_decode_world_event(
        world_event_packet, sizeof(world_event_packet), &decoded_world_event));
    assert(memcmp(&pig_hit_event, &decoded_world_event,
                  sizeof(pig_hit_event)) == 0);
    pig_hit_event.source_parameters = 3u;
    assert(bluewake_coop_encode_world_event(
               world_event_packet, sizeof(world_event_packet),
               &pig_hit_event) == 0u);
    pig_hit_event.source_parameters = 2u;
    pig_hit_event.value = 0x300u;
    assert(bluewake_coop_encode_world_event(
               world_event_packet, sizeof(world_event_packet),
               &pig_hit_event) == 0u);
    pig_hit_event.kind = BLUEWAKE_COOP_WORLD_PIG_HIT_RESULT;
    pig_hit_event.value = BLUEWAKE_COOP_PIG_HIT_RESULT_PACK(10u, 10u, 3u, 0x21u);
    // The attacker can differ from the client that observed the collision.
    pig_hit_event.source_parameters = 4u;
    assert(bluewake_coop_encode_world_event(
               world_event_packet, sizeof(world_event_packet),
               &pig_hit_event) == BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    assert(bluewake_coop_decode_world_event(
        world_event_packet, sizeof(world_event_packet), &decoded_world_event));
    assert(decoded_world_event.value == pig_hit_event.value);
    assert(BLUEWAKE_COOP_PIG_HIT_RESULT_HEALTH_BEFORE(decoded_world_event.value) == 10u);
    assert(BLUEWAKE_COOP_PIG_HIT_RESULT_HEALTH_AFTER(decoded_world_event.value) == 10u);
    assert(BLUEWAKE_COOP_PIG_HIT_RESULT_BEHAVIOR_AFTER(decoded_world_event.value) == 3u);
    assert(BLUEWAKE_COOP_PIG_HIT_RESULT_MODE_AFTER(decoded_world_event.value) == 0x21u);
    pig_hit_event.source_parameters = 0u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &pig_hit_event) == 0u);
    pig_hit_event.source_parameters = BLUEWAKE_COOP_PLAYERS + 1u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &pig_hit_event) == 0u);
    pig_hit_event.source_parameters = 4u;
    pig_hit_event.value = BLUEWAKE_COOP_PIG_HIT_RESULT_PACK(128u, 7u, 3u, 0x21u);
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &pig_hit_event) == 0u);
    pig_hit_event.value = BLUEWAKE_COOP_PIG_HIT_RESULT_PACK(10u, 128u, 3u, 0x21u);
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &pig_hit_event) == 0u);
    pig_hit_event.value = BLUEWAKE_COOP_PIG_HIT_RESULT_PACK(10u, 7u, 4u, 0x21u);
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &pig_hit_event) == 0u);
    pig_hit_event.value = BLUEWAKE_COOP_PIG_HIT_RESULT_PACK(10u, 9u, 3u, 0x21u);
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &pig_hit_event) == 0u);
    pig_hit_event.value = BLUEWAKE_COOP_PIG_HIT_RESULT_PACK(10u, 10u, 3u, 0x21u);
    pig_hit_event.award_after_rupees = 1u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &pig_hit_event) == 0u);
    pig_hit_event.award_after_rupees = 0u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &pig_hit_event) == BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    world_event_packet[8u + 58u] = 1u;
    assert(!bluewake_coop_decode_world_event(world_event_packet,
        sizeof(world_event_packet), &decoded_world_event));

    BlueWakeCoopWorldEvent beedle_award = {0};
    beedle_award.event_id = 1u;
    beedle_award.entity_id = 1u; // durable operation ID
    beedle_award.origin_slot = 2u;
    beedle_award.kind = BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD;
    memcpy(beedle_award.stage_name, "Beedle", 6u);
    beedle_award.value = 1u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &beedle_award) ==
        BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    assert(bluewake_coop_decode_world_event(world_event_packet,
        sizeof(world_event_packet), &decoded_world_event));
    assert(decoded_world_event.entity_id == 1u &&
           decoded_world_event.value == 1u);
    beedle_award.value = 0u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &beedle_award) == 0u);
    beedle_award.value = 1u;

    BlueWakeCoopWorldEvent beedle_trade = {0};
    beedle_trade.event_id = 2u;
    beedle_trade.entity_id = 2u;
    beedle_trade.origin_slot = 2u;
    beedle_trade.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE;
    memcpy(beedle_trade.stage_name, "Beedle", 6u);
    beedle_trade.value = BLUEWAKE_COOP_BEEDLE_TRADE_VALUE(0x1Fu, 1u);
    beedle_trade.source_parameters =
        BLUEWAKE_COOP_BEEDLE_TRADE_SOURCE(0x0F7Cu, 200u);
    beedle_trade.award_before_rupees = 500u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &beedle_trade) ==
        BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    assert(bluewake_coop_decode_world_event(world_event_packet,
        sizeof(world_event_packet), &decoded_world_event));
    assert(BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(decoded_world_event.value) ==
               0x1Fu &&
           BLUEWAKE_COOP_BEEDLE_TRADE_QUANTITY(decoded_world_event.value) ==
               1u &&
           BLUEWAKE_COOP_BEEDLE_TRADE_MESSAGE(
               decoded_world_event.source_parameters) == 0x0F7Cu &&
           BLUEWAKE_COOP_BEEDLE_TRADE_RUPEES(
               decoded_world_event.source_parameters) == 200u &&
           decoded_world_event.award_before_rupees == 500u);
    assert(!bluewake_coop_beedle_trade_message_is_sale(0x0F45u));
    assert(bluewake_coop_beedle_trade_message_is_sale(0x0F7Cu));
    beedle_trade.source_parameters =
        BLUEWAKE_COOP_BEEDLE_TRADE_SOURCE(0x9999u, 200u);
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &beedle_trade) == 0u);
    beedle_trade.source_parameters =
        BLUEWAKE_COOP_BEEDLE_TRADE_SOURCE(0x0F7Cu, 200u);
    beedle_trade.award_before_rupees = 5001u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &beedle_trade) == 0u);
    beedle_trade.award_before_rupees = 500u;
    beedle_trade.value = BLUEWAKE_COOP_BEEDLE_TRADE_VALUE(0x1Fu, 0u);
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &beedle_trade) == 0u);
    beedle_trade.value = BLUEWAKE_COOP_BEEDLE_TRADE_VALUE(0x1Fu, 1u);

    BlueWakeCoopWorldEvent beedle_reserve = beedle_trade;
    beedle_reserve.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE;
    beedle_reserve.entity_id = 3u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &beedle_reserve) ==
        BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    assert(bluewake_coop_decode_world_event(world_event_packet,
        sizeof(world_event_packet), &decoded_world_event));
    assert(decoded_world_event.kind ==
               BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE &&
           decoded_world_event.entity_id == 3u);

    BlueWakeCoopWorldEvent beedle_finish = {0};
    beedle_finish.event_id = 4u;
    beedle_finish.entity_id = beedle_reserve.entity_id;
    beedle_finish.origin_slot = beedle_reserve.origin_slot;
    beedle_finish.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH;
    memcpy(beedle_finish.stage_name, "Beedle", 6u);
    beedle_finish.value = 1u;
    beedle_finish.award_before_rupees = 500u;
    beedle_finish.award_after_rupees = 300u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &beedle_finish) ==
        BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE);
    assert(bluewake_coop_decode_world_event(world_event_packet,
        sizeof(world_event_packet), &decoded_world_event));
    beedle_finish.award_after_rupees = 500u;
    assert(bluewake_coop_encode_world_event(world_event_packet,
        sizeof(world_event_packet), &beedle_finish) == 0u);

    static BlueWakeCoopWorldState world_state;
    bluewake_coop_world_state_init(&world_state);
    bluewake_coop_world_state_set_connection_generation(&world_state, 2u, 1u);
    world_event.observed_revision = 0u;
    BlueWakeCoopWorldEvent committed = {0};
    assert(bluewake_coop_world_state_apply(&world_state, 2u, 1u, &world_event,
        &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.observed_revision == 1u);
    assert(world_state.object_count == 1u);
    const BlueWakeCoopWorldObject* object =
        bluewake_coop_world_state_object(&world_state, 0u);
    assert(object != NULL && object->revision == 1u &&
           object->value == world_event.value);
    assert(bluewake_coop_world_state_apply(&world_state, 2u, 1u, &world_event,
        &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    BlueWakeCoopWorldEvent stale_event = world_event;
    stale_event.event_id++;
    assert(bluewake_coop_world_state_apply(&world_state, 2u, 1u, &stale_event,
        &committed) == BLUEWAKE_COOP_WORLD_CONFLICT);
    stale_event.observed_revision = 1u;
    stale_event.value++;
    assert(bluewake_coop_world_state_apply(&world_state, 2u, 1u, &stale_event,
        &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.observed_revision == 2u && world_state.object_count == 1u);
    assert(bluewake_coop_world_state_object(&world_state, 0u)->value ==
           stale_event.value);

    BlueWakeCoopWorldState beedle_world = {0};
    bluewake_coop_world_state_init(&beedle_world);
    bluewake_coop_world_state_set_connection_generation(&beedle_world, 2u, 1u);
    BlueWakeCoopWorldEvent beedle_committed = {0};
    assert(bluewake_coop_world_state_apply(&beedle_world, 2u, 1u,
        &beedle_award, &beedle_committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(beedle_world.beedle_last_operation_id[2] == 1u &&
           beedle_world.object_count == 0u);
    beedle_award.event_id = 2u; // replay after lost transport ACK
    assert(bluewake_coop_world_state_apply(&beedle_world, 2u, 1u,
        &beedle_award, &beedle_committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    beedle_trade.event_id = 3u;
    beedle_trade.entity_id = 2u;
    assert(bluewake_coop_world_state_apply(&beedle_world, 2u, 1u,
        &beedle_trade, &beedle_committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(beedle_world.beedle_last_operation_id[2] == 2u &&
           beedle_world.object_count == 0u);
    beedle_trade.event_id = 4u;
    assert(bluewake_coop_world_state_apply(&beedle_world, 2u, 1u,
        &beedle_trade, &beedle_committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    bluewake_coop_world_state_set_connection_generation(&beedle_world, 2u, 2u);
    beedle_award.event_id = 1u;
    assert(bluewake_coop_world_state_apply(&beedle_world, 2u, 2u,
        &beedle_award, &beedle_committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    bluewake_coop_world_state_set_connection_generation(&beedle_world, 1u, 1u);
    beedle_award.origin_slot = 1u;
    beedle_award.event_id = 1u;
    assert(bluewake_coop_world_state_apply(&beedle_world, 1u, 1u,
        &beedle_award, &beedle_committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    BlueWakeCoopProgressReducer beedle_reducer;
    bluewake_coop_progress_reducer_init(&beedle_reducer);
    bluewake_coop_progress_reducer_add_beedle_points(&beedle_reducer, 250u);
    bluewake_coop_progress_reducer_add_beedle_points(&beedle_reducer, 10u);
    assert(beedle_reducer.canonical.or_bytes[
        BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX] == 255u);
    BlueWakeCoopWorldEvent wrong_kind_event = stale_event;
    wrong_kind_event.event_id++;
    wrong_kind_event.kind++;
    wrong_kind_event.observed_revision = 2u;
    assert(bluewake_coop_world_state_apply(&world_state, 2u, 1u,
        &wrong_kind_event, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    assert(world_state.object_count == 1u &&
           bluewake_coop_world_state_object(&world_state, 0u)->kind ==
               world_event.kind &&
           bluewake_coop_world_state_object(&world_state, 0u)->revision == 2u);
    assert(bluewake_coop_world_state_apply(&world_state, 1u, 1u, &stale_event,
        &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    stale_event.event_id++;
    stale_event.observed_revision = 0u;
    stale_event.room++;
    assert(bluewake_coop_world_state_apply(&world_state, 2u, 1u, &stale_event,
        &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(world_state.object_count == 2u);
    assert(bluewake_coop_world_state_object(&world_state, 2u) == NULL);
    // A reconnect may restart its event IDs at one; the new generation must
    // not be suppressed by the previous connection's dedup entry.
    bluewake_coop_world_state_set_connection_generation(&world_state, 2u, 2u);
    BlueWakeCoopWorldEvent reconnected_event = world_event;
    reconnected_event.event_id = 1u;
    reconnected_event.observed_revision = 2u;
    assert(bluewake_coop_world_state_apply(&world_state, 2u, 1u,
        &reconnected_event, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    assert(bluewake_coop_world_state_apply(&world_state, 2u, 2u,
        &reconnected_event, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    // A delayed admission/update from an older connection must not roll the
    // slot generation backward and make that disconnected connection valid.
    bluewake_coop_world_state_set_connection_generation(&world_state, 2u, 1u);
    BlueWakeCoopWorldEvent stale_connection_event = reconnected_event;
    stale_connection_event.event_id = 2u;
    stale_connection_event.observed_revision = committed.observed_revision;
    assert(bluewake_coop_world_state_apply(&world_state, 2u, 1u,
        &stale_connection_event, &committed) == BLUEWAKE_COOP_WORLD_INVALID);

    // Momentary switch state is a union of independent player occupancy,
    // rather than a last-writer-wins boolean or a latched save switch.
    static BlueWakeCoopWorldState switch_state;
    bluewake_coop_world_state_init(&switch_state);
    bluewake_coop_world_state_set_connection_generation(&switch_state, 0u, 4u);
    bluewake_coop_world_state_set_connection_generation(&switch_state, 1u, 9u);
    BlueWakeCoopWorldEvent switch_event = {0};
    switch_event.entity_id = UINT64_C(0x515749544348);
    switch_event.kind = BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH;
    memcpy(switch_event.stage_name, "M_Dra09", 7u);
    switch_event.room = 2;
    switch_event.value = 1u;
    switch_event.origin_slot = 0u;
    switch_event.event_id = 1u;
    assert(bluewake_coop_world_state_apply(&switch_state, 0u, 4u,
        &switch_event, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.value == 1u && committed.observed_revision == 1u);
    switch_event.origin_slot = 1u;
    switch_event.event_id = 1u;
    switch_event.observed_revision = 0u; // stale but independent holder bit
    assert(bluewake_coop_world_state_apply(&switch_state, 1u, 9u,
        &switch_event, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    const BlueWakeCoopWorldObject* switch_object =
        bluewake_coop_world_state_object(&switch_state, 0u);
    assert(switch_object != NULL && switch_object->value == 1u &&
           switch_object->transient_switch_holder_mask == 3u &&
           switch_object->revision == 2u);
    // Player 1 stepping off cannot release a plate still occupied by player 2.
    switch_event.origin_slot = 0u;
    switch_event.event_id = 2u;
    switch_event.value = 0u;
    switch_event.observed_revision = 0u;
    assert(bluewake_coop_world_state_apply(&switch_state, 0u, 4u,
        &switch_event, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    switch_object = bluewake_coop_world_state_object(&switch_state, 0u);
    assert(switch_object->value == 1u &&
           switch_object->transient_switch_holder_mask == 2u &&
           switch_object->revision == 3u);
    // Leaving the room clears only that slot's hold, and another stage/room
    // with the same numeric switch ID remains a distinct entity scope.
    switch_event.origin_slot = 1u;
    switch_event.event_id = 2u;
    switch_event.value = 1u;
    switch_event.entity_id++;
    switch_event.room = 3;
    assert(bluewake_coop_world_state_apply(&switch_state, 1u, 9u,
        &switch_event, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    switch_event.entity_id--;
    switch_event.room = 2;
    bluewake_coop_world_state_release_transient_switches(
        &switch_state, 1u, switch_event.stage_name, 3);
    switch_object = bluewake_coop_world_state_object(&switch_state, 0u);
    assert(switch_object->value == 0u &&
           switch_object->transient_switch_holder_mask == 0u);
    assert(bluewake_coop_world_state_object(&switch_state, 1u)->value == 1u);
    // A generation replacement drops a still-held bit, preventing stale
    // occupancy from surviving a disconnect/reconnect.
    switch_event.event_id = 3u;
    switch_event.value = 1u;
    assert(bluewake_coop_world_state_apply(&switch_state, 1u, 9u,
        &switch_event, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    bluewake_coop_world_state_set_connection_generation(&switch_state, 1u, 10u);
    assert(bluewake_coop_world_state_object(&switch_state, 1u)->value == 0u &&
           bluewake_coop_world_state_object(&switch_state, 1u)->
               transient_switch_holder_mask == 0u);
    BlueWakeCoopWorldEvent invalid_switch = switch_event;
    invalid_switch.origin_slot = 1u;
    invalid_switch.event_id = 1u;
    invalid_switch.value = 2u;
    assert(bluewake_coop_world_state_apply(&switch_state, 1u, 10u,
        &invalid_switch, &committed) == BLUEWAKE_COOP_WORLD_INVALID);

    // A SWHEAVY type-2 toggle stores the server-authoritative absolute state.
    // Its saved actor parameters bind the object to the toggle switch ID and
    // prevent the transient holder-union rules from being applied.
    static BlueWakeCoopWorldState heavy_toggle_state;
    bluewake_coop_world_state_init(&heavy_toggle_state);
    bluewake_coop_world_state_set_connection_generation(
        &heavy_toggle_state, 0u, 12u);
    BlueWakeCoopWorldEvent heavy_toggle = {0};
    heavy_toggle.event_id = 1u;
    heavy_toggle.entity_id = UINT64_C(0x53574845415659);
    heavy_toggle.origin_slot = 0u;
    heavy_toggle.kind = BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE;
    memcpy(heavy_toggle.stage_name, "M_NewD2", 7u);
    heavy_toggle.room = 6;
    heavy_toggle.value = 1u;
    heavy_toggle.source_parameters = 0x02003C00u;
    assert(bluewake_coop_world_state_apply(&heavy_toggle_state, 0u, 12u,
        &heavy_toggle, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.value == 1u && committed.observed_revision == 1u);
    const BlueWakeCoopWorldObject* heavy_toggle_object =
        bluewake_coop_world_state_object(&heavy_toggle_state, 0u);
    assert(heavy_toggle_object != NULL && heavy_toggle_object->value == 1u &&
           heavy_toggle_object->kind ==
               BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE &&
           heavy_toggle_object->source_parameters ==
               heavy_toggle.source_parameters);
    heavy_toggle.event_id++;
    heavy_toggle.observed_revision = 1u;
    heavy_toggle.value = 0u;
    assert(bluewake_coop_world_state_apply(&heavy_toggle_state, 0u, 12u,
        &heavy_toggle, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.value == 0u && committed.observed_revision == 2u);
    BlueWakeCoopWorldEvent invalid_heavy_toggle = heavy_toggle;
    invalid_heavy_toggle.event_id++;
    invalid_heavy_toggle.observed_revision = 2u;
    invalid_heavy_toggle.source_parameters &= ~(3u << 24u);
    assert(bluewake_coop_world_state_apply(&heavy_toggle_state, 0u, 12u,
        &invalid_heavy_toggle, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    invalid_heavy_toggle = heavy_toggle;
    invalid_heavy_toggle.event_id++;
    invalid_heavy_toggle.observed_revision = 2u;
    invalid_heavy_toggle.value = 2u;
    assert(bluewake_coop_world_state_apply(&heavy_toggle_state, 0u, 12u,
        &invalid_heavy_toggle, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    invalid_heavy_toggle = heavy_toggle;
    invalid_heavy_toggle.event_id++;
    invalid_heavy_toggle.observed_revision = 2u;
    invalid_heavy_toggle.source_parameters ^= 0x100u;
    assert(bluewake_coop_world_state_apply(&heavy_toggle_state, 0u, 12u,
        &invalid_heavy_toggle, &committed) == BLUEWAKE_COOP_WORLD_INVALID);

    // An old request must stay idempotent after it falls out of the bounded
    // dedup ring. Leave its object untouched so its original observed
    // revision is still current when the replay arrives.
    static BlueWakeCoopWorldState replay_state;
    bluewake_coop_world_state_init(&replay_state);
    bluewake_coop_world_state_set_connection_generation(&replay_state, 0u, 5u);
    BlueWakeCoopWorldEvent replay_candidate = {0};
    replay_candidate.event_id = 1u;
    replay_candidate.entity_id = UINT64_C(0xE001);
    replay_candidate.origin_slot = 0u;
    replay_candidate.kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
    memcpy(replay_candidate.stage_name, "sea", 3u);
    replay_candidate.value = 10u;
    assert(bluewake_coop_world_state_apply(&replay_state, 0u, 5u,
        &replay_candidate, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    for (uint64_t event_id = 2u;
         event_id <= BLUEWAKE_COOP_WORLD_DEDUP_WINDOW + 1u; ++event_id) {
        BlueWakeCoopWorldEvent newer = replay_candidate;
        newer.event_id = event_id;
        newer.entity_id = UINT64_C(0xE100) + event_id;
        newer.value = (uint32_t)event_id;
        assert(bluewake_coop_world_state_apply(&replay_state, 0u, 5u,
            &newer, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    }
    replay_candidate.value = 99u;
    assert(bluewake_coop_world_state_apply(&replay_state, 0u, 5u,
        &replay_candidate, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(replay_state.object_count == BLUEWAKE_COOP_WORLD_DEDUP_WINDOW + 1u &&
           bluewake_coop_world_state_object(&replay_state, 0u)->revision == 1u &&
           bluewake_coop_world_state_object(&replay_state, 0u)->value == 10u);

    static BlueWakeCoopWorldState chest_state;
    bluewake_coop_world_state_init(&chest_state);
    bluewake_coop_world_state_set_connection_generation(&chest_state, 0u, 3u);
    bluewake_coop_world_state_set_connection_generation(&chest_state, 1u, 4u);
    BlueWakeCoopWorldEvent chest_open = {0};
    chest_open.event_id = 101u;
    chest_open.entity_id = UINT64_C(0xC4E510);
    chest_open.origin_slot = 0u;
    chest_open.kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    memcpy(chest_open.stage_name, "Cave10", 6u);
    chest_open.room = 20;
    chest_open.value = 255u;
    assert(bluewake_coop_world_state_apply(&chest_state, 0u, 3u,
        &chest_open, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.observed_revision == 1u &&
           committed.value == 0x1FFu &&
           chest_state.object_count == 1u);
    // Event IDs are a per-connection FIFO sequence. A delayed, previously
    // unseen chest-open event must not mutate a second chest after a newer
    // event has already committed, even while the dedup ring is mostly empty.
    BlueWakeCoopWorldEvent stale_chest_open = chest_open;
    stale_chest_open.event_id = chest_open.event_id - 1u;
    stale_chest_open.entity_id++;
    stale_chest_open.value = 9u;
    assert(bluewake_coop_world_state_apply(&chest_state, 0u, 3u,
        &stale_chest_open, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(chest_state.object_count == 1u &&
           bluewake_coop_world_state_object(&chest_state, 0u)->revision == 1u &&
           bluewake_coop_world_state_object(&chest_state, 0u)->value == 0x1FFu);
    // A first-open proposal with a nonzero base revision conflicts and does
    // not consume its event ID, so the corrected retry can commit.
    static BlueWakeCoopWorldState chest_revision_state;
    bluewake_coop_world_state_init(&chest_revision_state);
    bluewake_coop_world_state_set_connection_generation(
        &chest_revision_state, 0u, 3u);
    BlueWakeCoopWorldEvent stale_revision_chest = chest_open;
    stale_revision_chest.event_id++;
    stale_revision_chest.entity_id++;
    stale_revision_chest.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(&chest_revision_state, 0u, 3u,
        &stale_revision_chest, &committed) == BLUEWAKE_COOP_WORLD_CONFLICT);
    assert(chest_revision_state.object_count == 0u);
    stale_revision_chest.observed_revision = 0u;
    assert(bluewake_coop_world_state_apply(&chest_revision_state, 0u, 3u,
        &stale_revision_chest, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.observed_revision == 1u &&
           chest_revision_state.object_count == 1u);

    // A reconnect gets a fresh event-ID sequence, but the canonical chest
    // remains open and cannot be claimed a second time by that same slot.
    BlueWakeCoopWorldState chest_reconnect_state = chest_state;
    bluewake_coop_world_state_set_connection_generation(
        &chest_reconnect_state, 0u, 5u);
    BlueWakeCoopWorldEvent reconnected_chest_open = chest_open;
    reconnected_chest_open.event_id = 1u;
    reconnected_chest_open.value = 3u;
    assert(bluewake_coop_world_state_apply(&chest_reconnect_state, 0u, 3u,
        &reconnected_chest_open, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    assert(bluewake_coop_world_state_apply(&chest_reconnect_state, 0u, 5u,
        &reconnected_chest_open, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(chest_reconnect_state.object_count == 1u &&
           bluewake_coop_world_state_object(&chest_reconnect_state, 0u)->revision == 1u &&
           bluewake_coop_world_state_object(&chest_reconnect_state, 0u)->value == 0x1FFu);

    BlueWakeCoopWorldEvent competing_claim = chest_open;
    competing_claim.event_id = 202u;
    competing_claim.origin_slot = 1u;
    competing_claim.observed_revision = 1u;
    competing_claim.value = 2u;
    assert(bluewake_coop_world_state_apply(&chest_state, 1u, 4u,
        &competing_claim, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(chest_state.object_count == 1u &&
           bluewake_coop_world_state_object(&chest_state, 0u)->revision == 1u &&
           bluewake_coop_world_state_object(&chest_state, 0u)->value == 0x1FFu);
    competing_claim.event_id++;
    competing_claim.observed_revision = 0u;
    competing_claim.value = 256u;
    assert(bluewake_coop_world_state_apply(&chest_state, 1u, 4u,
        &competing_claim, &committed) == BLUEWAKE_COOP_WORLD_INVALID);

    // A chest Small Key receipt is a one-shot event against the already-open
    // chest. It must retain the immutable TBOX object and claimant, and is
    // valid only for that claimant, exact item, source parameters and revision.
    static BlueWakeCoopWorldState tbox_key_state;
    bluewake_coop_world_state_init(&tbox_key_state);
    bluewake_coop_world_state_set_connection_generation(
        &tbox_key_state, 0u, 11u);
    bluewake_coop_world_state_set_connection_generation(
        &tbox_key_state, 1u, 12u);
    BlueWakeCoopWorldEvent key_chest = {0};
    key_chest.event_id = 1u;
    key_chest.entity_id = UINT64_C(0xC4E510);
    key_chest.origin_slot = 0u;
    key_chest.kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    memcpy(key_chest.stage_name, "Cave10", 6u);
    key_chest.room = 20;
    key_chest.value = 0x15u;
    key_chest.source_parameters = 0xFF200600u;
    assert(bluewake_coop_world_state_apply(&tbox_key_state, 0u, 11u,
        &key_chest, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    BlueWakeCoopWorldEvent key_receipt = key_chest;
    key_receipt.event_id = 1u;
    key_receipt.kind = BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT;
    key_receipt.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(&tbox_key_state, 1u, 12u,
        &key_receipt, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    key_receipt.origin_slot = 0u;
    key_receipt.event_id = 2u;
    key_receipt.value = 0x01u;
    assert(bluewake_coop_world_state_apply(&tbox_key_state, 0u, 11u,
        &key_receipt, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    key_receipt.value = 0x15u;
    key_receipt.source_parameters++;
    assert(bluewake_coop_world_state_apply(&tbox_key_state, 0u, 11u,
        &key_receipt, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    key_receipt.source_parameters = key_chest.source_parameters;
    key_receipt.observed_revision = 0u;
    assert(bluewake_coop_world_state_apply(&tbox_key_state, 0u, 11u,
        &key_receipt, &committed) == BLUEWAKE_COOP_WORLD_CONFLICT);
    key_receipt.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(&tbox_key_state, 0u, 11u,
        &key_receipt, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.kind == BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT &&
           committed.observed_revision == 1u &&
           tbox_key_state.object_count == 1u);
    const BlueWakeCoopWorldObject* key_chest_object =
        bluewake_coop_world_state_object(&tbox_key_state, 0u);
    assert(key_chest_object != NULL &&
           key_chest_object->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
           key_chest_object->revision == 1u &&
           key_chest_object->value == 0x115u &&
           key_chest_object->source_parameters ==
               key_chest.source_parameters &&
           key_chest_object->tbox_small_key_receipt_committed);
    assert(bluewake_coop_world_state_apply(&tbox_key_state, 0u, 11u,
        &key_receipt, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    key_receipt.event_id = 3u;
    assert(bluewake_coop_world_state_apply(&tbox_key_state, 0u, 11u,
        &key_receipt, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    bluewake_coop_world_state_set_connection_generation(
        &tbox_key_state, 0u, 13u);
    key_receipt.event_id = 1u;
    assert(bluewake_coop_world_state_apply(&tbox_key_state, 0u, 13u,
        &key_receipt, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);

    // MAP/COMPASS chest receipts are claimant-bound one-shot receipts too;
    // they cannot finalize a chest with a different reward or revision.
    static BlueWakeCoopWorldState tbox_dungeon_item_state;
    bluewake_coop_world_state_init(&tbox_dungeon_item_state);
    bluewake_coop_world_state_set_connection_generation(
        &tbox_dungeon_item_state, 0u, 21u);
    bluewake_coop_world_state_set_connection_generation(
        &tbox_dungeon_item_state, 1u, 22u);
    BlueWakeCoopWorldEvent map_chest = {0};
    map_chest.event_id = 1u;
    memcpy(map_chest.stage_name, "M_NewD2", 7u);
    map_chest.room = 0;
    map_chest.source_parameters = 0xFF000400u;
    map_chest.entity_id = UINT64_C(0xC4E54D2);
    map_chest.origin_slot = 0u;
    map_chest.kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    map_chest.value = BLUEWAKE_COOP_DUNGEON_MAP_ITEM_NUMBER;
    assert(bluewake_coop_world_state_apply(&tbox_dungeon_item_state, 0u, 21u,
        &map_chest, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    BlueWakeCoopWorldEvent map_receipt = map_chest;
    map_receipt.event_id = 1u;
    map_receipt.kind = BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT;
    map_receipt.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(&tbox_dungeon_item_state, 1u, 22u,
        &map_receipt, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    BlueWakeCoopWorldObject* mutable_map_chest =
        (BlueWakeCoopWorldObject*)bluewake_coop_world_state_object(
            &tbox_dungeon_item_state, 0u);
    assert(mutable_map_chest != NULL &&
           !mutable_map_chest->tbox_dungeon_item_baseline_valid);
    mutable_map_chest->tbox_dungeon_item_baseline_valid = true;
    mutable_map_chest->tbox_dungeon_item_baseline_sequence = 10u;
    mutable_map_chest->tbox_dungeon_item_baseline_save_slot = 3u;
    map_receipt.origin_slot = 0u;
    map_receipt.event_id = 2u;
    map_receipt.value = BLUEWAKE_COOP_DUNGEON_COMPASS_ITEM_NUMBER;
    assert(bluewake_coop_world_state_apply(&tbox_dungeon_item_state, 0u, 21u,
        &map_receipt, &committed) == BLUEWAKE_COOP_WORLD_INVALID);
    map_receipt.value = BLUEWAKE_COOP_DUNGEON_MAP_ITEM_NUMBER;
    map_receipt.observed_revision = 2u;
    assert(bluewake_coop_world_state_apply(&tbox_dungeon_item_state, 0u, 21u,
        &map_receipt, &committed) == BLUEWAKE_COOP_WORLD_CONFLICT);
    map_receipt.observed_revision = 1u;
    assert(bluewake_coop_world_state_apply(&tbox_dungeon_item_state, 0u, 21u,
        &map_receipt, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    const BlueWakeCoopWorldObject* map_chest_object =
        bluewake_coop_world_state_object(&tbox_dungeon_item_state, 0u);
    assert(committed.kind ==
               BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT &&
           map_chest_object != NULL && map_chest_object->revision == 1u &&
           map_chest_object->value ==
               (BLUEWAKE_COOP_DUNGEON_MAP_ITEM_NUMBER | 0x100u) &&
           map_chest_object->tbox_dungeon_item_receipt_pending &&
           !map_chest_object->tbox_dungeon_item_receipt_committed);
    map_receipt.event_id = 3u;
    assert(bluewake_coop_world_state_apply(&tbox_dungeon_item_state, 0u, 21u,
        &map_receipt, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);

    BlueWakeCoopWorldEvent pickup_claim = {0};
    pickup_claim.event_id = 301u;
    pickup_claim.entity_id = UINT64_C(0x1A7E0001);
    pickup_claim.origin_slot = 1u;
    pickup_claim.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(pickup_claim.stage_name, "sea", 3u);
    pickup_claim.room = 44;
    pickup_claim.value = 0x2Au;
    assert(bluewake_coop_world_state_apply(&chest_state, 1u, 4u,
        &pickup_claim, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.observed_revision == 1u && committed.value == 0x22Au &&
           committed.kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED);
    BlueWakeCoopWorldEvent unauthorized_finalize = pickup_claim;
    unauthorized_finalize.event_id++;
    unauthorized_finalize.origin_slot = 0u;
    unauthorized_finalize.observed_revision = 1u;
    unauthorized_finalize.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    assert(bluewake_coop_world_state_apply(&chest_state, 0u, 3u,
        &unauthorized_finalize, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    pickup_claim.event_id++;
    pickup_claim.observed_revision = 1u;
    pickup_claim.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    assert(bluewake_coop_world_state_apply(&chest_state, 1u, 4u,
        &pickup_claim, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.observed_revision == 2u && committed.value == 0x22Au &&
           committed.kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM);
    pickup_claim.event_id++;
    pickup_claim.origin_slot = 0u;
    pickup_claim.observed_revision = 2u;
    pickup_claim.value = 0x2Bu;
    assert(bluewake_coop_world_state_apply(&chest_state, 0u, 3u,
        &pickup_claim, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    pickup_claim.event_id++;
    pickup_claim.observed_revision = 0u;
    pickup_claim.value = 256u;
    assert(bluewake_coop_world_state_apply(&chest_state, 0u, 3u,
        &pickup_claim, &committed) == BLUEWAKE_COOP_WORLD_INVALID);

    BlueWakeCoopWorldEvent abandoned_reservation = {0};
    abandoned_reservation.event_id = 401u;
    abandoned_reservation.entity_id = UINT64_C(0x1A7E0002);
    abandoned_reservation.origin_slot = 0u;
    abandoned_reservation.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(abandoned_reservation.stage_name, "sea", 3u);
    abandoned_reservation.room = 44;
    abandoned_reservation.value = 0x2Bu;
    assert(bluewake_coop_world_state_apply(&chest_state, 0u, 3u,
        &abandoned_reservation, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(chest_state.object_count == 3u);
    bluewake_coop_world_state_release_pickup_reservations(&chest_state, 0u);
    assert(chest_state.object_count == 2u);
    assert(bluewake_coop_world_state_object(&chest_state, 1u)->kind ==
           BLUEWAKE_COOP_WORLD_PICKUP_CLAIM);

    // A door's open transition is idempotent, while the server's key-spend
    // metadata accepts the first real spender and refunds later race losers.
    // A distinct door remains an independent world object.
    static BlueWakeCoopWorldState door_state;
    bluewake_coop_world_state_init(&door_state);
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        bluewake_coop_world_state_set_connection_generation(
            &door_state, slot, (uint64_t)slot + 10u);
    BlueWakeCoopWorldEvent door_unlock = {0};
    door_unlock.event_id = 501u;
    door_unlock.entity_id = UINT64_C(0xD001);
    door_unlock.origin_slot = 0u;
    door_unlock.kind = BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
    door_unlock.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(3u, 0u);
    door_unlock.source_parameters = BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(
        0x3Cu, 0u);
    memcpy(door_unlock.stage_name, "D_MN05", 6u);
    door_unlock.room = 3;
    assert(bluewake_coop_world_state_apply(&door_state, 0u, 10u,
        &door_unlock, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(committed.observed_revision == 1u &&
           committed.kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED &&
           door_state.object_count == 1u &&
           door_state.objects[0].source_parameters ==
               door_unlock.source_parameters);
    for (uint8_t slot = 1u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        BlueWakeCoopWorldEvent concurrent = door_unlock;
        concurrent.event_id = 501u + slot;
        concurrent.origin_slot = slot;
        concurrent.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(3u, 1u);
        assert(bluewake_coop_world_state_apply(&door_state, slot,
            (uint64_t)slot + 10u, &concurrent, &committed) ==
            BLUEWAKE_COOP_WORLD_DUPLICATE);
        bool refund = false;
        const BlueWakeCoopWorldApplyResult spend_result =
            bluewake_coop_world_state_note_door_spend(
                &door_state, slot, &concurrent, &refund);
        if (slot == 1u)
            assert(spend_result == BLUEWAKE_COOP_WORLD_APPLIED && !refund);
        else
            assert(spend_result == BLUEWAKE_COOP_WORLD_DUPLICATE && refund);
    }
    assert(door_state.object_count == 1u &&
           bluewake_coop_world_state_object(&door_state, 0u)->revision == 2u);
    // Door-key accounting is a side path after an already-unlocked door is
    // rejected as a duplicate. It must enforce the same per-player ordering:
    // an old event ID cannot authorize a newly reported key spend.
    BlueWakeCoopWorldEvent prior_slot3_event = door_unlock;
    prior_slot3_event.event_id = 505u;
    prior_slot3_event.entity_id = UINT64_C(0xD099);
    prior_slot3_event.origin_slot = 3u;
    prior_slot3_event.kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
    prior_slot3_event.value = 1u;
    assert(bluewake_coop_world_state_apply(&door_state, 3u, 13u,
        &prior_slot3_event, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    BlueWakeCoopWorldEvent stale_key_spend = door_unlock;
    stale_key_spend.event_id = 500u;
    stale_key_spend.origin_slot = 3u;
    stale_key_spend.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(3u, 3u);
    assert(bluewake_coop_world_state_apply(&door_state, 3u, 13u,
        &stale_key_spend, &committed) == BLUEWAKE_COOP_WORLD_DUPLICATE);
    bool stale_refund = false;
    assert(bluewake_coop_world_state_note_door_spend(
        &door_state, 3u, &stale_key_spend, &stale_refund) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(stale_refund &&
           bluewake_coop_world_state_object(&door_state, 0u)->revision == 2u &&
           BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(
               bluewake_coop_world_state_object(&door_state, 0u)->value) == 1u);
    // Refund identity falls closed beyond its bounded replay window; an
    // arbitrarily old event ID must not mint a key after dedup history expires.
    stale_key_spend.event_id = 1u;
    stale_refund = true;
    assert(bluewake_coop_world_state_note_door_spend(
        &door_state, 3u, &stale_key_spend, &stale_refund) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(!stale_refund &&
           BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(
               bluewake_coop_world_state_object(&door_state, 0u)->value) == 1u);

    // Event IDs are allocated independently by each client. A busy slot 0
    // must not make slot 1's first low-ID door spend stale; after slot 1's
    // own window fills, replaying that same spend must still be rejected.
    static BlueWakeCoopWorldState interleaved_door_state;
    bluewake_coop_world_state_init(&interleaved_door_state);
    bluewake_coop_world_state_set_connection_generation(
        &interleaved_door_state, 0u, 20u);
    bluewake_coop_world_state_set_connection_generation(
        &interleaved_door_state, 1u, 21u);
    for (uint64_t event_id = 1u;
         event_id <= BLUEWAKE_COOP_WORLD_DEDUP_WINDOW + 1u; ++event_id) {
        BlueWakeCoopWorldEvent slot0_event = {0};
        slot0_event.event_id = event_id;
        slot0_event.entity_id = UINT64_C(0xF000) + event_id;
        slot0_event.origin_slot = 0u;
        slot0_event.kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
        memcpy(slot0_event.stage_name, "sea", 3u);
        slot0_event.value = (uint32_t)event_id;
        assert(bluewake_coop_world_state_apply(&interleaved_door_state,
            0u, 20u, &slot0_event, &committed) ==
            BLUEWAKE_COOP_WORLD_APPLIED);
    }
    BlueWakeCoopWorldEvent race_winner = {0};
    race_winner.event_id = BLUEWAKE_COOP_WORLD_DEDUP_WINDOW + 2u;
    race_winner.entity_id = UINT64_C(0xD0F0);
    race_winner.origin_slot = 0u;
    race_winner.kind = BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
    race_winner.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(4u, 0u);
    race_winner.source_parameters = BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(
        0x3Cu, 4u);
    memcpy(race_winner.stage_name, "D_MN05", 6u);
    race_winner.room = 4;
    assert(bluewake_coop_world_state_apply(&interleaved_door_state,
        0u, 20u, &race_winner, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);

    BlueWakeCoopWorldEvent slot1_first_event = {0};
    slot1_first_event.event_id = 1u;
    slot1_first_event.entity_id = UINT64_C(0xF101);
    slot1_first_event.origin_slot = 1u;
    slot1_first_event.kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
    memcpy(slot1_first_event.stage_name, "sea", 3u);
    assert(bluewake_coop_world_state_apply(&interleaved_door_state,
        1u, 21u, &slot1_first_event, &committed) ==
        BLUEWAKE_COOP_WORLD_APPLIED);

    BlueWakeCoopWorldEvent slot1_spend = race_winner;
    slot1_spend.event_id = 2u;
    slot1_spend.origin_slot = 1u;
    slot1_spend.value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(4u, 1u);
    assert(bluewake_coop_world_state_apply(&interleaved_door_state,
        1u, 21u, &slot1_spend, &committed) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    bool slot1_refund = false;
    assert(bluewake_coop_world_state_note_door_spend(
        &interleaved_door_state, 1u, &slot1_spend, &slot1_refund) ==
        BLUEWAKE_COOP_WORLD_APPLIED);
    assert(!slot1_refund);

    for (uint64_t event_id = 3u;
         event_id <= BLUEWAKE_COOP_WORLD_DEDUP_WINDOW + 2u; ++event_id) {
        BlueWakeCoopWorldEvent slot1_event = {0};
        slot1_event.event_id = event_id;
        slot1_event.entity_id = UINT64_C(0xF100);
        slot1_event.observed_revision = (uint32_t)(event_id - 3u);
        slot1_event.origin_slot = 1u;
        slot1_event.kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
        memcpy(slot1_event.stage_name, "sea", 3u);
        slot1_event.value = (uint32_t)event_id;
        assert(bluewake_coop_world_state_apply(&interleaved_door_state,
            1u, 21u, &slot1_event, &committed) ==
            BLUEWAKE_COOP_WORLD_APPLIED);
    }
    slot1_refund = false;
    assert(bluewake_coop_world_state_note_door_spend(
        &interleaved_door_state, 1u, &slot1_spend, &slot1_refund) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);
    assert(!slot1_refund &&
        BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(
            bluewake_coop_world_state_object(&interleaved_door_state,
                BLUEWAKE_COOP_WORLD_DEDUP_WINDOW + 1u)->value) ==
            1u);
    BlueWakeCoopWorldEvent slot0_replay = {0};
    slot0_replay.event_id = 1u;
    slot0_replay.entity_id = UINT64_C(0xF001);
    slot0_replay.origin_slot = 0u;
    slot0_replay.kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
    memcpy(slot0_replay.stage_name, "sea", 3u);
    slot0_replay.value = 999u;
    assert(bluewake_coop_world_state_apply(&interleaved_door_state,
        0u, 20u, &slot0_replay, &committed) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);

    door_unlock.entity_id++;
    door_unlock.event_id = 600u;
    door_unlock.origin_slot = 2u;
    assert(bluewake_coop_world_state_apply(&door_state, 2u, 12u,
        &door_unlock, &committed) == BLUEWAKE_COOP_WORLD_APPLIED);
    assert(door_state.object_count == 3u &&
           bluewake_coop_world_state_object(&door_state, 2u)->revision == 1u);
    door_unlock.entity_id++;
    door_unlock.event_id++;
    door_unlock.value = 0x100u;
    assert(bluewake_coop_world_state_apply(&door_state, 2u, 12u,
        &door_unlock, &committed) == BLUEWAKE_COOP_WORLD_INVALID &&
        door_state.object_count == 3u);

    uint8_t empty_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
    assert(!bluewake_coop_stage_name_valid(empty_stage));
    assert(!bluewake_coop_stage_name_valid(NULL));
    memcpy(empty_stage, "sea", 3);
    assert(bluewake_coop_stage_name_valid(empty_stage));

    BlueWakeCoopTransform scene_a = {0};
    BlueWakeCoopTransform scene_b = {0};
    BlueWakeCoopTransform title_scene = {.active = 1u, .room = 0};
    memcpy(title_scene.stage_name, "Name", 4u);
    assert(!bluewake_coop_transform_has_gameplay_scene(&title_scene));
    title_scene.room = -1;
    assert(!bluewake_coop_transform_has_gameplay_scene(&title_scene));
    title_scene.room = 0;
    memcpy(title_scene.stage_name, "M_NewD2", 7u);
    assert(bluewake_coop_transform_has_gameplay_scene(&title_scene));
    title_scene.active = 0u;
    assert(!bluewake_coop_transform_has_gameplay_scene(&title_scene));
    assert(!bluewake_coop_transform_has_gameplay_scene(NULL));
    memcpy(scene_a.stage_name, "sea", sizeof("sea"));
    memset(scene_b.stage_name, 0, sizeof(scene_b.stage_name));
    memcpy(scene_b.stage_name, "sea", sizeof("sea"));
    scene_a.room = scene_b.room = 2;
    scene_a.active = scene_b.active = 1;
    scene_a.sea_floor_group = scene_b.sea_floor_group = 1u;
    assert(bluewake_coop_transform_is_at_sea(&scene_a));
    assert(bluewake_coop_transforms_share_room(&scene_a, &scene_b));
    scene_b.room = 3;
    assert(bluewake_coop_transforms_share_stage(&scene_a, &scene_b));
    assert(!bluewake_coop_transforms_share_room(&scene_a, &scene_b));
    assert(bluewake_coop_transforms_share_play_space(&scene_a, &scene_b));
    BlueWakeCoopActorSnapshot room_actor = {0};
    memcpy(room_actor.stage_name, "sea", sizeof("sea"));
    room_actor.room = 2;
    room_actor.active = 1u;
    room_actor.profile_name = BLUEWAKE_COOP_KAMOME_PROFILE;
    assert(bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                       &scene_b));
    room_actor.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    assert(!bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                        &scene_b));
    room_actor.profile_name = BLUEWAKE_COOP_KAMOME_PROFILE;
    scene_b.room = 2;
    memcpy(scene_b.stage_name, "M_Dra", 5);
    assert(!bluewake_coop_transforms_share_stage(&scene_a, &scene_b));
    assert(!bluewake_coop_transforms_share_room(&scene_a, &scene_b));
    assert(!bluewake_coop_transforms_share_play_space(&scene_a, &scene_b));
    assert(!bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                        &scene_b));
    memset(scene_b.stage_name, 0, sizeof(scene_b.stage_name));
    memcpy(scene_b.stage_name, "sea", sizeof("sea"));
    // Red Lions have stage-global room routing within sea only; they must not
    // be visible in dungeon/island rooms or another sea-prefixed stage.
    room_actor.profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    memcpy(room_actor.stage_name, "sea", sizeof("sea"));
    scene_a.room = 1;
    scene_b.room = 7;
    scene_b.stage_name[5] = 0u;
    assert(bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                       &scene_b));
    // Fail closed outside room zero unless the game reports a sea-floor
    // collision group. This prevents stage-global ships on island ground.
    scene_b.room = 7;
    scene_b.sea_floor_group = 0u;
    assert(!bluewake_coop_transform_is_at_sea(&scene_b));
    assert(!bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                        &scene_b));
    // Room 44 is Outset within sea; do not project the stage-global ship
    // there unless the runtime's sea-space marker says Link is over water.
    scene_b.room = 44;
    scene_b.sea_floor_group = 0u;
    assert(!bluewake_coop_transform_is_at_sea(&scene_b));
    assert(!bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                        &scene_b));
    scene_b.sea_floor_group = 1u;
    assert(bluewake_coop_transform_is_at_sea(&scene_b));
    assert(bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                       &scene_b));
    memcpy(scene_b.stage_name, "sea_T", sizeof("sea_T"));
    assert(!bluewake_coop_transform_is_at_sea(&scene_b));
    assert(!bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                        &scene_b));
    scene_b.room = 0;
    memset(scene_b.stage_name, 0, sizeof(scene_b.stage_name));
    memcpy(scene_b.stage_name, "sea", sizeof("sea"));
    scene_b.sea_floor_group = 0u;
    // Room zero is normally open water, but a zero marker is explicit land
    // evidence. Do not let a stage-global Red Lions snapshot leak ashore.
    assert(!bluewake_coop_transform_is_at_sea(&scene_b));
    assert(!bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                        &scene_b));
    scene_b.sea_floor_group = 1u;
    assert(bluewake_coop_transform_is_at_sea(&scene_b));
    assert(bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                       &scene_b));
    memcpy(scene_b.stage_name, "M_NewD2", 7u);
    assert(!bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                        &scene_b));
    memcpy(scene_b.stage_name, "sea_T2", 6u);
    assert(!bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                        &scene_b));
    // Also reject a boat snapshot whose source stage is not the sea even if
    // the recipient happens to be in the sea.
    memcpy(room_actor.stage_name, "M_NewD2", 7u);
    memcpy(scene_b.stage_name, "sea", sizeof("sea"));
    assert(!bluewake_coop_actor_snapshot_in_play_space(&room_actor,
                                                        &scene_b));
    scene_b.active = 0;
    assert(!bluewake_coop_transforms_share_room(&scene_a, &scene_b));
    assert(!bluewake_coop_transforms_share_play_space(&scene_a, &scene_b));
    assert(!bluewake_coop_transforms_share_room(NULL, &scene_b));

    // This maximum-size wire buffer is larger than the default Windows test
    // thread stack. Keep it static so enabling additional snapshot fields
    // cannot push main() over the 1 MiB stack reservation.
    static uint8_t packet[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
    static BlueWakeCoopFrame sent;
    memset(&sent, 0, sizeof(sent));
    sent.frame = UINT64_C(0x0102030405060708);
    sent.simulator_sequence = UINT64_C(0x1112131415161718);
    sent.connected_player_mask = 0x0Bu;
    sent.simulator_active = 1u;
    sent.pig_all_anger_active = 1u;
    sent.player_boat_owner[0] = 1u;
    sent.player_boat_owner[1] = 2u;
    sent.player_boat_owner[2] = 0u;
    sent.player_boat_owner[3] = 4u;
    sent.player_boat_driver[0] = 2u;
    sent.player_boat_driver[1] = 1u;
    sent.player_boat_driver[3] = 4u;
    sent.runtime_birth_grant_count = 2u;
    sent.runtime_birth_grants[0] = (BlueWakeCoopRuntimeBirthGrant){
        .token = 0x10203040u,
        .signature_id = UINT64_C(0x1122334455667788),
        .actor_id = UINT64_C(0x8877665544332211),
        .spawn_ordinal = 12u,
        .status = BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_ACCEPTED,
    };
    sent.runtime_birth_grants[1] = (BlueWakeCoopRuntimeBirthGrant){
        .token = 0x50607080u,
        .signature_id = UINT64_C(0xFFEEDDCCBBAA9988),
        .status = BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_REJECTED,
    };
    sent.pig_hit_command_count = 1u;
    sent.pig_hit_commands[0].event_id = 0x501u;
    sent.pig_hit_commands[0].origin_connection_generation = 0x601u;
    sent.pig_hit_commands[0].actor_id = UINT64_C(0xAABBCCDDEEFF4020);
    sent.pig_hit_commands[0].observed_revision = 17u;
    sent.pig_hit_commands[0].origin_slot = 2u;
    sent.pig_hit_commands[0].attacker_slot = 1u;
    memcpy(sent.pig_hit_commands[0].stage_name, "sea", 3u);
    sent.pig_hit_commands[0].room = 0;
    sent.pig_hit_commands[0].health_before = 10u;
    sent.pig_hit_commands[0].health_after = 8u;
    sent.pig_hit_commands[0].pig_behavior = 0u;
    sent.pig_hit_commands[0].pig_mode = 4;
    sent.actor_count = 1u;
    sent.actors[0].actor_id = UINT64_C(0x8877665544332211);
    sent.actors[0].revision = 7u;
    sent.actors[0].profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    sent.actors[0].owner_player = 2u;
    sent.actors[0].owner_slot = 3u;
    sent.actors[0].ownership_epoch = 0x12345678u;
    sent.actors[0].ship_sail_angle = -12345;
    sent.actors[0].ship_steering_angle = 23456;
    sent.actors[0].ship_head_angle_3a0 = -3210;
    sent.actors[0].ship_head_angle_3a2 = 4321;
    sent.actors[0].ship_state_flags = 0x00000210u;
    sent.actors[0].ship_target_speed_bits = 0x41200000u;
    sent.actors[0].ship_mode = 4u;
    sent.actors[0].ship_next_mode = 1u;
    sent.actors[0].ship_part = 1u;
    sent.actors[0].ship_attention_flags = 0x80u;
    sent.actors[0].parameters = 0xA1B2C3D4u;
    memcpy(sent.actors[0].stage_name, "sea", 3u);
    sent.actors[0].room = 2;
    sent.actors[0].active = 1u;
    sent.actors[0].runtime_created = 1u;
    sent.actors[0].runtime_spawn_ordinal = 41u;
    sent.actors[0].runtime_birth_token = 0x13579BDFu;
    sent.actors[0].position_bits[0] = 0x41200000u;
    sent.actors[0].position_bits[1] = 0xC1200000u;
    sent.actors[0].position_bits[2] = 0x42A00000u;
    sent.actors[0].speed_bits[0] = 0x3F800000u;
    sent.actors[0].speed_bits[2] = 0xBF800000u;
    sent.actors[0].speed_f_bits = 0x41200000u;
    sent.actors[0].current_angles[0] = -1234;
    sent.actors[0].current_angles[1] = 4321;
    sent.actors[0].current_angles[2] = -99;
    sent.actors[0].shape_angles[0] = 321;
    sent.actors[0].shape_angles[1] = -456;
    sent.actors[0].shape_angles[2] = 789;
    sent.actors[0].max_health = 8;
    sent.actors[0].health = 5;
    for (unsigned i = 0; i < BLUEWAKE_COOP_PLAYERS; ++i) {
        sent.players[i].buttons = (uint16_t)(0x100u + i);
        sent.players[i].stick_x = (int8_t)(-100 + (int)i);
        sent.players[i].stick_y = (int8_t)(80 + (int)i);
        sent.players[i].substick_x = (int8_t)(-50 + (int)i);
        sent.players[i].substick_y = (int8_t)(40 + (int)i);
        sent.players[i].trigger_left = (uint8_t)(i * 20u);
        sent.players[i].trigger_right = (uint8_t)(255u - i * 20u);
        sent.players[i].analog_a = (uint8_t)(i * 30u);
        sent.players[i].analog_b = (uint8_t)(255u - i * 30u);
        sent.transforms[i].position_bits[0] = 0x3F800000u + i;
        sent.transforms[i].position_bits[1] = 0xC1200000u + i;
        sent.transforms[i].position_bits[2] = 0x41200000u + i;
        sent.transforms[i].speed_bits[0] = 0x3E800000u + i;
        sent.transforms[i].speed_bits[1] = 0xBF000000u + i;
        sent.transforms[i].speed_bits[2] = 0x3F400000u + i;
        sent.transforms[i].speed_f_bits = 0x42200000u + i;
        sent.transforms[i].yaw = (int16_t)(-16000 + (int)i * 1000);
        sent.transforms[i].shape_yaw = (int16_t)(12000 - (int)i * 700);
        sent.transforms[i].room = (int8_t)i;
        sent.transforms[i].active = 1;
        sent.transforms[i].sea_floor_group = (uint8_t)(i + 1u);
        sent.game_info_hashes[i] = UINT64_C(0x1020304050607080) + i;
        sent.input_event_acknowledged[i] = UINT64_C(0x100000000) + i;
        sent.world_event_acknowledged[i] = UINT64_C(0x200000000) + i;
        sent.world_event_result_id[i] = UINT64_C(0x300000000) + i;
        sent.world_event_result[i] = (uint8_t)(
            i % 2u == 0u ? BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED
                         : BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED);
        for (unsigned byte = 0; byte < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++byte)
            sent.transforms[i].stage_name[byte] =
                (uint8_t)(0x41u + i * BLUEWAKE_COOP_STAGE_NAME_SIZE + byte);
        sent.poses[i].joint_count = (uint16_t)(i + 1u);
        for (uint16_t j = 0; j < sent.poses[i].joint_count; ++j)
            for (unsigned w = 0; w < BLUEWAKE_COOP_MATRIX_WORDS; ++w)
                sent.poses[i].matrices[j][w] = 0x3F000000u + i * 100u + j * 12u + w;
    }
    sent.sea_spawn_anchor = sent.transforms[0];
    sent.progress.or_bytes[0] = 0xA5u;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i)
        sent.progress.letter_registers[i] = (uint8_t)(3u - (i % 4u));
    for (uint32_t i = 0;
         i < BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS; ++i)
        sent.progress.shared_event_registers[i] = (uint8_t)(0x80u + i);
    sent.progress.maximum_health = 12u;
    sent.progress.item_slots[0] = 0x20u;
    sent.progress.stage_keys[2] = 3u;
    sent.progress.stage_key_dirty_mask = 1u << 2;
    sent.progress.rupees = 0x1234u;
    sent.progress.rupees_dirty = 1u;
    sent.progress.bag_items[0] = 0x2Au;
    sent.progress.bag_counts[0] = 9u;
    sent.progress.bag_dirty_mask = 1u;
    sent.progress.bag_ever_owned[2] = 0x80u;
    sent.progress.resources[0] = 33u;
    sent.progress.resources[1] = 12u;
    sent.progress.resources[2] = 7u;
    sent.progress.resource_dirty_mask = 0x05u;
    memcpy(sent.progress.switch_stage_name, sent.transforms[2].stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    sent.progress.switch_save_slot = 12u;
    sent.progress.switch_sample_ready = 1u;
    sent.progress.dan_switches[0] = 0x12345678u;
    sent.progress.zone_switches[4][2] = 0xA55Au;
    sent.progress.ready = 1u;
    const size_t frame_size = bluewake_coop_encode_frame(packet, sizeof(packet), &sent);
    assert(frame_size == BLUEWAKE_COOP_FRAME_BASE_PACKET_SIZE +
                         (1u + 2u + 3u + 4u) * BLUEWAKE_COOP_MATRIX_BYTES +
                         sent.runtime_birth_grant_count *
                             BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_WIRE_SIZE +
                         sent.pig_hit_command_count *
                             BLUEWAKE_COOP_PIG_HIT_COMMAND_WIRE_SIZE +
                         BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    const size_t ship_snapshot_offset = frame_size -
        BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    assert(packet[ship_snapshot_offset + 111u] == 0xCFu &&
           packet[ship_snapshot_offset + 112u] == 0xC7u &&
           packet[ship_snapshot_offset + 113u] == 0x5Bu &&
           packet[ship_snapshot_offset + 114u] == 0xA0u);
    assert(packet[ship_snapshot_offset + 115u] == 0u &&
           packet[ship_snapshot_offset + 116u] == 0u &&
           packet[ship_snapshot_offset + 117u] == 0x02u &&
           packet[ship_snapshot_offset + 118u] == 0x10u &&
           packet[ship_snapshot_offset + 119u] == 4u &&
           packet[ship_snapshot_offset + 120u] == 1u &&
           packet[ship_snapshot_offset + 121u] == 1u &&
           packet[ship_snapshot_offset + 122u] == 0x80u &&
           packet[ship_snapshot_offset + 123u] == 0x41u &&
           packet[ship_snapshot_offset + 126u] == 0u &&
           packet[ship_snapshot_offset + 127u] == 2u);
    assert(packet[ship_snapshot_offset + 149u] == 0xF3u &&
           packet[ship_snapshot_offset + 150u] == 0x76u &&
           packet[ship_snapshot_offset + 151u] == 0x10u &&
           packet[ship_snapshot_offset + 152u] == 0xE1u);
    assert(packet[ship_snapshot_offset + 136u] == 3u &&
           packet[ship_snapshot_offset + 137u] == 0x12u &&
           packet[ship_snapshot_offset + 138u] == 0x34u &&
           packet[ship_snapshot_offset + 139u] == 0x56u &&
           packet[ship_snapshot_offset + 140u] == 0x78u);
    assert(packet[ship_snapshot_offset + 141u] == 0x13u &&
           packet[ship_snapshot_offset + 142u] == 0x57u &&
           packet[ship_snapshot_offset + 143u] == 0x9Bu &&
           packet[ship_snapshot_offset + 144u] == 0xDFu);
    assert(packet[0] == 'B' && packet[1] == 'W' && packet[2] == 'C' && packet[3] == 'P');
    assert(packet[4] == BLUEWAKE_COOP_PROTOCOL_VERSION);
    assert(BLUEWAKE_COOP_PROTOCOL_VERSION == 141u);
    assert(BLUEWAKE_COOP_ACTOR_MAX_ENTITIES == 1023u);
    assert(BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE == 188u);
    assert(BLUEWAKE_COOP_KAMOME_TARGET_PACKET_MAX_SIZE <= UINT16_MAX + 8u);
    assert(BLUEWAKE_COOP_SIMULATOR_POLL_MAX_PACKET_SIZE <= UINT16_MAX + 8u);
    assert(BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE <= UINT16_MAX + 8u);
    assert(BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE <= UINT16_MAX + 8u);
    static BlueWakeCoopFrame received;
    memset(&received, 0, sizeof(received));
    assert(bluewake_coop_decode_frame(packet, frame_size, &received));
    const size_t event_tag_offset = find_frame_tag(packet, frame_size, "IEV1");
    assert(event_tag_offset >= BLUEWAKE_COOP_PLAYERS * 9u);
    const size_t result_offset = event_tag_offset -
        BLUEWAKE_COOP_PLAYERS * 9u;
    const uint8_t saved_result = sent.world_event_result[0];
    sent.world_event_result[0] = 3u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.world_event_result[0] = saved_result;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) ==
           frame_size);
    const uint8_t valid_result = packet[result_offset + 8u];
    packet[result_offset + 8u] = 3u;
    assert(!bluewake_coop_decode_frame(packet, frame_size, &received));
    packet[result_offset + 8u] = valid_result;
    assert(bluewake_coop_decode_frame(packet, frame_size, &received));
    assert(received.frame == sent.frame);
    assert(received.simulator_sequence == sent.simulator_sequence);
    assert(received.connected_player_mask == sent.connected_player_mask);
    assert(received.simulator_active == 1u);
    assert(received.pig_all_anger_active == 1u);
    assert(memcmp(received.player_boat_owner, sent.player_boat_owner,
                  sizeof(sent.player_boat_owner)) == 0);
    assert(memcmp(received.player_boat_driver, sent.player_boat_driver,
                  sizeof(sent.player_boat_driver)) == 0);
    assert(received.runtime_birth_grant_count ==
           sent.runtime_birth_grant_count);
    assert(received.pig_hit_command_count == 1u);
    assert(memcmp(received.pig_hit_commands, sent.pig_hit_commands,
                  sizeof(sent.pig_hit_commands[0])) == 0);
    const size_t pig_command_tag = find_frame_tag(packet, frame_size, "PHT1");
    assert(pig_command_tag < frame_size);
    const size_t pig_command_wire = pig_command_tag +
        BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE + 1u;
    packet[pig_command_wire + 41u] = 4u;
    assert(!bluewake_coop_decode_frame(packet, frame_size, &received));
    packet[pig_command_wire + 41u] = sent.pig_hit_commands[0].pig_behavior;
    assert(bluewake_coop_decode_frame(packet, frame_size, &received));
    sent.pig_hit_commands[0].origin_connection_generation = 0u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.pig_hit_commands[0].origin_connection_generation = 0x601u;
    sent.pig_hit_commands[0].health_before = 128u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.pig_hit_commands[0].health_before = 10u;
    sent.pig_hit_commands[0].attacker_slot = BLUEWAKE_COOP_PLAYERS;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.pig_hit_commands[0].attacker_slot = 1u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == frame_size);
    for (uint8_t i = 0u; i < sent.runtime_birth_grant_count; ++i) {
        assert(received.runtime_birth_grants[i].token ==
               sent.runtime_birth_grants[i].token);
        assert(received.runtime_birth_grants[i].signature_id ==
               sent.runtime_birth_grants[i].signature_id);
        assert(received.runtime_birth_grants[i].actor_id ==
               sent.runtime_birth_grants[i].actor_id);
        assert(received.runtime_birth_grants[i].spawn_ordinal ==
               sent.runtime_birth_grants[i].spawn_ordinal);
        assert(received.runtime_birth_grants[i].status ==
               sent.runtime_birth_grants[i].status);
    }
    assert(received.actor_count == 1u);
    assert(received.actors[0].ship_attention_flags == 0x80u);
    assert(memcmp(&received.actors[0], &sent.actors[0],
                  sizeof(sent.actors[0])) == 0);
    const BlueWakeCoopActorSnapshot saved_ship_snapshot = sent.actors[0];
    memset(&sent.actors[0], 0, sizeof(sent.actors[0]));
    sent.actors[0].actor_id = UINT64_C(0x8877665544332244);
    sent.actors[0].revision = 9u;
    sent.actors[0].profile_name = BLUEWAKE_COOP_MOVEBOX_PROFILE;
    memcpy(sent.actors[0].stage_name, "sea", 3u);
    sent.actors[0].active = 1u;
    sent.actors[0].parent_is_root = 1u;
    sent.actors[0].door_lock_state = BLUEWAKE_COOP_DOOR_LOCK_UNKNOWN;
    sent.actors[0].state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME;
    sent.actors[0].movebox_mode = 1u;
    sent.actors[0].movebox_afloat_phase = -1234;
    sent.actors[0].movebox_path_x = -4567;
    sent.actors[0].movebox_path_z = 7654;
    sent.actors[0].movebox_walk_rate_bits = 0x3F800000u;
    sent.actors[0].movebox_walk_direction = 2;
    sent.actors[0].movebox_walk_frames = 37;
    sent.actors[0].movebox_land_delay = 8;
    const size_t movebox_frame_size =
        bluewake_coop_encode_frame(packet, sizeof(packet), &sent);
    assert(movebox_frame_size != 0u);
    const size_t movebox_snapshot_offset = movebox_frame_size -
        BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    assert(packet[movebox_snapshot_offset + 149u] == 1u);
    assert(bluewake_coop_decode_frame(packet, movebox_frame_size, &received));
    assert(received.actors[0].movebox_mode == 1u);
    assert(received.actors[0].movebox_afloat_phase == -1234);
    assert(received.actors[0].movebox_path_x == -4567);
    assert(received.actors[0].movebox_path_z == 7654);
    assert(received.actors[0].movebox_walk_rate_bits == 0x3F800000u);
    assert(received.actors[0].movebox_walk_direction == 2);
    assert(received.actors[0].movebox_walk_frames == 37);
    assert(received.actors[0].movebox_land_delay == 8);
    packet[movebox_snapshot_offset + 149u] = 3u;
    assert(!bluewake_coop_decode_frame(packet, movebox_frame_size, &received));
    sent.actors[0] = saved_ship_snapshot;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) ==
           frame_size);
    assert(memcmp(received.players, sent.players, sizeof(sent.players)) == 0);
    assert(memcmp(received.transforms, sent.transforms, sizeof(sent.transforms)) == 0);
    assert(memcmp(&received.sea_spawn_anchor, &sent.sea_spawn_anchor,
                  sizeof(sent.sea_spawn_anchor)) == 0);
    assert(memcmp(received.game_info_hashes, sent.game_info_hashes,
                  sizeof(sent.game_info_hashes)) == 0);
    assert(memcmp(received.input_event_acknowledged,
                  sent.input_event_acknowledged,
                  sizeof(sent.input_event_acknowledged)) == 0);
    assert(memcmp(received.world_event_acknowledged,
                  sent.world_event_acknowledged,
                  sizeof(sent.world_event_acknowledged)) == 0);
    assert(memcmp(received.world_event_result_id,
                  sent.world_event_result_id,
                  sizeof(sent.world_event_result_id)) == 0);
    assert(memcmp(received.world_event_result, sent.world_event_result,
                  sizeof(sent.world_event_result)) == 0);
    assert(memcmp(&received.progress, &sent.progress,
                  sizeof(sent.progress)) == 0);
    assert(received.world_object_total_count == 0u);
    assert(received.world_object_page_index == 0u);
    assert(received.world_object_page_count == 1u);

    // Legacy zero-initialized metadata normalizes to a single page, while
    // explicit v61 metadata describes exact segments of the full snapshot.
    static BlueWakeCoopFrame paged_frame;
    paged_frame = sent;
    paged_frame.world_object_total_count = 300u;
    paged_frame.world_object_page_count = 2u;
    paged_frame.world_object_page_index = 0u;
    paged_frame.world_object_count = BLUEWAKE_COOP_WORLD_MAX_ENTITIES;
    for (uint16_t i = 0u; i < paged_frame.world_object_count; ++i) {
        BlueWakeCoopWorldObject* object = &paged_frame.world_objects[i];
        object->entity_id = (uint64_t)i + 1u;
        object->revision = 1u;
        object->kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
        memcpy(object->stage_name, "sea", 3u);
    }
    paged_frame.world_objects[0].kind = BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
    paged_frame.world_objects[0].source_parameters =
        BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(0x3Cu, 0u);
    size_t paged_size = bluewake_coop_encode_frame(
        packet, sizeof(packet), &paged_frame);
    assert(paged_size != 0u);
    const size_t metadata_offset =
        frame_world_object_count_offset(&paged_frame) + 2u;
    assert(packet[metadata_offset] == 0x01u &&
           packet[metadata_offset + 1u] == 0x2Cu);
    assert(packet[metadata_offset + 2u] == 0u &&
           packet[metadata_offset + 3u] == 0u);
    assert(packet[metadata_offset + 4u] == 0u &&
           packet[metadata_offset + 5u] == 2u);
    memset(&received, 0, sizeof(received));
    assert(bluewake_coop_decode_frame(packet, paged_size, &received));
    assert(received.world_object_count == 256u &&
           received.world_object_total_count == 300u &&
           received.world_object_page_index == 0u &&
           received.world_object_page_count == 2u);
    assert(received.world_objects[255].entity_id == 256u &&
           received.world_objects[0].source_parameters ==
               BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(0x3Cu, 0u));

    paged_frame.world_object_page_index = 1u;
    paged_frame.world_object_count = 44u;
    for (uint16_t i = 0u; i < paged_frame.world_object_count; ++i) {
        BlueWakeCoopWorldObject* object = &paged_frame.world_objects[i];
        object->entity_id = (uint64_t)i + 257u;
        object->revision = 1u;
        object->kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
        memcpy(object->stage_name, "sea", 3u);
    }
    paged_size = bluewake_coop_encode_frame(packet, sizeof(packet),
                                             &paged_frame);
    assert(paged_size != 0u);
    memset(&received, 0, sizeof(received));
    assert(bluewake_coop_decode_frame(packet, paged_size, &received));
    assert(received.world_object_count == 44u &&
           received.world_object_total_count == 300u &&
           received.world_object_page_index == 1u &&
           received.world_object_page_count == 2u);
    assert(received.world_objects[0].entity_id == 257u &&
           received.world_objects[43].entity_id == 300u);

    paged_frame.world_object_total_count =
        BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES;
    paged_frame.world_object_page_index = 3u;
    paged_frame.world_object_page_count = 4u;
    paged_frame.world_object_count = BLUEWAKE_COOP_WORLD_MAX_ENTITIES;
    paged_size = bluewake_coop_encode_frame(packet, sizeof(packet),
                                             &paged_frame);
    assert(paged_size != 0u);
    memset(&received, 0, sizeof(received));
    assert(bluewake_coop_decode_frame(packet, paged_size, &received));
    assert(received.world_object_total_count ==
               BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES &&
           received.world_object_page_index == 3u &&
           received.world_object_page_count == 4u &&
           received.world_object_count == BLUEWAKE_COOP_WORLD_MAX_ENTITIES);

    // Metadata bounds and segment sizes are enforced symmetrically by codec.
    static BlueWakeCoopFrame invalid_page;
    paged_frame.world_object_total_count = 300u;
    paged_frame.world_object_page_index = 1u;
    paged_frame.world_object_page_count = 2u;
    paged_frame.world_object_count = 44u;
    invalid_page = paged_frame;
    invalid_page.world_object_total_count =
        BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES + 1u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &invalid_page) == 0u);
    invalid_page = paged_frame;
    invalid_page.world_object_page_count = 1u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &invalid_page) == 0u);
    invalid_page = paged_frame;
    invalid_page.world_object_page_index = 2u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &invalid_page) == 0u);
    invalid_page = paged_frame;
    invalid_page.world_object_count = 43u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &invalid_page) == 0u);

    paged_size = bluewake_coop_encode_frame(packet, sizeof(packet),
                                             &paged_frame);
    assert(paged_size != 0u);
    set_wire_u16(packet, metadata_offset, 1025u);
    assert(!bluewake_coop_decode_frame(packet, paged_size, &received));
    paged_size = bluewake_coop_encode_frame(packet, sizeof(packet),
                                             &paged_frame);
    set_wire_u16(packet, metadata_offset + 4u, 1u);
    assert(!bluewake_coop_decode_frame(packet, paged_size, &received));
    paged_size = bluewake_coop_encode_frame(packet, sizeof(packet),
                                             &paged_frame);
    set_wire_u16(packet, metadata_offset + 2u, 2u);
    assert(!bluewake_coop_decode_frame(packet, paged_size, &received));
    paged_size = bluewake_coop_encode_frame(packet, sizeof(packet),
                                             &paged_frame);
    set_wire_u16(packet, metadata_offset + 4u, 0u);
    assert(!bluewake_coop_decode_frame(packet, paged_size, &received));
    paged_size = bluewake_coop_encode_frame(packet, sizeof(packet),
                                             &paged_frame);
    set_wire_u16(packet, frame_world_object_count_offset(&paged_frame), 43u);
    assert(!bluewake_coop_decode_frame(packet, paged_size, &received));

    // A zero-initialized single-page caller with objects is upgraded on write;
    // a legacy all-zero metadata triple is normalized when read as well.
    static BlueWakeCoopFrame legacy_page;
    legacy_page = sent;
    legacy_page.world_object_count = 1u;
    legacy_page.world_objects[0].entity_id = 900u;
    legacy_page.world_objects[0].revision = 1u;
    legacy_page.world_objects[0].kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
    memcpy(legacy_page.world_objects[0].stage_name, "sea", 3u);
    paged_size = bluewake_coop_encode_frame(packet, sizeof(packet),
                                             &legacy_page);
    assert(paged_size != 0u);
    const size_t legacy_metadata_offset =
        frame_world_object_count_offset(&legacy_page) + 2u;
    assert(packet[legacy_metadata_offset + 1u] == 1u &&
           packet[legacy_metadata_offset + 5u] == 1u);
    memset(&received, 0, sizeof(received));
    set_wire_u16(packet, legacy_metadata_offset, 0u);
    set_wire_u16(packet, legacy_metadata_offset + 2u, 0u);
    set_wire_u16(packet, legacy_metadata_offset + 4u, 0u);
    assert(bluewake_coop_decode_frame(packet, paged_size, &received));
    assert(received.world_object_total_count == 1u &&
           received.world_object_page_index == 0u &&
           received.world_object_page_count == 1u &&
           received.world_object_count == 1u);

    // At the worst actor/pose combination, the frame still fits the 16-bit
    // wire length while retaining all four boat slots for simulator replies.
    static BlueWakeCoopFrame capacity_frame;
    const uint16_t capacity_actor_page_count = (uint16_t)(
        (BLUEWAKE_COOP_ACTOR_MAX_ENTITIES +
         BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES - 1u) /
        BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
    capacity_frame.progress.ready = 1u;
    capacity_frame.actor_count = BLUEWAKE_COOP_ACTOR_MAX_ENTITIES;
    for (uint16_t i = 0u; i < capacity_frame.actor_count; ++i) {
        BlueWakeCoopActorSnapshot* actor = &capacity_frame.actors[i];
        actor->actor_id = (uint64_t)i + 1u;
        actor->revision = 1u;
        actor->profile_name = BLUEWAKE_COOP_TBOX_PROFILE;
        memcpy(actor->stage_name, "sea", 3u);
        actor->active = 1u;
        actor->parent_is_root = 1u;
    }
    for (uint8_t i = 0u; i < BLUEWAKE_COOP_PLAYERS; ++i)
        capacity_frame.poses[i].joint_count = BLUEWAKE_COOP_MAX_JOINTS;
    const size_t capacity_frame_size = bluewake_coop_encode_frame(
        packet, sizeof(packet), &capacity_frame);
    assert(capacity_frame_size != 0u &&
           capacity_frame_size <= BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE &&
           capacity_frame_size <= UINT16_MAX + 8u);
    memset(&received, 0, sizeof(received));
    assert(bluewake_coop_decode_frame(packet, capacity_frame_size, &received));
    assert(received.actor_count == BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
    assert(received.actor_total_count == BLUEWAKE_COOP_ACTOR_MAX_ENTITIES);
    assert(received.actor_page_index == 0u &&
           received.actor_page_count == capacity_actor_page_count);
    assert(received.poses[0].joint_count == BLUEWAKE_COOP_MAX_JOINTS);
    assert(received.actors[BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES - 1u].actor_id ==
           BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
    capacity_frame.actor_page_index = 1u;
    capacity_frame.actor_page_count = capacity_actor_page_count;
    const size_t capacity_frame_size_page1 = bluewake_coop_encode_frame(
        packet, sizeof(packet), &capacity_frame);
    assert(capacity_frame_size_page1 != 0u &&
           bluewake_coop_decode_frame(packet, capacity_frame_size_page1,
                                      &received));
    assert(received.actor_count == BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
    assert(received.actor_page_index == 1u &&
           received.actor_page_count == capacity_actor_page_count);
    assert(received.actors[received.actor_count - 1u].actor_id ==
           (2u * BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES));
    const uint16_t capacity_last_page =
        (uint16_t)(capacity_actor_page_count - 1u);
    capacity_frame.actor_page_index = capacity_last_page;
    const size_t capacity_frame_size_page2 = bluewake_coop_encode_frame(
        packet, sizeof(packet), &capacity_frame);
    assert(capacity_frame_size_page2 != 0u &&
           bluewake_coop_decode_frame(packet, capacity_frame_size_page2,
                                      &received));
    assert(received.actor_count == BLUEWAKE_COOP_ACTOR_MAX_ENTITIES -
                                       (capacity_last_page *
                                        BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES));
    assert(received.actor_page_index == capacity_last_page &&
           received.actor_page_count == capacity_actor_page_count);
    assert(received.actors[received.actor_count - 1u].actor_id ==
           BLUEWAKE_COOP_ACTOR_MAX_ENTITIES);

    // The reusable page encoder must preserve the existing wire bytes while
    // reading the immutable full snapshot directly across both page axes.
    static BlueWakeCoopFrame direct_page_frame;
    static BlueWakeCoopFrame legacy_page_frame;
    static BlueWakeCoopWorldObject direct_page_objects[300];
    static uint8_t direct_page_packet[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
    BlueWakeCoopFramePageEncoder direct_page_encoder;
    direct_page_frame = capacity_frame;
    direct_page_frame.actor_count = 481u;
    direct_page_frame.actor_total_count = 0u;
    direct_page_frame.actor_page_index = 0u;
    direct_page_frame.actor_page_count = 0u;
    direct_page_frame.world_object_count = 0u;
    direct_page_frame.world_object_total_count = 0u;
    direct_page_frame.world_object_page_index = 0u;
    direct_page_frame.world_object_page_count = 0u;
    for (uint16_t i = 0u; i < 300u; ++i) {
        direct_page_objects[i] = (BlueWakeCoopWorldObject){0};
        direct_page_objects[i].entity_id = (uint64_t)i + 5000u;
        direct_page_objects[i].revision = 1u;
        direct_page_objects[i].kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
        memcpy(direct_page_objects[i].stage_name, "sea", 3u);
    }
    static const uint16_t direct_actor_counts[] = {0u, 165u, 166u, 465u, 481u};
    for (size_t count_index = 0u;
         count_index < sizeof(direct_actor_counts) /
                           sizeof(direct_actor_counts[0]);
         ++count_index) {
        direct_page_frame.actor_count = direct_actor_counts[count_index];
        assert(bluewake_coop_frame_page_encoder_init(
            &direct_page_encoder, &direct_page_frame,
            direct_page_objects, 300u));
        const uint16_t direct_actor_pages = direct_page_frame.actor_count == 0u
            ? 1u : (uint16_t)((direct_page_frame.actor_count +
                BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES - 1u) /
                BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
        for (uint16_t world_page = 0u; world_page < 2u; ++world_page) {
            const uint16_t world_start = (uint16_t)(
                world_page * BLUEWAKE_COOP_WORLD_MAX_ENTITIES);
            const uint16_t world_count = world_page == 0u ? 256u : 44u;
            for (uint16_t actor_page = 0u;
                 actor_page < direct_actor_pages; ++actor_page) {
                legacy_page_frame = direct_page_frame;
                legacy_page_frame.world_object_count = world_count;
                legacy_page_frame.world_object_total_count = 300u;
                legacy_page_frame.world_object_page_index = world_page;
                legacy_page_frame.world_object_page_count = 2u;
                memcpy(legacy_page_frame.world_objects,
                       direct_page_objects + world_start,
                       (size_t)world_count * sizeof(direct_page_objects[0]));
                legacy_page_frame.actor_total_count =
                    legacy_page_frame.actor_count;
                legacy_page_frame.actor_page_index = actor_page;
                legacy_page_frame.actor_page_count = direct_actor_pages;
                const size_t legacy_size = bluewake_coop_encode_frame(
                    packet, sizeof(packet), &legacy_page_frame);
                const size_t direct_size = bluewake_coop_encode_frame_page(
                    direct_page_packet, sizeof(direct_page_packet),
                    &direct_page_encoder, world_page, actor_page);
                assert(legacy_size != 0u && direct_size == legacy_size);
                assert(memcmp(packet, direct_page_packet, legacy_size) == 0);
            }
        }
    }

    // The reported 338-actor snapshot must encode and decode as exactly
    // three actor pages (165, 165, 8), preserving ordering across boundaries.
    static const uint16_t actor_338_page_sizes[] = {165u, 165u, 8u};
    direct_page_frame.actor_count = 338u;
    assert(bluewake_coop_frame_page_encoder_init(
        &direct_page_encoder, &direct_page_frame, NULL, 0u));
    for (uint16_t actor_page = 0u;
         actor_page < sizeof(actor_338_page_sizes) /
                          sizeof(actor_338_page_sizes[0]);
         ++actor_page) {
        const size_t page_size = bluewake_coop_encode_frame_page(
            direct_page_packet, sizeof(direct_page_packet),
            &direct_page_encoder, 0u, actor_page);
        assert(page_size != 0u);
        memset(&received, 0, sizeof(received));
        assert(bluewake_coop_decode_frame(
            direct_page_packet, page_size, &received));
        assert(received.actor_total_count == 338u);
        assert(received.actor_page_index == actor_page);
        assert(received.actor_page_count == 3u);
        assert(received.actor_count == actor_338_page_sizes[actor_page]);
        assert(received.actors[0].actor_id ==
               (uint64_t)actor_page *
                       BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES +
                   1u);
        assert(received.actors[received.actor_count - 1u].actor_id ==
               (uint64_t)actor_page *
                       BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES +
                   received.actor_count);
    }

    direct_page_frame.actor_count = 481u;
    direct_page_frame.actors[165].actor_id =
        direct_page_frame.actors[0].actor_id;
    assert(!bluewake_coop_frame_page_encoder_init(
        &direct_page_encoder, &direct_page_frame, direct_page_objects, 300u));
    direct_page_frame.actors[165].actor_id = 166u;
    direct_page_frame.actors[0].revision = 0u;
    assert(!bluewake_coop_frame_page_encoder_init(
        &direct_page_encoder, &direct_page_frame, direct_page_objects, 300u));

    // Duplicate actor IDs remain invalid across the complete logical frame,
    // including IDs on different wire pages.
    const uint64_t capacity_actor_one_id = capacity_frame.actors[1].actor_id;
    capacity_frame.actors[1].actor_id = capacity_frame.actors[0].actor_id;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet),
                                      &capacity_frame) == 0u);
    capacity_frame.actors[1].actor_id = capacity_actor_one_id;

    // A page decoder rejects duplicates within that page while preserving the
    // original order for a valid maximum-size actor set.
    capacity_frame.actor_page_index = 1u;
    const size_t duplicate_page_size = bluewake_coop_encode_frame(
        packet, sizeof(packet), &capacity_frame);
    assert(duplicate_page_size != 0u);
    assert(bluewake_coop_decode_frame(packet, duplicate_page_size, &received));
    for (uint16_t i = 0u; i < received.actor_count; ++i)
        assert(received.actors[i].actor_id ==
               capacity_frame.actors[
                   BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES + i].actor_id);
    const size_t page_actor_offset = frame_actor_snapshots_offset(
        &capacity_frame);
    memcpy(packet + page_actor_offset + BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE,
           packet + page_actor_offset, sizeof(uint64_t));
    assert(!bluewake_coop_decode_frame(packet, duplicate_page_size, &received));
    capacity_frame.actor_page_index = 2u;

    // Frame outputs are reused by the runtime. A Moblin action in actor slot
    // zero must not leak into a Red Lions snapshot that occupies the same slot
    // in the next frame.
    const BlueWakeCoopActorSnapshot ship_for_reuse = sent.actors[0];
    sent.actors[0] = (BlueWakeCoopActorSnapshot){0};
    sent.actors[0].actor_id = ship_for_reuse.actor_id;
    sent.actors[0].revision = ship_for_reuse.revision;
    sent.actors[0].profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    memcpy(sent.actors[0].stage_name, "sea", 3u);
    sent.actors[0].active = 1u;
    sent.actors[0].parent_is_root = 1u;
    sent.actors[0].state_flags = BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION;
    sent.actors[0].moblin_mode = 2;
    sent.actors[0].moblin_action = 5;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) != 0u);
    received.actors[0].ship_attention_flags = 0x80u;
    assert(bluewake_coop_decode_frame(packet, frame_size, &received));
    assert(received.actors[0].ship_attention_flags == 0u);
    assert(received.actors[0].moblin_mode == 2);
    assert(received.actors[0].moblin_action == 5);
    sent.actors[0] = ship_for_reuse;
    const size_t ship_reuse_frame_size =
        bluewake_coop_encode_frame(packet, sizeof(packet), &sent);
    assert(ship_reuse_frame_size != 0u);
    assert(bluewake_coop_decode_frame(packet, ship_reuse_frame_size,
                                      &received));
    assert(received.actors[0].profile_name == BLUEWAKE_COOP_SHIP_PROFILE);
    assert(received.actors[0].moblin_mode == 0);
    assert(received.actors[0].moblin_action == 0);
    packet[94] = 0x7Fu;
    packet[95] = 0x80u;
    packet[96] = 0u;
    packet[97] = 0u;
    assert(!bluewake_coop_decode_frame(packet, frame_size, &received));
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == frame_size);
    sent.simulator_active = 2u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.simulator_active = 1u;
    sent.pig_all_anger_active = 2u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.pig_all_anger_active = 1u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == frame_size);
    sent.connected_player_mask = 0x10u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.connected_player_mask = 0x0Bu;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == frame_size);
    sent.player_boat_owner[0] = (uint8_t)(BLUEWAKE_COOP_PLAYERS + 1u);
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.player_boat_owner[0] = 1u;
    sent.player_boat_driver[0] =
        (uint8_t)(BLUEWAKE_COOP_PLAYERS + 1u);
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.player_boat_driver[0] = 2u;
    sent.actors[0].owner_player = (uint8_t)(BLUEWAKE_COOP_PLAYERS + 1u);
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.actors[0].owner_player = 2u;
    sent.actors[0].profile_name = 0x1234u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == 0u);
    sent.actors[0].profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == frame_size);
    const size_t birth_grant_tag_offset =
        find_frame_tag(packet, frame_size, "BGT1");
    assert(birth_grant_tag_offset < frame_size);
    packet[birth_grant_tag_offset] = 0x10u;
    assert(!bluewake_coop_decode_frame(packet, frame_size, &received));
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == frame_size);
    const size_t input_event_tag_offset =
        find_frame_tag(packet, frame_size, "IEV1");
    assert(input_event_tag_offset < frame_size);
    packet[input_event_tag_offset] = 0x10u;
    assert(!bluewake_coop_decode_frame(packet, frame_size, &received));
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == frame_size);
    // Corrupt the first transform position with a NaN. Game-info hashes are
    // opaque integers and must not be interpreted as floating-point values.
    packet[64] = 0x7Fu;
    packet[65] = 0xC0u;
    packet[66] = 0u;
    packet[67] = 1u;
    assert(!bluewake_coop_decode_frame(packet, frame_size, &received));
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &sent) == frame_size);
    assert(bluewake_coop_decode_frame(packet, frame_size, &received));
    // Inject queued edges after the wire round-trip checks: the wire format
    // intentionally carries only one event per ack cycle.
    for (uint8_t slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        received.players[slot].event_count = 1u;
        received.players[slot].events[0].sequence = slot + 1u;
        received.players[slot].events[0].buttons_held =
            received.players[slot].buttons;
        received.players[slot].events[0].buttons_pressed = 0x20u;
        received.players[slot].events[0].buttons_released = 0x40u;
    }
    for (uint8_t local_slot = 0; local_slot < BLUEWAKE_COOP_PLAYERS; ++local_slot) {
        const BlueWakeCoopInput* local_input =
            bluewake_coop_frame_local_input(&received, local_slot);
        assert(local_input == &received.players[local_slot]);
        assert(local_input->buttons == (uint16_t)(0x100u + local_slot));
        for (uint8_t actor_slot = 0; actor_slot < BLUEWAKE_COOP_PLAYERS;
             ++actor_slot) {
            const BlueWakeCoopInput* actor_input =
                bluewake_coop_frame_actor_input(&received, actor_slot);
            assert(actor_input == &received.players[actor_slot]);
            assert(actor_input->buttons == (uint16_t)(0x100u + actor_slot));
        }
        for (uint8_t active_actor = 0;
             active_actor <= BLUEWAKE_COOP_PLAYERS; ++active_actor) {
            for (uint8_t channel = 0; channel < BLUEWAKE_COOP_PLAYERS;
                 ++channel) {
                const BlueWakeCoopInput* pad_input =
                    bluewake_coop_frame_guest_pad_input(
                        &received, local_slot,
                        active_actor == BLUEWAKE_COOP_PLAYERS
                            ? UINT8_MAX : active_actor,
                        active_actor != BLUEWAKE_COOP_PLAYERS,
                        channel);
                assert(pad_input != NULL);
                const uint8_t owner_slot =
                    active_actor == BLUEWAKE_COOP_PLAYERS
                        ? local_slot : active_actor;
                const uint8_t expected_slot =
                    (uint8_t)((owner_slot + channel) % 4u);
                if (owner_slot == local_slot) {
                    assert(pad_input == &received.players[expected_slot]);
                    assert(pad_input->buttons ==
                           (uint16_t)(0x100u + expected_slot));
                } else {
                    assert(pad_input != &received.players[expected_slot]);
                    assert(pad_input->buttons == 0u);
                    assert(pad_input->stick_x ==
                           received.players[expected_slot].stick_x);
                    assert(pad_input->stick_y ==
                           received.players[expected_slot].stick_y);
                    assert(pad_input->substick_x ==
                           received.players[expected_slot].substick_x);
                    assert(pad_input->substick_y ==
                           received.players[expected_slot].substick_y);
                    assert(pad_input->trigger_left == 0u &&
                           pad_input->trigger_right == 0u &&
                           pad_input->analog_a == 0u &&
                           pad_input->analog_b == 0u &&
                           pad_input->event_count == 0u);
                    for (size_t event = 0;
                         event < BLUEWAKE_COOP_INPUT_EVENT_CAPACITY; ++event) {
                        const BlueWakeCoopInputEvent empty_event = {0};
                        assert(memcmp(&pad_input->events[event], &empty_event,
                                      sizeof(empty_event)) == 0);
                    }
                }
            }
        }
        bool seen[BLUEWAKE_COOP_PLAYERS] = {false};
        for (uint8_t channel = 0; channel < BLUEWAKE_COOP_PLAYERS; ++channel) {
            const BlueWakeCoopInput* channel_input =
                bluewake_coop_frame_controller_input(&received, local_slot, channel);
            assert(channel_input != NULL);
            assert(channel_input->buttons >= 0x100u &&
                   channel_input->buttons < 0x100u + BLUEWAKE_COOP_PLAYERS);
            const uint8_t player = (uint8_t)(channel_input->buttons - 0x100u);
            assert(!seen[player]);
            seen[player] = true;
            if (channel == 0)
                assert(player == local_slot);
        }
    }
    // A late join must navigate its own menus without requiring player 1.
    for (uint8_t local_slot = 0; local_slot < BLUEWAKE_COOP_PLAYERS;
         ++local_slot) {
        for (uint8_t actor_slot = 0; actor_slot < BLUEWAKE_COOP_PLAYERS;
             ++actor_slot) {
            const BlueWakeCoopInput* startup_input =
                bluewake_coop_frame_guest_pad_input(
                    &received, local_slot, actor_slot, false, 0);
            assert(startup_input == &received.players[local_slot]);
        }
    }
    assert(bluewake_coop_frame_controller_input(&received, 0,
                                                 BLUEWAKE_COOP_PLAYERS) == NULL);
    for (uint8_t channel = 0; channel < BLUEWAKE_COOP_PLAYERS; ++channel) {
        const BlueWakeCoopInput* global_input =
            bluewake_coop_frame_global_input(&received, channel);
        assert(global_input == &received.players[channel]);
        assert(global_input->buttons == (uint16_t)(0x100u + channel));
    }
    assert(bluewake_coop_frame_global_input(&received,
                                             BLUEWAKE_COOP_PLAYERS) == NULL);
    assert(bluewake_coop_frame_global_input(NULL, 0) == NULL);
    assert(bluewake_coop_frame_local_input(&received, BLUEWAKE_COOP_PLAYERS) == NULL);
    assert(bluewake_coop_frame_local_input(NULL, 0) == NULL);
    assert(bluewake_coop_frame_actor_input(&received,
                                            BLUEWAKE_COOP_PLAYERS) == NULL);
    assert(bluewake_coop_frame_actor_input(NULL, 0) == NULL);
    assert(bluewake_coop_frame_guest_pad_input(
               &received, BLUEWAKE_COOP_PLAYERS, UINT8_MAX, false, 0) == NULL);
    assert(bluewake_coop_frame_guest_pad_input(
               &received, 0, UINT8_MAX, false, BLUEWAKE_COOP_PLAYERS) == NULL);
    assert(bluewake_coop_frame_guest_pad_input(
               NULL, 0, UINT8_MAX, false, 0) == NULL);
    for (unsigned i = 0; i < BLUEWAKE_COOP_PLAYERS; ++i) {
        assert(received.poses[i].joint_count == sent.poses[i].joint_count);
        assert(memcmp(received.poses[i].matrices, sent.poses[i].matrices,
                      sent.poses[i].joint_count * sizeof(sent.poses[i].matrices[0])) == 0);
    }

    uint64_t input_frame = 0;
    uint8_t input_slot = 0;
    uint8_t boat_owner_back = 0u;
    BlueWakeCoopInput input_back = {0};
    BlueWakeCoopTransform transform_back = {0};
    uint64_t game_info_hash_back = 0u;
    uint64_t simulator_ack_back = 0u;
    BlueWakeCoopPose pose_back = {0};
    BlueWakeCoopProgress progress_back = {0};
    sent.poses[2].joint_count = BLUEWAKE_COOP_MAX_JOINTS;
    sent.progress.or_bytes[17] = 0xA5u;
    sent.progress.maximum_health = 0x1234u;
    sent.progress.capacities[2] = 99u;
    sent.progress.item_slots[14] = 0x51u;
    sent.progress.item_slot_dirty_mask = 1u << 14;
    sent.progress.stage_keys[2] = 7u;
    sent.progress.stage_key_dirty_mask = 1u << 2;
    sent.progress.rupees = 0x2345u;
    sent.progress.rupees_dirty = 1u;
    sent.progress.bag_items[7] = 0x34u;
    sent.progress.bag_counts[7] = 12u;
    sent.progress.bag_items[16] = 0x51u;
    sent.progress.bag_counts[16] = 1u;
    sent.progress.bag_dirty_mask = (1u << 7) | (1u << 16);
    sent.progress.bag_ever_owned[5] = 0x40u;
    sent.progress.resources[0] = 88u;
    sent.progress.resources[1] = 26u;
    sent.progress.resources[2] = 15u;
    sent.progress.resource_dirty_mask = 0x07u;
    memcpy(sent.progress.switch_stage_name, sent.transforms[2].stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    sent.progress.switch_save_slot = 12u;
    sent.progress.switch_sample_ready = 1u;
    sent.progress.dan_switches[1] = 0x87654321u;
    sent.progress.zone_switches[63][0] = 0xBEEFu;
    sent.progress.item_ownership_flags[0] = 0xA5u;
    sent.progress.item_ownership_flags[20] = 0x5Au;
    sent.progress.collectible_flags[0] = 0xFEu;
    sent.progress.collectible_flags[4] = 0xFDu;
    sent.progress.collectible_flags[7] = 0x81u;
    sent.progress.tact_flags = 0x12u;
    sent.progress.triforce_flags = 0x34u;
    sent.progress.symbol_flags = 0x56u;
    sent.progress.ready = 1u;
    for (unsigned j = 0; j < BLUEWAKE_COOP_MAX_JOINTS; ++j)
        for (unsigned w = 0; w < BLUEWAKE_COOP_MATRIX_WORDS; ++w)
            sent.poses[2].matrices[j][w] = 0xA0000000u + j * 12u + w;
    const size_t input_size = bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
                                      &sent.players[2], &sent.transforms[2],
                                      sent.game_info_hashes[2], &sent.poses[2],
                                      &sent.progress, 0x1122334455667788u, 3u);
    assert(input_size == BLUEWAKE_COOP_INPUT_BASE_PACKET_SIZE +
                        BLUEWAKE_COOP_MAX_JOINTS * BLUEWAKE_COOP_MATRIX_BYTES);
    BlueWakeCoopProgress transient_collectible_progress = sent.progress;
    transient_collectible_progress.collectible_flags[0] |= 0x01u;
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &transient_collectible_progress, 0u, 0u) == input_size);
    BlueWakeCoopPose invalid_pose = sent.poses[2];
    invalid_pose.matrices[0][0] = 0x7FC00000u;
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &invalid_pose,
               &sent.progress, 0u, 0u) == 0u);
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &sent.progress, 0x1122334455667788u, 3u) == input_size);
    BlueWakeCoopProgress invalid_bag_progress = sent.progress;
    invalid_bag_progress.bag_dirty_mask = 0x01000000u;
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &invalid_bag_progress, 0u, 0u) == 0u);
    BlueWakeCoopProgress invalid_resource_progress = sent.progress;
    invalid_resource_progress.resource_dirty_mask = 0x08u;
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &invalid_resource_progress, 0u, 0u) == 0u);
    BlueWakeCoopProgress invalid_collectible_progress = sent.progress;
    invalid_collectible_progress.collectible_flags[4] |= 0x02u;
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &invalid_collectible_progress, 0u, 0u) == 0u);
    packet[79] = 0xFFu;
    packet[80] = 0x80u;
    packet[81] = 0u;
    packet[82] = 0u;
    assert(!bluewake_coop_decode_input(packet, input_size,
               &input_frame, &input_slot, &input_back, &transform_back,
               &game_info_hash_back, &pose_back, &progress_back,
               &simulator_ack_back, NULL));
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &sent.progress, 0x1122334455667788u, 3u) == input_size);
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &sent.progress, 0u, BLUEWAKE_COOP_PLAYERS + 1u) == 0u);
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &sent.progress, 0x1122334455667788u, 3u) == input_size);
    assert(bluewake_coop_decode_input(packet, input_size,
                                      &input_frame, &input_slot, &input_back,
                                      &transform_back, &game_info_hash_back,
                                      &pose_back, &progress_back,
                                      &simulator_ack_back, &boat_owner_back));
    assert(input_frame == sent.frame && input_slot == 2);
    assert(memcmp(&input_back, &sent.players[2], sizeof(input_back)) == 0);
    assert(memcmp(&transform_back, &sent.transforms[2], sizeof(transform_back)) == 0);
    assert(game_info_hash_back == sent.game_info_hashes[2]);
    assert(simulator_ack_back == 0x1122334455667788u);
    assert(boat_owner_back == 3u);
    assert(pose_back.joint_count == BLUEWAKE_COOP_MAX_JOINTS);
    assert(memcmp(pose_back.matrices, sent.poses[2].matrices, sizeof(pose_back.matrices)) == 0);
    assert(memcmp(&progress_back, &sent.progress, sizeof(progress_back)) == 0);
    // The sequenced player-input packet carries the rendered client's
    // boarding relation: zero is an explicit dismount, 1..4 are candidate
    // boat owners, and 0xFF means that the source has no report.
    const uint8_t boat_claim_samples[] = {
        0u, 1u, BLUEWAKE_COOP_PLAYERS,
        BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED};
    for (size_t i = 0u;
         i < sizeof(boat_claim_samples) / sizeof(boat_claim_samples[0]); ++i) {
        assert(bluewake_coop_encode_input(
                   packet, sizeof(packet), sent.frame + i, 2u,
                   &sent.players[2], &sent.transforms[2],
                   sent.game_info_hashes[2], &sent.poses[2], &sent.progress,
                   0u, boat_claim_samples[i]) == input_size);
        assert(bluewake_coop_decode_input(
            packet, input_size, &input_frame, &input_slot, &input_back,
            &transform_back, &game_info_hash_back, &pose_back,
            &progress_back, &simulator_ack_back, &boat_owner_back));
        assert(input_frame == sent.frame + i && input_slot == 2u &&
               boat_owner_back == boat_claim_samples[i]);
    }
    packet[input_size - 1u] = BLUEWAKE_COOP_PLAYERS + 1u;
    assert(!bluewake_coop_decode_input(packet, input_size,
               &input_frame, &input_slot, &input_back, &transform_back,
               &game_info_hash_back, &pose_back, &progress_back,
               &simulator_ack_back, NULL));
    const size_t progress_offset = 8u + 69u + 2u +
        BLUEWAKE_COOP_MAX_JOINTS * BLUEWAKE_COOP_MATRIX_BYTES;
    packet[progress_offset + BLUEWAKE_COOP_PROGRESS_OR_BYTES +
           BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES] |= 0x01u;
    assert(!bluewake_coop_decode_input(packet, input_size,
               &input_frame, &input_slot, &input_back, &transform_back,
               &game_info_hash_back, &pose_back, &progress_back,
               &simulator_ack_back, NULL));
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &sent.progress, 0x1122334455667788u, 3u) == input_size);
    BlueWakeCoopProgress invalid_switch_progress = sent.progress;
    invalid_switch_progress.switch_sample_ready = 1u;
    invalid_switch_progress.switch_save_slot = BLUEWAKE_COOP_PROGRESS_STAGES;
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &sent.transforms[2],
               sent.game_info_hashes[2], &sent.poses[2],
               &invalid_switch_progress, 0u, 0u) == 0u);
    BlueWakeCoopTransform invalid_transform = sent.transforms[2];
    invalid_transform.speed_f_bits = 0x7F800000u;
    assert(bluewake_coop_encode_input(packet, sizeof(packet), sent.frame, 2,
               &sent.players[2], &invalid_transform,
               sent.game_info_hashes[2], &sent.poses[2],
               &sent.progress, 0u, 0u) == 0u);
    packet[65] = 0x7Fu;
    packet[66] = 0x80u;
    packet[67] = 0u;
    packet[68] = 0u;
    assert(!bluewake_coop_decode_input(packet, input_size,
               &input_frame, &input_slot, &input_back, &transform_back,
               &game_info_hash_back, &pose_back, &progress_back,
               &simulator_ack_back, NULL));
    assert(!bluewake_coop_decode_input(packet, input_size - 1, &input_frame,
                                       &input_slot, &input_back, &transform_back,
                                       &game_info_hash_back, &pose_back,
                                       &progress_back, &simulator_ack_back, NULL));
    packet[6] = 0xFF;
    packet[7] = 0xFF;
    assert(!bluewake_coop_decode_input(packet, input_size, &input_frame,
                                       &input_slot, &input_back, &transform_back,
                                       &game_info_hash_back, &pose_back,
                                       &progress_back, &simulator_ack_back, NULL));

    BlueWakeCoopHello hello = {0}, decoded = {0};
    hello.slot = 3;
    for (unsigned i = 0; i < 16; ++i) hello.session_token[i] = (uint8_t)(i + 1);
    for (unsigned i = 0; i < 32; ++i) {
        hello.game_build_id[i] = (uint8_t)(0x20 + i);
        hello.starting_save_id[i] = (uint8_t)(0x80 + i);
    }
    for (unsigned i = 0; i < sizeof(hello.player_identity); ++i)
        hello.player_identity[i] = (uint8_t)(0xA0 + i);
    uint8_t hello_packet[BLUEWAKE_COOP_HELLO_PACKET_SIZE];
    assert(bluewake_coop_encode_hello(hello_packet, sizeof(hello_packet), &hello) == sizeof(hello_packet));
    assert(bluewake_coop_decode_hello(hello_packet, sizeof(hello_packet), &decoded));
    assert(memcmp(&hello, &decoded, sizeof(hello)) == 0);

    hello.slot = BLUEWAKE_COOP_SIMULATOR_SLOT;
    memset(hello.player_identity, 0, sizeof(hello.player_identity));
    assert(bluewake_coop_encode_hello(hello_packet, sizeof(hello_packet),
                                      &hello) == sizeof(hello_packet));
    assert(bluewake_coop_decode_hello(hello_packet, sizeof(hello_packet),
                                      &decoded));
    assert(decoded.slot == BLUEWAKE_COOP_SIMULATOR_SLOT);
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        hello.simulator_shard = shard;
        assert(bluewake_coop_encode_hello(hello_packet, sizeof(hello_packet),
                                          &hello) == sizeof(hello_packet));
        assert(bluewake_coop_decode_hello(hello_packet, sizeof(hello_packet),
                                          &decoded));
        assert(decoded.simulator_shard == shard);
    }
    hello.simulator_shard = BLUEWAKE_COOP_SIMULATOR_SHARDS;
    assert(bluewake_coop_encode_hello(hello_packet, sizeof(hello_packet),
                                      &hello) == 0u);
    hello.simulator_shard = 0u;
    assert(bluewake_coop_encode_hello(hello_packet, sizeof(hello_packet),
                                      &hello) == sizeof(hello_packet));
    hello_packet[9] = BLUEWAKE_COOP_SIMULATOR_SHARDS;
    assert(!bluewake_coop_decode_hello(hello_packet, sizeof(hello_packet),
                                       &decoded));

    BlueWakeCoopReady ready = {3, BLUEWAKE_COOP_PLAYERS, UINT64_C(0x0102030405060708)}, ready_back = {0};
    memcpy(ready.campaign_id, "BW-CAMPAIGN-TEST", 16u);
    uint8_t ready_packet[BLUEWAKE_COOP_READY_PACKET_SIZE];
    assert(bluewake_coop_encode_ready(ready_packet, sizeof(ready_packet), &ready) == sizeof(ready_packet));
    assert(bluewake_coop_decode_ready(ready_packet, sizeof(ready_packet), &ready_back));
    assert(ready.slot == ready_back.slot && ready.player_count == ready_back.player_count);
    assert(ready.connection_generation == ready_back.connection_generation);
    assert(memcmp(ready.campaign_id, ready_back.campaign_id, 16u) == 0);

    ready.slot = BLUEWAKE_COOP_SIMULATOR_SLOT;
    assert(bluewake_coop_encode_ready(ready_packet, sizeof(ready_packet),
                                      &ready) == sizeof(ready_packet));
    assert(bluewake_coop_decode_ready(ready_packet, sizeof(ready_packet),
                                      &ready_back));
    assert(ready_back.slot == BLUEWAKE_COOP_SIMULATOR_SLOT);

    static BlueWakeCoopSimulatorPoll simulator_poll = {
        .sequence = UINT64_C(0x1020304050607080),
        .followed_player_slot = 2u,
        .boat_owner_player = 3u,
        .pig_hit_acknowledged = {11u, 22u, 33u, 44u},
        .pig_hit_ack_generation = {101u, 102u, 103u, 104u}};
    static BlueWakeCoopSimulatorPoll simulator_poll_back;
    static uint8_t simulator_poll_packet[
        BLUEWAKE_COOP_SIMULATOR_POLL_MAX_PACKET_SIZE];
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) ==
        BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE, &simulator_poll_back));
    assert(simulator_poll_back.sequence == simulator_poll.sequence);
    assert(simulator_poll_back.boat_owner_player ==
           simulator_poll.boat_owner_player);
    assert(simulator_poll_back.followed_player_slot == 2u);
    assert(memcmp(simulator_poll_back.pig_hit_acknowledged,
                  simulator_poll.pig_hit_acknowledged,
                  sizeof(simulator_poll.pig_hit_acknowledged)) == 0);
    assert(memcmp(simulator_poll_back.pig_hit_ack_generation,
                  simulator_poll.pig_hit_ack_generation,
                  sizeof(simulator_poll.pig_hit_ack_generation)) == 0);
    simulator_poll.pig_hit_ack_generation[0] = 0u;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == 0u);
    simulator_poll.pig_hit_ack_generation[0] = 101u;
    simulator_poll.followed_player_slot = BLUEWAKE_COOP_PLAYERS;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == 0u);
    simulator_poll.followed_player_slot = BLUEWAKE_COOP_SIMULATOR_SLOT;
    const size_t unfollowed_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(unfollowed_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        unfollowed_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.followed_player_slot ==
           BLUEWAKE_COOP_SIMULATOR_SLOT);
    simulator_poll.followed_player_slot = 2u;
    simulator_poll.boat_owner_player =
        (uint8_t)(BLUEWAKE_COOP_PLAYERS + 1u);
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == 0u);
    simulator_poll.boat_owner_player = 3u;
    BlueWakeCoopActorSnapshot actor = {0};
    actor.actor_id = UINT64_C(0x8877665544332211);
    actor.revision = 7u;
    actor.profile_name = BLUEWAKE_COOP_TBOX_PROFILE;
    actor.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    actor.ownership_epoch = 0xFEDCBA98u;
    actor.parameters = 0xA1B2C3D4u;
    memcpy(actor.stage_name, "sea", 3u);
    actor.room = 2;
    actor.active = 1u;
    actor.position_bits[0] = 0x41200000u;
    actor.position_bits[1] = 0xC1200000u;
    actor.position_bits[2] = 0x42A00000u;
    actor.speed_bits[0] = 0x3F800000u;
    actor.speed_bits[1] = 0u;
    actor.speed_bits[2] = 0xBF800000u;
    actor.speed_f_bits = 0x41200000u;
    actor.current_angles[0] = -1234;
    actor.current_angles[1] = 4321;
    actor.current_angles[2] = -99;
    actor.shape_angles[0] = 321;
    actor.shape_angles[1] = -456;
    actor.shape_angles[2] = 789;
    actor.max_health = 8;
    actor.health = 5;
    actor.spawn_position_bits[0] = 0x41200000u;
    actor.spawn_position_bits[1] = 0xC1200000u;
    actor.spawn_position_bits[2] = 0x42A00000u;
    actor.spawn_angles[0] = -321;
    actor.spawn_angles[1] = 654;
    actor.spawn_angles[2] = -987;
    actor.scale_bits[0] = 0x41200000u;
    actor.scale_bits[1] = 0x41200000u;
    actor.scale_bits[2] = 0x41200000u;
    actor.argument = -3;
    actor.parent_is_root = 1u;
    actor.spawn_room = 2;
    actor.runtime_created = 1u;
    actor.runtime_spawn_ordinal = 37u;
    actor.parent_is_root = 0u;
    actor.parent_actor_id = UINT64_C(0xA17C3B2904D5E6F1);
    actor.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    actor.animation_frame_bits = 0x422A0000u; // 42.5 frames
    assert(bluewake_coop_actor_snapshot_valid(&actor));
    // These supported enemy profiles have verified primary MORF pointers in
    // ZeldaRET GZLE01 headers and in resolve_frame_address, so their sampled
    // frames must survive snapshot validation and the wire round trip.
    const uint16_t generic_animation_profiles[] = {
        BLUEWAKE_COOP_KARGAROC_PROFILE,
        BLUEWAKE_COOP_MORTH_PROFILE,
        BLUEWAKE_COOP_REDEAD_PROFILE,
        BLUEWAKE_COOP_GYORG_PROFILE,
        BLUEWAKE_COOP_MOLGERA_PROFILE,
    };
    for (size_t i = 0u;
         i < sizeof(generic_animation_profiles) /
                 sizeof(generic_animation_profiles[0]);
         ++i) {
        BlueWakeCoopActorSnapshot framed = actor;
        framed.profile_name = generic_animation_profiles[i];
        assert(bluewake_coop_actor_snapshot_valid(&framed));
        simulator_poll.actor_count = 1u;
        simulator_poll.actors[0] = framed;
        const size_t framed_size = bluewake_coop_encode_simulator_poll(
            simulator_poll_packet, sizeof(simulator_poll_packet),
            &simulator_poll);
        assert(framed_size ==
               BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
                   BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
        assert(bluewake_coop_decode_simulator_poll(
            simulator_poll_packet, framed_size, &simulator_poll_back));
        assert(simulator_poll_back.actor_count == 1u);
        assert(simulator_poll_back.actors[0].profile_name == framed.profile_name);
        assert(simulator_poll_back.actors[0].state_flags ==
               BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME);
        assert(simulator_poll_back.actors[0].animation_frame_bits ==
               framed.animation_frame_bits);
    }
    BlueWakeCoopActorSnapshot unverified_baba_animation = actor;
    unverified_baba_animation.profile_name = BLUEWAKE_COOP_BOKO_BABA_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&unverified_baba_animation));
    BlueWakeCoopActorSnapshot disappear_actor = {0};
    disappear_actor.actor_id = UINT64_C(0x8877665544332213);
    disappear_actor.revision = 1u;
    disappear_actor.profile_name = BLUEWAKE_COOP_DISAPPEAR_PROFILE;
    memcpy(disappear_actor.stage_name, "sea", 3u);
    disappear_actor.active = 1u;
    disappear_actor.runtime_created = 1u;
    disappear_actor.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    disappear_actor.disappear_item_table_idx = 0xBEEFu;
    assert(bluewake_coop_actor_snapshot_valid(&disappear_actor));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = disappear_actor;
    const size_t disappear_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(disappear_poll_size != 0u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        disappear_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].disappear_item_table_idx == 0xBEEFu);
    BlueWakeCoopActorSnapshot carry_prop = {0};
    carry_prop.actor_id = UINT64_C(0x8877665544332212);
    carry_prop.revision = 1u;
    carry_prop.profile_name = BLUEWAKE_COOP_ITEM_PROFILE;
    memcpy(carry_prop.stage_name, "sea", 3u);
    carry_prop.active = 1u;
    carry_prop.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    assert(bluewake_coop_actor_snapshot_valid(&carry_prop));
    carry_prop.carry_draw_visible = 1u;
    carry_prop.carry_draw_visible_valid = 1u;
    assert(bluewake_coop_actor_snapshot_valid(&carry_prop));
    carry_prop.carry_prop = 1u;
    assert(bluewake_coop_actor_snapshot_valid(&carry_prop));
    BlueWakeCoopActorSnapshot stone2_carry = carry_prop;
    stone2_carry.carry_draw_visible = 0u;
    stone2_carry.carry_draw_visible_valid = 0u;
    stone2_carry.profile_name = BLUEWAKE_COOP_STONE2_PROFILE;
    stone2_carry.carrier_player = 1u;
    stone2_carry.carry_capability_flags =
        BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_OWNED |
        BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_EQUIPPED;
    assert(bluewake_coop_actor_snapshot_valid(&stone2_carry));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = stone2_carry;
    const size_t stone2_carry_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(stone2_carry_poll_size != 0u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        stone2_carry_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].carry_capability_flags ==
           stone2_carry.carry_capability_flags);
    stone2_carry.carry_capability_flags = 0x80u;
    assert(!bluewake_coop_actor_snapshot_valid(&stone2_carry));
    stone2_carry.carry_capability_flags =
        BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_OWNED;
    stone2_carry.carrier_player = 0u;
    assert(!bluewake_coop_actor_snapshot_valid(&stone2_carry));
    stone2_carry.carry_capability_flags = 0u;
    BlueWakeCoopActorSnapshot bomb_carry = stone2_carry;
    bomb_carry.profile_name = BLUEWAKE_COOP_BOMB_PROFILE;
    bomb_carry.state_flags = BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME;
    bomb_carry.bomb_rest_time = 100;
    bomb_carry.carrier_player = 1u;
    bomb_carry.carrier_offset_valid = 1u;
    bomb_carry.carrier_offset_position_bits[0] = 0x3F800000u;
    bomb_carry.carrier_offset_position_bits[1] = 0x40000000u;
    bomb_carry.carrier_offset_position_bits[2] = 0x40400000u;
    assert(bluewake_coop_actor_snapshot_valid(&bomb_carry));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = bomb_carry;
    const size_t bomb_carry_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bomb_carry_poll_size != 0u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        bomb_carry_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_BOMB_PROFILE);
    assert(simulator_poll_back.actors[0].carrier_player == 1u);
    assert(simulator_poll_back.actors[0].carrier_offset_valid == 1u);
    assert(simulator_poll_back.actors[0].carry_prop == 1u);
    assert(simulator_poll_back.actors[0].bomb_rest_time == 100);
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = carry_prop;
    const size_t carry_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(carry_poll_size != 0u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        carry_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].carry_prop == 1u);
    assert(simulator_poll_back.actors[0].carry_draw_visible == 1u);
    assert(simulator_poll_back.actors[0].carry_draw_visible_valid == 1u);
    BlueWakeCoopActorSnapshot invalid_carry_draw = carry_prop;
    invalid_carry_draw.profile_name = BLUEWAKE_COOP_STONE2_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_carry_draw));
    carry_prop.profile_name = BLUEWAKE_COOP_TBOX_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&carry_prop));
    BlueWakeCoopActorSnapshot enemy_hp = actor;
    enemy_hp.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    enemy_hp.max_health = 3;
    enemy_hp.health = 2;
    assert(bluewake_coop_actor_snapshot_valid(&enemy_hp));
    BlueWakeCoopActorSnapshot enemy_state_a = {0};
    enemy_state_a.actor_id = UINT64_C(0xAABBCCDD);
    enemy_state_a.profile_name = BLUEWAKE_COOP_ARMOS_PROFILE;
    enemy_state_a.active = 1u;
    enemy_state_a.max_health = 3;
    enemy_state_a.health = 3;
    enemy_state_a.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION;
    enemy_state_a.armos_action = 1u;
    BlueWakeCoopActorSnapshot enemy_state_b = enemy_state_a;
    enemy_state_b.revision = 99u;
    enemy_state_b.position_bits[0] = 0x41200000u;
    enemy_state_b.health = 1;
    enemy_state_b.animation_frame_bits = 0x422A0000u;
    assert(bluewake_coop_actor_snapshot_equal_except_pose(
        &enemy_state_a, &enemy_state_b));
    enemy_state_b.armos_action = 2u;
    assert(!bluewake_coop_actor_snapshot_equal_except_pose(
        &enemy_state_a, &enemy_state_b));
    assert(BLUEWAKE_COOP_MAGTAIL_PROFILE == 0x00D9u);
    assert(bluewake_coop_actor_profile_has_shared_enemy_state(
        BLUEWAKE_COOP_MAGTAIL_PROFILE));
    assert(BLUEWAKE_COOP_KARGAROC_PROFILE == 0x00B6u);
    assert(BLUEWAKE_COOP_BOKO_BABA_PROFILE == 0x00D7u);
    assert(bluewake_coop_actor_profile_has_shared_enemy_state(
        BLUEWAKE_COOP_KARGAROC_PROFILE));
    assert(bluewake_coop_actor_profile_has_shared_enemy_state(
        BLUEWAKE_COOP_BOKO_BABA_PROFILE));
    assert(BLUEWAKE_COOP_PEAHAT_PROFILE == 0x00D2u);
    assert(bluewake_coop_actor_profile_has_shared_enemy_state(
        BLUEWAKE_COOP_PEAHAT_PROFILE));
    BlueWakeCoopActorSnapshot boko_baba_hp = enemy_hp;
    boko_baba_hp.profile_name = BLUEWAKE_COOP_BOKO_BABA_PROFILE;
    boko_baba_hp.state_flags = 0u;
    boko_baba_hp.animation_frame_bits = 0u;
    boko_baba_hp.max_health = 4;
    boko_baba_hp.health = 3;
    assert(bluewake_coop_actor_snapshot_valid(&boko_baba_hp));
    BlueWakeCoopActorSnapshot kargaroc_hp = enemy_hp;
    kargaroc_hp.profile_name = BLUEWAKE_COOP_KARGAROC_PROFILE;
    kargaroc_hp.state_flags = 0u;
    kargaroc_hp.animation_frame_bits = 0u;
    kargaroc_hp.max_health = 4;
    kargaroc_hp.health = 3;
    assert(bluewake_coop_actor_snapshot_valid(&kargaroc_hp));
    BlueWakeCoopActorSnapshot peahat = enemy_hp;
    peahat.profile_name = BLUEWAKE_COOP_PEAHAT_PROFILE;
    peahat.max_health = 6;
    peahat.health = 5;
    peahat.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
        BLUEWAKE_COOP_ACTOR_STATE_PEAHAT_PROP_FRAME;
    peahat.animation_frame_bits = 0x41200000u;
    peahat.peahat_propeller_frame_bits = 0x41A00000u;
    assert(bluewake_coop_actor_snapshot_valid(&peahat));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = peahat;
    const size_t peahat_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(peahat_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, peahat_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_PEAHAT_PROFILE);
    assert(simulator_poll_back.actors[0].animation_frame_bits ==
           0x41200000u);
    assert(simulator_poll_back.actors[0].peahat_propeller_frame_bits ==
           0x41A00000u);
    BlueWakeCoopActorSnapshot bad_peahat = peahat;
    bad_peahat.peahat_propeller_frame_bits = 0x7FC00000u;
    assert(!bluewake_coop_actor_snapshot_valid(&bad_peahat));
    BlueWakeCoopActorSnapshot magtail_hp = enemy_hp;
    magtail_hp.profile_name = BLUEWAKE_COOP_MAGTAIL_PROFILE;
    magtail_hp.state_flags = 0u;
    magtail_hp.animation_frame_bits = 0u;
    magtail_hp.max_health = 8;
    magtail_hp.health = 6;
    assert(bluewake_coop_actor_snapshot_valid(&magtail_hp));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = magtail_hp;
    const size_t magtail_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(magtail_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, magtail_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_MAGTAIL_PROFILE);
    assert(simulator_poll_back.actors[0].max_health == 8);
    assert(simulator_poll_back.actors[0].health == 6);
    BlueWakeCoopActorSnapshot rat = actor;
    rat.profile_name = BLUEWAKE_COOP_RAT_PROFILE;
    rat.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
                      BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION;
    rat.animation_frame_bits = 0x422A0000u;
    rat.max_health = 0;
    rat.health = 0;
    rat.rat_behavior_mode = 2u;
    rat.rat_behavior_substate = 0x14u;
    rat.rat_animation_clip = 35u;
    rat.rat_animation_loop_mode = 2u;
    rat.rat_animation_morph_bits = 0x40A00000u; // 5.0f
    rat.rat_animation_speed_bits = 0x3F800000u; // 1.0f
    rat.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_RAT_ANIMATION;
    rat.rat_target_actor_id = UINT64_C(0xB0B0000000000001);
    rat.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_RAT_TARGET;
    assert(bluewake_coop_actor_snapshot_valid(&rat));
    simulator_poll.actors[0] = rat;
    const size_t rat_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(rat_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, rat_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].rat_behavior_mode == 2u);
    assert(simulator_poll_back.actors[0].rat_behavior_substate == 0x14u);
    assert(simulator_poll_back.actors[0].rat_animation_clip == 35u);
    assert(simulator_poll_back.actors[0].rat_animation_loop_mode == 2u);
    assert(simulator_poll_back.actors[0].rat_animation_morph_bits ==
           0x40A00000u);
    assert(simulator_poll_back.actors[0].rat_animation_speed_bits ==
           0x3F800000u);
    assert(simulator_poll_back.actors[0].rat_target_actor_id ==
           rat.rat_target_actor_id);
    BlueWakeCoopActorSnapshot bomb = actor;
    bomb.profile_name = BLUEWAKE_COOP_BOMB_PROFILE;
    bomb.state_flags = BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME;
    bomb.animation_frame_bits = 0u;
    bomb.max_health = 0;
    bomb.health = 0;
    bomb.bomb_rest_time = 149;
    assert(bluewake_coop_actor_snapshot_valid(&bomb));
    simulator_poll.actors[0] = bomb;
    const size_t bomb_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bomb_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, bomb_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_BOMB_PROFILE);
    assert(simulator_poll_back.actors[0].bomb_rest_time == 149);
    bomb.bomb_rest_time = 0;
    bomb.bomb_explosion_visual_kind = BLUEWAKE_COOP_BOMB_VISUAL_WATER;
    bomb.state_flags |=
        BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL;
    assert(bluewake_coop_actor_snapshot_valid(&bomb));
    simulator_poll.actors[0] = bomb;
    const size_t water_bomb_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(water_bomb_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, water_bomb_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].bomb_explosion_visual_kind ==
           BLUEWAKE_COOP_BOMB_VISUAL_WATER);
    bomb.bomb_explosion_visual_kind = 3u;
    assert(!bluewake_coop_actor_snapshot_valid(&bomb));
    bomb.bomb_explosion_visual_kind = BLUEWAKE_COOP_BOMB_VISUAL_WATER;
    bomb.bomb_rest_time = 1;
    assert(!bluewake_coop_actor_snapshot_valid(&bomb));
    bomb.bomb_rest_time = 149;
    bomb.state_flags &= (uint8_t)~
        BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL;
    bomb.bomb_explosion_visual_kind = BLUEWAKE_COOP_BOMB_VISUAL_NONE;
    bomb.bomb_rest_time = 151;
    assert(!bluewake_coop_actor_snapshot_valid(&bomb));
    bomb.bomb_rest_time = 1;
    bomb.profile_name = BLUEWAKE_COOP_RAT_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&bomb));
    rat.rat_target_actor_id = 0u;
    assert(!bluewake_coop_actor_snapshot_valid(&rat));
    rat.rat_target_actor_id = UINT64_C(0xB0B0000000000001);
    rat.profile_name = BLUEWAKE_COOP_CRAB_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&rat));
    rat.profile_name = BLUEWAKE_COOP_RAT_PROFILE;
    rat.state_flags &= (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_RAT_TARGET;
    rat.rat_target_actor_id = 0u;
    assert(bluewake_coop_actor_snapshot_valid(&rat));
    BlueWakeCoopActorSnapshot crab = actor;
    crab.profile_name = BLUEWAKE_COOP_CRAB_PROFILE;
    crab.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    crab.animation_frame_bits = 0x41FC0000u;
    assert(bluewake_coop_actor_snapshot_valid(&crab));
    simulator_poll.actors[0] = crab;
    const size_t crab_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(crab_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, crab_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_CRAB_PROFILE);
    assert(simulator_poll_back.actors[0].animation_frame_bits ==
           0x41FC0000u);
    crab.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION;
    crab.crab_movement_mode = 6u;
    crab.crab_water_state = 1u;
    crab.crab_burrow_state = 1u;
    crab.crab_state = 3u;
    crab.crab_vertical_offset_bits = 0xC1000000u; // -8.0
    crab.crab_animation_clip = 0x1234u;
    crab.crab_animation_speed_q4_4 = 32;
    crab.crab_timers[0] = 12;
    crab.crab_timers[1] = 34;
    crab.crab_timers[2] = 56;
    crab.crab_timers[3] = 78;
    crab.crab_target_yaw = -1234;
    crab.crab_turn_step = 2345;
    assert(bluewake_coop_actor_snapshot_valid(&crab));
    simulator_poll.actors[0] = crab;
    const size_t crab_state_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(crab_state_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, crab_state_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].crab_movement_mode == 6u);
    assert(simulator_poll_back.actors[0].crab_water_state == 1u);
    assert(simulator_poll_back.actors[0].crab_burrow_state == 1u);
    assert(simulator_poll_back.actors[0].crab_state == 3u);
    assert(simulator_poll_back.actors[0].crab_vertical_offset_bits ==
           0xC1000000u);
    assert(simulator_poll_back.actors[0].crab_animation_clip == 0x1234u);
    assert(simulator_poll_back.actors[0].crab_animation_speed_q4_4 == 32);
    assert(simulator_poll_back.actors[0].crab_timers[0] == 12);
    assert(simulator_poll_back.actors[0].crab_timers[1] == 34);
    assert(simulator_poll_back.actors[0].crab_timers[2] == 56);
    assert(simulator_poll_back.actors[0].crab_timers[3] == 78);
    assert(simulator_poll_back.actors[0].crab_target_yaw == -1234);
    assert(simulator_poll_back.actors[0].crab_turn_step == 2345);
    BlueWakeCoopActorSnapshot retail_npc_kam = magtail_hp;
    retail_npc_kam.actor_id = UINT64_C(0xC400000000000001);
    retail_npc_kam.profile_name = 0x00C4u;
    retail_npc_kam.state_flags = 0u;
    retail_npc_kam.animation_frame_bits = 0u;
    retail_npc_kam.runtime_created = 0u;
    retail_npc_kam.runtime_spawn_ordinal = 0u;
    retail_npc_kam.parent_is_root = 1u;
    retail_npc_kam.parent_actor_id = 0u;
    retail_npc_kam.placement_set_id = 0x1234u;
    assert(!bluewake_coop_actor_snapshot_valid(&retail_npc_kam));
    crab.crab_movement_mode = 11u;
    assert(!bluewake_coop_actor_snapshot_valid(&crab));
    crab.crab_movement_mode = 6u;
    crab.crab_animation_speed_q4_4 = 65;
    assert(!bluewake_coop_actor_snapshot_valid(&crab));
    simulator_poll.actors[0] = rat;
    rat.rat_behavior_mode = 6u;
    assert(!bluewake_coop_actor_snapshot_valid(&rat));
    rat.rat_behavior_mode = 2u;
    rat.rat_animation_loop_mode = 1u;
    assert(!bluewake_coop_actor_snapshot_valid(&rat));
    rat.rat_animation_loop_mode = 2u;
    rat.rat_animation_speed_bits = 0x7FC00000u;
    assert(!bluewake_coop_actor_snapshot_valid(&rat));
    rat.rat_animation_speed_bits = 0x3F800000u;
    rat.rat_behavior_mode = 0u;
    rat.rat_behavior_substate = 1u;
    rat.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    rat.rat_animation_clip = 0u;
    rat.rat_animation_loop_mode = 0u;
    rat.rat_animation_morph_bits = 0u;
    rat.rat_animation_speed_bits = 0u;
    assert(!bluewake_coop_actor_snapshot_valid(&rat));
    assert(BLUEWAKE_COOP_GYORG_PROFILE == 0x00E5u);
    assert(bluewake_coop_actor_profile_has_shared_enemy_state(
        BLUEWAKE_COOP_GYORG_PROFILE));
    BlueWakeCoopActorSnapshot gyorg_hp = enemy_hp;
    gyorg_hp.profile_name = BLUEWAKE_COOP_GYORG_PROFILE;
    gyorg_hp.state_flags = 0u;
    gyorg_hp.animation_frame_bits = 0u;
    gyorg_hp.max_health = 12;
    gyorg_hp.health = 7;
    assert(bluewake_coop_actor_snapshot_valid(&gyorg_hp));
    assert(BLUEWAKE_COOP_MOLGERA_PROFILE == 0x00DAu);
    assert(bluewake_coop_actor_profile_has_shared_enemy_state(
        BLUEWAKE_COOP_MOLGERA_PROFILE));
    BlueWakeCoopActorSnapshot molgera_hp = enemy_hp;
    molgera_hp.profile_name = BLUEWAKE_COOP_MOLGERA_PROFILE;
    molgera_hp.state_flags = 0u;
    molgera_hp.animation_frame_bits = 0u;
    molgera_hp.max_health = 12;
    molgera_hp.health = 7;
    assert(bluewake_coop_actor_snapshot_valid(&molgera_hp));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = molgera_hp;
    const size_t molgera_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(molgera_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, molgera_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_MOLGERA_PROFILE);
    assert(simulator_poll_back.actors[0].max_health == 12);
    assert(simulator_poll_back.actors[0].health == 7);
    assert(BLUEWAKE_COOP_STALFOS_PROFILE == 0x00BFu);
    enemy_hp.profile_name = BLUEWAKE_COOP_STALFOS_PROFILE;
    enemy_hp.state_flags = 0u;
    enemy_hp.animation_frame_bits = 0u;
    enemy_hp.max_health = 16;
    enemy_hp.health = 9;
    assert(bluewake_coop_actor_snapshot_valid(&enemy_hp));
    BlueWakeCoopActorSnapshot stalfos_animation = enemy_hp;
    stalfos_animation.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
        BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION |
        BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION;
    stalfos_animation.animation_frame_bits = 0x41A00000u;
    stalfos_animation.pig_target_position_bits[0] =
        0x05000000u | 0x00100000u | 0x00000009u;
    stalfos_animation.pig_target_position_bits[1] =
        0x08000000u | 0x00100000u | 0x00000213u;
    stalfos_animation.pig_target_position_bits[2] = 0x42080000u;
    stalfos_animation.armos_action = 0x1Du;
    stalfos_animation.armos_mode = 0x65u;
    stalfos_animation.armos_state = 1u;
    assert(bluewake_coop_actor_snapshot_valid(&stalfos_animation));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = stalfos_animation;
    const size_t stalfos_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(stalfos_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, stalfos_poll_size, &simulator_poll_back));
    assert((simulator_poll_back.actors[0].pig_target_position_bits[0] & 0xFFu)
           == 0x09u);
    assert((simulator_poll_back.actors[0].pig_target_position_bits[1] & 0xFFu)
           == 0x13u);
    assert(simulator_poll_back.actors[0].pig_target_position_bits[2] ==
           0x42080000u);
    assert(simulator_poll_back.actors[0].armos_action == 0x1Du);
    assert(simulator_poll_back.actors[0].armos_mode == 0x65u);
    assert(simulator_poll_back.actors[0].armos_state == 1u);
    BlueWakeCoopActorSnapshot stalfos_switch_proof = stalfos_animation;
    stalfos_switch_proof.actor_id = UINT64_C(0xAC71000000000044);
    stalfos_switch_proof.room = 2;
    stalfos_switch_proof.spawn_room = 2;
    stalfos_switch_proof.active = 0u;
    stalfos_switch_proof.max_health = 12;
    stalfos_switch_proof.health = 0;
    stalfos_switch_proof.parent_is_root = 1u;
    stalfos_switch_proof.parent_actor_id = 0u;
    stalfos_switch_proof.runtime_created = 0u;
    stalfos_switch_proof.runtime_spawn_ordinal = 0u;
    stalfos_switch_proof.runtime_birth_token = 0u;
    stalfos_switch_proof.spawn_angles[2] = 0xE4;
    stalfos_switch_proof.stalfos_death_switch_proof = 1u;
    stalfos_switch_proof.stalfos_death_switch_id = 0xE4u;
    stalfos_switch_proof.stalfos_death_switch_room = 2u;
    assert(bluewake_coop_actor_snapshot_valid(&stalfos_switch_proof));
    simulator_poll.actors[0] = stalfos_switch_proof;
    const size_t stalfos_proof_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(stalfos_proof_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, stalfos_proof_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].stalfos_death_switch_proof == 1u);
    assert(simulator_poll_back.actors[0].stalfos_death_switch_id == 0xE4u);
    assert(simulator_poll_back.actors[0].stalfos_death_switch_room == 2u);
    stalfos_switch_proof.health = 1;
    assert(!bluewake_coop_actor_snapshot_valid(&stalfos_switch_proof));
    simulator_poll.actors[0] = stalfos_switch_proof;
    assert(bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet),
        &simulator_poll) == 0u);
    stalfos_switch_proof.health = 0;
    simulator_poll.actors[0] = stalfos_switch_proof;
    stalfos_switch_proof.parent_is_root = 0u;
    stalfos_switch_proof.parent_actor_id = UINT64_C(0x1111);
    assert(!bluewake_coop_actor_snapshot_valid(&stalfos_switch_proof));
    stalfos_switch_proof.parent_is_root = 1u;
    stalfos_switch_proof.parent_actor_id = 0u;
    stalfos_switch_proof.stalfos_death_switch_id = 0xE5u;
    assert(!bluewake_coop_actor_snapshot_valid(&stalfos_switch_proof));
    stalfos_switch_proof.stalfos_death_switch_id = 0xFFu;
    stalfos_switch_proof.spawn_angles[2] = 0xFF;
    assert(!bluewake_coop_actor_snapshot_valid(&stalfos_switch_proof));
    simulator_poll.actors[1] = stalfos_animation;
    stalfos_animation.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION;
    stalfos_animation.animation_frame_bits = 0u;
    memset(stalfos_animation.pig_target_position_bits, 0,
           sizeof(stalfos_animation.pig_target_position_bits));
    assert(bluewake_coop_actor_snapshot_valid(&stalfos_animation));
    simulator_poll.actors[0] = stalfos_animation;
    const size_t stalfos_action_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(stalfos_action_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, stalfos_action_poll_size,
        &simulator_poll_back));
    assert(simulator_poll_back.actors[0].armos_action == 0x1Du);
    assert(simulator_poll_back.actors[0].armos_mode == 0x65u);
    assert(simulator_poll_back.actors[0].armos_state == 1u);
    stalfos_animation = simulator_poll.actors[1];
    stalfos_animation.state_flags &=
        (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    stalfos_animation.animation_frame_bits = 0u;
    assert(!bluewake_coop_actor_snapshot_valid(&stalfos_animation));
    stalfos_animation.state_flags |=
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    stalfos_animation.animation_frame_bits = 0x41A00000u;
    stalfos_animation.armos_action = 0x22u;
    assert(!bluewake_coop_actor_snapshot_valid(&stalfos_animation));
    stalfos_animation.armos_action = 0x1Du;
    stalfos_animation.armos_mode = 0x66u;
    assert(!bluewake_coop_actor_snapshot_valid(&stalfos_animation));
    stalfos_animation.armos_mode = 0x65u;
    stalfos_animation.armos_state = 2u;
    assert(!bluewake_coop_actor_snapshot_valid(&stalfos_animation));
    stalfos_animation.armos_state = 1u;
    stalfos_animation.pig_target_position_bits[0] =
        (stalfos_animation.pig_target_position_bits[0] & ~0xFFu) | 0x03u;
    assert(!bluewake_coop_actor_snapshot_valid(&stalfos_animation));
    enemy_hp.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    enemy_hp.max_health = 3;
    enemy_hp.health = 2;
    enemy_hp.health = 4;
    assert(!bluewake_coop_actor_snapshot_valid(&enemy_hp));
    enemy_hp.health = -1;
    assert(!bluewake_coop_actor_snapshot_valid(&enemy_hp));
    simulator_poll.sequence += 1u;
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = enemy_hp;
    size_t invalid_hp_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(invalid_hp_poll_size != 0u);
    memset(&simulator_poll_back, 0, sizeof(simulator_poll_back));
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        invalid_hp_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].health == -1);
    assert(simulator_poll_back.actors[0].position_bits[0] ==
           enemy_hp.position_bits[0]);
    enemy_hp.health = 0;
    enemy_hp.max_health = 0;
    assert(bluewake_coop_actor_snapshot_valid(&enemy_hp));
    enemy_hp.health = 1;
    assert(!bluewake_coop_actor_snapshot_valid(&enemy_hp));
    enemy_hp.active = 0u;
    assert(bluewake_coop_actor_snapshot_valid(&enemy_hp));
    BlueWakeCoopActorSnapshot swheavy = {0};
    swheavy.actor_id = UINT64_C(0x1020304050607080);
    swheavy.revision = 1u;
    swheavy.profile_name = BLUEWAKE_COOP_SWHEAVY_PROFILE;
    swheavy.parameters = 0x02003C00u; // type 2, memory switch 0x3C
    memcpy(swheavy.stage_name, "M_NewD2", 7u);
    swheavy.room = 6;
    swheavy.active = 1u;
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        swheavy.position_bits[axis] = 0x3F800000u;
        swheavy.spawn_position_bits[axis] = 0x3F800000u;
        swheavy.scale_bits[axis] = 0x3F800000u;
    }
    swheavy.parent_is_root = 1u;
    swheavy.state_flags = BLUEWAKE_COOP_ACTOR_STATE_SWHEAVY_SPRING;
    swheavy.swheavy_m328_bits = 0x3F800000u;
    swheavy.swheavy_top_pos_bits[0] = 0x41200000u;
    swheavy.swheavy_top_pos_bits[1] = 0x41A00000u;
    swheavy.swheavy_top_pos_bits[2] = 0xC1200000u;
    swheavy.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    assert(bluewake_coop_actor_snapshot_valid(&swheavy));
    BlueWakeCoopWorldEvent swheavy_authorization = {0};
    swheavy_authorization.event_id = 1u;
    swheavy_authorization.entity_id = swheavy.actor_id;
    swheavy_authorization.kind = BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE;
    memcpy(swheavy_authorization.stage_name, "M_NewD2", 7u);
    swheavy_authorization.room = 6;
    swheavy_authorization.value = 1u;
    swheavy_authorization.source_parameters = swheavy.parameters;
    assert(bluewake_coop_world_swheavy_toggle_actor_matches(
        &swheavy_authorization, &swheavy));
    BlueWakeCoopActorSnapshot invalid_swheavy_actor = swheavy;
    invalid_swheavy_actor.profile_name = BLUEWAKE_COOP_MOVEBOX_PROFILE;
    assert(!bluewake_coop_world_swheavy_toggle_actor_matches(
        &swheavy_authorization, &invalid_swheavy_actor));
    invalid_swheavy_actor = swheavy;
    invalid_swheavy_actor.parameters ^= 0x100u;
    assert(!bluewake_coop_world_swheavy_toggle_actor_matches(
        &swheavy_authorization, &invalid_swheavy_actor));
    invalid_swheavy_actor = swheavy;
    invalid_swheavy_actor.active = 0u;
    assert(!bluewake_coop_world_swheavy_toggle_actor_matches(
        &swheavy_authorization, &invalid_swheavy_actor));
    invalid_swheavy_actor = swheavy;
    invalid_swheavy_actor.runtime_created = 1u;
    assert(!bluewake_coop_world_swheavy_toggle_actor_matches(
        &swheavy_authorization, &invalid_swheavy_actor));
    BlueWakeCoopWorldEvent invalid_swheavy_event = swheavy_authorization;
    invalid_swheavy_event.value = 2u;
    assert(!bluewake_coop_world_swheavy_toggle_actor_matches(
        &invalid_swheavy_event, &swheavy));
    invalid_swheavy_event = swheavy_authorization;
    invalid_swheavy_event.source_parameters ^= 0x100u;
    assert(!bluewake_coop_world_swheavy_toggle_actor_matches(
        &invalid_swheavy_event, &swheavy));
    puts("SWHEAVY toggle authorization requires the exact active placed type-2 actor and allowlisted stage switch");
    BlueWakeCoopPlayerActorPoll swheavy_poll = {0};
    swheavy_poll.sequence = 1u;
    swheavy_poll.actor_count = 1u;
    swheavy_poll.actors[0] = swheavy;
    uint8_t swheavy_packet[BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE];
    const size_t swheavy_size = bluewake_coop_encode_player_actor_poll(
        swheavy_packet, sizeof(swheavy_packet), &swheavy_poll);
    assert(swheavy_size != 0u);
    BlueWakeCoopPlayerActorPoll swheavy_poll_back = {0};
    assert(bluewake_coop_decode_player_actor_poll(
        swheavy_packet, swheavy_size, &swheavy_poll_back));
    assert(swheavy_poll_back.actor_count == 1u);
    assert(memcmp(&swheavy_poll_back.actors[0], &swheavy,
                  sizeof(swheavy)) == 0);
    BlueWakeCoopActorSnapshot invalid_swheavy = swheavy;
    invalid_swheavy.swheavy_top_pos_bits[1] = 0x7F800000u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_swheavy));
    invalid_swheavy = swheavy;
    invalid_swheavy.parent_is_root = 0u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_swheavy));
    BlueWakeCoopActorSnapshot invalid_owner = actor;
    invalid_owner.owner_slot = BLUEWAKE_COOP_PLAYERS;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_owner));
    invalid_owner = actor;
    invalid_owner.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR;
    assert(bluewake_coop_actor_snapshot_valid(&invalid_owner));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = actor;
    const size_t simulator_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(simulator_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        simulator_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actor_count == 1u);
    assert(memcmp(&simulator_poll_back.actors[0], &actor, sizeof(actor)) == 0);
    assert(simulator_poll_back.actors[0].owner_slot ==
           BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED);
    assert(simulator_poll_back.actors[0].ownership_epoch == 0xFEDCBA98u);
    actor.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR;
    simulator_poll.actors[0] = actor;
    const size_t simulator_owned_poll_size =
        bluewake_coop_encode_simulator_poll(simulator_poll_packet,
            sizeof(simulator_poll_packet), &simulator_poll);
    assert(simulator_owned_poll_size == simulator_poll_size);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        simulator_owned_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].owner_slot ==
           BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR);
    simulator_poll_packet[18u + 136u] = 0xFDu;
    assert(!bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        simulator_owned_poll_size, &simulator_poll_back));
    actor.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    BlueWakeCoopPlayerActorPoll player_actor_poll = {0};
    player_actor_poll.sequence = UINT64_C(0x0102030405060708);
    player_actor_poll.actor_count = 1u;
    player_actor_poll.actors[0] = actor;
    uint8_t player_actor_poll_packet[
        BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE];
    BlueWakeCoopPlayerActorPoll player_actor_poll_back = {0};
    const size_t player_actor_poll_size =
        bluewake_coop_encode_player_actor_poll(player_actor_poll_packet,
            sizeof(player_actor_poll_packet), &player_actor_poll);
    assert(player_actor_poll_size ==
        BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE +
            BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(player_actor_poll_packet[5] == 10u);
    assert(bluewake_coop_decode_player_actor_poll(player_actor_poll_packet,
        player_actor_poll_size, &player_actor_poll_back));
    assert(player_actor_poll_back.sequence == player_actor_poll.sequence &&
           player_actor_poll_back.actor_count == 1u &&
           memcmp(&player_actor_poll_back.actors[0], &actor,
                  sizeof(actor)) == 0);
    assert(bluewake_coop_encode_player_actor_poll(player_actor_poll_packet,
        player_actor_poll_size - 1u, &player_actor_poll) == 0u);
    assert(!bluewake_coop_decode_player_actor_poll(player_actor_poll_packet,
        player_actor_poll_size - 1u, &player_actor_poll_back));
    player_actor_poll.actors[1] = actor;
    player_actor_poll.actor_count = 2u;
    assert(bluewake_coop_encode_player_actor_poll(player_actor_poll_packet,
        sizeof(player_actor_poll_packet), &player_actor_poll) == 0u);
    player_actor_poll.actors[1].actor_id++;
    assert(bluewake_coop_encode_player_actor_poll(player_actor_poll_packet,
        sizeof(player_actor_poll_packet), &player_actor_poll) ==
        BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE +
            (2u * BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE));
    memcpy(player_actor_poll_packet +
               BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE +
                   BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE,
           player_actor_poll_packet + BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE,
           sizeof(actor.actor_id));
    assert(!bluewake_coop_decode_player_actor_poll(player_actor_poll_packet,
        BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE +
            (2u * BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE),
        &player_actor_poll_back));
    player_actor_poll.actors[1].actor_id++;
    assert(bluewake_coop_encode_player_actor_poll(player_actor_poll_packet,
        sizeof(player_actor_poll_packet), &player_actor_poll) != 0u);
    player_actor_poll_packet[5] = 0xFFu;
    assert(!bluewake_coop_decode_player_actor_poll(player_actor_poll_packet,
        BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE +
            (2u * BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE),
        &player_actor_poll_back));
    player_actor_poll_packet[5] = 10u;
    player_actor_poll.actor_count =
        BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS + 1u;
    assert(bluewake_coop_encode_player_actor_poll(player_actor_poll_packet,
        sizeof(player_actor_poll_packet), &player_actor_poll) == 0u);

    // Exercise the bounded maximum with deliberately unordered IDs. Encoding
    // and decoding must retain actor order; duplicate detection must reject at
    // the tail without quadratic rescanning.
    player_actor_poll.actor_count =
        BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS;
    for (uint16_t i = 0u; i < player_actor_poll.actor_count; ++i) {
        player_actor_poll.actors[i] = actor;
        player_actor_poll.actors[i].actor_id =
            UINT64_C(0x100000000) +
            (uint64_t)(player_actor_poll.actor_count - i);
    }
    const size_t max_player_poll_size = bluewake_coop_encode_player_actor_poll(
        player_actor_poll_packet, sizeof(player_actor_poll_packet),
        &player_actor_poll);
    assert(max_player_poll_size != 0u);
    assert(bluewake_coop_decode_player_actor_poll(player_actor_poll_packet,
        max_player_poll_size, &player_actor_poll_back));
    for (uint16_t i = 0u; i < player_actor_poll.actor_count; ++i)
        assert(player_actor_poll_back.actors[i].actor_id ==
               player_actor_poll.actors[i].actor_id);
    const uint64_t max_poll_last_id =
        player_actor_poll.actors[player_actor_poll.actor_count - 1u].actor_id;
    player_actor_poll.actors[player_actor_poll.actor_count - 1u].actor_id =
        player_actor_poll.actors[0].actor_id;
    assert(bluewake_coop_encode_player_actor_poll(player_actor_poll_packet,
        sizeof(player_actor_poll_packet), &player_actor_poll) == 0u);
    player_actor_poll.actors[player_actor_poll.actor_count - 1u].actor_id =
        max_poll_last_id;
    const size_t max_unique_poll_size = bluewake_coop_encode_player_actor_poll(
        player_actor_poll_packet, sizeof(player_actor_poll_packet),
        &player_actor_poll);
    set_wire_u64(player_actor_poll_packet,
        BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE +
            (size_t)(player_actor_poll.actor_count - 1u) *
                BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE,
        player_actor_poll.actors[0].actor_id);
    assert(!bluewake_coop_decode_player_actor_poll(player_actor_poll_packet,
        max_unique_poll_size, &player_actor_poll_back));
    // Door lock state occupies the final profile-dependent snapshot byte,
    // without growing the actor record or packet.
    BlueWakeCoopActorSnapshot door = actor;
    door.profile_name = BLUEWAKE_COOP_DOOR10_PROFILE;
    door.parameters = (1u << 8u) | 7u;
    door.state_flags = 0u;
    door.animation_frame_bits = 0u;
    door.door_lock_state = BLUEWAKE_COOP_DOOR_LOCK_LOCKED;
    assert(bluewake_coop_door_type_is_keyed(
        door.profile_name, door.parameters));
    uint8_t door_spend_count = UINT8_MAX;
    assert(bluewake_coop_door_key_spend_count(
        door.profile_name, door.parameters, &door_spend_count));
    assert(door_spend_count == 0u);
    assert(bluewake_coop_actor_snapshot_valid(&door));
    simulator_poll.actors[0] = door;
    const size_t door_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(door_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(simulator_poll_packet[18u + 127u] ==
           BLUEWAKE_COOP_DOOR_LOCK_LOCKED);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        door_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].door_lock_state ==
           BLUEWAKE_COOP_DOOR_LOCK_LOCKED);
    assert(memcmp(&simulator_poll_back.actors[0], &door, sizeof(door)) == 0);
    door.profile_name = BLUEWAKE_COOP_DOOR12_PROFILE;
    door.parameters = (3u << 8u) | 9u;
    door.door_lock_state = BLUEWAKE_COOP_DOOR_LOCK_UNLOCKED;
    assert(bluewake_coop_door_type_is_keyed(
        door.profile_name, door.parameters));
    assert(bluewake_coop_door_key_spend_count(
        door.profile_name, door.parameters, &door_spend_count));
    assert(door_spend_count == 1u);
    assert(bluewake_coop_actor_snapshot_valid(&door));
    door.profile_name = BLUEWAKE_COOP_KDDOOR_PROFILE;
    door.parameters = (2u << 8u) | 9u;
    door.door_lock_state = BLUEWAKE_COOP_DOOR_LOCK_LOCKED;
    assert(bluewake_coop_door_profile_supported(door.profile_name));
    assert(bluewake_coop_door_type_is_keyed(
        door.profile_name, door.parameters));
    assert(bluewake_coop_door_key_spend_count(
        door.profile_name, door.parameters, &door_spend_count));
    assert(door_spend_count == 1u);
    assert(bluewake_coop_actor_snapshot_valid(&door));
    simulator_poll.actors[0] = door;
    const size_t kddoor_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(kddoor_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        kddoor_poll_size, &simulator_poll_back));
    assert(memcmp(&simulator_poll_back.actors[0], &door, sizeof(door)) == 0);
    door.parameters = (1u << 8u) | 9u;
    assert(!bluewake_coop_door_type_is_keyed(
        door.profile_name, door.parameters));
    assert(!bluewake_coop_actor_snapshot_valid(&door));
    door.profile_name = BLUEWAKE_COOP_DOOR12_PROFILE;
    door.parameters = (2u << 8u) | 9u;
    assert(!bluewake_coop_door_type_is_keyed(
        door.profile_name, door.parameters));
    assert(!bluewake_coop_actor_snapshot_valid(&door));
    door.profile_name = BLUEWAKE_COOP_DOOR10_PROFILE;
    door.parameters = (2u << 8u) | 9u;
    door.door_lock_state = BLUEWAKE_COOP_DOOR_LOCK_UNKNOWN;
    assert(bluewake_coop_actor_snapshot_valid(&door));
    door.door_lock_state = BLUEWAKE_COOP_DOOR_LOCK_LOCKED;
    assert(!bluewake_coop_actor_snapshot_valid(&door));
    door.parameters = (4u << 8u) | 9u;
    door.door_lock_state = 3u;
    assert(!bluewake_coop_actor_snapshot_valid(&door));
    door = actor;
    door.door_lock_state = BLUEWAKE_COOP_DOOR_LOCK_LOCKED;
    assert(!bluewake_coop_actor_snapshot_valid(&door));
    simulator_poll.actors[0] = actor;
    // The animation scalar is explicitly supported for known actor layouts,
    // but not arbitrary actors with unknown layouts.
    BlueWakeCoopActorSnapshot keese = actor;
    keese.profile_name = BLUEWAKE_COOP_KEESE_PROFILE;
    keese.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    keese.animation_frame_bits = 0x41A00000u;
    assert(bluewake_coop_actor_snapshot_valid(&keese));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = keese;
    const size_t keese_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(keese_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        keese_poll_size, &simulator_poll_back));
    assert(memcmp(&simulator_poll_back.actors[0], &keese, sizeof(keese)) == 0);
    keese.animation_frame_bits = 0x7FC00000u;
    assert(!bluewake_coop_actor_snapshot_valid(&keese));
    BlueWakeCoopActorSnapshot pig = actor;
    pig.profile_name = BLUEWAKE_COOP_PIG_PROFILE;
    pig.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    pig.animation_frame_bits = 0x41A00000u;
    assert(bluewake_coop_actor_snapshot_valid(&pig));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = pig;
    const size_t pig_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(pig_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        pig_poll_size, &simulator_poll_back));
    assert(memcmp(&simulator_poll_back.actors[0], &pig, sizeof(pig)) == 0);
    pig.animation_frame_bits = 0x7FC00000u;
    assert(!bluewake_coop_actor_snapshot_valid(&pig));
    pig.animation_frame_bits = 0x41A00000u;
    pig.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION;
    pig.pig_mode = 4;
    pig.pig_target_yaw = -1234;
    pig.pig_wander_timer = 73;
    assert(bluewake_coop_actor_snapshot_valid(&pig));
    simulator_poll.actors[0] = pig;
    const size_t pig_behavior_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        pig_behavior_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].pig_mode == 4 &&
           simulator_poll_back.actors[0].pig_target_yaw == -1234 &&
           simulator_poll_back.actors[0].pig_wander_timer == 73 &&
           memcmp(&simulator_poll_back.actors[0], &pig, sizeof(pig)) == 0);
    pig.pig_mode = 10;
    assert(!bluewake_coop_actor_snapshot_valid(&pig));
    pig.pig_mode = 4;
    pig.pig_wander_timer = 0;
    pig.state_flags &= (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION;
    assert(!bluewake_coop_actor_snapshot_valid(&pig));
    pig.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION;
    pig.pig_behavior = 2u;
    pig.pig_mode = 0x16;
    pig.pig_target_yaw = 0;
    pig.pig_wander_timer = 0;
    pig.pig_swim_phase = -1234;
    pig.pig_swim_timer = 18;
    pig.pig_swim_surface_state = 1u;
    pig.pig_swim_animation_clip = 0x0123u;
    pig.pig_swim_animation_loop_mode = 2u;
    pig.pig_swim_animation_speed_q4_4 = 16;
    pig.pig_swim_animation_morph_frames = 5u;
    pig.pig_swim_animation_aux_clip = -1;
    pig.pig_swim_animation_valid = 1u;
    assert(bluewake_coop_actor_snapshot_valid(&pig));
    simulator_poll.actors[0] = pig;
    const size_t pig_swim_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        pig_swim_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].pig_behavior == 2u &&
           simulator_poll_back.actors[0].pig_mode == 0x16 &&
           simulator_poll_back.actors[0].pig_swim_phase == -1234 &&
           simulator_poll_back.actors[0].pig_swim_timer == 18 &&
           simulator_poll_back.actors[0].pig_swim_surface_state == 1u &&
           simulator_poll_back.actors[0].pig_swim_animation_clip == 0x0123u &&
           simulator_poll_back.actors[0].pig_swim_animation_loop_mode == 2u &&
           simulator_poll_back.actors[0].pig_swim_animation_speed_q4_4 == 16 &&
           simulator_poll_back.actors[0].pig_swim_animation_morph_frames == 5u &&
           simulator_poll_back.actors[0].pig_swim_animation_aux_clip == -1 &&
           simulator_poll_back.actors[0].pig_swim_animation_valid == 1u &&
           memcmp(&simulator_poll_back.actors[0], &pig, sizeof(pig)) == 0);
    pig.pig_mode = 0x13;
    assert(!bluewake_coop_actor_snapshot_valid(&pig));
    pig.pig_mode = 0x16;
    pig.pig_swim_timer = 31;
    assert(!bluewake_coop_actor_snapshot_valid(&pig));
    pig.pig_swim_timer = 18;
    pig.pig_swim_surface_state = 2u;
    assert(!bluewake_coop_actor_snapshot_valid(&pig));
    pig.pig_swim_surface_state = 1u;
    pig.pig_swim_animation_clip = (uint16_t)(INT16_MAX + 1u);
    assert(!bluewake_coop_actor_snapshot_valid(&pig));
    pig.pig_swim_animation_clip = 0x0123u;
    pig.pig_behavior = 1u;
    pig.pig_mode = 0x0Au;
    pig.pig_carrier_player = 2u;
    pig.pig_target_yaw = 0;
    pig.pig_wander_timer = 0;
    pig.pig_swim_phase = 0;
    pig.pig_swim_timer = 0;
    pig.pig_swim_surface_state = 0u;
    pig.pig_target_valid = 1u;
    pig.pig_target_position_bits[0] = 0x3F800000u;
    pig.pig_target_position_bits[1] = 0x40000000u;
    pig.pig_target_position_bits[2] = 0x40400000u;
    pig.pig_carrier_sample_id = 987654u;
    pig.pig_carrier_position_bits[0] = 0x41200000u;
    pig.pig_carrier_position_bits[1] = 0x40A00000u;
    pig.pig_carrier_position_bits[2] = 0x41A00000u;
    pig.pig_carrier_shape_yaw = -1200;
    assert(bluewake_coop_actor_snapshot_valid(&pig));
    pig.pig_carrier_sample_id = 0u;
    assert(!bluewake_coop_actor_snapshot_valid(&pig));
    pig.pig_carrier_sample_id = 987654u;
    static BlueWakeCoopPlayerActorPoll pig_carry_poll;
    static BlueWakeCoopPlayerActorPoll pig_carry_poll_back;
    memset(&pig_carry_poll, 0, sizeof(pig_carry_poll));
    memset(&pig_carry_poll_back, 0, sizeof(pig_carry_poll_back));
    pig_carry_poll.sequence = 77u;
    pig_carry_poll.actor_count = 1u;
    pig_carry_poll.actors[0] = pig;
    const size_t pig_carry_poll_size = bluewake_coop_encode_player_actor_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &pig_carry_poll);
    assert(pig_carry_poll_size != 0u);
    assert(bluewake_coop_decode_player_actor_poll(simulator_poll_packet,
        pig_carry_poll_size, &pig_carry_poll_back));
    assert(pig_carry_poll_back.actors[0].pig_carrier_sample_id ==
               pig.pig_carrier_sample_id &&
           memcmp(pig_carry_poll_back.actors[0].pig_carrier_position_bits,
                  pig.pig_carrier_position_bits,
                  sizeof(pig.pig_carrier_position_bits)) == 0 &&
           pig_carry_poll_back.actors[0].pig_carrier_shape_yaw ==
               pig.pig_carrier_shape_yaw);
    const size_t pig_carry_target_size =
        bluewake_coop_encode_kamome_target_sidecar(
            simulator_poll_packet, sizeof(simulator_poll_packet),
            pig_carry_poll.sequence, &pig, 1u);
    assert(pig_carry_target_size == BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE +
        BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE);
    assert(bluewake_coop_decode_kamome_target_sidecar(
        simulator_poll_packet, pig_carry_target_size, pig_carry_poll.sequence,
        1u, pig_carry_poll_back.actors, 1u));
    assert(pig_carry_poll_back.actors[0].pig_behavior == 1u &&
           pig_carry_poll_back.actors[0].pig_mode == 0x0Au &&
           pig_carry_poll_back.actors[0].pig_carrier_player == 2u &&
           memcmp(&pig_carry_poll_back.actors[0], &pig, sizeof(pig)) == 0);
    BlueWakeCoopActorSnapshot combat_pig = pig;
    combat_pig.pig_behavior = 3u;
    combat_pig.pig_mode = 0x21;
    combat_pig.pig_carrier_player = 0u;
    combat_pig.pig_combat_flash_phase = (int16_t)0xD234u;
    combat_pig.pig_combat_flash_blend_q8_8 = 192u;
    combat_pig.pig_swim_animation_clip = 0x016u;
    combat_pig.pig_swim_animation_loop_mode = 1u;
    combat_pig.pig_swim_animation_speed_q4_4 = 32;
    combat_pig.pig_swim_animation_morph_frames = 5u;
    combat_pig.pig_swim_animation_aux_clip = 0x0028;
    combat_pig.pig_swim_animation_valid = 1u;
    combat_pig.pig_target_valid = 0u;
    memset(combat_pig.pig_target_position_bits, 0,
           sizeof(combat_pig.pig_target_position_bits));
    combat_pig.pig_carrier_sample_id = 0u;
    memset(combat_pig.pig_carrier_position_bits, 0,
           sizeof(combat_pig.pig_carrier_position_bits));
    combat_pig.pig_carrier_shape_yaw = 0;
    assert(bluewake_coop_actor_snapshot_valid(&combat_pig));
    simulator_poll.actors[0] = combat_pig;
    const size_t pig_combat_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        pig_combat_poll_size, &simulator_poll_back));
    assert(memcmp(&simulator_poll_back.actors[0], &combat_pig,
                  sizeof(combat_pig)) == 0);
    combat_pig.pig_combat_flash_blend_q8_8 = 257u;
    assert(!bluewake_coop_actor_snapshot_valid(&combat_pig));
    combat_pig.pig_combat_flash_blend_q8_8 = 192u;
    combat_pig.pig_mode = 0x25;
    assert(!bluewake_coop_actor_snapshot_valid(&combat_pig));
    BlueWakeCoopActorSnapshot disconnected_carrier_pig = pig;
    assert(bluewake_coop_actor_snapshot_release_disconnected_pig_carrier(
        &disconnected_carrier_pig, (uint8_t)(1u << 1)));
    assert(disconnected_carrier_pig.pig_behavior == 1u &&
           disconnected_carrier_pig.pig_carrier_player == 2u);
    disconnected_carrier_pig = pig;
    assert(bluewake_coop_actor_snapshot_release_disconnected_pig_carrier(
        &disconnected_carrier_pig, 0u));
    assert(disconnected_carrier_pig.pig_behavior == 0u &&
           disconnected_carrier_pig.pig_mode == 0 &&
           disconnected_carrier_pig.pig_carrier_player == 0u &&
           (disconnected_carrier_pig.state_flags &
            BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u &&
           bluewake_coop_actor_snapshot_valid(&disconnected_carrier_pig));
    pig.pig_carrier_player = 0u;
    assert(!bluewake_coop_actor_snapshot_valid(&pig));
    BlueWakeCoopActorSnapshot bokoblin = actor;
    bokoblin.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    bokoblin.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    bokoblin.animation_frame_bits = 0x41A00000u;
    assert(bluewake_coop_actor_snapshot_valid(&bokoblin));
    bokoblin.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION;
    bokoblin.bokoblin_mode = -1;
    bokoblin.bokoblin_action = 19;
    bokoblin.bokoblin_invincible_timer = 73;
    bokoblin.state_flags |=
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ANIMATION;
    bokoblin.bokoblin_animation_clip = 42u;
    bokoblin.bokoblin_animation_loop_mode = 4u;
    bokoblin.bokoblin_animation_speed_q4_4 = 16;
    bokoblin.bokoblin_animation_morph_frames = 10u;
    assert(bluewake_coop_actor_snapshot_valid(&bokoblin));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = bokoblin;
    const size_t bokoblin_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bokoblin_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        bokoblin_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].bokoblin_mode == -1);
    assert(simulator_poll_back.actors[0].bokoblin_action == 19);
    assert(simulator_poll_back.actors[0].bokoblin_invincible_timer == 73);
    assert(simulator_poll_back.actors[0].bokoblin_animation_clip == 42u);
    assert(simulator_poll_back.actors[0].bokoblin_animation_loop_mode == 4u);
    assert(simulator_poll_back.actors[0].bokoblin_animation_speed_q4_4 == 16);
    assert(simulator_poll_back.actors[0].bokoblin_animation_morph_frames == 10u);
    BlueWakeCoopActorSnapshot invalid_bokoblin_animation = bokoblin;
    invalid_bokoblin_animation.bokoblin_animation_loop_mode = 5u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_bokoblin_animation));
    invalid_bokoblin_animation = bokoblin;
    invalid_bokoblin_animation.bokoblin_animation_speed_q4_4 = 65;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_bokoblin_animation));
    invalid_bokoblin_animation = bokoblin;
    invalid_bokoblin_animation.bokoblin_animation_morph_frames = 33u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_bokoblin_animation));
    invalid_bokoblin_animation = bokoblin;
    invalid_bokoblin_animation.state_flags &= (uint8_t)~
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_bokoblin_animation));
    bokoblin.health = 0;
    bokoblin.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH;
    bokoblin.bokoblin_death_reaction_state = 1u;
    bokoblin.bokoblin_death_yaw = -1200;
    bokoblin.bokoblin_death_joint_angle = 0x4000;
    bokoblin.bokoblin_death_knockback_bits = 0xC1000000u;
    bokoblin.bokoblin_death_joint_phase = 1u;
    bokoblin.bokoblin_death_joint_random[0] = 1200;
    bokoblin.bokoblin_death_joint_random[1] = 2200;
    bokoblin.bokoblin_death_joint_random[2] = -3200;
    bokoblin.bokoblin_death_joint_random[3] = -4200;
    assert(bluewake_coop_actor_snapshot_valid(&bokoblin));
    simulator_poll.actors[0] = bokoblin;
    const size_t bokoblin_death_poll_size =
        bluewake_coop_encode_simulator_poll(
            simulator_poll_packet, sizeof(simulator_poll_packet),
            &simulator_poll);
    assert(bokoblin_death_poll_size != 0u);
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, bokoblin_death_poll_size,
        &simulator_poll_back));
    assert(simulator_poll_back.actors[0].health == 0);
    assert(simulator_poll_back.actors[0].bokoblin_death_reaction_state == 1u);
    assert(simulator_poll_back.actors[0].bokoblin_death_yaw == -1200);
    assert(simulator_poll_back.actors[0].bokoblin_death_joint_angle == 0x4000);
    assert(simulator_poll_back.actors[0].bokoblin_death_knockback_bits ==
           0xC1000000u);
    assert(simulator_poll_back.actors[0].bokoblin_death_joint_phase == 1u);
    assert(simulator_poll_back.actors[0].bokoblin_death_joint_random[3] ==
           -4200);
    bokoblin.health = 1;
    assert(!bluewake_coop_actor_snapshot_valid(&bokoblin));
    bokoblin.health = 0;
    bokoblin.state_flags &= (uint8_t)~
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH;
    bokoblin.bokoblin_death_reaction_state = 0u;
    bokoblin.bokoblin_death_yaw = 0;
    bokoblin.bokoblin_death_joint_angle = 0;
    bokoblin.bokoblin_death_knockback_bits = 0u;
    bokoblin.bokoblin_death_joint_phase = 0u;
    memset(bokoblin.bokoblin_death_joint_random, 0,
           sizeof(bokoblin.bokoblin_death_joint_random));
    bokoblin.bokoblin_invincible_timer = -73;
    assert(!bluewake_coop_actor_snapshot_valid(&bokoblin));
    bokoblin.bokoblin_invincible_timer = 73;
    BlueWakeCoopActorSnapshot invalid_bokoblin = bokoblin;
    invalid_bokoblin.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_bokoblin));
    BlueWakeCoopActorSnapshot chuchu = actor;
    chuchu.profile_name = BLUEWAKE_COOP_CHUCHU_PROFILE;
    chuchu.max_health = 5;
    chuchu.health = 4;
    chuchu.animation_frame_bits = 0x41C80000u;
    chuchu.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
        BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION;
    chuchu.chuchu_current_action = 4u;
    chuchu.chuchu_state = 0x32u;
    assert(bluewake_coop_actor_snapshot_valid(&chuchu));
    simulator_poll.actors[0] = chuchu;
    const size_t chuchu_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(chuchu_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(simulator_poll_packet[18u + 111u] == 0u &&
           simulator_poll_packet[18u + 112u] == 4u &&
           simulator_poll_packet[18u + 113u] == 0u &&
           simulator_poll_packet[18u + 114u] == 0x32u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        chuchu_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].chuchu_current_action == 4u);
    assert(simulator_poll_back.actors[0].chuchu_state == 0x32u);
    assert(simulator_poll_back.actors[0].animation_frame_bits ==
           0x41C80000u);
    assert(simulator_poll_back.actors[0].bokoblin_mode == 0);
    chuchu.chuchu_state = 0x35u;
    chuchu.chuchu_death_animation_frame_bits = 0x42100000u;
    chuchu.chuchu_death_animation_frame_valid = 1u;
    assert(bluewake_coop_actor_snapshot_valid(&chuchu));
    simulator_poll.actors[0] = chuchu;
    const size_t chuchu_death_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(chuchu_death_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(simulator_poll_packet[18u + 128u] == 0x42u &&
           simulator_poll_packet[18u + 129u] == 0x10u &&
           simulator_poll_packet[18u + 130u] == 0u &&
           simulator_poll_packet[18u + 131u] == 0u &&
           simulator_poll_packet[18u + 132u] == 1u);
    assert(bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, chuchu_death_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].chuchu_death_animation_frame_bits ==
           0x42100000u);
    assert(simulator_poll_back.actors[0].chuchu_death_animation_frame_valid ==
           1u);
    simulator_poll_packet[18u + 132u] = 2u;
    assert(!bluewake_coop_decode_simulator_poll(
        simulator_poll_packet, chuchu_death_size, &simulator_poll_back));
    BlueWakeCoopActorSnapshot bad_chuchu_death = chuchu;
    bad_chuchu_death.chuchu_state = 0x34u;
    assert(!bluewake_coop_actor_snapshot_valid(&bad_chuchu_death));
    bad_chuchu_death = chuchu;
    bad_chuchu_death.chuchu_death_animation_frame_bits = 0x7FC00000u;
    assert(!bluewake_coop_actor_snapshot_valid(&bad_chuchu_death));
    bad_chuchu_death = chuchu;
    bad_chuchu_death.chuchu_death_animation_frame_valid = 2u;
    assert(!bluewake_coop_actor_snapshot_valid(&bad_chuchu_death));
    BlueWakeCoopActorSnapshot armos = actor;
    armos.profile_name = BLUEWAKE_COOP_ARMOS_PROFILE;
    armos.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
        BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION |
        BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION;
    armos.animation_frame_bits = 0x41D00000u;
    armos.armos_action = 3u;
    armos.armos_mode = 7u;
    armos.armos_state = 1u;
    armos.armos_animation_clip = BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU;
    armos.armos_animation_loop_mode = 2u;
    armos.armos_animation_speed_q4_4 = 16;
    armos.armos_animation_morph_frames = 8u;
    assert(bluewake_coop_actor_snapshot_valid(&armos));
    simulator_poll.actors[0] = armos;
    const size_t armos_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(armos_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(simulator_poll_packet[18u + 111u] == 3u &&
           simulator_poll_packet[18u + 112u] == 7u &&
           simulator_poll_packet[18u + 113u] == 1u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        armos_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].armos_action == 3u);
    assert(simulator_poll_back.actors[0].armos_mode == 7u);
    assert(simulator_poll_back.actors[0].armos_state == 1u);
    assert(simulator_poll_back.actors[0].armos_animation_clip ==
           BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU);
    assert(simulator_poll_back.actors[0].armos_animation_loop_mode == 2u);
    assert(simulator_poll_back.actors[0].armos_animation_speed_q4_4 == 16);
    assert(simulator_poll_back.actors[0].armos_animation_morph_frames == 8u);
    assert(simulator_poll_back.actors[0].animation_frame_bits == 0x41D00000u);
    BlueWakeCoopActorSnapshot armos_action_only = armos;
    armos_action_only.state_flags &=
        (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION;
    armos_action_only.armos_animation_clip = 0u;
    armos_action_only.armos_animation_loop_mode = 0u;
    armos_action_only.armos_animation_speed_q4_4 = 0;
    armos_action_only.armos_animation_morph_frames = 0u;
    assert(bluewake_coop_actor_snapshot_valid(&armos_action_only));
    simulator_poll.actors[0] = armos_action_only;
    const size_t armos_action_only_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        armos_action_only_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].armos_action == 3u);
    assert(simulator_poll_back.actors[0].armos_animation_clip == 0u);
    BlueWakeCoopActorSnapshot armos_animation_only = armos;
    armos_animation_only.state_flags &=
        (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION;
    armos_animation_only.armos_action = 0u;
    armos_animation_only.armos_mode = 0u;
    armos_animation_only.armos_state = 0u;
    assert(bluewake_coop_actor_snapshot_valid(&armos_animation_only));
    simulator_poll.actors[0] = armos_animation_only;
    const size_t armos_animation_only_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        armos_animation_only_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].armos_action == 0u);
    assert(simulator_poll_back.actors[0].armos_animation_clip ==
           BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU);
    BlueWakeCoopActorSnapshot redead = actor;
    redead.profile_name = BLUEWAKE_COOP_REDEAD_PROFILE;
    redead.state_flags = BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE;
    redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_KANOKE;
    redead.animation_frame_bits = 0u;
    assert(bluewake_coop_redead_mode_valid(redead.redead_mode));
    assert(bluewake_coop_actor_snapshot_valid(&redead));
    simulator_poll.actors[0] = redead;
    const size_t redead_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(redead_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(simulator_poll_packet[18u + 111u] ==
           BLUEWAKE_COOP_REDEAD_MODE_KANOKE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        redead_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].redead_mode == redead.redead_mode);
    assert(memcmp(&simulator_poll_back.actors[0], &redead, sizeof(redead)) == 0);
    for (uint8_t mode = 0u; mode <= 11u; ++mode) {
        const bool allowed = mode == BLUEWAKE_COOP_REDEAD_MODE_WAIT ||
            mode == BLUEWAKE_COOP_REDEAD_MODE_DAMAGE ||
            mode == BLUEWAKE_COOP_REDEAD_MODE_DEATH ||
            mode == BLUEWAKE_COOP_REDEAD_MODE_PARALYSIS ||
            mode == BLUEWAKE_COOP_REDEAD_MODE_MOVE ||
            mode == BLUEWAKE_COOP_REDEAD_MODE_CRY_WAIT ||
            mode == BLUEWAKE_COOP_REDEAD_MODE_RETURN ||
            mode == BLUEWAKE_COOP_REDEAD_MODE_SILENT_PRAY ||
            mode == BLUEWAKE_COOP_REDEAD_MODE_SW_WAIT ||
            mode == BLUEWAKE_COOP_REDEAD_MODE_KANOKE;
        assert(bluewake_coop_redead_mode_valid(mode) == allowed);
    }
    redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_CRY;
    assert(!bluewake_coop_actor_snapshot_valid(&redead));
    redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_ATTACK;
    assert(!bluewake_coop_actor_snapshot_valid(&redead));
    redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_DEATH;
    assert(!bluewake_coop_actor_snapshot_valid(&redead));
    redead.health = 0;
    assert(bluewake_coop_actor_snapshot_valid(&redead));
    simulator_poll.actors[0] = redead;
    const size_t redead_death_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(redead_death_poll_size == redead_poll_size);
    assert(simulator_poll_packet[18u + 111u] ==
           BLUEWAKE_COOP_REDEAD_MODE_DEATH);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        redead_death_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].redead_mode ==
           BLUEWAKE_COOP_REDEAD_MODE_DEATH);
    redead.health = 5;
    assert(!bluewake_coop_actor_snapshot_valid(&redead));
    redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_DAMAGE;
    assert(bluewake_coop_actor_snapshot_valid(&redead));
    simulator_poll.actors[0] = redead;
    const size_t redead_damage_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(redead_damage_poll_size == redead_poll_size);
    assert(simulator_poll_packet[18u + 111u] ==
           BLUEWAKE_COOP_REDEAD_MODE_DAMAGE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        redead_damage_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].redead_mode ==
           BLUEWAKE_COOP_REDEAD_MODE_DAMAGE);
    redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_WAIT;
    assert(bluewake_coop_actor_snapshot_valid(&redead));
    redead.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_KANOKE;
    assert(!bluewake_coop_actor_snapshot_valid(&redead));
    redead.profile_name = BLUEWAKE_COOP_REDEAD_PROFILE;
    redead.state_flags = 0u;
    assert(!bluewake_coop_actor_snapshot_valid(&redead));
    armos.armos_action = 5u;
    assert(!bluewake_coop_actor_snapshot_valid(&armos));
    armos.armos_action = 3u;
    armos.armos_mode = 43u;
    assert(!bluewake_coop_actor_snapshot_valid(&armos));
    armos.armos_mode = 7u;
    armos.armos_state = 9u;
    assert(!bluewake_coop_actor_snapshot_valid(&armos));
    armos.armos_state = 1u;
    armos.armos_animation_clip = 0x0123u;
    assert(!bluewake_coop_actor_snapshot_valid(&armos));
    assert(!bluewake_coop_armos_animation_clip_valid(5u));
    assert(!bluewake_coop_armos_animation_clip_valid(16u));
    assert(bluewake_coop_armos_action_valid(3u, 7u, 1u));
    assert(!bluewake_coop_armos_action_valid(5u, 7u, 1u));
    assert(!bluewake_coop_armos_action_valid(3u, 43u, 1u));
    assert(!bluewake_coop_armos_action_valid(3u, 7u, 9u));
    assert(bluewake_coop_armos_animation_valid(
        BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU, 0u, 16, 8u));
    assert(!bluewake_coop_armos_animation_valid(5u, 0u, 16, 8u));
    assert(!bluewake_coop_armos_animation_valid(
        BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU, 4u, 16, 8u));
    assert(!bluewake_coop_armos_animation_valid(
        BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU, 0u, 65, 8u));
    assert(!bluewake_coop_armos_animation_valid(
        BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU, 0u, 16, 33u));
    for (uint16_t clip = BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU;
         clip <= BLUEWAKE_COOP_ARMOS_ANIMATION_WAIT; ++clip)
        assert(bluewake_coop_armos_animation_clip_valid(clip));
    BlueWakeCoopActorSnapshot wizzrobe = actor;
    wizzrobe.profile_name = BLUEWAKE_COOP_WIZZROBE_PROFILE;
    wizzrobe.max_health = 6;
    wizzrobe.health = 4;
    wizzrobe.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
        BLUEWAKE_COOP_ACTOR_STATE_WIZZROBE_ANIMATION;
    wizzrobe.animation_frame_bits = 0x41A00000u;
    wizzrobe.wizzrobe_animation_clip = 7u;
    wizzrobe.wizzrobe_animation_loop_mode = 2u;
    wizzrobe.wizzrobe_animation_speed_q4_4 = 16;
    wizzrobe.wizzrobe_animation_morph_frames = 8u;
    assert(bluewake_coop_actor_snapshot_valid(&wizzrobe));
    simulator_poll.actors[0] = wizzrobe;
    const size_t wizzrobe_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(wizzrobe_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(simulator_poll_packet[18u + 123u] == 0u &&
           simulator_poll_packet[18u + 124u] == 7u &&
           simulator_poll_packet[18u + 125u] == 2u &&
           simulator_poll_packet[18u + 126u] == 16u &&
           simulator_poll_packet[18u + 127u] == 8u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        wizzrobe_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_WIZZROBE_PROFILE);
    assert(simulator_poll_back.actors[0].health == 4);
    assert(simulator_poll_back.actors[0].max_health == 6);
    assert(simulator_poll_back.actors[0].animation_frame_bits ==
           0x41A00000u);
    assert(simulator_poll_back.actors[0].wizzrobe_animation_clip == 7u);
    assert(simulator_poll_back.actors[0].wizzrobe_animation_loop_mode == 2u);
    assert(simulator_poll_back.actors[0].wizzrobe_animation_speed_q4_4 == 16);
    assert(simulator_poll_back.actors[0].wizzrobe_animation_morph_frames == 8u);
    BlueWakeCoopActorSnapshot invalid_wizzrobe = wizzrobe;
    invalid_wizzrobe.wizzrobe_animation_loop_mode = 4u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_wizzrobe));
    invalid_wizzrobe = wizzrobe;
    invalid_wizzrobe.wizzrobe_animation_clip = 256u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_wizzrobe));
    invalid_wizzrobe = wizzrobe;
    invalid_wizzrobe.wizzrobe_animation_speed_q4_4 = 65;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_wizzrobe));
    invalid_wizzrobe.wizzrobe_animation_speed_q4_4 = -65;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_wizzrobe));
    invalid_wizzrobe = wizzrobe;
    invalid_wizzrobe.wizzrobe_animation_morph_frames = 33u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_wizzrobe));
    invalid_wizzrobe = wizzrobe;
    invalid_wizzrobe.state_flags &= (uint8_t)~
        BLUEWAKE_COOP_ACTOR_STATE_WIZZROBE_ANIMATION;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_wizzrobe));
    invalid_wizzrobe = wizzrobe;
    invalid_wizzrobe.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_wizzrobe));
    assert(bluewake_coop_wizzrobe_animation_clip_valid(0u));
    assert(bluewake_coop_wizzrobe_animation_clip_valid(255u));
    assert(!bluewake_coop_wizzrobe_animation_clip_valid(256u));
    simulator_poll_packet[18u + 123u] = 1u;
    assert(!bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        wizzrobe_poll_size, &simulator_poll_back));
    simulator_poll_packet[18u + 123u] = 0u;
    chuchu.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&chuchu));
    BlueWakeCoopActorSnapshot moblin = actor;
    assert(BLUEWAKE_COOP_MOBLIN_PROFILE == 0x00BDu);
    moblin.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    moblin.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
        BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION |
        BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION |
        BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK;
    moblin.animation_frame_bits = 0x42200000u;
    moblin.moblin_mode = 2;
    moblin.moblin_action = 5;
    moblin.moblin_invincible_timer = 47;
    moblin.moblin_animation_clip = 0x0123u;
    moblin.moblin_animation_loop_mode = 2u;
    moblin.moblin_animation_speed_q4_4 = -8;
    moblin.moblin_animation_morph_frames = 12u;
    assert(bluewake_coop_actor_snapshot_valid(&moblin));
    simulator_poll.actors[0] = moblin;
    const size_t moblin_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(moblin_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        moblin_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_MOBLIN_PROFILE);
    assert(simulator_poll_back.actors[0].animation_frame_bits == 0x42200000u);
    assert(simulator_poll_back.actors[0].moblin_mode == 2);
    assert(simulator_poll_back.actors[0].moblin_action == 5);
    assert(simulator_poll_back.actors[0].moblin_invincible_timer == 47);
    assert(simulator_poll_back.actors[0].moblin_animation_clip == 0x0123u);
    assert(simulator_poll_back.actors[0].moblin_animation_loop_mode == 2u);
    assert(simulator_poll_back.actors[0].moblin_animation_speed_q4_4 == -8);
    assert(simulator_poll_back.actors[0].moblin_animation_morph_frames == 12u);
    moblin.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES;
    moblin.moblin_eye_frame = 7u;
    moblin.moblin_eye_active = 1u;
    moblin.moblin_eye_max_frame = 12u;
    moblin.moblin_eye_timer = 24u;
    assert(bluewake_coop_actor_snapshot_valid(&moblin));
    simulator_poll.actors[0] = moblin;
    const size_t moblin_eyes_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        moblin_eyes_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].moblin_eye_frame == 7u);
    assert(simulator_poll_back.actors[0].moblin_eye_active == 1u);
    assert(simulator_poll_back.actors[0].moblin_eye_max_frame == 12u);
    assert(simulator_poll_back.actors[0].moblin_eye_timer == 24u);
    assert(simulator_poll_back.actors[0].moblin_invincible_timer == 47);
    simulator_poll_packet[18u + 129u] = 2u;
    assert(!bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        moblin_eyes_poll_size, &simulator_poll_back));
    moblin.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&moblin));
    moblin.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    moblin.state_flags &= (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES;
    moblin.moblin_eye_frame = 0u;
    moblin.moblin_eye_active = 0u;
    moblin.moblin_eye_max_frame = 0u;
    moblin.moblin_eye_timer = 0u;
    moblin.moblin_invincible_timer = -1;
    assert(!bluewake_coop_actor_snapshot_valid(&moblin));
    moblin.moblin_invincible_timer = 47;
    simulator_poll_packet[18u + 125u] = 5u;
    assert(!bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        moblin_poll_size, &simulator_poll_back));
    moblin.state_flags &= (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION;
    moblin.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK;
    moblin.moblin_animation_clip = 0u;
    moblin.moblin_animation_morph_frames = 0u;
    moblin.moblin_animation_loop_mode = 4u;
    moblin.moblin_animation_speed_q4_4 = 16;
    assert(bluewake_coop_actor_snapshot_valid(&moblin));
    simulator_poll.actors[0] = moblin;
    const size_t moblin_playback_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        moblin_playback_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].moblin_animation_loop_mode == 4u);
    assert(simulator_poll_back.actors[0].moblin_animation_speed_q4_4 == 16);
    assert(simulator_poll_back.actors[0].moblin_animation_clip == 0u);
    assert(simulator_poll_back.actors[0].moblin_animation_morph_frames == 0u);
    BlueWakeCoopActorSnapshot darknut = actor;
    assert(BLUEWAKE_COOP_DARKNUT_PROFILE == 0x00C0u);
    darknut.profile_name = BLUEWAKE_COOP_DARKNUT_PROFILE;
    darknut.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION;
    darknut.animation_frame_bits = 0x41F00000u;
    darknut.darknut_mode = -9;
    darknut.darknut_action = 18;
    darknut.darknut_animation_clip = 0x1234u;
    darknut.darknut_animation_loop_mode = 2u;
    darknut.darknut_animation_speed_q4_4 = 16;
    darknut.darknut_animation_morph_frames = 10u;
    darknut.darknut_shield_animation_clip = 0x0234u;
    darknut.darknut_shield_animation_loop_mode = 1u;
    darknut.darknut_shield_animation_speed_q4_4 = -8;
    darknut.darknut_shield_animation_morph_frames = 4u;
    darknut.darknut_armor_animation_clip = 0x0345u;
    darknut.darknut_armor_animation_loop_mode = 2u;
    darknut.darknut_armor_animation_speed_q4_4 = 16;
    darknut.darknut_armor_animation_morph_frames = 8u;
    darknut.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION;
    darknut.state_flags |= BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_SHIELD_ANIMATION |
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ARMOR_ANIMATION;
    assert(bluewake_coop_actor_snapshot_valid(&darknut));
    simulator_poll.actors[0] = darknut;
    const size_t darknut_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(darknut_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        darknut_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_DARKNUT_PROFILE);
    assert(simulator_poll_back.actors[0].darknut_mode == -9);
    assert(simulator_poll_back.actors[0].darknut_action == 18);
    assert(simulator_poll_back.actors[0].darknut_animation_clip == 0x1234u);
    assert(simulator_poll_back.actors[0].darknut_animation_loop_mode == 2u);
    assert(simulator_poll_back.actors[0].darknut_animation_speed_q4_4 == 16);
    assert(simulator_poll_back.actors[0].darknut_animation_morph_frames == 10u);
    assert(simulator_poll_back.actors[0].darknut_shield_animation_clip == 0x0234u);
    assert(simulator_poll_back.actors[0].darknut_shield_animation_loop_mode == 1u);
    assert(simulator_poll_back.actors[0].darknut_shield_animation_speed_q4_4 == -8);
    assert(simulator_poll_back.actors[0].darknut_shield_animation_morph_frames == 4u);
    assert(simulator_poll_back.actors[0].darknut_armor_animation_clip == 0x0345u);
    assert(simulator_poll_back.actors[0].darknut_armor_animation_loop_mode == 2u);
    assert(simulator_poll_back.actors[0].darknut_armor_animation_speed_q4_4 == 16);
    assert(simulator_poll_back.actors[0].darknut_armor_animation_morph_frames == 8u);
    BlueWakeCoopActorSnapshot kamome = actor;
    assert(BLUEWAKE_COOP_KAMOME_PROFILE == 0x00C3u);
    kamome.profile_name = BLUEWAKE_COOP_KAMOME_PROFILE;
    kamome.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
        BLUEWAKE_COOP_ACTOR_STATE_KAMOME |
        BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION |
        BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION;
    kamome.parent_is_root = 1u;
    kamome.parent_actor_id = 0u;
    kamome.runtime_created = 0u;
    kamome.runtime_spawn_ordinal = 0u;
    kamome.placement_set_id = 0xBEEFu;
    kamome.kamome_anim_state = 10u;
    kamome.kamome_move_state = -1;
    kamome.animation_frame_bits = 0x41A80000u;
    kamome.kamome_animation_clip = 18u;
    kamome.kamome_animation_loop_mode = 2u;
    kamome.kamome_animation_speed_q4_4 = 16;
    kamome.kamome_animation_morph_frames = 12u;
    kamome.kamome_sound_animation = 8u;
    assert(bluewake_coop_kamome_animation_clip_valid(18u));
    assert(bluewake_coop_kamome_animation_clip_valid(0xFFu));
    assert(!bluewake_coop_kamome_animation_clip_valid(0x100u));
    kamome.kamome_joint_rotations[0] = -123;
    kamome.kamome_joint_rotations[1] = 456;
    kamome.kamome_joint_target_rotations[0] = -789;
    kamome.kamome_joint_target_rotations[1] = 987;
    assert(bluewake_coop_actor_snapshot_valid(&kamome));
    BlueWakeCoopActorSnapshot invalid_kamome_clip = kamome;
    invalid_kamome_clip.kamome_animation_clip = 0x100u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome_clip));
    simulator_poll.actors[0] = kamome;
    const size_t kamome_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(kamome_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
           BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(simulator_poll_packet[18u + 134u] == 0xBEu);
    assert(simulator_poll_packet[18u + 135u] == 0xEFu);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        kamome_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_KAMOME_PROFILE);
    assert(simulator_poll_back.actors[0].placement_set_id == 0xBEEFu);
    assert(simulator_poll_back.actors[0].kamome_animation_clip == 18u);
    assert(simulator_poll_back.actors[0].kamome_animation_loop_mode == 2u);
    assert(simulator_poll_back.actors[0].kamome_animation_speed_q4_4 == 16);
    assert(simulator_poll_back.actors[0].kamome_animation_morph_frames == 12u);
    assert(simulator_poll_back.actors[0].kamome_sound_animation == 8u);
    assert(simulator_poll_back.actors[0].kamome_joint_rotations[0] == -123);
    assert(simulator_poll_back.actors[0].kamome_joint_rotations[1] == 456);
    assert(simulator_poll_back.actors[0].kamome_joint_target_rotations[0] == -789);
    assert(simulator_poll_back.actors[0].kamome_joint_target_rotations[1] == 987);
    assert(simulator_poll_back.actors[0].kamome_anim_state == 10u);
    assert(simulator_poll_back.actors[0].kamome_move_state == -1);
    BlueWakeCoopActorSnapshot zero_set_id_kamome = kamome;
    zero_set_id_kamome.placement_set_id = 0u;
    simulator_poll.actors[0] = zero_set_id_kamome;
    const size_t zero_set_id_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        zero_set_id_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].placement_set_id == 0u &&
           simulator_poll_back.actors[0].runtime_created == 0u &&
           simulator_poll_back.actors[0].parent_is_root == 1u);
    BlueWakeCoopActorSnapshot target_kamome = kamome;
    target_kamome.actor_id = UINT64_C(0x1122334455667788);
    target_kamome.kamome_target_valid = 1u;
    target_kamome.kamome_target_position_bits[0] = 0x44200000u;
    target_kamome.kamome_target_position_bits[1] = 0xC1200000u;
    target_kamome.kamome_target_position_bits[2] = 0x42A00000u;
    target_kamome.kamome_forward_target_valid = 1u;
    target_kamome.kamome_forward_target_bits = 0x41A00000u;
    simulator_poll.sequence = 77u;
    simulator_poll.kamome_target_count = 1u;
    simulator_poll.actors[0] = target_kamome;
    const size_t target_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(target_poll_size != 0u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        target_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.kamome_target_count == 1u);
    assert(simulator_poll_back.actors[0].kamome_target_valid == 0u);
    const size_t target_sidecar_size =
        bluewake_coop_encode_kamome_target_sidecar(
            simulator_poll_packet, sizeof(simulator_poll_packet), 77u,
            &target_kamome, 1u);
    assert(target_sidecar_size ==
        BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE +
        BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE);
    assert(bluewake_coop_decode_kamome_target_sidecar(
        simulator_poll_packet, target_sidecar_size, 77u, 1u,
        simulator_poll_back.actors, 1u));
    assert(simulator_poll_back.actors[0].kamome_target_valid == 1u);
    assert(memcmp(simulator_poll_back.actors[0].kamome_target_position_bits,
                  target_kamome.kamome_target_position_bits,
                  sizeof(target_kamome.kamome_target_position_bits)) == 0);
    assert(simulator_poll_back.actors[0].kamome_forward_target_valid == 1u);
    assert(simulator_poll_back.actors[0].kamome_forward_target_bits ==
           0x41A00000u);
    simulator_poll_back.actors[0] = simulator_poll.actors[1];
    simulator_poll_back.actors[1] = target_kamome;
    assert(bluewake_coop_decode_kamome_target_sidecar(
        simulator_poll_packet, target_sidecar_size, 77u, 1u,
        simulator_poll_back.actors, 2u));
    assert(simulator_poll_back.actors[0].pig_target_position_bits[0] ==
           simulator_poll.actors[1].pig_target_position_bits[0]);
    assert(simulator_poll_back.actors[0].pig_target_position_bits[1] ==
           simulator_poll.actors[1].pig_target_position_bits[1]);
    assert(simulator_poll_back.actors[0].pig_target_position_bits[2] ==
           simulator_poll.actors[1].pig_target_position_bits[2]);
    simulator_poll_back.actors[0] = target_kamome;
    uint8_t invalid_kamome_sidecar[
        BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE +
        BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE];
    memcpy(invalid_kamome_sidecar, simulator_poll_packet,
           target_sidecar_size);
    const size_t target_x_offset =
        BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE + 8u;
    invalid_kamome_sidecar[target_x_offset + 0u] = 0x7Fu;
    invalid_kamome_sidecar[target_x_offset + 1u] = 0xC0u;
    invalid_kamome_sidecar[target_x_offset + 2u] = 0u;
    invalid_kamome_sidecar[target_x_offset + 3u] = 0u;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == kamome_poll_size);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        kamome_poll_size, &simulator_poll_back));
    assert(bluewake_coop_decode_kamome_target_sidecar(
        invalid_kamome_sidecar, target_sidecar_size, 77u, 1u,
        simulator_poll_back.actors, 1u));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_KAMOME_PROFILE);
    assert(simulator_poll_back.actors[0].kamome_target_valid == 0u);
    assert(simulator_poll_back.actors[0].kamome_target_position_bits[0] == 0u);
    assert(simulator_poll_back.actors[0].kamome_forward_target_valid == 1u);
    assert(simulator_poll_back.actors[0].kamome_forward_target_bits ==
           0x41A00000u);
    assert(bluewake_coop_encode_kamome_target_sidecar(
        simulator_poll_packet, sizeof(simulator_poll_packet), 77u,
        &target_kamome, 1u) == target_sidecar_size);
    memcpy(invalid_kamome_sidecar, simulator_poll_packet, target_sidecar_size);
    const size_t forward_target_offset =
        BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE + 20u;
    invalid_kamome_sidecar[forward_target_offset + 0u] = 0x7Fu;
    invalid_kamome_sidecar[forward_target_offset + 1u] = 0xC0u;
    invalid_kamome_sidecar[forward_target_offset + 2u] = 0u;
    invalid_kamome_sidecar[forward_target_offset + 3u] = 0u;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == kamome_poll_size);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        kamome_poll_size, &simulator_poll_back));
    assert(bluewake_coop_decode_kamome_target_sidecar(
        invalid_kamome_sidecar, target_sidecar_size, 77u, 1u,
        simulator_poll_back.actors, 1u));
    assert(simulator_poll_back.actors[0].kamome_target_valid == 1u);
    assert(simulator_poll_back.actors[0].kamome_forward_target_valid == 0u);
    assert(simulator_poll_back.actors[0].kamome_target_position_bits[0] ==
           0x44200000u);
    BlueWakeCoopActorSnapshot invalid_kamome_throttle = target_kamome;
    invalid_kamome_throttle.kamome_forward_target_bits = 0x7FC00000u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome_throttle));
    invalid_kamome_throttle = target_kamome;
    invalid_kamome_throttle.profile_name = BLUEWAKE_COOP_PIG_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome_throttle));
    BlueWakeCoopActorSnapshot target_pig = {0};
    target_pig.actor_id = UINT64_C(0x2233445566778899);
    target_pig.revision = 1u;
    target_pig.profile_name = BLUEWAKE_COOP_PIG_PROFILE;
    target_pig.stage_name[0] = 'O';
    target_pig.stage_name[1] = 'u';
    target_pig.stage_name[2] = 't';
    target_pig.stage_name[3] = 's';
    target_pig.stage_name[4] = 'e';
    target_pig.stage_name[5] = 't';
    target_pig.active = 1u;
    target_pig.parent_is_root = 1u;
    target_pig.state_flags = BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION;
    target_pig.pig_mode = 3;
    target_pig.pig_wander_timer = 37;
    target_pig.pig_target_valid = 1u;
    target_pig.pig_target_position_bits[0] = 0x447A1005u;
    target_pig.pig_target_position_bits[1] = 0xC1200000u;
    target_pig.pig_target_position_bits[2] = 0x42A00000u;
    BlueWakeCoopActorSnapshot target_esa = {0};
    target_esa.actor_id = UINT64_C(0x8877665544332211);
    target_esa.revision = 1u;
    target_esa.profile_name = BLUEWAKE_COOP_ESA_PROFILE;
    memcpy(target_esa.stage_name, target_pig.stage_name,
           sizeof(target_esa.stage_name));
    target_esa.active = 1u;
    target_esa.parent_is_root = 1u;
    target_pig.pig_feed_bait_actor_id = target_esa.actor_id;
    BlueWakeCoopActorSnapshot sidecar_actors[3] = {
        target_kamome, target_pig, target_esa};
    simulator_poll.kamome_target_count = 2u;
    simulator_poll.actor_count = 3u;
    simulator_poll.actors[0] = target_kamome;
    simulator_poll.actors[1] = target_pig;
    simulator_poll.actors[2] = target_esa;
    assert(bluewake_coop_actor_snapshot_valid(&target_kamome));
    assert(bluewake_coop_actor_snapshot_valid(&target_pig));
    assert(bluewake_coop_actor_snapshot_valid(&target_esa));
    assert(target_kamome.actor_id != target_pig.actor_id &&
           target_kamome.actor_id != target_esa.actor_id &&
           target_pig.actor_id != target_esa.actor_id);
    const size_t mixed_target_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(mixed_target_poll_size != 0u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        mixed_target_poll_size, &simulator_poll_back));
    const size_t mixed_target_sidecar_size =
        bluewake_coop_encode_kamome_target_sidecar(
            simulator_poll_packet, sizeof(simulator_poll_packet), 77u,
            sidecar_actors, 3u);
    assert(mixed_target_sidecar_size ==
        BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE +
        2u * BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE);
    assert(bluewake_coop_decode_kamome_target_sidecar(
        simulator_poll_packet, mixed_target_sidecar_size, 77u, 2u,
        simulator_poll_back.actors, 3u));
    assert(simulator_poll_back.actors[1].pig_target_valid == 1u);
    assert(memcmp(simulator_poll_back.actors[1].pig_target_position_bits,
                  target_pig.pig_target_position_bits,
                  sizeof(target_pig.pig_target_position_bits)) == 0);
    assert(simulator_poll_back.actors[1].pig_feed_bait_actor_id ==
           target_esa.actor_id);
    BlueWakeCoopActorSnapshot feed_only_actors[2] = {
        target_pig, target_esa};
    feed_only_actors[0].state_flags = 0u;
    feed_only_actors[0].pig_mode = 0;
    feed_only_actors[0].pig_wander_timer = 0;
    feed_only_actors[0].pig_target_yaw = 0;
    feed_only_actors[0].pig_target_valid = 0u;
    memset(feed_only_actors[0].pig_target_position_bits, 0,
           sizeof(feed_only_actors[0].pig_target_position_bits));
    const size_t feed_only_sidecar_size =
        bluewake_coop_encode_kamome_target_sidecar(
            simulator_poll_packet, sizeof(simulator_poll_packet), 78u,
            feed_only_actors, 2u);
    assert(feed_only_sidecar_size ==
        BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE +
        BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE);
    assert(bluewake_coop_decode_kamome_target_sidecar(
        simulator_poll_packet, feed_only_sidecar_size, 78u, 1u,
        feed_only_actors, 2u));
    assert(feed_only_actors[0].pig_target_valid == 0u &&
           feed_only_actors[0].pig_feed_bait_actor_id == target_esa.actor_id);
    BlueWakeCoopActorSnapshot feed_visual[2] = {target_pig, target_esa};
    feed_visual[0].pig_behavior =
        BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL;
    feed_visual[0].pig_mode = 0x2Au;
    feed_visual[0].pig_target_valid = 0u;
    memset(feed_visual[0].pig_target_position_bits, 0,
           sizeof(feed_visual[0].pig_target_position_bits));
    feed_visual[0].pig_wander_timer = 0;
    feed_visual[0].pig_swim_animation_clip = 7u;
    feed_visual[0].pig_swim_animation_loop_mode = 0u;
    feed_visual[0].pig_swim_animation_speed_q4_4 = 16;
    feed_visual[0].pig_swim_animation_morph_frames = 5u;
    feed_visual[0].pig_swim_animation_aux_clip = -1;
    feed_visual[0].pig_swim_animation_valid = 1u;
    feed_visual[0].pig_feed_bait_actor_id = target_esa.actor_id;
    assert(bluewake_coop_actor_snapshot_valid(&feed_visual[0]));
    const size_t feed_visual_wire_size =
        bluewake_coop_encode_kamome_target_sidecar(
            simulator_poll_packet, sizeof(simulator_poll_packet), 79u,
            feed_visual, 2u);
    assert(feed_visual_wire_size == BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE +
        BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE);
    assert(bluewake_coop_decode_kamome_target_sidecar(
        simulator_poll_packet, feed_visual_wire_size, 79u, 1u,
        feed_visual, 2u));
    assert(feed_visual[0].pig_feed_bait_actor_id == target_esa.actor_id &&
           feed_visual[0].pig_swim_animation_valid == 1u &&
           feed_visual[0].pig_swim_animation_clip == 7u);
    feed_visual[0].pig_mode = 0x2Cu;
    feed_visual[0].pig_feed_bait_actor_id = 0u;
    feed_visual[0].pig_swim_animation_valid = 0u;
    feed_visual[0].pig_swim_animation_clip = 0u;
    feed_visual[0].pig_swim_animation_loop_mode = 0u;
    feed_visual[0].pig_swim_animation_speed_q4_4 = 0;
    feed_visual[0].pig_swim_animation_morph_frames = 0u;
    feed_visual[0].pig_swim_animation_aux_clip = 0;
    const size_t feed_tombstone_wire_size =
        bluewake_coop_encode_kamome_target_sidecar(
            simulator_poll_packet, sizeof(simulator_poll_packet), 80u,
            feed_visual, 2u);
    assert(feed_tombstone_wire_size ==
           BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE);
    assert(bluewake_coop_decode_kamome_target_sidecar(
        simulator_poll_packet, feed_tombstone_wire_size, 80u, 0u,
        feed_visual, 2u));
    feed_visual[0].pig_mode = 0x2Au;
    feed_visual[0].pig_feed_bait_actor_id = 0u;
    feed_visual[0].pig_swim_animation_valid = 1u;
    feed_visual[0].pig_swim_animation_clip = 7u;
    feed_visual[0].pig_swim_animation_loop_mode = 0u;
    feed_visual[0].pig_swim_animation_speed_q4_4 = 16;
    feed_visual[0].pig_swim_animation_morph_frames = 5u;
    feed_visual[0].pig_swim_animation_aux_clip = -1;
    const size_t missing_feed_link_size =
        bluewake_coop_encode_kamome_target_sidecar(
            simulator_poll_packet, sizeof(simulator_poll_packet), 81u,
            feed_visual, 2u);
    assert(missing_feed_link_size == 0u);
    // A stable ID that does not resolve to an active same-room ESA actor is
    // rejected; decoder must never accept a process-local or guessed target.
    simulator_poll_back.actors[2].profile_name = BLUEWAKE_COOP_PIG_PROFILE;
    assert(!bluewake_coop_decode_kamome_target_sidecar(
        simulator_poll_packet, mixed_target_sidecar_size, 77u, 2u,
        simulator_poll_back.actors, 3u));
    assert(!bluewake_coop_decode_kamome_target_sidecar(
        simulator_poll_packet, target_sidecar_size, 80u, 1u,
        simulator_poll_back.actors, 1u));
    simulator_poll.sequence = 0u;
    simulator_poll.kamome_target_count = 0u;
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = kamome;
    assert(simulator_poll_packet[18u + 111u] == 0xFFu);
    assert(simulator_poll_packet[18u + 112u] == 0x85u);
    assert(simulator_poll_packet[18u + 113u] == 0x01u);
    assert(simulator_poll_packet[18u + 114u] == 0xC8u);
    assert(simulator_poll_packet[18u + 115u] == 10u);
    assert(simulator_poll_packet[18u + 116u] == 0xFFu);
    assert(simulator_poll_packet[18u + 117u] == 0xFCu);
    assert(simulator_poll_packet[18u + 118u] == 0xEBu);
    assert(simulator_poll_packet[18u + 119u] == 0x03u);
    assert(simulator_poll_packet[18u + 120u] == 0xDBu);
    for (unsigned i = 121u; i <= 122u; ++i)
        assert(simulator_poll_packet[18u + i] == 0u);
    assert(simulator_poll_packet[18u + 123u] == 0u);
    assert(simulator_poll_packet[18u + 124u] == 18u);
    assert(simulator_poll_packet[18u + 125u] == 2u);
    assert(simulator_poll_packet[18u + 126u] == 8u);
    assert(simulator_poll_back.actors[0].bokoblin_mode == 0);
    assert(simulator_poll_back.actors[0].moblin_mode == 0);
    assert(simulator_poll_back.actors[0].darknut_mode == 0);
    // The J3D frame-controller loop mode has four defined values.
    simulator_poll_packet[18u + 125u] = 4u;
    assert(!bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        kamome_poll_size, &simulator_poll_back));
    simulator_poll_packet[BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE + 125u] = 2u;
    BlueWakeCoopActorSnapshot invalid_kamome = kamome;
    invalid_kamome.kamome_anim_state = 3u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome));
    invalid_kamome = kamome;
    invalid_kamome.kamome_move_state = 2;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome));
    invalid_kamome = kamome;
    invalid_kamome.kamome_move_state = 0x1Au;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome));
    invalid_kamome = kamome;
    invalid_kamome.parent_is_root = 0u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome));
    invalid_kamome = kamome;
    invalid_kamome.parent_actor_id = 99u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome));
    invalid_kamome = kamome;
    invalid_kamome.state_flags &= (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome));
    invalid_kamome = kamome;
    invalid_kamome.state_flags &= (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_KAMOME;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_kamome));
    static const uint8_t legal_kamome_anim_states[] = {0u, 1u, 2u, 10u, 20u};
    static const int8_t legal_kamome_move_states[] = {
        -1, 0, 1, 10, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19};
    for (unsigned i = 0u;
         i < sizeof(legal_kamome_anim_states) /
                 sizeof(legal_kamome_anim_states[0]); ++i) {
        invalid_kamome = kamome;
        invalid_kamome.kamome_anim_state = legal_kamome_anim_states[i];
        assert(bluewake_coop_actor_snapshot_valid(&invalid_kamome));
    }
    for (unsigned i = 0u;
         i < sizeof(legal_kamome_move_states) /
                 sizeof(legal_kamome_move_states[0]); ++i) {
        invalid_kamome = kamome;
        invalid_kamome.kamome_move_state = legal_kamome_move_states[i];
        assert(bluewake_coop_actor_snapshot_valid(&invalid_kamome));
    }
    BlueWakeCoopActorSnapshot parented_kamome = kamome;
    parented_kamome.placement_set_id = 0u;
    parented_kamome.parent_is_root = 0u;
    parented_kamome.parent_actor_id = UINT64_C(0x1122334455667788);
    assert(bluewake_coop_actor_snapshot_valid(&parented_kamome));
    simulator_poll.actors[0] = parented_kamome;
    const size_t parented_kamome_poll_size =
        bluewake_coop_encode_simulator_poll(simulator_poll_packet,
            sizeof(simulator_poll_packet), &simulator_poll);
    assert(parented_kamome_poll_size ==
           BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
               BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(simulator_poll_packet[18u + 134u] == 0u);
    assert(simulator_poll_packet[18u + 135u] == 0u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        parented_kamome_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].actor_id ==
           parented_kamome.actor_id);
    assert(simulator_poll_back.actors[0].parent_actor_id ==
           parented_kamome.parent_actor_id);
    assert(simulator_poll_back.actors[0].parent_is_root == 0u);
    assert(simulator_poll_back.actors[0].kamome_anim_state ==
           parented_kamome.kamome_anim_state);
    assert(simulator_poll_back.actors[0].kamome_move_state ==
           parented_kamome.kamome_move_state);
    assert(memcmp(simulator_poll_back.actors[0].kamome_joint_target_rotations,
                  parented_kamome.kamome_joint_target_rotations,
                  sizeof(parented_kamome.kamome_joint_target_rotations)) == 0);
    BlueWakeCoopActorSnapshot invalid_placement_identity = kamome;
    invalid_placement_identity.parent_is_root = 0u;
    invalid_placement_identity.parent_actor_id =
        UINT64_C(0x1122334455667788);
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_placement_identity));
    invalid_placement_identity = actor;
    invalid_placement_identity.placement_set_id = 1u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_placement_identity));
    assert(simulator_poll_packet[18u + 115u] == 0x11u &&
           simulator_poll_packet[18u + 122u] == 0x88u);
    assert(simulator_poll_packet[18u + 128u] ==
           parented_kamome.kamome_anim_state);
    assert(simulator_poll_packet[18u + 129u] ==
           (uint8_t)parented_kamome.kamome_move_state);
    simulator_poll_packet[18u + 134u] = 1u;
    assert(!bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        parented_kamome_poll_size, &simulator_poll_back));
    simulator_poll_packet[18u + 134u] = 0u;
    simulator_poll.actors[0] = kamome;
    const size_t root_kamome_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    simulator_poll_packet[18u + 115u] = 3u;
    assert(!bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        root_kamome_poll_size, &simulator_poll_back));
    simulator_poll_packet[18u + 115u] = 10u;
    simulator_poll_packet[18u + 121u] = 1u;
    assert(!bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        root_kamome_poll_size, &simulator_poll_back));
    simulator_poll_packet[18u + 121u] = 0u;
    // GZLE01 maps 0x00C0 to Darknut/Tn, not Moblin.
    moblin.profile_name = 0x00C0u;
    assert(!bluewake_coop_actor_snapshot_valid(&moblin));
    darknut.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    assert(!bluewake_coop_actor_snapshot_valid(&darknut));
    bokoblin.profile_name = 0x1234u;
    assert(!bluewake_coop_actor_snapshot_valid(&bokoblin));
    bokoblin.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    bokoblin.state_flags &= (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION;
    bokoblin.bokoblin_action = 0;
    bokoblin.profile_name = 0x1234u;
    assert(!bluewake_coop_actor_snapshot_valid(&bokoblin));
    BlueWakeCoopActorSnapshot invalid_actor = actor;
    invalid_actor.animation_frame_bits = 0x7FC00000u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_actor));
    invalid_actor = actor;
    invalid_actor.speed_f_bits = 0x7FC00000u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_actor));
    invalid_actor = actor;
    invalid_actor.profile_name = 0x1234u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_actor));
    invalid_actor = actor;
    invalid_actor.ship_sail_angle = 1;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_actor));
    invalid_actor = actor;
    invalid_actor.ship_head_angle_3a0 = 1;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_actor));
    invalid_actor = actor;
    invalid_actor.ship_head_angle_3a2 = 1;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_actor));
    invalid_actor = actor;
    invalid_actor.ship_state_flags = 1u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_actor));
    invalid_actor = actor;
    invalid_actor.ship_attention_flags = 0x80u;
    assert(!bluewake_coop_actor_snapshot_valid(&invalid_actor));
    BlueWakeCoopActorSnapshot ship_attention = {0};
    ship_attention.actor_id = 1u;
    ship_attention.revision = 1u;
    ship_attention.profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    memcpy(ship_attention.stage_name, "sea", 3u);
    ship_attention.active = 1u;
    ship_attention.ship_attention_flags = 0x80u;
    assert(bluewake_coop_actor_snapshot_valid(&ship_attention));
    ship_attention.ship_attention_flags = 0x01u;
    assert(!bluewake_coop_actor_snapshot_valid(&ship_attention));
    BlueWakeCoopActorSnapshot item = {0};
    item.actor_id = UINT64_C(0x1A2B3C4D5E6F7788);
    item.revision = 1u;
    item.profile_name = BLUEWAKE_COOP_ITEM_ACTOR_PROFILE;
    memcpy(item.stage_name, "sea", 3u);
    item.active = 1u;
    item.parent_is_root = 1u;
    item.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    assert(bluewake_coop_actor_snapshot_valid(&item));
    for (uint8_t carrier = 0u; carrier <= BLUEWAKE_COOP_PLAYERS; ++carrier) {
        item.carrier_player = carrier;
        item.carrier_offset_valid = carrier != 0u;
        item.carrier_offset_position_bits[0] =
            carrier != 0u ? 0x3F800000u : 0u;
        item.carrier_offset_position_bits[1] =
            carrier != 0u ? 0x40000000u : 0u;
        item.carrier_offset_position_bits[2] =
            carrier != 0u ? 0x40400000u : 0u;
        item.carrier_offset_yaw = carrier != 0u ? 0x1000 : 0;
        assert(bluewake_coop_actor_snapshot_valid(&item));
        simulator_poll.actor_count = 1u;
        simulator_poll.actors[0] = item;
        const size_t item_poll_size = bluewake_coop_encode_simulator_poll(
            simulator_poll_packet, sizeof(simulator_poll_packet),
            &simulator_poll);
        assert(item_poll_size == BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
                                     BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
        assert(simulator_poll_packet[18u + 172u] == carrier);
        assert(simulator_poll_packet[18u + 187u] ==
               (carrier != 0u ? 1u : 0u));
        assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
            item_poll_size, &simulator_poll_back));
        assert(simulator_poll_back.actors[0].carrier_player == carrier);
        assert(simulator_poll_back.actors[0].carrier_offset_valid ==
               (carrier != 0u ? 1u : 0u));
        if (carrier != 0u) {
            assert(simulator_poll_back.actors[0]
                       .carrier_offset_position_bits[0] == 0x3F800000u);
            assert(simulator_poll_back.actors[0]
                       .carrier_offset_position_bits[1] == 0x40000000u);
            assert(simulator_poll_back.actors[0]
                       .carrier_offset_position_bits[2] == 0x40400000u);
            assert(simulator_poll_back.actors[0].carrier_offset_yaw ==
                   0x1000);
        }
        assert(simulator_poll_back.actors[0].parent_is_root == 1u);
        assert(simulator_poll_back.actors[0].parent_actor_id == 0u);
    }
    item.profile_name = BLUEWAKE_COOP_MOVEBOX_PROFILE;
    item.carrier_player = 2u;
    item.carrier_offset_valid = 1u;
    item.carrier_offset_position_bits[0] = 0x3F800000u;
    item.carrier_offset_position_bits[1] = 0x40000000u;
    item.carrier_offset_position_bits[2] = 0x40400000u;
    item.carrier_offset_yaw = 0x1000;
    assert(bluewake_coop_actor_snapshot_valid(&item));
    simulator_poll.actor_count = 1u;
    simulator_poll.actors[0] = item;
    const size_t carried_actor_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet),
        &simulator_poll);
    assert(carried_actor_poll_size ==
        BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
        BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    assert(simulator_poll_packet[18u + 172u] == 2u);
    assert(simulator_poll_packet[18u + 187u] == 1u);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        carried_actor_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actors[0].profile_name ==
           BLUEWAKE_COOP_MOVEBOX_PROFILE);
    assert(simulator_poll_back.actors[0].carrier_player == 2u);
    assert(simulator_poll_back.actors[0].carrier_offset_valid == 1u);
    item.profile_name = BLUEWAKE_COOP_ITEM_ACTOR_PROFILE;
    item.carrier_player = 1u;
    item.carrier_offset_valid = 1u;
    item.carrier_offset_position_bits[0] = 0x7F800000u;
    assert(!bluewake_coop_actor_snapshot_valid(&item));
    item.carrier_offset_valid = 0u;
    memset(item.carrier_offset_position_bits, 0,
           sizeof(item.carrier_offset_position_bits));
    item.carrier_offset_yaw = 0;
    item.carrier_player = BLUEWAKE_COOP_PLAYERS + 1u;
    assert(!bluewake_coop_actor_snapshot_valid(&item));
    item.carrier_player = 1u;
    item.active = 0u;
    item.carrier_player = 0u;
    assert(bluewake_coop_actor_snapshot_valid(&item));
    item.carrier_player = 1u;
    assert(!bluewake_coop_actor_snapshot_valid(&item));
    item.carrier_player = UINT8_MAX;
    assert(!bluewake_coop_actor_snapshot_valid(&item));
    item.active = 1u;
    item.carrier_player = 1u;
    item.profile_name = BLUEWAKE_COOP_TBOX_PROFILE;
    item.carrier_offset_valid = 1u;
    item.carrier_offset_position_bits[0] = 0x3F800000u;
    item.carrier_offset_position_bits[1] = 0x40000000u;
    item.carrier_offset_position_bits[2] = 0x40400000u;
    item.carrier_offset_yaw = 0x1000;
    assert(bluewake_coop_actor_snapshot_valid(&item));
    simulator_poll.actor_count = 0u;
    simulator_poll.actor_count = BLUEWAKE_COOP_SIMULATOR_POLL_MAX_ACTORS;
    simulator_poll.kamome_target_count = 0u;
    for (size_t i = 0; i < simulator_poll.actor_count; ++i) {
        simulator_poll.actors[i] = actor;
        simulator_poll.actors[i].actor_id = (uint64_t)i + 1u;
    }
    const size_t max_simulator_poll_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(max_simulator_poll_size ==
        BLUEWAKE_COOP_SIMULATOR_POLL_MAX_PACKET_SIZE);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        max_simulator_poll_size, &simulator_poll_back));
    assert(simulator_poll_back.actor_count ==
        BLUEWAKE_COOP_SIMULATOR_POLL_MAX_ACTORS);
    assert(simulator_poll_back.actors[BLUEWAKE_COOP_SIMULATOR_POLL_MAX_ACTORS - 1u]
        .actor_id == BLUEWAKE_COOP_SIMULATOR_POLL_MAX_ACTORS);
    const uint64_t simulator_last_id =
        simulator_poll.actors[simulator_poll.actor_count - 1u].actor_id;
    simulator_poll.actors[simulator_poll.actor_count - 1u].actor_id =
        simulator_poll.actors[0].actor_id;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == 0u);
    simulator_poll.actors[simulator_poll.actor_count - 1u].actor_id =
        simulator_last_id;
    const size_t unique_simulator_poll_size =
        bluewake_coop_encode_simulator_poll(simulator_poll_packet,
            sizeof(simulator_poll_packet), &simulator_poll);
    assert(unique_simulator_poll_size == max_simulator_poll_size);
    set_wire_u64(simulator_poll_packet,
        18u + (size_t)(simulator_poll.actor_count - 1u) *
                BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE,
        simulator_poll.actors[0].actor_id);
    assert(!bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        unique_simulator_poll_size, &simulator_poll_back));
    simulator_poll.actor_count = 1u;
    const uint64_t deleted_actor_id = actor.actor_id;
    memset(&actor, 0, sizeof(actor));
    actor.actor_id = deleted_actor_id;
    actor.revision = 8u;
    actor.profile_name = 0x1234u;
    memcpy(actor.stage_name, "sea", 3u);
    actor.room = 2;
    actor.active = 0u;
    actor.state_flags = 0u;
    actor.animation_frame_bits = 0u;
    simulator_poll.actors[0] = actor;
    const size_t tombstone_size = bluewake_coop_encode_simulator_poll(
        simulator_poll_packet, sizeof(simulator_poll_packet), &simulator_poll);
    assert(tombstone_size == simulator_poll_size);
    assert(bluewake_coop_decode_simulator_poll(simulator_poll_packet,
        tombstone_size, &simulator_poll_back));
    assert(simulator_poll_back.actor_count == 1u);
    assert(simulator_poll_back.actors[0].active == 0u);
    assert(simulator_poll_back.actors[0].actor_id == deleted_actor_id);
    simulator_poll.actors[0].position_bits[1] = 0x7FC00000u;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == 0u);
    simulator_poll.actors[0] = actor;
    simulator_poll.actors[0].scale_bits[2] = 0x7FC00000u;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == 0u);
    simulator_poll.actors[0] = actor;
    simulator_poll.actors[0].parent_is_root = 2u;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == 0u);
    simulator_poll.actors[0] = actor;
    simulator_poll.actors[0].runtime_created = 2u;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == 0u);
    simulator_poll.actors[0] = actor;
    simulator_poll.actors[0].actor_id = 0u;
    assert(bluewake_coop_encode_simulator_poll(simulator_poll_packet,
        sizeof(simulator_poll_packet), &simulator_poll) == 0u);

    uint8_t reject_packet[BLUEWAKE_COOP_REJECT_PACKET_SIZE];
    BlueWakeCoopRejectReason reject_reason = BLUEWAKE_COOP_REJECT_INVALID_HANDSHAKE;
    for (BlueWakeCoopRejectReason reason = BLUEWAKE_COOP_REJECT_INVALID_HANDSHAKE;
         reason <= BLUEWAKE_COOP_REJECT_PLAYER_IDENTITY_MISMATCH;
         reason = (BlueWakeCoopRejectReason)(reason + 1)) {
        assert(bluewake_coop_encode_reject(reject_packet, sizeof(reject_packet),
                                           reason) == sizeof(reject_packet));
        assert(bluewake_coop_decode_reject(reject_packet, sizeof(reject_packet),
                                           &reject_reason));
        assert(reject_reason == reason);
        assert(bluewake_coop_reject_reason_string(reason)[0] != '\0');
    }
    assert(strstr(bluewake_coop_reject_reason_string(
                      BLUEWAKE_COOP_REJECT_BUILD_MISMATCH),
                  "same co-op test ZIP") != NULL);
    assert(bluewake_coop_encode_reject(reject_packet, sizeof(reject_packet),
        (BlueWakeCoopRejectReason)0) == 0);
    assert(bluewake_coop_encode_reject(reject_packet, sizeof(reject_packet),
        (BlueWakeCoopRejectReason)7) == 0);
    reject_packet[8] = 0xFF;
    assert(!bluewake_coop_decode_reject(reject_packet, sizeof(reject_packet),
                                        &reject_reason));

    uint8_t stop_packet[BLUEWAKE_COOP_STOP_PACKET_SIZE];
    BlueWakeCoopStopReason stop_reason = BLUEWAKE_COOP_STOP_SERVER_ERROR;
    for (BlueWakeCoopStopReason reason = BLUEWAKE_COOP_STOP_SERVER_ERROR;
         reason <= BLUEWAKE_COOP_STOP_INVALID_FRAME;
         reason = (BlueWakeCoopStopReason)(reason + 1)) {
        assert(bluewake_coop_encode_stop(stop_packet, sizeof(stop_packet),
                                         reason) == sizeof(stop_packet));
        assert(bluewake_coop_decode_stop(stop_packet, sizeof(stop_packet),
                                         &stop_reason));
        assert(stop_reason == reason);
        assert(bluewake_coop_stop_reason_string(reason)[0] != '\0');
    }
    assert(bluewake_coop_encode_stop(stop_packet, sizeof(stop_packet),
        (BlueWakeCoopStopReason)0) == 0);
    stop_packet[8] = 0xFF;
    assert(!bluewake_coop_decode_stop(stop_packet, sizeof(stop_packet),
                                      &stop_reason));

    assert(!bluewake_coop_decode_frame(packet, frame_size - 1, &received));
    packet[4]++;
    assert(!bluewake_coop_decode_frame(packet, frame_size, &received));
    packet[4] = BLUEWAKE_COOP_PROTOCOL_VERSION;
    packet[5] = 0xFF;
    assert(!bluewake_coop_decode_frame(packet, frame_size, &received));
    assert(bluewake_coop_encode_input(packet, sizeof(packet), 0, 4,
                                      &sent.players[0], &sent.transforms[0], 0u,
                                      &sent.poses[0], &sent.progress, 0u, 0u) == 0);
    received.poses[0].joint_count = BLUEWAKE_COOP_MAX_JOINTS + 1u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &received) == 0);
    received.poses[0].joint_count = 1u;
    received.poses[0].matrices[0][7] = 0xFF800000u;
    assert(bluewake_coop_encode_frame(packet, sizeof(packet), &received) == 0);
    received.poses[0].matrices[0][7] = 0x3F000000u;
    assert(bluewake_coop_encode_frame(packet, frame_size - 1, &received) == 0);
    return 0;
}
