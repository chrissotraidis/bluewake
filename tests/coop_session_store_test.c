// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_session_store.h"
#include "coop_actor_lifecycle.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_PIG_FEED_RECORD_SIZE (8u + 8u + 4u + \
    BLUEWAKE_COOP_STAGE_NAME_SIZE + 4u + 4u)
#define TEST_RUNTIME_IDENTITY_RECORD_SIZE 18u
#define TEST_PIG_COMBAT_RECEIPT_SIZE (8u + 8u + 4u + \
    BLUEWAKE_COOP_STAGE_NAME_SIZE + 4u + 3u)
#define TEST_PIG_COMBAT_RECEIPT_COUNT 2u
#define TEST_PENDING_PICKUP_RECORD_SIZE 145u
#define TEST_BOMB_TRANSACTION_RECORD_SIZE 28u
#define TEST_BEEDLE_TRANSACTION_RECORD_SIZE 21u
#define TEST_RUNTIME_REWARD_RECORD_SIZE (8u + 4u + 2u + 4u + \
    BLUEWAKE_COOP_STAGE_NAME_SIZE + 1u + 1u + 12u + 12u + 6u + 6u + \
    12u + 6u + 12u + 1u + 1u + 1u + 1u + 2u + 8u + 1u)
enum {
    TEST_PIG_FEED_STATE_OFFSET = 8u + 8u + 4u +
        BLUEWAKE_COOP_STAGE_NAME_SIZE + 4u,
    TEST_PIG_FEED_BAIT_OFFSET = 8u
};

static void set_scope(BlueWakeCoopWorldObject* o, uint64_t id,
                      uint8_t kind, const char* stage, int8_t room) {
    memset(o, 0, sizeof(*o));
    o->entity_id = id;
    o->revision = 1u;
    o->kind = kind;
    o->room = room;
    memcpy(o->stage_name, stage, strlen(stage));
}

static void test_pending_pickup_survives_session_store_restart(void) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopProgressReducer restored_reducer;
    static BlueWakeCoopWorldState world;
    static BlueWakeCoopWorldState restored_world;
    static BlueWakeCoopSessionKeyAuth key_auth;
    static BlueWakeCoopSessionKeyAuth restored_key_auth;
    static uint8_t bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_world_state_init(&world);

    // A green rupee pickup has been reserved and its award callback has run,
    // but the post-award progress sample has not yet arrived. A host restart
    // must retain both the reservation and the exact baseline needed to finish.
    BlueWakeCoopWorldObject* object = &world.objects[0];
    set_scope(object, UINT64_C(0xAABBCCDD00112233),
              BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, "sea", 0);
    object->value = 0x101u; // claimant slot 0, green rupee item 1
    // The award callback has been durably accepted, but the final pickup
    // claim has not arrived yet. This is the receipt-before-claim restart
    // window, so persist the receipt bit together with its pending baseline.
    object->pickup_award_receipt_committed = true;
    world.object_count = 1u;

    BlueWakeCoopPendingPickupCommit* pending =
        &world.pending_pickup_commits[0];
    pending->active = true;
    pending->slot = 0u;
    pending->connection_generation = 7u;
    pending->pickup_award_receipt_required = true;
    pending->rupee_receipt_required = true;
    pending->rupee_baseline_valid = true;
    pending->rupee_item_id = 1u;
    pending->rupee_baseline = 120u;
    pending->rupee_wallet_cap = 200u;
    pending->rupee_baseline_sequence = 0x70000065u;
    pending->event.event_id = 23u;
    pending->event.entity_id = object->entity_id;
    pending->event.observed_revision = 0u;
    pending->event.origin_slot = 0u;
    pending->event.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(pending->event.stage_name, "sea", 3u);
    pending->event.room = 0;
    pending->event.value = 1u;

    const size_t size = bluewake_coop_session_store_encode(
        &reducer, &world, &key_auth, bytes, sizeof(bytes));
    assert(size != 0u);
    assert(bluewake_coop_session_store_decode(
        bytes, size, &restored_reducer, &restored_world,
        &restored_key_auth));
    assert(restored_world.object_count == 1u);
    assert(restored_world.objects[0].kind ==
           BLUEWAKE_COOP_WORLD_PICKUP_RESERVED);
    assert(restored_world.objects[0].pickup_award_receipt_committed);
    assert(restored_world.pending_pickup_commits[0].active);
    assert(restored_world.pending_pickup_commits[0].slot == 0u);
    assert(restored_world.pending_pickup_commits[0].connection_generation ==
           7u);
    assert(restored_world.pending_pickup_commits[0].rupee_baseline == 120u);
    assert(restored_world.pending_pickup_commits[0].rupee_wallet_cap == 200u);
    assert(restored_world.pending_pickup_commits[0].rupee_baseline_sequence ==
           0x70000065u);
    assert(restored_world.pending_pickup_commits[0].event.event_id == 23u);
    assert(restored_world.pending_pickup_commits[0].event.kind ==
           BLUEWAKE_COOP_WORLD_PICKUP_RESERVED);

    // A fail-closed bottle claim with no sequenced inventory baseline has no
    // typed receipt yet. It must remain persistable across a host restart and
    // must not be upgraded into an award receipt by serialization.
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_progress_reducer_init(&restored_reducer);
    bluewake_coop_world_state_init(&world);
    bluewake_coop_world_state_init(&restored_world);
    object = &world.objects[0];
    set_scope(object, UINT64_C(0xAABBCCDD00112234),
              BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, "sea", 0);
    object->value = 0x152u; // claimant slot 0, green potion bottle item.
    world.object_count = 1u;
    pending = &world.pending_pickup_commits[0];
    pending->active = true;
    pending->slot = 0u;
    pending->connection_generation = 8u;
    pending->typed_receipt_required = true;
    pending->event.event_id = 24u;
    pending->event.entity_id = object->entity_id;
    pending->event.origin_slot = 0u;
    pending->event.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    memcpy(pending->event.stage_name, "sea", 3u);
    pending->event.room = 0;
    pending->event.value = 0x52u;
    const size_t fail_closed_size = bluewake_coop_session_store_encode(
        &reducer, &world, &key_auth, bytes, sizeof(bytes));
    assert(fail_closed_size != 0u);
    assert(bluewake_coop_session_store_decode(
        bytes, fail_closed_size, &restored_reducer, &restored_world,
        &restored_key_auth));
    assert(restored_world.pending_pickup_commits[0].active);
    assert(restored_world.pending_pickup_commits[0].typed_receipt_required);
    assert(!restored_world.pending_pickup_commits[0].typed_receipt.active);
}

static void test_swheavy_toggle_survives_session_store_restart(void) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopProgressReducer restored_reducer;
    static BlueWakeCoopWorldState world;
    static BlueWakeCoopWorldState restored_world;
    static BlueWakeCoopSessionKeyAuth key_auth;
    static BlueWakeCoopSessionKeyAuth restored_key_auth;
    static uint8_t bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_world_state_init(&world);

    BlueWakeCoopWorldObject* toggle = &world.objects[0];
    set_scope(toggle, UINT64_C(0x02003C0000000006),
              BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE, "K_Test2", 0);
    toggle->value = 1u;
    toggle->source_parameters = 0x02000800u;
    world.object_count = 1u;
    assert(bluewake_coop_progress_switch_is_toggle(
        toggle->stage_name, 0x08u, 0u));

    const size_t size = bluewake_coop_session_store_encode(
        &reducer, &world, &key_auth, bytes, sizeof(bytes));
    assert(size != 0u);
    assert(bluewake_coop_session_store_decode(
        bytes, size, &restored_reducer, &restored_world,
        &restored_key_auth));
    assert(restored_world.object_count == 1u);
    assert(restored_world.objects[0].kind ==
           BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE);
    assert(restored_world.objects[0].entity_id == toggle->entity_id);
    assert(restored_world.objects[0].value == 1u);
    assert(restored_world.objects[0].source_parameters == 0x02000800u);

    toggle->source_parameters = 0x03000800u;
    assert(bluewake_coop_session_store_encode(
        &reducer, &world, &key_auth, bytes, sizeof(bytes)) == 0u);
    toggle->source_parameters = 0x02000800u;
    toggle->value = 2u;
    assert(bluewake_coop_session_store_encode(
        &reducer, &world, &key_auth, bytes, sizeof(bytes)) == 0u);
}

static void test_door_spend_stage_name_validation(void) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopWorldState world;
    static BlueWakeCoopSessionKeyAuth key_auth;
    static BlueWakeCoopRuntimeIdentityLedger identities;
    memset(&reducer, 0, sizeof(reducer));
    memset(&key_auth, 0, sizeof(key_auth));
    memset(&identities, 0, sizeof(identities));
    bluewake_coop_world_state_init(&world);
    key_auth.door_spend_counts[0][3] = 1u;
    assert(bluewake_coop_session_store_validate(
        &reducer, &world, &key_auth, &identities) ==
        BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_KEY_AUTH);
    memcpy(key_auth.reward_stage_names[0][3], "M_NewD2", 7u);
    assert(bluewake_coop_session_store_validate(
        &reducer, &world, &key_auth, &identities) ==
        BLUEWAKE_COOP_SESSION_STORE_ENCODE_OK);
}

static uint32_t test_crc32(const uint8_t* data, size_t size) {
    uint32_t crc = UINT32_C(0xFFFFFFFF);
    for (size_t i = 0u; i < size; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0u; bit < 8u; ++bit)
            crc = (crc >> 1) ^
                (UINT32_C(0xEDB88320) & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

static void refresh_crc(uint8_t* bytes, size_t size) {
    const uint32_t payload = (uint32_t)(size - 24u);
    const uint32_t crc = test_crc32(bytes + 24u, payload);
    bytes[18] = (uint8_t)(crc >> 24);
    bytes[19] = (uint8_t)(crc >> 16);
    bytes[20] = (uint8_t)(crc >> 8);
    bytes[21] = (uint8_t)crc;
}

static void test_player_identity_v24_round_trip_and_v23_migration(void) {
    static BlueWakeCoopProgressReducer reducer, decoded_reducer;
    static BlueWakeCoopWorldState world, decoded_world;
    static BlueWakeCoopSessionKeyAuth key_auth, decoded_key_auth;
    static BlueWakeCoopRuntimeIdentityLedger identities, decoded_identities;
    static BlueWakeCoopTerminalEnemyLedger tombstones, decoded_tombstones;
    static BlueWakeCoopRuntimeRewardLedger rewards, decoded_rewards;
    static uint8_t bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    static const uint8_t expected[BLUEWAKE_COOP_PLAYERS][16] = {
        {0x01u, 0x23u, 0x45u, 0x67u, 0x89u, 0xABu, 0xCDu, 0xEFu,
         0x10u, 0x32u, 0x54u, 0x76u, 0x98u, 0xBAu, 0xDCu, 0xFEu},
        {0xFEu, 0xDCu, 0xBAu, 0x98u, 0x76u, 0x54u, 0x32u, 0x10u,
         0xEFu, 0xCDu, 0xABu, 0x89u, 0x67u, 0x45u, 0x23u, 0x01u},
        {0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u, 0x77u, 0x88u,
         0x99u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu, 0xFFu, 0x00u},
        {0xA1u, 0xB2u, 0xC3u, 0xD4u, 0xE5u, 0xF6u, 0x07u, 0x18u,
         0x29u, 0x3Au, 0x4Bu, 0x5Cu, 0x6Du, 0x7Eu, 0x8Fu, 0x90u},
    };
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_world_state_init(&world);
    memset(&key_auth, 0, sizeof(key_auth));
    memset(&identities, 0, sizeof(identities));
    memset(&tombstones, 0, sizeof(tombstones));
    memset(&rewards, 0, sizeof(rewards));
    memcpy(key_auth.player_identity, expected, sizeof(expected));

    const size_t v24_size = bluewake_coop_session_store_encode_with_runtime_rewards(
        &reducer, &world, &key_auth, &identities, &tombstones, &rewards,
        bytes, sizeof(bytes));
    assert(v24_size > 24u && bytes[9] == 24u);
    assert(bluewake_coop_session_store_decode_with_runtime_rewards(
        bytes, v24_size, &decoded_reducer, &decoded_world, &decoded_key_auth,
        &decoded_identities, &decoded_tombstones, &decoded_rewards));
    assert(memcmp(decoded_key_auth.player_identity, expected,
                  sizeof(expected)) == 0);

    // The v23 encoding ends immediately before the v24-only identity rows.
    // Recreate that legacy image by stripping the trailer and restoring its
    // version/header fields, then verify migration yields zero identities.
    const size_t v23_size = v24_size - sizeof(expected);
    bytes[9] = 23u;
    const uint32_t payload = (uint32_t)(v23_size - 24u);
    bytes[14] = (uint8_t)(payload >> 24);
    bytes[15] = (uint8_t)(payload >> 16);
    bytes[16] = (uint8_t)(payload >> 8);
    bytes[17] = (uint8_t)payload;
    refresh_crc(bytes, v23_size);
    memset(&decoded_key_auth, 0xA5, sizeof(decoded_key_auth));
    assert(bluewake_coop_session_store_decode_with_runtime_rewards(
        bytes, v23_size, &decoded_reducer, &decoded_world, &decoded_key_auth,
        &decoded_identities, &decoded_tombstones, &decoded_rewards));
    static const uint8_t zero_identities[BLUEWAKE_COOP_PLAYERS][16] = {{0}};
    assert(memcmp(decoded_key_auth.player_identity, zero_identities,
                  sizeof(zero_identities)) == 0);
}

static size_t test_runtime_reward_payload_size(const uint8_t* bytes,
                                               size_t size) {
    if (bytes[9] < 22u) return 0u;
    const size_t player_identity_trailer = bytes[9] >= 24u
        ? BLUEWAKE_COOP_PLAYERS * 16u : 0u;
    if (player_identity_trailer > size) return 0u;
    size -= player_identity_trailer;
    for (uint16_t count = 0u;
         count <= BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY; ++count) {
        const size_t trailer_size = 2u +
            (size_t)count * TEST_RUNTIME_REWARD_RECORD_SIZE;
        if (trailer_size > size) continue;
        const size_t count_offset = size - trailer_size;
        const uint16_t stored_count = (uint16_t)(
            ((uint16_t)bytes[count_offset] << 8u) |
            bytes[count_offset + 1u]);
        if (stored_count == count)
            return trailer_size + player_identity_trailer;
    }
    return 0u;
}

static size_t test_beedle_transaction_payload_size(const uint8_t* bytes,
                                                    size_t size) {
    if (bytes[9] < 18u) return 0u;
    const size_t rewards = test_runtime_reward_payload_size(bytes, size);
    if (rewards > size) return 0u;
    size -= rewards;
    const size_t record_size = bytes[9] >= 19u
        ? TEST_BEEDLE_TRANSACTION_RECORD_SIZE + 2u
        : TEST_BEEDLE_TRANSACTION_RECORD_SIZE;
    for (uint32_t count = BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY + 1u;
         count-- > 0u;) {
        const size_t trailer_size = 2u +
            (size_t)count * record_size;
        if (trailer_size > size) continue;
        const size_t count_offset = size - trailer_size;
        const uint16_t stored_count = (uint16_t)(
            ((uint16_t)bytes[count_offset] << 8u) |
            bytes[count_offset + 1u]);
        if (stored_count == count) return trailer_size + rewards;
    }
    return 0u;
}

static size_t test_bomb_transaction_payload_size(const uint8_t* bytes,
                                                 size_t size) {
    if (bytes[9] < 17u) return 0u;
    const size_t beedle_trailer =
        test_beedle_transaction_payload_size(bytes, size);
    if (beedle_trailer > size) return 0u;
    size -= beedle_trailer;
    for (uint32_t count = BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY + 1u;
         count-- > 0u;) {
        const size_t trailer_size = 2u +
            (size_t)count * TEST_BOMB_TRANSACTION_RECORD_SIZE;
        if (trailer_size > size) continue;
        const size_t count_offset = size - trailer_size;
        const uint16_t stored_count = (uint16_t)(
            ((uint16_t)bytes[count_offset] << 8u) |
            bytes[count_offset + 1u]);
        if (stored_count == count) return trailer_size + beedle_trailer;
    }
    return 0u;
}

static bool test_terminal_enemy_rows_plausible(const uint8_t* bytes,
                                               size_t offset,
                                               uint16_t count,
                                               uint8_t version) {
    const size_t record_size = version >= 23u ? 65u :
        (version >= 21u ? 53u : 52u);
    for (uint16_t i = 0u; i < count; ++i) {
        const uint8_t* row = bytes + offset + (size_t)i * record_size;
        uint64_t actor_id = 0u;
        for (uint8_t b = 0u; b < 8u; ++b)
            actor_id = (actor_id << 8u) | row[b];
        const int8_t room = (int8_t)row[34u];
        const uint16_t profile = (uint16_t)(((uint16_t)row[36u] << 8u) |
                                             row[37u]);
        if (actor_id == 0u ||
            !bluewake_coop_stage_name_valid(row + 12u) ||
            room < 0 || room >= 64 || (int8_t)row[38u] <= 0 ||
            (int8_t)row[39u] != 0 ||
            (profile != BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
             profile != BLUEWAKE_COOP_MOBLIN_PROFILE &&
             profile != BLUEWAKE_COOP_DARKNUT_PROFILE &&
             profile != BLUEWAKE_COOP_CHUCHU_PROFILE &&
             profile != BLUEWAKE_COOP_STALFOS_PROFILE))
            return false;
        if (version >= 21u && row[52u] > 2u) return false;
        if (version >= 23u) {
            const uint8_t runtime_created = row[63u];
            const uint8_t parent_is_root = row[64u];
            if (runtime_created > 1u || parent_is_root > 1u ||
                (runtime_created != 0u && parent_is_root != 1u))
                return false;
        }
    }
    return true;
}

static size_t test_terminal_enemy_payload_size(const uint8_t* bytes,
                                               size_t size) {
    if (bytes[9] < 15u) return 0u;
    const size_t bomb_trailer =
        test_bomb_transaction_payload_size(bytes, size);
    if (bomb_trailer > size) return 0u;
    size -= bomb_trailer;
    for (uint16_t count = 1u;
         count <= BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY; ++count) {
        const size_t record_size = bytes[9] >= 23u ? 65u :
            (bytes[9] >= 21u ? 53u : 52u);
        const size_t trailer_size = 2u + (size_t)count * record_size;
        if (trailer_size > size) continue;
        const size_t count_offset = size - trailer_size;
        const uint16_t stored_count = (uint16_t)(
            ((uint16_t)bytes[count_offset] << 8u) |
            bytes[count_offset + 1u]);
        if (stored_count == count &&
            test_terminal_enemy_rows_plausible(
                bytes, count_offset + 2u, count, bytes[9]))
            return trailer_size;
    }
    // No plausible nonempty row matched, so callers are dealing with the
    // always-present empty-ledger count field.
    return 2u;
}

static size_t test_pending_pickup_payload_size(const uint8_t* bytes,
                                               size_t size) {
    if (bytes[9] < 14u) return 0u;
    const size_t enemy_trailer =
        test_terminal_enemy_payload_size(bytes, size);
    if (enemy_trailer > size) return 0u;
    size -= enemy_trailer;
    const size_t bomb_trailer =
        test_bomb_transaction_payload_size(bytes, size + enemy_trailer);
    if (bomb_trailer > size) return 0u;
    size -= bomb_trailer;
    // The v14 trailer is a u16 count followed by fixed-width records. Search
    // the bounded count space so the test can locate the count without
    // assuming the runtime-identity ledger is still the final payload field.
    for (uint16_t count = 0u;
         count <= BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++count) {
        const size_t trailer_size = 2u +
            (size_t)count * TEST_PENDING_PICKUP_RECORD_SIZE;
        if (trailer_size > size) return 0u;
        const size_t count_offset = size - trailer_size;
        const uint16_t stored_count = (uint16_t)(
            ((uint16_t)bytes[count_offset] << 8u) |
            bytes[count_offset + 1u]);
        if (stored_count == count) return trailer_size;
    }
    return 0u;
}

static size_t test_runtime_identity_payload_size(const uint8_t* bytes,
                                                 size_t size) {
    if (bytes[9] < 6u) return 0u;
    const size_t enemy_trailer =
        test_terminal_enemy_payload_size(bytes, size);
    if (enemy_trailer > size) return 0u;
    size -= enemy_trailer;
    const size_t bomb_trailer =
        test_bomb_transaction_payload_size(bytes, size + enemy_trailer);
    if (bomb_trailer > size) return 0u;
    size -= bomb_trailer;
    const size_t pending_size = test_pending_pickup_payload_size(bytes, size);
    if (pending_size > size || size - pending_size < 2u) return 0u;
    const size_t ledger_end = size - pending_size;
    const uint16_t count = (uint16_t)(
        ((uint16_t)bytes[ledger_end - 2u] << 8u) |
        bytes[ledger_end - 1u]);
    // Ledger is a u16 count followed by fixed width records.
    return 2u + (size_t)count * TEST_RUNTIME_IDENTITY_RECORD_SIZE;
}

static size_t test_progress_payload_size(void) {
    return BLUEWAKE_COOP_PROGRESS_OR_BYTES +
        BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES +
        BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES + 3u +
        BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS +
        BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS +
        BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS + 2u +
        BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES +
        BLUEWAKE_COOP_PROGRESS_STAGES + 2u +
        BLUEWAKE_COOP_PROGRESS_BAG_ITEMS * 2u +
        BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES +
        BLUEWAKE_COOP_PROGRESS_RESOURCES;
}

static size_t test_progress_payload_size_for_version(uint8_t version) {
    return test_progress_payload_size() -
        (version >= 20u ? 0u :
         BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS);
}

static size_t test_copy_progress_for_version(uint8_t* target,
                                             const uint8_t* current,
                                             uint8_t version) {
    const size_t prefix = BLUEWAKE_COOP_PROGRESS_OR_BYTES +
        BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES +
        BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES + 3u +
        BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS;
    const size_t current_start = 24u;
    const size_t target_start = 24u;
    memcpy(target, current, current_start);
    memcpy(target + target_start, current + current_start, prefix);
    size_t target_offset = target_start + prefix;
    size_t source_offset = current_start + prefix;
    if (version < 20u)
        source_offset += BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS;
    const size_t suffix = test_progress_payload_size_for_version(version) -
                          prefix;
    memcpy(target + target_offset, current + source_offset, suffix);
    return target_start + test_progress_payload_size_for_version(version);
}

static void test_legacy_tbox_decode(const uint8_t* current,
                                   size_t current_size, uint8_t version) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopWorldState world;
    static BlueWakeCoopSessionKeyAuth key_auth;
    static uint8_t legacy[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    const uint16_t object_count = (uint16_t)(
        ((uint16_t)current[12] << 8) | current[13]);
    const size_t key_auth_size = BLUEWAKE_COOP_PLAYERS *
        BLUEWAKE_COOP_PROGRESS_STAGES *
        (BLUEWAKE_COOP_STAGE_NAME_SIZE + 2u + 1u + 8u + 1u);
    size_t target_offset = test_copy_progress_for_version(
        legacy, current, version);
    uint16_t legacy_object_count = 0u;
    const size_t epoch_records_size = 4u * 16u;
    const size_t epoch_size = epoch_records_size + 1u;
    const size_t beedle_ledger_size = current[9] >= 12u
        ? BLUEWAKE_COOP_PLAYERS * 8u : 0u;
    const size_t campaign_id_size = current[9] >= 13u ? 16u : 0u;
    // Current stores place the sequence-seen mask after the v12 operation
    // ledger and v13 campaign ID. Legacy v1/v2 have none of these fields.
    size_t source_offset = 24u + test_progress_payload_size() + epoch_size +
        beedle_ledger_size + campaign_id_size;
    const size_t feed_size = (size_t)(((uint16_t)current[22] << 8) |
                                      current[23]) *
                             TEST_PIG_FEED_RECORD_SIZE;
    const size_t combat_size = 2u + TEST_PIG_COMBAT_RECEIPT_COUNT *
        TEST_PIG_COMBAT_RECEIPT_SIZE;
    const size_t identity_size = test_runtime_identity_payload_size(
        current, current_size);
    const size_t pending_size = test_pending_pickup_payload_size(
        current, current_size);
    const size_t enemy_size = test_terminal_enemy_payload_size(
        current, current_size);
    const size_t bomb_size = test_bomb_transaction_payload_size(
        current, current_size);
    const size_t world_end = current_size - key_auth_size - feed_size - combat_size -
                             identity_size - pending_size - enemy_size - bomb_size;
    uint16_t tbox_count = 0u;
    for (uint16_t i = 0u; i < object_count; ++i) {
        const uint8_t kind = current[source_offset + 16u];
        const size_t record_size = kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN
            ? (current[9] >= 10u ? 70u : current[9] >= 7u ? 65u : 51u)
            : 31u;
        if (kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE) {
            source_offset += record_size;
            continue;
        }
        memcpy(legacy + target_offset, current + source_offset, 31u);
        if (kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN)
            legacy[target_offset + 30u] &= 0x0Fu;
        source_offset += record_size;
        target_offset += 31u;
        ++legacy_object_count;
        if (kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN)
            ++tbox_count;
    }
    assert(source_offset == world_end);
    legacy[9] = version;
    legacy[8] = 0u;
    legacy[12] = (uint8_t)(legacy_object_count >> 8);
    legacy[13] = (uint8_t)legacy_object_count;
    legacy[22] = 0u;
    legacy[23] = 0u;
    const uint32_t payload = (uint32_t)(target_offset - 24u);
    legacy[14] = (uint8_t)(payload >> 24);
    legacy[15] = (uint8_t)(payload >> 16);
    legacy[16] = (uint8_t)(payload >> 8);
    legacy[17] = (uint8_t)payload;
    const uint32_t crc = test_crc32(legacy + 24u, payload);
    legacy[18] = (uint8_t)(crc >> 24);
    legacy[19] = (uint8_t)(crc >> 16);
    legacy[20] = (uint8_t)(crc >> 8);
    legacy[21] = (uint8_t)crc;
    const size_t expected_target = current_size - key_auth_size - feed_size -
        combat_size - epoch_size - beedle_ledger_size - campaign_id_size -
        identity_size - pending_size - enemy_size - bomb_size - 31u - (size_t)tbox_count *
            (current[9] >= 10u ? 39u :
             current[9] >= 7u ? 34u : 20u) -
        BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS;
    assert(target_offset == expected_target);
    const bool decoded = bluewake_coop_session_store_decode(
        legacy, target_offset, &reducer, &world, &key_auth);
    assert(decoded);
    assert(world.object_count == legacy_object_count);
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        assert(world.beedle_last_operation_id[slot] ==
               (version >= 12u ? (uint64_t)(slot + 100u) : 0u));
    assert(!world.objects[0].tbox_dungeon_item_receipt_pending);
    assert(world.objects[2].tbox_small_key_receipt_committed);
}

static void test_legacy_v1_decode(void) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopWorldState world;
    static BlueWakeCoopProgressReducer decoded_reducer;
    static BlueWakeCoopWorldState decoded_world;
    static BlueWakeCoopSessionKeyAuth key_auth;
    static BlueWakeCoopSessionKeyAuth decoded_key_auth;
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_world_state_init(&world);
    static uint8_t bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    const size_t encoded_size = bluewake_coop_session_store_encode(
        &reducer, &world, &key_auth, bytes, sizeof(bytes));
    assert(encoded_size != 0u);
    const size_t key_auth_size = BLUEWAKE_COOP_PLAYERS *
        BLUEWAKE_COOP_PROGRESS_STAGES *
        (BLUEWAKE_COOP_STAGE_NAME_SIZE + 2u + 1u + 8u + 1u);
    const size_t epoch_records_size = 4u * 16u;
    const size_t beedle_ledger_size = BLUEWAKE_COOP_PLAYERS * 8u;
    const size_t campaign_id_size = 16u;
    const size_t epoch_size = epoch_records_size + 1u;
    const size_t metadata_size = epoch_size + beedle_ledger_size +
        campaign_id_size + 8u +
        test_runtime_reward_payload_size(bytes, encoded_size);
    const size_t legacy_size = encoded_size - metadata_size -
        key_auth_size - 4u - BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS;
    const size_t progress_end = 24u +
        test_progress_payload_size_for_version(1u);
    const size_t current_progress_end = 24u + test_progress_payload_size();
    memmove(bytes + progress_end,
            bytes + current_progress_end + metadata_size,
            legacy_size - progress_end);
    bytes[9] = 1u;
    bytes[8] = 0u;
    const uint32_t payload = (uint32_t)(legacy_size - 24u);
    bytes[14] = (uint8_t)(payload >> 24);
    bytes[15] = (uint8_t)(payload >> 16);
    bytes[16] = (uint8_t)(payload >> 8);
    bytes[17] = (uint8_t)payload;
    const uint32_t crc = test_crc32(bytes + 24u, payload);
    bytes[18] = (uint8_t)(crc >> 24);
    bytes[19] = (uint8_t)(crc >> 16);
    bytes[20] = (uint8_t)(crc >> 8);
    bytes[21] = (uint8_t)crc;
    assert(bluewake_coop_session_store_decode(
        bytes, legacy_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth));
    assert(decoded_world.object_count == 0u);
}

static void test_legacy_version_decode(const uint8_t* current,
                                       size_t current_size,
                                       uint8_t version) {
    const size_t key_auth_size = BLUEWAKE_COOP_PLAYERS *
        BLUEWAKE_COOP_PROGRESS_STAGES *
        (BLUEWAKE_COOP_STAGE_NAME_SIZE + 2u + 1u + 8u + 1u);
    const uint16_t object_count = (uint16_t)(
        ((uint16_t)current[12] << 8) | current[13]);
    const size_t feed_size = (size_t)(((uint16_t)current[22] << 8) |
                                      current[23]) *
                             TEST_PIG_FEED_RECORD_SIZE;
    const size_t combat_size = 2u + TEST_PIG_COMBAT_RECEIPT_COUNT *
        TEST_PIG_COMBAT_RECEIPT_SIZE;
    const size_t identity_size = test_runtime_identity_payload_size(
        current, current_size);
    const size_t pending_size = test_pending_pickup_payload_size(
        current, current_size);
    const size_t enemy_size = test_terminal_enemy_payload_size(
        current, current_size);
    const size_t bomb_size = test_bomb_transaction_payload_size(
        current, current_size);
    const size_t world_end = current_size - key_auth_size - feed_size - combat_size -
                             identity_size - pending_size - enemy_size - bomb_size;
    static uint8_t legacy[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    size_t target_offset = test_copy_progress_for_version(
        legacy, current, version);
    uint16_t legacy_object_count = 0u;
    const size_t epoch_records_size = 4u * 16u;
    const size_t epoch_size = epoch_records_size + 1u;
    const size_t beedle_ledger_size = current[9] >= 12u
        ? BLUEWAKE_COOP_PLAYERS * 8u : 0u;
    const size_t campaign_id_size = current[9] >= 13u ? 16u : 0u;
    size_t source_offset = 24u + test_progress_payload_size();
    if (version >= 3u) {
        memcpy(legacy + target_offset, current + source_offset,
               epoch_records_size);
        target_offset += epoch_records_size;
    }
    source_offset += epoch_records_size;
    const uint8_t sequence_seen_mask = current[source_offset++];
    if (version >= 3u)
        legacy[target_offset++] = sequence_seen_mask;
    if (version >= 12u) {
        memcpy(legacy + target_offset, current + source_offset,
               BLUEWAKE_COOP_PLAYERS * 8u);
        source_offset += beedle_ledger_size;
        target_offset += beedle_ledger_size;
    } else {
        source_offset += beedle_ledger_size;
    }
    if (version >= 13u) {
        memcpy(legacy + target_offset, current + source_offset, 16u);
        source_offset += campaign_id_size;
        target_offset += campaign_id_size;
    } else {
        source_offset += campaign_id_size;
    }
    for (uint16_t i = 0u; i < object_count; ++i) {
        const uint8_t kind = current[source_offset + 16u];
        const bool tbox = kind ==
            BLUEWAKE_COOP_WORLD_TBOX_OPEN;
        const size_t current_record_size = tbox
            ? (current[9] >= 10u ? 70u : 65u) : 31u;
        const size_t legacy_record_size = tbox
            ? (version >= 10u ? 70u : version >= 7u ? 65u : 51u) : 31u;
        if (kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE) {
            source_offset += current_record_size;
            continue;
        }
        memcpy(legacy + target_offset, current + source_offset,
               legacy_record_size);
        source_offset += current_record_size;
        target_offset += legacy_record_size;
        ++legacy_object_count;
    }
    assert(source_offset == world_end);
    if (version >= 4u) {
        for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
            for (uint8_t stage = 0u;
                 stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
                const size_t current_stride = BLUEWAKE_COOP_STAGE_NAME_SIZE +
                    2u + 1u + 8u + 1u;
                const size_t legacy_stride = BLUEWAKE_COOP_STAGE_NAME_SIZE +
                    2u + 1u;
                memcpy(legacy + target_offset,
                       current + source_offset,
                       version >= 8u ? current_stride : legacy_stride);
                source_offset += current_stride;
                target_offset += version >= 8u ? current_stride : legacy_stride;
            }
    }
    if (version >= 5u) {
        memcpy(legacy + target_offset, current + source_offset, feed_size);
        source_offset += feed_size;
        target_offset += feed_size;
    }
    if (version >= 9u) {
        memcpy(legacy + target_offset, current + source_offset, combat_size);
        source_offset += combat_size;
        target_offset += combat_size;
    } else {
        source_offset += combat_size;
    }
    if (version >= 6u) {
        memcpy(legacy + target_offset, current + source_offset,
               identity_size);
        source_offset += identity_size;
        target_offset += identity_size;
    }
    const size_t expected_source_offset = world_end +
        (version >= 4u ? key_auth_size : 0u) +
        (version >= 5u ? feed_size : 0u) +
        combat_size +
        (version >= 6u ? identity_size : 0u);
    assert(source_offset == expected_source_offset);
    const size_t legacy_size = target_offset;
    legacy[9] = version;
    legacy[8] = version >= 11u ? current[8] : 0u;
    legacy[12] = (uint8_t)(legacy_object_count >> 8);
    legacy[13] = (uint8_t)legacy_object_count;
    if (version < 5u) {
        legacy[22] = 0u;
        legacy[23] = 0u;
    }
    const uint32_t payload = (uint32_t)(legacy_size - 24u);
    legacy[14] = (uint8_t)(payload >> 24);
    legacy[15] = (uint8_t)(payload >> 16);
    legacy[16] = (uint8_t)(payload >> 8);
    legacy[17] = (uint8_t)payload;
    const uint32_t crc = test_crc32(legacy + 24u, payload);
    legacy[18] = (uint8_t)(crc >> 24);
    legacy[19] = (uint8_t)(crc >> 16);
    legacy[20] = (uint8_t)(crc >> 8);
    legacy[21] = (uint8_t)crc;
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopWorldState world;
    static BlueWakeCoopSessionKeyAuth key_auth;
    static BlueWakeCoopRuntimeIdentityLedger identities;
    if (version >= 6u) {
        fprintf(stderr, "legacy session-store version %u\n", version);
        assert(bluewake_coop_session_store_decode_with_runtime_identities(
            legacy, legacy_size, &reducer, &world, &key_auth, &identities));
        assert(identities.count == 0u);
    } else {
        assert(bluewake_coop_session_store_decode(
            legacy, legacy_size, &reducer, &world, &key_auth));
    }
    assert(world.object_count == legacy_object_count);
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        assert(world.beedle_last_operation_id[slot] ==
               (version >= 12u ? (uint64_t)(slot + 100u) : 0u));
    if (version < 13u) {
        static const uint8_t zero_campaign[16] = {0};
        assert(memcmp(world.campaign_id, zero_campaign, 16u) == 0);
    }
    assert(reducer.player_initialized_mask ==
        (version >= 11u ? 0x0Fu :
         version >= 3u ? reducer.inventory_key_sequence_seen_mask : 0x0Fu));
    assert(world.pig_feed_txns.count == (version >= 5u ? 2u : 0u));
    assert(world.pig_feed_txns.combat_receipt_count ==
           (version >= 9u ? TEST_PIG_COMBAT_RECEIPT_COUNT : 0u));
    if (version >= 4u) {
        assert(key_auth.reward_counts[1][3] == (version >= 8u ? 2u : 0u));
        assert(key_auth.reward_after_sequences[1][3] ==
               (version >= 8u ? ((UINT64_C(42) << 32) | 10u) : 0u));
        assert(key_auth.door_spend_counts[1][3] == 1u);
        assert(memcmp(key_auth.reward_stage_names[1][3], "M_Dai", 5u) == 0);
    }
    else
        for (size_t i = 0u; i < sizeof(key_auth); ++i)
            assert(((const uint8_t*)&key_auth)[i] == 0u);
}

static BlueWakeCoopProgressReducer source;
static BlueWakeCoopWorldState source_world;
static BlueWakeCoopSessionKeyAuth source_key_auth;
static BlueWakeCoopProgressReducer restored;
static BlueWakeCoopWorldState restored_world;
static BlueWakeCoopSessionKeyAuth restored_key_auth;
static BlueWakeCoopProgressReducer before_reducer;
static BlueWakeCoopWorldState before_world;
static BlueWakeCoopSessionKeyAuth before_key_auth;
static BlueWakeCoopProgressReducer failed_reducer_snapshot;
static BlueWakeCoopWorldState failed_world_snapshot;
static uint8_t main_bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
static uint8_t damaged_bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
static uint8_t identity_bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];

static void test_terminal_enemy_tombstone_codec(void) {
    static BlueWakeCoopProgressReducer reducer, decoded_reducer;
    static BlueWakeCoopWorldState world, decoded_world;
    static BlueWakeCoopSessionKeyAuth key_auth, decoded_key_auth;
    static BlueWakeCoopRuntimeIdentityLedger identities, decoded_identities;
    static BlueWakeCoopTerminalEnemyLedger tombstones, decoded_tombstones;
    static uint8_t bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_world_state_init(&world);
    memset(&key_auth, 0, sizeof(key_auth));
    memset(&identities, 0, sizeof(identities));
    memset(&tombstones, 0, sizeof(tombstones));
    key_auth.beedle_transaction_count = 2u;
    key_auth.beedle_transactions[0] = (BlueWakeCoopBeedleTxnRecord){
        .operation_id = 1u, .price = 50u, .before_rupees = 500u,
        .message_id = 0x0F45u, .item_id = 0x31u, .quantity = 1u,
        .kind = BLUEWAKE_COOP_BEEDLE_OPERATION_BUY, .slot = 0u,
        .state = BLUEWAKE_COOP_BEEDLE_TXN_RESERVED,
    };
    key_auth.beedle_transactions[1] = (BlueWakeCoopBeedleTxnRecord){
        .operation_id = 2u, .price = 20u, .before_rupees = 100u,
        .after_rupees = 120u, .message_id = 0x0F7Cu, .item_id = 0x1Fu,
        .quantity = 1u, .kind = BLUEWAKE_COOP_BEEDLE_OPERATION_SELL,
        .slot = 1u, .state = BLUEWAKE_COOP_BEEDLE_TXN_COMMITTED,
    };
    tombstones.count = 1u;
    BlueWakeCoopTerminalEnemyTombstone* death = &tombstones.records[0];
    death->actor_id = UINT64_C(0xAABBCCDDEEFF0011);
    death->parameters = 0x12345678u;
    memcpy(death->stage_name, "sea", 3u);
    death->spawn_position_bits[0] = 0x41200000u;
    death->room = 3;
    death->spawn_room = -1;
    death->profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    death->max_health = 5;
    death->health = 0;
    death->state_flags = BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION;
    death->moblin_action = 20;
    death->spawn_angle_z = 7;
    death->death_proof_kind = 1u;
    const BlueWakeCoopTerminalEnemyTombstone retail_death = *death;

    const size_t size = bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &key_auth, &identities, &tombstones,
        bytes, sizeof(bytes));
    assert(size != 0u && bytes[9] == BLUEWAKE_COOP_SESSION_STORE_VERSION);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, size, &decoded_reducer, &decoded_world, &decoded_key_auth,
        &decoded_identities, &decoded_tombstones));
    assert(decoded_tombstones.count == 1u);
    assert(memcmp(&decoded_tombstones.records[0], death, sizeof(*death)) == 0);
    assert(decoded_key_auth.beedle_transaction_count == 2u);
    assert(memcmp(decoded_key_auth.beedle_transactions,
                  key_auth.beedle_transactions,
                  2u * sizeof(key_auth.beedle_transactions[0])) == 0);

    // Recreate the v20 layout with its original 52-byte terminal-enemy row.
    // This proves nonempty v20 tombstones still decode after later extensions.
    const size_t bomb_trailer = test_bomb_transaction_payload_size(bytes, size);
    const size_t enemy_trailer = test_terminal_enemy_payload_size(bytes, size);
    assert(bomb_trailer >= 2u && enemy_trailer == 2u + 65u);
    size_t v20_candidate_size = size;
    const size_t enemy_offset = size - bomb_trailer - enemy_trailer;
    const size_t runtime_identity_extension_offset = enemy_offset + 2u + 53u;
    memmove(bytes + runtime_identity_extension_offset,
            bytes + runtime_identity_extension_offset + 12u,
            size - runtime_identity_extension_offset - 12u);
    v20_candidate_size -= 12u;
    const size_t proof_kind_offset = enemy_offset + 2u + 52u;
    memmove(bytes + proof_kind_offset, bytes + proof_kind_offset + 1u,
            v20_candidate_size - proof_kind_offset - 1u);
    const size_t runtime_reward_trailer =
        test_runtime_reward_payload_size(bytes, v20_candidate_size - 1u);
    const size_t v20_tombstone_size =
        v20_candidate_size - 1u - runtime_reward_trailer;
    bytes[9] = 20u;
    const uint32_t v20_payload = (uint32_t)(v20_tombstone_size - 24u);
    bytes[14] = (uint8_t)(v20_payload >> 24);
    bytes[15] = (uint8_t)(v20_payload >> 16);
    bytes[16] = (uint8_t)(v20_payload >> 8);
    bytes[17] = (uint8_t)v20_payload;
    refresh_crc(bytes, v20_tombstone_size);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, v20_tombstone_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth, &decoded_identities, &decoded_tombstones));
    assert(decoded_tombstones.count == 1u &&
           decoded_tombstones.records[0].actor_id == death->actor_id &&
           decoded_tombstones.records[0].profile_name ==
               BLUEWAKE_COOP_MOBLIN_PROFILE &&
           decoded_tombstones.records[0].health == 0 &&
           decoded_tombstones.records[0].death_proof_kind == 0u);

    // A canonical zero-health proof persists a placed-enemy session
    // tombstone without claiming retail action or save-switch evidence.
    death->actor_id++;
    death->profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    death->state_flags = 0u;
    death->moblin_action = 0;
    death->bokoblin_action = 0;
    death->death_proof_kind = 2u;
    const size_t zero_health_size =
        bluewake_coop_session_store_encode_with_enemy_tombstones(
            &reducer, &world, &key_auth, &identities, &tombstones,
            bytes, sizeof(bytes));
    assert(zero_health_size != 0u);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, zero_health_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth, &decoded_identities, &decoded_tombstones));
    assert(decoded_tombstones.count == 1u &&
           decoded_tombstones.records[0].death_proof_kind == 2u &&
           decoded_tombstones.records[0].health == 0);

    // Keep persistence coverage aligned with the protocol's shared-health
    // profile table so adding an enemy cannot silently reintroduce a
    // hard-coded tombstone whitelist.
    static const uint16_t shared_enemy_profiles[] = {
        BLUEWAKE_COOP_BOKOBLIN_PROFILE,
        BLUEWAKE_COOP_MOBLIN_PROFILE,
        BLUEWAKE_COOP_KARGAROC_PROFILE,
        BLUEWAKE_COOP_BOKO_BABA_PROFILE,
        BLUEWAKE_COOP_PEAHAT_PROFILE,
        BLUEWAKE_COOP_STALFOS_PROFILE,
        BLUEWAKE_COOP_CHUCHU_PROFILE,
        BLUEWAKE_COOP_KEESE_PROFILE,
        BLUEWAKE_COOP_DARKNUT_PROFILE,
        BLUEWAKE_COOP_ARMOS_PROFILE,
        BLUEWAKE_COOP_WIZZROBE_PROFILE,
        BLUEWAKE_COOP_PIG_PROFILE,
        BLUEWAKE_COOP_MORTH_PROFILE,
        BLUEWAKE_COOP_REDEAD_PROFILE,
        BLUEWAKE_COOP_MAGTAIL_PROFILE,
        BLUEWAKE_COOP_GYORG_PROFILE,
        BLUEWAKE_COOP_MOLGERA_PROFILE,
    };
    for (size_t i = 0u; i < sizeof(shared_enemy_profiles) /
                                  sizeof(shared_enemy_profiles[0]); ++i) {
        assert(bluewake_coop_actor_profile_has_shared_enemy_state(
            shared_enemy_profiles[i]));
        death->actor_id = UINT64_C(0xABCD000000010000) + i;
        death->profile_name = shared_enemy_profiles[i];
        death->max_health = 5;
        death->health = 0;
        death->state_flags = 0u;
        death->bokoblin_action = 0;
        death->moblin_action = 0;
        death->darknut_action = 0;
        death->bokoblin_death_reaction_state = 0u;
        death->stalfos_death_switch_proof = 0u;
        death->stalfos_death_switch_id = 0u;
        death->stalfos_death_switch_room = 0u;
        death->death_proof_kind = 2u;
        const size_t profile_size =
            bluewake_coop_session_store_encode_with_enemy_tombstones(
                &reducer, &world, &key_auth, &identities, &tombstones,
                bytes, sizeof(bytes));
        assert(profile_size != 0u);
        assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
            bytes, profile_size, &decoded_reducer, &decoded_world,
            &decoded_key_auth, &decoded_identities, &decoded_tombstones));
        assert(decoded_tombstones.count == 1u &&
               decoded_tombstones.records[0].profile_name ==
                   shared_enemy_profiles[i] &&
               decoded_tombstones.records[0].death_proof_kind == 2u);
    }
    BlueWakeCoopTerminalEnemyLedger invalid = tombstones;
    invalid.records[0].moblin_action = 20;
    assert(bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &key_auth, &identities, &invalid,
        NULL, 0u) == 0u);
    *death = retail_death;

    invalid = tombstones;
    invalid.records[0].moblin_action = 19;
    assert(bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &key_auth, &identities, &invalid,
        NULL, 0u) == 0u);
    invalid = tombstones;
    invalid.count = 2u;
    invalid.records[1] = invalid.records[0];
    assert(bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &key_auth, &identities, &invalid,
        NULL, 0u) == 0u);

    BlueWakeCoopSessionKeyAuth invalid_auth = key_auth;
    invalid_auth.beedle_transactions[0].quantity = 0u;
    assert(bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &invalid_auth, &identities, &tombstones,
        NULL, 0u) == 0u);

    // Runtime Moblin deaths survive restart only with a server-issued stable
    // identity; an arbitrary runtime actor ID must not enter the durable file.
    memset(&identities, 0, sizeof(identities));
    memset(&tombstones, 0, sizeof(tombstones));
    BlueWakeCoopTerminalEnemyTombstone* runtime_death =
        &tombstones.records[0];
    runtime_death->parameters = 0x76543210u;
    memcpy(runtime_death->stage_name, "sea", 3u);
    runtime_death->spawn_position_bits[0] = 0x41200000u;
    runtime_death->room = 3;
    runtime_death->spawn_room = 0;
    runtime_death->profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    runtime_death->max_health = 5;
    runtime_death->health = 0;
    runtime_death->death_proof_kind = 2u;
    runtime_death->runtime_created = 1u;
    runtime_death->parent_is_root = 1u;
    runtime_death->runtime_spawn_ordinal = 4u;
    const uint64_t runtime_signature = bluewake_coop_runtime_actor_id(
        runtime_death->stage_name, runtime_death->spawn_room,
        runtime_death->profile_name, runtime_death->parameters,
        runtime_death->spawn_position_bits);
    runtime_death->actor_id = bluewake_coop_runtime_actor_instance_id(
        runtime_signature, runtime_death->runtime_spawn_ordinal);
    tombstones.count = 1u;
    identities.count = 1u;
    identities.records[0].signature_id = runtime_signature;
    identities.records[0].actor_id = runtime_death->actor_id;
    identities.records[0].spawn_ordinal =
        runtime_death->runtime_spawn_ordinal;
    const size_t runtime_size =
        bluewake_coop_session_store_encode_with_enemy_tombstones(
            &reducer, &world, &key_auth, &identities, &tombstones,
            bytes, sizeof(bytes));
    assert(runtime_size != 0u &&
           bytes[9] == BLUEWAKE_COOP_SESSION_STORE_VERSION);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, runtime_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth, &decoded_identities, &decoded_tombstones));
    assert(decoded_tombstones.count == 1u &&
           decoded_tombstones.records[0].runtime_created == 1u &&
           decoded_tombstones.records[0].runtime_spawn_ordinal == 4u &&
           decoded_tombstones.records[0].actor_id == runtime_death->actor_id);

    // Runtime Keese has no shared action-state payload. Its strict zero-HP
    // tombstone is durable only when paired with its server-issued identity.
    runtime_death->profile_name = BLUEWAKE_COOP_KEESE_PROFILE;
    const uint64_t runtime_keese_signature = bluewake_coop_runtime_actor_id(
        runtime_death->stage_name, runtime_death->spawn_room,
        runtime_death->profile_name, runtime_death->parameters,
        runtime_death->spawn_position_bits);
    runtime_death->actor_id = bluewake_coop_runtime_actor_instance_id(
        runtime_keese_signature, runtime_death->runtime_spawn_ordinal);
    identities.records[0].signature_id = runtime_keese_signature;
    identities.records[0].actor_id = runtime_death->actor_id;
    const size_t runtime_keese_size =
        bluewake_coop_session_store_encode_with_enemy_tombstones(
            &reducer, &world, &key_auth, &identities, &tombstones,
            bytes, sizeof(bytes));
    assert(runtime_keese_size != 0u);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, runtime_keese_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth, &decoded_identities, &decoded_tombstones));
    assert(decoded_tombstones.count == 1u &&
           decoded_tombstones.records[0].profile_name ==
               BLUEWAKE_COOP_KEESE_PROFILE &&
           decoded_tombstones.records[0].death_proof_kind == 2u &&
           decoded_tombstones.records[0].actor_id == runtime_death->actor_id);
    BlueWakeCoopRuntimeIdentityLedger forged_identity = identities;
    forged_identity.records[0].actor_id++;
    assert(bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &key_auth, &forged_identity, &tombstones,
        NULL, 0u) == 0u);
    memset(&identities, 0, sizeof(identities));
    memset(&tombstones, 0, sizeof(tombstones));

    // Version 20 adds the audited event-register payload. Strip it to recover
    // the v19 layout; with an empty Beedle ledger that payload is also a valid
    // v18 fixture. Remove each empty count trailer for v17 and v16.
    memset(&tombstones, 0, sizeof(tombstones));
    memset(key_auth.beedle_transactions, 0,
           sizeof(key_auth.beedle_transactions));
    key_auth.beedle_transaction_count = 0u;
    const size_t v20_size = bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &key_auth, &identities, &tombstones,
        bytes, sizeof(bytes));
    assert(v20_size >= 30u && bytes[9] == BLUEWAKE_COOP_SESSION_STORE_VERSION &&
           bytes[v20_size - 1u] == 0u);
    const size_t shared_register_offset = 24u +
        BLUEWAKE_COOP_PROGRESS_OR_BYTES +
        BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES +
        BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES + 3u +
        BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS;
    const size_t empty_runtime_reward_trailer =
        test_runtime_reward_payload_size(bytes, v20_size);
    const size_t v18_size = v20_size - empty_runtime_reward_trailer -
        BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS;
    memmove(bytes + shared_register_offset,
            bytes + shared_register_offset +
                BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS,
            v20_size - shared_register_offset -
                BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS -
                empty_runtime_reward_trailer);
    uint32_t payload = (uint32_t)(v18_size - 24u);
    bytes[14] = (uint8_t)(payload >> 24);
    bytes[15] = (uint8_t)(payload >> 16);
    bytes[16] = (uint8_t)(payload >> 8);
    bytes[17] = (uint8_t)payload;
    bytes[9] = 18u;
    refresh_crc(bytes, v18_size);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, v18_size, &decoded_reducer, &decoded_world, &decoded_key_auth,
        &decoded_identities, &decoded_tombstones));
    const size_t v17_size = v18_size - 2u;
    bytes[9] = 17u;
    payload = (uint32_t)(v17_size - 24u);
    bytes[14] = (uint8_t)(payload >> 24);
    bytes[15] = (uint8_t)(payload >> 16);
    bytes[16] = (uint8_t)(payload >> 8);
    bytes[17] = (uint8_t)payload;
    refresh_crc(bytes, v17_size);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, v17_size, &decoded_reducer, &decoded_world, &decoded_key_auth,
        &decoded_identities, &decoded_tombstones));
    const size_t v16_size = v17_size - 2u;
    bytes[9] = 16u;
    payload = (uint32_t)(v16_size - 24u);
    bytes[14] = (uint8_t)(payload >> 24);
    bytes[15] = (uint8_t)(payload >> 16);
    bytes[16] = (uint8_t)(payload >> 8);
    bytes[17] = (uint8_t)payload;
    refresh_crc(bytes, v16_size);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, v16_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth, &decoded_identities, &decoded_tombstones));
    bytes[9] = 15u;
    refresh_crc(bytes, v16_size);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, v16_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth, &decoded_identities, &decoded_tombstones));
    assert(decoded_tombstones.count == 0u);
}

static void test_maximum_terminal_enemy_and_bomb_ledgers_fit_store_bound(void) {
    static BlueWakeCoopProgressReducer reducer, decoded_reducer;
    static BlueWakeCoopWorldState world, decoded_world;
    static BlueWakeCoopSessionKeyAuth key_auth, decoded_key_auth;
    static BlueWakeCoopRuntimeIdentityLedger identities, decoded_identities;
    static BlueWakeCoopTerminalEnemyLedger tombstones, decoded_tombstones;
    static uint8_t bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_world_state_init(&world);
    memset(&key_auth, 0, sizeof(key_auth));
    memset(&identities, 0, sizeof(identities));
    memset(&tombstones, 0, sizeof(tombstones));
    key_auth.bomb_transaction_count =
        BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY;
    for (uint16_t i = 0u; i < key_auth.bomb_transaction_count; ++i) {
        key_auth.bomb_transactions[i] = (BlueWakeCoopBombTxnRecord){
            .operation_id = (uint64_t)i + 1u,
            .before_sequence = (uint64_t)i + 1u,
            .before_count = 1u,
            .slot = (uint8_t)(i % BLUEWAKE_COOP_PLAYERS),
            .state = BLUEWAKE_COOP_BOMB_TXN_CANCELLED,
        };
    }
    key_auth.bomb_transactions[0].state =
        BLUEWAKE_COOP_BOMB_TXN_RESERVED;
    key_auth.bomb_transactions[1] = (BlueWakeCoopBombTxnRecord){
        .operation_id = 2u,
        .before_sequence = 2u,
        .after_sequence = 3u,
        .before_count = 1u,
        .after_count = 0u,
        .slot = 1u,
        .state = BLUEWAKE_COOP_BOMB_TXN_COMMITTED,
    };
    key_auth.beedle_transaction_count =
        BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY;
    for (uint16_t i = 0u; i < key_auth.beedle_transaction_count; ++i) {
        key_auth.beedle_transactions[i] =
            (BlueWakeCoopBeedleTxnRecord){
                .operation_id = (uint64_t)i + 1u,
                .price = 1u,
                .before_rupees = 100u,
                .after_rupees = i == 1u ? 99u : 0u,
                .message_id = 0x0F45u,
                .item_id = 0x31u,
                .quantity = 1u,
                .kind = BLUEWAKE_COOP_BEEDLE_OPERATION_BUY,
                .slot = (uint8_t)(i % BLUEWAKE_COOP_PLAYERS),
                .state = i == 0u ? BLUEWAKE_COOP_BEEDLE_TXN_RESERVED :
                    i == 1u ? BLUEWAKE_COOP_BEEDLE_TXN_COMMITTED :
                              BLUEWAKE_COOP_BEEDLE_TXN_CANCELLED,
            };
    }
    tombstones.count = BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY;
    for (uint16_t i = 0u; i < tombstones.count; ++i) {
        BlueWakeCoopTerminalEnemyTombstone* death =
            &tombstones.records[i];
        death->actor_id = UINT64_C(0xAABBCCDD00000000) + i;
        death->parameters = i;
        memcpy(death->stage_name, "sea", 3u);
        death->spawn_position_bits[0] = 0x41200000u + i;
        death->room = (int8_t)(i % 64u);
        death->spawn_room = -1;
        death->profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
        death->max_health = 5;
        death->health = 0;
        death->state_flags = BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION;
        death->moblin_action = 20;
        death->spawn_angle_z = 7;
    }

    const size_t needed = bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &key_auth, &identities, &tombstones, NULL, 0u);
    assert(needed != 0u);
    assert(needed <= bluewake_coop_session_store_max_size());
    assert(needed <= sizeof(bytes));
    assert(bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &key_auth, &identities, &tombstones,
        bytes, sizeof(bytes)) == needed);
    assert(bluewake_coop_session_store_decode_with_enemy_tombstones(
        bytes, needed, &decoded_reducer, &decoded_world, &decoded_key_auth,
        &decoded_identities, &decoded_tombstones));
    assert(decoded_tombstones.count ==
           BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY);
    assert(decoded_tombstones.records[
        BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY - 1u].actor_id ==
        tombstones.records[BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY -
                           1u].actor_id);
    assert(decoded_key_auth.bomb_transaction_count ==
           BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY);
    assert(decoded_key_auth.bomb_transactions[
        BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY - 1u].operation_id ==
        key_auth.bomb_transactions[
            BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY - 1u].operation_id);
    assert(decoded_key_auth.beedle_transaction_count ==
           BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY);
    assert(memcmp(&decoded_key_auth.beedle_transactions[
                      BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY - 1u],
                  &key_auth.beedle_transactions[
                      BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY - 1u],
                  sizeof(BlueWakeCoopBeedleTxnRecord)) == 0);
    assert(decoded_key_auth.bomb_transactions[0].state ==
           BLUEWAKE_COOP_BOMB_TXN_RESERVED);
    assert(decoded_key_auth.bomb_transactions[1].state ==
           BLUEWAKE_COOP_BOMB_TXN_COMMITTED &&
           decoded_key_auth.bomb_transactions[1].after_sequence == 3u);
}

static void init_reconnect_progress(BlueWakeCoopProgress* progress,
                                    uint8_t slot, uint32_t epoch,
                                    uint32_t sample) {
    memset(progress, 0, sizeof(*progress));
    memset(progress->item_slots, 0xFF, sizeof(progress->item_slots));
    memset(progress->bag_items, 0xFF, sizeof(progress->bag_items));
    progress->ready = 1u;
    progress->inventory_key_sequence[slot] =
        ((uint64_t)epoch << 32u) | sample;
}

static uint8_t find_test_bag_count(const BlueWakeCoopProgress* progress,
                                   uint8_t bag, uint8_t item) {
    const uint32_t start = (uint32_t)bag * BLUEWAKE_COOP_PROGRESS_BAG_SLOTS;
    for (uint32_t i = start;
         i < start + BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++i) {
        if (progress->bag_items[i] == item)
            return progress->bag_counts[i];
    }
    return 0u;
}

static void assert_reconnect_canonical(
    const BlueWakeCoopProgressReducer* reducer,
    const uint8_t* item_slots, uint16_t rupees, uint8_t arrows,
    uint8_t stage_keys, uint8_t bag_count) {
    assert(memcmp(reducer->canonical.item_slots, item_slots,
                  BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS) == 0);
    assert(reducer->canonical.rupees == rupees);
    assert(reducer->canonical.resources[0] == arrows);
    assert(reducer->canonical.stage_keys[2] == stage_keys);
    assert(find_test_bag_count(&reducer->canonical, 0u, 0x10u) == bag_count);
}

static void test_two_player_inventory_reconnect_round_trip(void) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopProgressReducer restored;
    static BlueWakeCoopWorldState world;
    static BlueWakeCoopWorldState restored_world;
    static BlueWakeCoopSessionKeyAuth key_auth;
    static BlueWakeCoopSessionKeyAuth restored_key_auth;
    static BlueWakeCoopProgress snapshot;
    static uint8_t bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    static uint8_t expected_slots[BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS];

    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_world_state_init(&world);

    // Both players establish the same session inventory baseline. The second
    // player's matching bag stack must be recognized as already represented.
    init_reconnect_progress(&snapshot, 0u, 10u, 1u);
    snapshot.item_slots[0] = 0x20u;
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 4u;
    snapshot.rupees = 100u;
    snapshot.resources[0] = 10u;
    snapshot.capacities[2] = 30u;
    snapshot.stage_keys[2] = 3u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);

    init_reconnect_progress(&snapshot, 1u, 10u, 1u);
    snapshot.item_slots[0] = 0x20u;
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 4u;
    snapshot.rupees = 100u;
    snapshot.resources[0] = 10u;
    snapshot.capacities[2] = 30u;
    snapshot.stage_keys[2] = 3u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &snapshot);

    // Each player's accepted deltas contribute once to the shared reducer.
    init_reconnect_progress(&snapshot, 0u, 10u, 2u);
    snapshot.item_slots[0] = 0x20u;
    snapshot.item_slots[1] = 0x30u;
    snapshot.item_slot_dirty_mask = 1u << 1u;
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 5u;
    snapshot.bag_dirty_mask = 1u;
    snapshot.rupees = 110u;
    snapshot.rupees_dirty = 1u;
    snapshot.resources[0] = 12u;
    snapshot.resource_dirty_mask = 1u;
    snapshot.stage_keys[2] = 2u;
    snapshot.stage_key_dirty_mask = 1u << 2u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);

    init_reconnect_progress(&snapshot, 1u, 10u, 2u);
    snapshot.item_slots[0] = 0x20u;
    snapshot.item_slots[1] = 0x30u;
    snapshot.item_slots[2] = 0x31u;
    snapshot.item_slot_dirty_mask = 1u << 2u;
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 6u;
    snapshot.bag_dirty_mask = 1u;
    snapshot.rupees = 120u;
    snapshot.rupees_dirty = 1u;
    snapshot.resources[0] = 9u;
    snapshot.resource_dirty_mask = 1u;
    snapshot.stage_keys[2] = 4u;
    snapshot.stage_key_dirty_mask = 1u << 2u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &snapshot);

    memcpy(expected_slots, reducer.canonical.item_slots,
           sizeof(expected_slots));
    assert(expected_slots[0] == 0x20u && expected_slots[1] == 0x30u &&
           expected_slots[2] == 0x31u);
    assert_reconnect_canonical(&reducer, expected_slots, 130u, 11u, 3u, 7u);

    const size_t size = bluewake_coop_session_store_encode(
        &reducer, &world, &key_auth, bytes, sizeof(bytes));
    assert(size != 0u);
    assert(bluewake_coop_session_store_decode(
        bytes, size, &restored, &restored_world, &restored_key_auth));
    assert(restored.last_inventory_key_sequence[0] ==
           (((uint64_t)10u << 32u) | 2u));
    assert(restored.last_inventory_key_sequence[1] ==
           (((uint64_t)10u << 32u) | 2u));
    assert((restored.player_initialized_mask & 0x03u) == 0x03u);
    assert_reconnect_canonical(&restored, expected_slots, 130u, 11u, 3u, 7u);

    // A delayed snapshot from the old connection epoch must not roll back or
    // re-add mutable inventory after restart. Disconnect reset clears local
    // baselines but preserves the persisted sequence watermarks.
    bluewake_coop_progress_reducer_reset_player(&restored, 0u);
    bluewake_coop_progress_reducer_reset_player(&restored, 1u);
    init_reconnect_progress(&snapshot, 0u, 9u, UINT32_MAX);
    snapshot.item_slots[0] = 0x20u;
    snapshot.item_slots[1] = 0x10u;
    snapshot.item_slot_dirty_mask = 1u << 1u;
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 1u;
    snapshot.bag_dirty_mask = 1u;
    snapshot.rupees = 1u;
    snapshot.rupees_dirty = 1u;
    snapshot.resources[0] = 0u;
    snapshot.resource_dirty_mask = 1u;
    snapshot.stage_keys[2] = 0u;
    snapshot.stage_key_dirty_mask = 1u << 2u;
    bluewake_coop_progress_reducer_merge(&restored, 0u, &snapshot);

    init_reconnect_progress(&snapshot, 1u, 9u, UINT32_MAX);
    snapshot.item_slots[0] = 0x20u;
    snapshot.item_slots[2] = 0x10u;
    snapshot.item_slot_dirty_mask = 1u << 2u;
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 1u;
    snapshot.bag_dirty_mask = 1u;
    snapshot.rupees = 1u;
    snapshot.rupees_dirty = 1u;
    snapshot.resources[0] = 0u;
    snapshot.resource_dirty_mask = 1u;
    snapshot.stage_keys[2] = 0u;
    snapshot.stage_key_dirty_mask = 1u << 2u;
    bluewake_coop_progress_reducer_merge(&restored, 1u, &snapshot);
    assert_reconnect_canonical(&restored, expected_slots, 130u, 11u, 3u, 7u);

    // Fresh epoch baselines reflect each game's currently applied shared
    // state. Repeating them must seed connection-local baselines only, not
    // duplicate bag quantities or apply the same rupee/key/resource values.
    init_reconnect_progress(&snapshot, 0u, 11u, 1u);
    memcpy(snapshot.item_slots, expected_slots, sizeof(expected_slots));
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 5u;
    snapshot.rupees = 110u;
    snapshot.resources[0] = 12u;
    snapshot.stage_keys[2] = 2u;
    bluewake_coop_progress_reducer_merge(&restored, 0u, &snapshot);
    bluewake_coop_progress_reducer_merge(&restored, 0u, &snapshot);

    init_reconnect_progress(&snapshot, 1u, 11u, 1u);
    memcpy(snapshot.item_slots, expected_slots, sizeof(expected_slots));
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 6u;
    snapshot.rupees = 120u;
    snapshot.resources[0] = 9u;
    snapshot.stage_keys[2] = 4u;
    bluewake_coop_progress_reducer_merge(&restored, 1u, &snapshot);
    bluewake_coop_progress_reducer_merge(&restored, 1u, &snapshot);
    assert_reconnect_canonical(&restored, expected_slots, 130u, 11u, 3u, 7u);

    // Subsequent post-reconnect changes from both players are real deltas and
    // must be added exactly once on top of the restored canonical state.
    init_reconnect_progress(&snapshot, 0u, 11u, 2u);
    memcpy(snapshot.item_slots, expected_slots, sizeof(expected_slots));
    snapshot.item_slots[3] = 0x40u;
    snapshot.item_slot_dirty_mask = 1u << 3u;
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 6u;
    snapshot.bag_dirty_mask = 1u;
    snapshot.rupees = 115u;
    snapshot.rupees_dirty = 1u;
    snapshot.resources[0] = 13u;
    snapshot.resource_dirty_mask = 1u;
    snapshot.stage_keys[2] = 1u;
    snapshot.stage_key_dirty_mask = 1u << 2u;
    bluewake_coop_progress_reducer_merge(&restored, 0u, &snapshot);

    init_reconnect_progress(&snapshot, 1u, 11u, 2u);
    memcpy(snapshot.item_slots, expected_slots, sizeof(expected_slots));
    snapshot.item_slots[4] = 0x41u;
    snapshot.item_slot_dirty_mask = 1u << 4u;
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 7u;
    snapshot.bag_dirty_mask = 1u;
    snapshot.rupees = 125u;
    snapshot.rupees_dirty = 1u;
    snapshot.resources[0] = 11u;
    snapshot.resource_dirty_mask = 1u;
    snapshot.stage_keys[2] = 5u;
    snapshot.stage_key_dirty_mask = 1u << 2u;
    bluewake_coop_progress_reducer_merge(&restored, 1u, &snapshot);

    memcpy(expected_slots, restored.canonical.item_slots,
           sizeof(expected_slots));
    assert(expected_slots[3] == 0x40u && expected_slots[4] == 0x41u);
    assert_reconnect_canonical(&restored, expected_slots, 140u, 14u, 3u, 9u);
}

static void test_runtime_reward_drop_survives_store_restart_and_v21_decodes(void) {
    static BlueWakeCoopProgressReducer reducer, decoded_reducer;
    static BlueWakeCoopWorldState world, decoded_world;
    static BlueWakeCoopSessionKeyAuth key_auth, decoded_key_auth;
    static BlueWakeCoopRuntimeIdentityLedger identities, decoded_identities;
    static BlueWakeCoopTerminalEnemyLedger tombstones, decoded_tombstones;
    static BlueWakeCoopRuntimeRewardLedger rewards, decoded_rewards;
    static uint8_t bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];

    memset(&key_auth, 0, sizeof(key_auth));
    memset(&identities, 0, sizeof(identities));
    memset(&tombstones, 0, sizeof(tombstones));
    memset(&rewards, 0, sizeof(rewards));
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_world_state_init(&world);

    BlueWakeCoopActorSnapshot* drop = &rewards.records[0];
    drop->revision = 7u;
    drop->profile_name = BLUEWAKE_COOP_ITEM_PROFILE;
    drop->parameters = 1u;
    memcpy(drop->stage_name, "sea", 3u);
    drop->room = 0;
    drop->active = 1u;
    drop->spawn_room = 0;
    drop->runtime_created = 1u;
    drop->parent_is_root = 1u;
    for (unsigned axis = 0u; axis < 3u; ++axis)
        drop->scale_bits[axis] = UINT32_C(0x3F800000);
    const uint64_t signature = bluewake_coop_runtime_actor_id(
        drop->stage_name, drop->spawn_room, drop->profile_name,
        drop->parameters, drop->spawn_position_bits);
    assert(signature != 0u);
    drop->actor_id = bluewake_coop_runtime_actor_instance_id(signature, 0u);
    assert(drop->actor_id != 0u);
    rewards.count = 1u;

    const size_t size = bluewake_coop_session_store_encode_with_runtime_rewards(
        &reducer, &world, &key_auth, &identities, &tombstones, &rewards,
        bytes, sizeof(bytes));
    assert(size != 0u && bytes[9] == BLUEWAKE_COOP_SESSION_STORE_VERSION);
    assert(bluewake_coop_session_store_decode_with_runtime_rewards(
        bytes, size, &decoded_reducer, &decoded_world, &decoded_key_auth,
        &decoded_identities, &decoded_tombstones, &decoded_rewards));
    assert(decoded_rewards.count == 1u);
    assert(decoded_rewards.records[0].actor_id == drop->actor_id);
    assert(decoded_rewards.records[0].revision == drop->revision);
    assert(decoded_rewards.records[0].profile_name ==
           BLUEWAKE_COOP_ITEM_PROFILE);
    assert(decoded_rewards.records[0].active == 1u &&
           decoded_rewards.records[0].runtime_created == 1u);
    assert(memcmp(decoded_rewards.records[0].stage_name, "sea", 3u) == 0);

    // A persisted pickup claim and the formerly active reward may coexist in
    // the codec; the server filters that identity before restoring its actor.
    BlueWakeCoopWorldObject* claim = &world.objects[0];
    memset(claim, 0, sizeof(*claim));
    claim->entity_id = drop->actor_id;
    claim->revision = 1u;
    claim->kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    memcpy(claim->stage_name, "sea", 3u);
    world.object_count = 1u;
    const size_t claimed_size =
        bluewake_coop_session_store_encode_with_runtime_rewards(
            &reducer, &world, &key_auth, &identities, &tombstones, &rewards,
            bytes, sizeof(bytes));
    assert(claimed_size != 0u);
    assert(bluewake_coop_session_store_decode_with_runtime_rewards(
        bytes, claimed_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth, &decoded_identities, &decoded_tombstones,
        &decoded_rewards));
    assert(decoded_world.objects[0].kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM);
    assert(decoded_rewards.count == 1u);

    // The durable reward ledger must hold every actor slot from every
    // simulator shard, not silently cap at a small fraction of the shared
    // world. Encode and restore its full configured capacity.
    for (uint16_t ordinal = 1u;
         ordinal < BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY;
         ++ordinal) {
        rewards.records[ordinal] = rewards.records[0];
        rewards.records[ordinal].runtime_spawn_ordinal = ordinal;
        rewards.records[ordinal].actor_id =
            bluewake_coop_runtime_actor_instance_id(signature, ordinal);
        assert(rewards.records[ordinal].actor_id != 0u);
    }
    rewards.count = BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY;
    bluewake_coop_world_state_init(&world);
    const size_t full_ledger_size =
        bluewake_coop_session_store_encode_with_runtime_rewards(
            &reducer, &world, &key_auth, &identities, &tombstones, &rewards,
            bytes, sizeof(bytes));
    assert(full_ledger_size != 0u &&
           full_ledger_size <= BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES);
    assert(bluewake_coop_session_store_decode_with_runtime_rewards(
        bytes, full_ledger_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth, &decoded_identities, &decoded_tombstones,
        &decoded_rewards));
    assert(decoded_rewards.count ==
           BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY);
    assert(decoded_rewards.records[
               BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY - 1u].actor_id ==
           rewards.records[BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY - 1u]
               .actor_id);

    // Version 21 ended after the Beedle ledger. Remove the v24 identity rows
    // and v22 empty reward count trailer, then prove the prior format decodes.
    bluewake_coop_world_state_init(&world);
    const size_t current_size = bluewake_coop_session_store_encode_with_enemy_tombstones(
        &reducer, &world, &key_auth, &identities, &tombstones,
        bytes, sizeof(bytes));
    const size_t identity_trailer_size =
        BLUEWAKE_COOP_PLAYERS * 16u;
    assert(current_size >= identity_trailer_size + 2u &&
           bytes[9] == BLUEWAKE_COOP_SESSION_STORE_VERSION &&
           bytes[current_size - 2u] == 0u && bytes[current_size - 1u] == 0u);
    const size_t v21_size = current_size - identity_trailer_size - 2u;
    bytes[9] = 21u;
    const uint32_t payload = (uint32_t)(v21_size - 24u);
    bytes[14] = (uint8_t)(payload >> 24);
    bytes[15] = (uint8_t)(payload >> 16);
    bytes[16] = (uint8_t)(payload >> 8);
    bytes[17] = (uint8_t)payload;
    refresh_crc(bytes, v21_size);
    assert(bluewake_coop_session_store_decode_with_runtime_rewards(
        bytes, v21_size, &decoded_reducer, &decoded_world,
        &decoded_key_auth, &decoded_identities, &decoded_tombstones,
        &decoded_rewards));
    assert(decoded_rewards.count == 0u);
}

int main(void) {
    test_player_identity_v24_round_trip_and_v23_migration();
    test_two_player_inventory_reconnect_round_trip();
    test_door_spend_stage_name_validation();
    bluewake_coop_progress_reducer_init(&source);
    bluewake_coop_world_state_init(&source_world);

    source.canonical.ready = 1u;
    memset(source.canonical.item_slots, 0xFF,
           sizeof(source.canonical.item_slots));
    source.canonical.item_ownership_flags[5] = 0x04u;
    source.canonical.item_slots[0] = 0x20u;
    memset(source.canonical.bag_items, 0xFF,
           sizeof(source.canonical.bag_items));
    source.canonical.or_bytes[17] = 0xA5u;
    source.canonical.shared_event_registers[0] = 0x5Au;
    source.canonical.shared_event_registers[17] = 0x02u;
    source.canonical.shared_event_registers[19] = 0x07u;
    source.canonical.stage_keys[3] = 2u;
    source.canonical.rupees = 317u;
    source.canonical.inventory_key_sequence[0] = 99u;
    source.canonical.item_slot_dirty_mask = UINT32_MAX;
    source.canonical.switch_sample_ready = 1u;
    source_world.connection_generation[0] = 42u;
    memcpy(source_world.campaign_id, "BW-CAMPAIGN-TEST", 16u);
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        source_world.beedle_last_operation_id[slot] = slot + 100u;
    BlueWakeCoopPigFeedStartEvidence feed_start = {0};
    feed_start.pig_actor_id = 0xA11u;
    feed_start.bait_actor_id = 0xB11u;
    feed_start.revision = 1u;
    memcpy(feed_start.stage_name, "sea", 3u);
    feed_start.room_id = 0;
    feed_start.pig_active = 1u;
    feed_start.bait_active = 1u;
    feed_start.pig_feed_mode = 4u;
    feed_start.pig_feed_substate = 0x28u;
    feed_start.bait_is_esa = 1u;
    feed_start.pig_authority_slot = 1u;
    feed_start.authenticated_slot = 1u;
    assert(bluewake_coop_pig_feed_txn_start(
        &source_world.pig_feed_txns, &feed_start) ==
        BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    BlueWakeCoopPigCombatEvidence combat = {0};
    combat.pig_actor_id = 0xA11u;
    combat.target_player_actor_id = 0xC01u;
    combat.event_sequence = 1u;
    memcpy(combat.stage_name, "sea", 3u);
    combat.room_id = 0;
    combat.outcome = BLUEWAKE_COOP_PIG_COMBAT_HIT;
    combat.pig_authority_slot = 1u;
    combat.target_player_slot = 2u;
    source_world.pig_feed_txns.combat_receipt_count =
        TEST_PIG_COMBAT_RECEIPT_COUNT;
    source_world.pig_feed_txns.combat_receipts[0].evidence = combat;
    combat.target_player_actor_id = 0xC02u;
    combat.event_sequence = 2u;
    combat.outcome = BLUEWAKE_COOP_PIG_COMBAT_BLOCK;
    combat.target_player_slot = 3u;
    source_world.pig_feed_txns.combat_receipts[1].evidence = combat;
    BlueWakeCoopPigFeedCompleteEvidence feed_complete = {0};
    feed_complete.pig_actor_id = feed_start.pig_actor_id;
    feed_complete.bait_actor_id = feed_start.bait_actor_id;
    feed_complete.revision = 2u;
    memcpy(feed_complete.stage_name, feed_start.stage_name,
           sizeof(feed_complete.stage_name));
    feed_complete.room_id = feed_start.room_id;
    feed_complete.pig_active = 1u;
    feed_complete.bait_active = 0u;
    feed_complete.pig_mode_before = 0x2Bu;
    feed_complete.pig_mode_after = 0x2Cu;
    feed_complete.pig_authority_slot = 1u;
    feed_complete.authenticated_slot = 1u;
    assert(bluewake_coop_pig_feed_txn_complete(
        &source_world.pig_feed_txns, &feed_complete) ==
        BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    feed_start.bait_actor_id = 0xB12u;
    feed_start.revision = 3u;
    assert(bluewake_coop_pig_feed_txn_start(
        &source_world.pig_feed_txns, &feed_start) ==
        BLUEWAKE_COOP_PIG_FEED_ACCEPTED);
    source.last_inventory_key_sequence[0] = (UINT64_C(42) << 32) | 9u;
    source.inventory_key_sequence_seen_mask = 1u;
    source.player_initialized_mask = 0x0Fu;

    // Unknown/non-whitelisted switch bits are filtered out instead of being
    // copied into the persisted cache.
    source.switch_stage_count = 1u;
    memcpy(source.switch_stages[0].stage_name, "Unknown", 7u);
    source.switch_stages[0].dan_switches[0] = 1u;

    source_world.object_count = 9u;
    set_scope(&source_world.objects[0], 0x1001u,
              BLUEWAKE_COOP_WORLD_TBOX_OPEN, "Dra09", 2);
    source_world.objects[0].revision = 4u;
    source_world.objects[0].value = 0x14Cu;
    source_world.objects[0].source_parameters = 0x12345678u;
    source_world.objects[0].tbox_dungeon_item_baseline_valid = true;
    source_world.objects[0].tbox_dungeon_item_baseline_sequence =
        (UINT64_C(42) << 32) | 8u;
    source_world.objects[0].tbox_dungeon_item_baseline_save_slot = 3u;
    source_world.objects[0].tbox_dungeon_item_receipt_pending = true;

    set_scope(&source_world.objects[1], 0x1007u,
              BLUEWAKE_COOP_WORLD_TBOX_OPEN, "M_Dai", 1);
    source_world.objects[1].value = 0x207u;
    source_world.objects[1].tbox_heart_baseline_valid = true;
    source_world.objects[1].tbox_heart_baseline_sequence =
        (UINT64_C(42) << 32) | 12u;
    source_world.objects[1].tbox_heart_baseline_maximum_health = 12u;
    source_world.objects[1].tbox_heart_item_number = 0x07u;
    source_world.objects[1].tbox_heart_receipt_pending = true;

    set_scope(&source_world.objects[2], 0x1008u,
              BLUEWAKE_COOP_WORLD_TBOX_OPEN, "Dra09", 3);
    source_world.objects[2].value = 0x115u;
    source_world.objects[2].tbox_small_key_receipt_committed = true;

    set_scope(&source_world.objects[3], 0x1002u,
              BLUEWAKE_COOP_WORLD_MUTABLE_STATE, "sea", 0);
    source_world.objects[3].value = 0xBEEFu;
    source_world.objects[3].revision = 8u;

    set_scope(&source_world.objects[4], 0x1003u,
              BLUEWAKE_COOP_WORLD_PICKUP_CLAIM, "sea", 0);
    source_world.objects[4].value = 0x201u;
    source_world.objects[4].pickup_award_receipt_committed = true;

    set_scope(&source_world.objects[5], 0x1004u,
              BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED, "M_Dai", 4);
    source_world.objects[5].value = 0x31u;
    source_world.objects[5].source_parameters =
        BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(0x3Cu, 0u);
    memcpy(source_key_auth.reward_stage_names[1][3], "M_Dai", 5u);
    source_key_auth.reward_counts[1][3] = 2u;
    source_key_auth.door_spend_counts[1][3] = 1u;
    source_key_auth.reward_after_sequences[1][3] =
        (UINT64_C(42) << 32) | 10u;
    source_key_auth.reward_after_stage_keys[1][3] = 3u;

    set_scope(&source_world.objects[6], 0x1005u,
              BLUEWAKE_COOP_WORLD_TBOX_OPEN, "Outset", 0);
    source_world.objects[6].value = 0x120u;
    source_world.objects[6].tbox_exact_receipt_pending = true;
    source_world.objects[6].tbox_exact_baseline_valid = true;
    source_world.objects[6].tbox_exact_baseline_sequence = 25u;
    source_world.objects[6].tbox_exact_item_number = 0x20u;
    source_world.objects[6].tbox_exact_kind =
        BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT;
    source_world.objects[6].tbox_exact_baseline_item_slot = 0xFFu;

    set_scope(&source_world.objects[7], 0x1006u,
              BLUEWAKE_COOP_WORLD_TBOX_OPEN, "Outset", 1);
    source_world.objects[7].value = 0x1B9u;
    source_world.objects[7].tbox_exact_receipt_committed = true;
    source_world.objects[7].tbox_exact_baseline_valid = true;
    source_world.objects[7].tbox_exact_baseline_sequence = 77u;
    source_world.objects[7].tbox_exact_item_number = 0xB9u;
    source_world.objects[7].tbox_exact_flag_byte = 0x35u;
    source_world.objects[7].tbox_exact_flag_mask = 0x08u;
    source_world.objects[7].tbox_exact_kind =
        BLUEWAKE_COOP_PICKUP_RECEIPT_EVENT_FLAG;

    set_scope(&source_world.objects[8], 0x1009u,
              BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE, "sea", 0);
    source_world.objects[8].value =
        BLUEWAKE_COOP_MOVEBOX_PATH_PACK(1u, 0u, true);
    source_world.objects[8].source_parameters = 0x02001500u;
    source_world.objects[8].revision = 3u;

    const size_t needed = bluewake_coop_session_store_encode(
        &source, &source_world, &source_key_auth, NULL, 0u);
    assert(needed != 0u);
    assert(needed <= bluewake_coop_session_store_max_size());
    assert(bluewake_coop_session_store_encode(
        &source, &source_world, &source_key_auth,
        main_bytes, sizeof(main_bytes)) == needed);
    assert(main_bytes[8] == 0x0Fu);
    test_legacy_tbox_decode(main_bytes, needed, 1u);
    test_legacy_tbox_decode(main_bytes, needed, 2u);
    test_legacy_version_decode(main_bytes, needed, 3u);
    test_legacy_version_decode(main_bytes, needed, 4u);
    test_legacy_version_decode(main_bytes, needed, 5u);
    test_legacy_version_decode(main_bytes, needed, 6u);
    test_legacy_version_decode(main_bytes, needed, 7u);
    test_legacy_version_decode(main_bytes, needed, 8u);
    test_legacy_version_decode(main_bytes, needed, 11u);
    test_legacy_version_decode(main_bytes, needed, 12u);

    memset(&restored, 0xA7, sizeof(restored));
    memset(&restored_world, 0xB8, sizeof(restored_world));
    memset(&restored_key_auth, 0xC9, sizeof(restored_key_auth));
    assert(bluewake_coop_session_store_decode(
        main_bytes, needed, &restored, &restored_world, &restored_key_auth));
    assert(restored.canonical.ready == 1u);
    assert(restored.canonical.or_bytes[17] == 0xA5u);
    assert(restored.canonical.shared_event_registers[0] == 0x5Au);
    assert(restored.canonical.shared_event_registers[17] == 0x02u);
    assert(restored.canonical.shared_event_registers[19] == 0x07u);
    assert(restored.canonical.item_ownership_flags[5] == 0x04u);
    assert(restored.canonical.item_slots[0] == 0x20u);
    assert(restored.canonical.stage_keys[3] == 2u);
    assert(restored.canonical.rupees == 317u);
    assert(restored.canonical.inventory_key_sequence[0] == 0u);
    assert(restored.canonical.item_slot_dirty_mask == 0u);
    assert(restored.canonical.switch_sample_ready == 0u);
    assert(restored.switch_stage_count == 0u);
    assert(restored.inventory_key_sequence_seen_mask == 1u);
    assert(restored.player_initialized_mask == 0x0Fu);
    assert(restored.last_inventory_key_sequence[0] ==
           ((UINT64_C(42) << 32) | 9u));

    // Simulate a server restart followed by player 1 reconnecting with a
    // stale save that still contains a bag item already cleared canonically.
    // The persisted initialized marker makes this a baseline, not a new grant.
    bluewake_coop_progress_reducer_reset_player(&restored, 0u);
    BlueWakeCoopProgress stale_reconnect = {0};
    memset(stale_reconnect.item_slots, 0xFF,
           sizeof(stale_reconnect.item_slots));
    memset(stale_reconnect.bag_items, 0xFF,
           sizeof(stale_reconnect.bag_items));
    stale_reconnect.ready = 1u;
    stale_reconnect.inventory_key_sequence[0] = 1u;
    stale_reconnect.item_slots[0] = 0x30u;
    stale_reconnect.item_slot_dirty_mask = 1u;
    stale_reconnect.bag_items[0] = 0x10u;
    stale_reconnect.bag_counts[0] = 1u;
    bluewake_coop_progress_reducer_merge(&restored, 0u, &stale_reconnect);
    assert(restored.canonical.bag_items[0] == 0xFFu);
    assert(restored.canonical.bag_counts[0] == 0u);
    assert(restored.canonical.item_ownership_flags[5] == 0x04u);
    assert(restored.canonical.item_slots[0] == 0x20u);

    assert(restored_world.object_count == 9u);
    assert(restored_world.objects[0].kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN);
    assert(restored_world.objects[0].source_parameters == 0x12345678u);
    assert(!restored_world.objects[0].tbox_dungeon_item_receipt_committed);
    assert(restored_world.objects[0].tbox_dungeon_item_receipt_pending);
    assert(restored_world.objects[0].tbox_dungeon_item_baseline_valid);
    assert(restored_world.objects[0].tbox_dungeon_item_baseline_sequence ==
           ((UINT64_C(42) << 32) | 9u));
    assert(restored_world.objects[0].tbox_dungeon_item_baseline_save_slot == 3u);
    assert(restored_world.objects[1].tbox_heart_receipt_pending);
    assert(restored_world.objects[1].tbox_heart_baseline_valid);
    assert(restored_world.objects[1].tbox_heart_baseline_sequence ==
           ((UINT64_C(42) << 32) | 12u));
    assert(restored_world.objects[1].tbox_heart_baseline_maximum_health == 12u);
    assert(restored_world.objects[1].tbox_heart_item_number == 0x07u);
    assert(restored_world.objects[2].tbox_small_key_receipt_committed);
    assert(restored_world.objects[3].kind == BLUEWAKE_COOP_WORLD_MUTABLE_STATE);
    assert(restored_world.objects[3].value == 0xBEEFu);
    assert(restored_world.objects[4].kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM);
    assert(restored_world.objects[4].pickup_award_receipt_committed);
    assert(restored_world.objects[5].kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED);
    assert(restored_world.objects[5].source_parameters ==
           BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(0x3Cu, 0u));
    assert(restored_world.objects[6].tbox_exact_receipt_pending);
    assert(restored_world.objects[6].tbox_exact_baseline_valid);
    assert(restored_world.objects[6].tbox_exact_baseline_sequence ==
           ((UINT64_C(42) << 32) | 9u));
    assert(restored_world.objects[6].tbox_exact_item_number == 0x20u);
    assert(restored_world.objects[6].tbox_exact_kind ==
           BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT);
    assert(restored_world.objects[6].tbox_exact_baseline_item_slot == 0xFFu);
    assert(restored_world.objects[7].tbox_exact_receipt_committed);
    assert(restored_world.objects[7].tbox_exact_baseline_valid);
    assert(restored_world.objects[7].tbox_exact_baseline_sequence ==
           ((UINT64_C(42) << 32) | 9u));
    assert(restored_world.objects[7].tbox_exact_item_number == 0xB9u);
    assert(restored_world.objects[7].tbox_exact_flag_byte == 0x35u);
    assert(restored_world.objects[7].tbox_exact_flag_mask == 0x08u);
    assert(restored_world.objects[7].tbox_exact_kind ==
           BLUEWAKE_COOP_PICKUP_RECEIPT_EVENT_FLAG);
    assert(restored_world.objects[8].kind ==
           BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE);
    assert(restored_world.objects[8].entity_id == 0x1009u);
    assert(restored_world.objects[8].revision == 3u);
    assert(restored_world.objects[8].value ==
           BLUEWAKE_COOP_MOVEBOX_PATH_PACK(1u, 0u, true));
    assert(restored_world.objects[8].source_parameters == 0x02001500u);
    assert(restored_world.connection_generation[0] == 42u);
    assert(memcmp(restored_world.campaign_id,
                  "BW-CAMPAIGN-TEST", 16u) == 0);
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        assert(restored_world.beedle_last_operation_id[slot] == slot + 100u);
    assert(restored_world.pig_feed_txns.count == 2u);
    assert(restored_world.pig_feed_txns.records[0].state == 2u);
    assert(restored_world.pig_feed_txns.records[0].revision == 2u);
    assert(restored_world.pig_feed_txns.records[0].completion_mode_before ==
           0x2Bu);
    assert(restored_world.pig_feed_txns.records[0].completion_mode_after ==
           0x2Cu);
    assert(restored_world.pig_feed_txns.records[1].state == 1u);
    assert(restored_world.pig_feed_txns.records[1].revision == 3u);
    assert(restored_world.pig_feed_txns.records[1].bait_actor_id == 0xB12u);
    assert(restored_world.pig_feed_txns.combat_receipt_count ==
           TEST_PIG_COMBAT_RECEIPT_COUNT);
    assert(memcmp(restored_world.pig_feed_txns.combat_receipts,
                  source_world.pig_feed_txns.combat_receipts,
                  sizeof(source_world.pig_feed_txns.combat_receipts[0]) *
                      TEST_PIG_COMBAT_RECEIPT_COUNT) == 0);
    assert(restored_world.last_committed_event_id[0] == 0u);
    assert(restored_key_auth.reward_counts[1][3] == 2u);
    assert(memcmp(restored_key_auth.reward_stage_names[1][3], "M_Dai", 5u) == 0);
    assert(restored_key_auth.door_spend_counts[1][3] == 1u);
    assert(restored_key_auth.reward_after_sequences[1][3] ==
           ((UINT64_C(42) << 32) | 10u));
    assert(restored_key_auth.reward_after_stage_keys[1][3] == 3u);

    // A receipt that had already entered the pending state before the
    // restart cannot be replayed to create a second transaction. Its baseline
    // is advanced to the last accepted pre-restart sequence; the resumed
    // connection must use a newer persisted server generation to finish it.
    BlueWakeCoopWorldEvent replayed_receipt = {0};
    replayed_receipt.entity_id = restored_world.objects[0].entity_id;
    replayed_receipt.observed_revision = restored_world.objects[0].revision;
    replayed_receipt.kind = BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT;
    replayed_receipt.origin_slot = 0u;
    replayed_receipt.event_id = 1u;
    replayed_receipt.room = restored_world.objects[0].room;
    replayed_receipt.value = 0x4Cu;
    replayed_receipt.source_parameters =
        restored_world.objects[0].source_parameters;
    memcpy(replayed_receipt.stage_name,
           restored_world.objects[0].stage_name,
           sizeof(replayed_receipt.stage_name));
    bluewake_coop_world_state_set_connection_generation(
        &restored_world, 0u, 43u);
    BlueWakeCoopWorldEvent authoritative = {0};
    assert(bluewake_coop_world_state_apply(
        &restored_world, 0u, 43u, &replayed_receipt, &authoritative) ==
        BLUEWAKE_COOP_WORLD_DUPLICATE);

    BlueWakeCoopPickupReceipt pickup_receipt = {0};
    pickup_receipt.baseline_sequence =
        restored_world.objects[0].tbox_dungeon_item_baseline_sequence;
    pickup_receipt.item_id = 0x4Cu;
    pickup_receipt.owner_slot = 0u;
    pickup_receipt.flag_byte = 3u;
    pickup_receipt.flag_mask = 1u;
    pickup_receipt.kind = BLUEWAKE_COOP_PICKUP_RECEIPT_DUNGEON_ITEM;
    pickup_receipt.active = true;
    BlueWakeCoopProgress sample = {0};
    sample.ready = 1u;
    sample.or_bytes[BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET + 3u * 33u + 32u] = 1u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &pickup_receipt, &sample, 0u));
    sample.inventory_key_sequence[0] = (UINT64_C(42) << 32) | 9u;
    assert(!bluewake_coop_world_pickup_receipt_matches(
        &pickup_receipt, &sample, 0u));
    sample.inventory_key_sequence[0] = (UINT64_C(43) << 32) | 1u;
    assert(bluewake_coop_world_pickup_receipt_matches(
        &pickup_receipt, &sample, 0u));

    before_reducer = restored;
    before_world = restored_world;
    before_key_auth = restored_key_auth;
    memcpy(damaged_bytes, main_bytes, needed);
    size_t serialized_world_size = 0u;
    for (uint16_t i = 0u; i < source_world.object_count; ++i)
        if (source_world.objects[i].kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN)
            serialized_world_size += 70u;
        else if (source_world.objects[i].kind ==
                     BLUEWAKE_COOP_WORLD_MUTABLE_STATE ||
                 source_world.objects[i].kind ==
                     BLUEWAKE_COOP_WORLD_PICKUP_CLAIM ||
                 source_world.objects[i].kind ==
                     BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED ||
                 source_world.objects[i].kind ==
                     BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE)
            serialized_world_size += 31u;
    const size_t key_auth_entry_size = BLUEWAKE_COOP_STAGE_NAME_SIZE +
        2u + 1u + 8u + 1u;
    const size_t key_auth_start = 24u + test_progress_payload_size() +
        4u * 16u + 1u + BLUEWAKE_COOP_PLAYERS * 8u + 16u +
        serialized_world_size;
    const size_t invalid_sequence_offset = key_auth_start +
        (1u * BLUEWAKE_COOP_PROGRESS_STAGES + 3u) * key_auth_entry_size +
        BLUEWAKE_COOP_STAGE_NAME_SIZE + 2u + 1u;
    memset(damaged_bytes + invalid_sequence_offset, 0, 8u);
    refresh_crc(damaged_bytes, needed);
    assert(!bluewake_coop_session_store_decode(
        damaged_bytes, needed, &restored, &restored_world,
        &restored_key_auth));
    assert(memcmp(&restored, &before_reducer, sizeof(restored)) == 0);
    assert(memcmp(&restored_world, &before_world, sizeof(restored_world)) == 0);
    assert(memcmp(&restored_key_auth, &before_key_auth,
                  sizeof(restored_key_auth)) == 0);

    memcpy(damaged_bytes, main_bytes, needed);
    damaged_bytes[needed - 1u] ^= 0x80u;
    assert(!bluewake_coop_session_store_decode(
        damaged_bytes, needed, &restored, &restored_world,
        &restored_key_auth));
    assert(memcmp(&restored, &before_reducer, sizeof(restored)) == 0);
    assert(memcmp(&restored_world, &before_world, sizeof(restored_world)) == 0);
    assert(memcmp(&restored_key_auth, &before_key_auth,
                  sizeof(restored_key_auth)) == 0);

    memcpy(damaged_bytes, main_bytes, needed);
    damaged_bytes[9] = (uint8_t)(BLUEWAKE_COOP_SESSION_STORE_VERSION + 1u);
    assert(!bluewake_coop_session_store_decode(
        damaged_bytes, needed, &restored, &restored_world,
        &restored_key_auth));
    assert(memcmp(&restored, &before_reducer, sizeof(restored)) == 0);
    assert(memcmp(&restored_world, &before_world, sizeof(restored_world)) == 0);
    assert(memcmp(&restored_key_auth, &before_key_auth,
                  sizeof(restored_key_auth)) == 0);

    memcpy(damaged_bytes, main_bytes, needed);
    damaged_bytes[13] = (uint8_t)(damaged_bytes[13] + 1u); // count/payload mismatch
    assert(!bluewake_coop_session_store_decode(
        damaged_bytes, needed, &restored, &restored_world,
        &restored_key_auth));
    assert(memcmp(&restored, &before_reducer, sizeof(restored)) == 0);
    assert(memcmp(&restored_world, &before_world, sizeof(restored_world)) == 0);
    assert(memcmp(&restored_key_auth, &before_key_auth,
                  sizeof(restored_key_auth)) == 0);

    // Reject an impossible store count before reading any record bytes.
    memcpy(damaged_bytes, main_bytes, needed);
    damaged_bytes[22] = (uint8_t)(
        (BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY + 1u) >> 8);
    damaged_bytes[23] = (uint8_t)(
        BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY + 1u);
    assert(!bluewake_coop_session_store_decode(
        damaged_bytes, needed, &restored, &restored_world,
        &restored_key_auth));
    assert(memcmp(&restored_world, &before_world, sizeof(restored_world)) == 0);

    // A valid CRC must not make an invalid transaction state acceptable.
    memcpy(damaged_bytes, main_bytes, needed);
    const size_t identity_payload_size =
        test_runtime_identity_payload_size(main_bytes, needed);
    const size_t pending_payload_size =
        test_pending_pickup_payload_size(main_bytes, needed);
    const size_t enemy_payload_size =
        test_terminal_enemy_payload_size(main_bytes, needed);
    const size_t bomb_payload_size =
        test_bomb_transaction_payload_size(main_bytes, needed);
    const size_t feed_records_offset = needed - identity_payload_size -
        pending_payload_size - enemy_payload_size - bomb_payload_size -
        (2u + TEST_PIG_COMBAT_RECEIPT_COUNT * TEST_PIG_COMBAT_RECEIPT_SIZE) -
        source_world.pig_feed_txns.count * TEST_PIG_FEED_RECORD_SIZE;
    damaged_bytes[feed_records_offset + TEST_PIG_FEED_STATE_OFFSET] = 3u;
    refresh_crc(damaged_bytes, needed);
    assert(!bluewake_coop_session_store_decode(
        damaged_bytes, needed, &restored, &restored_world,
        &restored_key_auth));

    // The receipt count and each validated row are durable-format invariants.
    memcpy(damaged_bytes, main_bytes, needed);
    const size_t combat_rows_offset = feed_records_offset - 0u +
        source_world.pig_feed_txns.count * TEST_PIG_FEED_RECORD_SIZE;
    damaged_bytes[combat_rows_offset + 2u + 8u + 8u + 4u +
        BLUEWAKE_COOP_STAGE_NAME_SIZE + 4u] = 0x7Fu;
    refresh_crc(damaged_bytes, needed);
    assert(!bluewake_coop_session_store_decode(
        damaged_bytes, needed, &restored, &restored_world,
        &restored_key_auth));
    assert(memcmp(&restored_world, &before_world, sizeof(restored_world)) == 0);

    memcpy(damaged_bytes, main_bytes, needed);
    damaged_bytes[combat_rows_offset] = 0x04u;
    damaged_bytes[combat_rows_offset + 1u] = 0x01u;
    refresh_crc(damaged_bytes, needed);
    assert(!bluewake_coop_session_store_decode(
        damaged_bytes, needed, &restored, &restored_world,
        &restored_key_auth));
    assert(memcmp(&restored, &before_reducer, sizeof(restored)) == 0);
    assert(memcmp(&restored_world, &before_world, sizeof(restored_world)) == 0);
    assert(memcmp(&restored_key_auth, &before_key_auth,
                  sizeof(restored_key_auth)) == 0);

    static BlueWakeCoopWorldState invalid_world;
    invalid_world = source_world;
    invalid_world.pig_feed_txns.combat_receipts[0].evidence.target_player_slot = 0u;
    assert(bluewake_coop_session_store_encode(
        &source, &invalid_world, &source_key_auth, NULL, 0u) == 0u);
    invalid_world = source_world;
    invalid_world.pig_feed_txns.combat_receipt_count =
        BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY + 1u;
    assert(bluewake_coop_session_store_encode(
        &source, &invalid_world, &source_key_auth, NULL, 0u) == 0u);
    invalid_world = source_world;
    invalid_world.pig_feed_txns.combat_receipts[1].evidence.event_sequence = 1u;
    assert(bluewake_coop_session_store_encode(
        &source, &invalid_world, &source_key_auth, NULL, 0u) == 0u);
    assert(memcmp(&restored, &before_reducer, sizeof(restored)) == 0);
    assert(memcmp(&restored_world, &before_world, sizeof(restored_world)) == 0);
    assert(memcmp(&restored_key_auth, &before_key_auth,
                  sizeof(restored_key_auth)) == 0);

    // Duplicate bait identities are rejected, even when records otherwise
    // have valid states, scopes, and a recomputed checksum.
    memcpy(damaged_bytes, main_bytes, needed);
    memcpy(damaged_bytes + feed_records_offset + TEST_PIG_FEED_RECORD_SIZE +
               TEST_PIG_FEED_BAIT_OFFSET,
           damaged_bytes + feed_records_offset + TEST_PIG_FEED_BAIT_OFFSET,
           8u);
    refresh_crc(damaged_bytes, needed);
    assert(!bluewake_coop_session_store_decode(
        damaged_bytes, needed, &restored, &restored_world,
        &restored_key_auth));

    static BlueWakeCoopRuntimeIdentityLedger identities;
    memset(&identities, 0, sizeof(identities));
    identities.count = BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY;
    for (uint16_t i = 0u; i < identities.count; ++i) {
        identities.records[i].signature_id = UINT64_C(0x1122334455667788);
        identities.records[i].spawn_ordinal = i;
        identities.records[i].actor_id = bluewake_coop_runtime_actor_instance_id(
            identities.records[i].signature_id,
            identities.records[i].spawn_ordinal);
    }
    const size_t identity_size =
        bluewake_coop_session_store_encode_with_runtime_identities(
            &source, &source_world, &source_key_auth, &identities,
            identity_bytes, sizeof(identity_bytes));
    assert(identity_size != 0u);
    assert(identity_bytes[9] == BLUEWAKE_COOP_SESSION_STORE_VERSION);
    static BlueWakeCoopRuntimeIdentityLedger restored_identities;
    memset(&restored_identities, 0, sizeof(restored_identities));
    assert(bluewake_coop_session_store_decode_with_runtime_identities(
        identity_bytes, identity_size, &restored, &restored_world,
        &restored_key_auth, &restored_identities));
    assert(restored_identities.count == identities.count);
    assert(memcmp(restored_identities.records, identities.records,
                  identities.count * sizeof(identities.records[0])) == 0);
    // Existing server call sites can read v6 and intentionally discard ledger.
    assert(bluewake_coop_session_store_decode(
        identity_bytes, identity_size, &restored, &restored_world,
        &restored_key_auth));

    memcpy(damaged_bytes, identity_bytes, identity_size);
    const size_t identity_rows_offset = identity_size - 2u -
        identities.count * TEST_RUNTIME_IDENTITY_RECORD_SIZE;
    damaged_bytes[identity_rows_offset + 8u] ^= 1u;
    refresh_crc(damaged_bytes, identity_size);
    static BlueWakeCoopProgressReducer before_identity_reducer;
    static BlueWakeCoopWorldState before_identity_world;
    static BlueWakeCoopSessionKeyAuth before_identity_key_auth;
    before_identity_reducer = restored;
    before_identity_world = restored_world;
    before_identity_key_auth = restored_key_auth;
    static BlueWakeCoopRuntimeIdentityLedger before_identities;
    before_identities = restored_identities;
    assert(!bluewake_coop_session_store_decode_with_runtime_identities(
        damaged_bytes, identity_size, &restored, &restored_world,
        &restored_key_auth, &restored_identities));
    assert(memcmp(&restored, &before_identity_reducer, sizeof(restored)) == 0);
    assert(memcmp(&restored_world, &before_identity_world,
                  sizeof(restored_world)) == 0);
    assert(memcmp(&restored_key_auth, &before_identity_key_auth,
                  sizeof(restored_key_auth)) == 0);
    assert(memcmp(&restored_identities, &before_identities,
                  sizeof(restored_identities)) == 0);

    static BlueWakeCoopRuntimeIdentityLedger invalid_identities;
    invalid_identities = identities;
    invalid_identities.records[0].signature_id = 0u;
    assert(bluewake_coop_session_store_encode_with_runtime_identities(
        &source, &source_world, &source_key_auth, &invalid_identities,
        NULL, 0u) == 0u);
    invalid_identities = identities;
    invalid_identities.records[0].actor_id = 0u;
    assert(bluewake_coop_session_store_encode_with_runtime_identities(
        &source, &source_world, &source_key_auth, &invalid_identities,
        NULL, 0u) == 0u);
    invalid_identities = identities;
    invalid_identities.records[1].actor_id =
        invalid_identities.records[0].actor_id;
    assert(bluewake_coop_session_store_encode_with_runtime_identities(
        &source, &source_world, &source_key_auth, &invalid_identities,
        NULL, 0u) == 0u);
    invalid_identities = identities;
    invalid_identities.count =
        BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY + 1u;
    assert(bluewake_coop_session_store_encode_with_runtime_identities(
        &source, &source_world, &source_key_auth, &invalid_identities,
        NULL, 0u) == 0u);
    assert(bluewake_coop_session_store_encode_with_runtime_identities(
        &source, &source_world, &source_key_auth, &identities,
        identity_bytes, identity_size - 1u) == 0u);

    test_legacy_v1_decode();
    test_pending_pickup_survives_session_store_restart();
    test_swheavy_toggle_survives_session_store_restart();
    test_runtime_reward_drop_survives_store_restart_and_v21_decodes();
    test_terminal_enemy_tombstone_codec();
    test_maximum_terminal_enemy_and_bomb_ledgers_fit_store_bound();
    puts("coop session store tests passed");
    return 0;
}
