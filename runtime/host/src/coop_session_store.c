// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_session_store.h"

#include "coop_actor_lifecycle.h"
#include "coop_enemy_death.h"
#include "coop_tbox_reward.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define STORE_HEADER_SIZE 24u
#define STORE_VERSION_1 1u
#define STORE_VERSION_2 2u
#define STORE_VERSION_3 3u
#define STORE_VERSION_4 4u
#define STORE_VERSION_5 5u
#define STORE_VERSION_6 6u
#define STORE_VERSION_7 7u
#define STORE_VERSION_8 8u
#define STORE_VERSION_9 9u
#define STORE_VERSION_10 10u
#define STORE_VERSION_11 11u
#define STORE_VERSION_12 12u
#define STORE_VERSION_13 13u
#define STORE_VERSION_14 14u
#define STORE_VERSION_15 15u
#define STORE_VERSION_16 16u
#define STORE_VERSION_17 17u
#define STORE_VERSION_18 18u
#define STORE_VERSION_19 19u
#define STORE_VERSION_20 20u
#define STORE_VERSION_21 21u
#define STORE_VERSION_22 22u
#define STORE_VERSION_23 23u
#define STORE_VERSION_24 24u
#define STORE_TERMINAL_ENEMY_RECORD_SIZE 65u
#define STORE_MAX_WORLD BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS
#define STORE_MAX_STAGES BLUEWAKE_COOP_SWITCH_STAGE_CACHE
#define STORE_PICKUP_COMMIT_SIZE (2u + 1u + 8u + 8u + 8u + 4u + 4u + \
    1u + 1u + 1u + BLUEWAKE_COOP_STAGE_NAME_SIZE + 1u + 1u + 8u + \
    1u + 2u + 2u + 8u + 1u + 1u + 1u + 8u + 1u + 2u + 8u + \
    8u + 1u + 1u + 1u + 1u + 1u + 1u + 1u + 4u + 1u + 1u)
#define STORE_PIG_FEED_RECORD_SIZE (8u + 8u + 4u + \
    BLUEWAKE_COOP_STAGE_NAME_SIZE + 4u + 4u)
#define STORE_PIG_COMBAT_RECEIPT_SIZE (8u + 8u + 4u + \
    BLUEWAKE_COOP_STAGE_NAME_SIZE + 4u + 3u)
#define STORE_KEY_AUTH_SIZE (BLUEWAKE_COOP_PLAYERS * \
    BLUEWAKE_COOP_PROGRESS_STAGES * \
    (BLUEWAKE_COOP_STAGE_NAME_SIZE + 2u + 1u + 8u + 1u))
#define STORE_BOMB_TRANSACTION_SIZE (8u + 8u + 8u + 1u + 1u + 1u + 1u)
#define STORE_BEEDLE_TRANSACTION_SIZE (8u + 2u + 2u + 2u + 2u + 2u + \
    1u + 1u + 1u + 1u + 1u)
#define STORE_KEY_AUTH_LEGACY_SIZE (BLUEWAKE_COOP_PLAYERS * \
    BLUEWAKE_COOP_PROGRESS_STAGES * \
    (BLUEWAKE_COOP_STAGE_NAME_SIZE + 2u + 1u))
#define STORE_RUNTIME_REWARD_RECORD_SIZE (8u + 4u + 2u + 4u + \
    BLUEWAKE_COOP_STAGE_NAME_SIZE + 1u + 1u + 12u + 12u + 6u + 6u + \
    12u + 6u + 12u + 1u + 1u + 1u + 1u + 2u + 8u + 1u)

#if BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY < \
    BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY
#error "session identity ledger must cover runtime identity registry"
#endif

typedef struct StoreWriter {
    uint8_t* data;
    size_t capacity;
    size_t offset;
    bool ok;
} StoreWriter;

typedef struct StoreReader {
    const uint8_t* data;
    size_t size;
    size_t offset;
    bool ok;
} StoreReader;

static void put_bytes(StoreWriter* w, const void* src, size_t n) {
    if (!w->ok || n > SIZE_MAX - w->offset ||
        (w->data != NULL && n > w->capacity - w->offset)) {
        w->ok = false;
        return;
    }
    if (w->data != NULL && n != 0u)
        memcpy(w->data + w->offset, src, n);
    w->offset += n;
}

static void put_u8(StoreWriter* w, uint8_t v) { put_bytes(w, &v, 1u); }
static void put_u16(StoreWriter* w, uint16_t v) {
    const uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)v}; put_bytes(w, b, 2u);
}
static void put_u32(StoreWriter* w, uint32_t v) {
    const uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16),
                          (uint8_t)(v >> 8), (uint8_t)v}; put_bytes(w, b, 4u);
}
static void put_u64(StoreWriter* w, uint64_t v) {
    put_u32(w, (uint32_t)(v >> 32));
    put_u32(w, (uint32_t)v);
}

static void get_bytes(StoreReader* r, void* dst, size_t n) {
    if (!r->ok || n > r->size - r->offset) { r->ok = false; return; }
    if (n != 0u) memcpy(dst, r->data + r->offset, n);
    r->offset += n;
}
static uint8_t get_u8(StoreReader* r) {
    uint8_t v = 0u; get_bytes(r, &v, 1u); return v;
}
static uint16_t get_u16(StoreReader* r) {
    uint8_t b[2] = {0}; get_bytes(r, b, 2u);
    return (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
}
static uint32_t get_u32(StoreReader* r) {
    uint8_t b[4] = {0}; get_bytes(r, b, 4u);
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
           ((uint32_t)b[2] << 8) | b[3];
}
static uint64_t get_u64(StoreReader* r) {
    return ((uint64_t)get_u32(r) << 32) | get_u32(r);
}

static bool runtime_reward_record_valid(
    const BlueWakeCoopActorSnapshot* actor) {
    if (actor == NULL || actor->actor_id == 0u || actor->revision == 0u ||
        actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE ||
        actor->active != 1u || actor->runtime_created != 1u ||
        actor->parent_is_root > 1u ||
        actor->parent_is_root != (actor->parent_actor_id == 0u) ||
        actor->carrier_player != 0u || actor->carry_prop != 0u ||
        actor->carrier_offset_valid != 0u ||
        !bluewake_coop_actor_snapshot_valid(actor))
        return false;
    const uint64_t signature = actor->parent_is_root != 0u
        ? bluewake_coop_runtime_actor_id(
              actor->stage_name, actor->spawn_room, actor->profile_name,
              actor->parameters, actor->spawn_position_bits)
        : bluewake_coop_runtime_child_signature_id(
              actor->parent_actor_id, actor->stage_name, actor->spawn_room,
              actor->profile_name, actor->parameters,
              actor->spawn_position_bits);
    return signature != 0u && actor->actor_id ==
        bluewake_coop_runtime_actor_instance_id(
            signature, actor->runtime_spawn_ordinal);
}

static bool runtime_reward_ledger_valid(
    const BlueWakeCoopRuntimeRewardLedger* ledger) {
    if (ledger == NULL || ledger->count >
            BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY)
        return false;
    for (uint16_t i = 0u; i < ledger->count; ++i) {
        const BlueWakeCoopActorSnapshot* actor = &ledger->records[i];
        if (!runtime_reward_record_valid(actor)) return false;
        for (uint16_t j = 0u; j < i; ++j)
            if (ledger->records[j].actor_id == actor->actor_id)
                return false;
    }
    return true;
}

static void write_runtime_reward(StoreWriter* w,
                                 const BlueWakeCoopActorSnapshot* a) {
    put_u64(w, a->actor_id);
    put_u32(w, a->revision);
    put_u16(w, a->profile_name);
    put_u32(w, a->parameters);
    put_bytes(w, a->stage_name, sizeof(a->stage_name));
    put_u8(w, (uint8_t)a->room);
    put_u8(w, a->active);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        put_u32(w, a->position_bits[axis]);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        put_u32(w, a->speed_bits[axis]);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        put_u16(w, (uint16_t)a->current_angles[axis]);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        put_u16(w, (uint16_t)a->shape_angles[axis]);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        put_u32(w, a->spawn_position_bits[axis]);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        put_u16(w, (uint16_t)a->spawn_angles[axis]);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        put_u32(w, a->scale_bits[axis]);
    put_u8(w, (uint8_t)a->argument);
    put_u8(w, a->parent_is_root);
    put_u8(w, (uint8_t)a->spawn_room);
    put_u8(w, a->runtime_created);
    put_u16(w, a->runtime_spawn_ordinal);
    put_u64(w, a->parent_actor_id);
    put_u8(w, a->owner_player);
}

static void read_runtime_reward(StoreReader* r,
                                BlueWakeCoopActorSnapshot* a) {
    memset(a, 0, sizeof(*a));
    a->actor_id = get_u64(r);
    a->revision = get_u32(r);
    a->profile_name = get_u16(r);
    a->parameters = get_u32(r);
    get_bytes(r, a->stage_name, sizeof(a->stage_name));
    a->room = (int8_t)get_u8(r);
    a->active = get_u8(r);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        a->position_bits[axis] = get_u32(r);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        a->speed_bits[axis] = get_u32(r);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        a->current_angles[axis] = (int16_t)get_u16(r);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        a->shape_angles[axis] = (int16_t)get_u16(r);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        a->spawn_position_bits[axis] = get_u32(r);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        a->spawn_angles[axis] = (int16_t)get_u16(r);
    for (uint8_t axis = 0u; axis < 3u; ++axis)
        a->scale_bits[axis] = get_u32(r);
    a->argument = (int8_t)get_u8(r);
    a->parent_is_root = get_u8(r);
    a->spawn_room = (int8_t)get_u8(r);
    a->runtime_created = get_u8(r);
    a->runtime_spawn_ordinal = get_u16(r);
    a->parent_actor_id = get_u64(r);
    a->owner_player = get_u8(r);
}

static uint32_t crc32_bytes(const uint8_t* data, size_t size) {
    uint32_t crc = UINT32_C(0xFFFFFFFF);
    for (size_t i = 0u; i < size; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0u; bit < 8u; ++bit)
            crc = (crc >> 1) ^ (UINT32_C(0xEDB88320) &
                               (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

static bool switch_stage_valid(const BlueWakeCoopStageSwitchState* s) {
    if (s->save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES) return false;
    for (uint32_t w = 0u; w < 2u; ++w)
        for (uint32_t b = 0u; b < 32u; ++b)
            if ((s->dan_switches[w] & (UINT32_C(1) << b)) != 0u &&
                !bluewake_coop_progress_switch_is_latching(
                    s->stage_name, (uint8_t)(0x80u + w * 32u + b), 0u))
                return false;
    for (uint32_t room = 0u; room < 64u; ++room)
        for (uint32_t w = 0u; w < 3u; ++w)
            for (uint32_t b = 0u; b < 16u; ++b)
                if ((s->zone_switches[room][w] & (uint16_t)(1u << b)) != 0u &&
                    !bluewake_coop_progress_switch_is_latching(
                        s->stage_name,
                        (uint8_t)(0xC0u + w * 16u + b), (uint8_t)room))
                    return false;
    return true;
}

static bool switch_stage_has_latching_state(
    const BlueWakeCoopStageSwitchState* s) {
    if (s->save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES) return false;
    for (uint32_t w = 0u; w < 2u; ++w)
        for (uint32_t b = 0u; b < 32u; ++b)
            if ((s->dan_switches[w] & (UINT32_C(1) << b)) != 0u &&
                bluewake_coop_progress_switch_is_latching(
                    s->stage_name, (uint8_t)(0x80u + w * 32u + b), 0u))
                return true;
    for (uint32_t room = 0u; room < 64u; ++room)
        for (uint32_t w = 0u; w < 3u; ++w)
            for (uint32_t b = 0u; b < 16u; ++b)
                if ((s->zone_switches[room][w] & (uint16_t)(1u << b)) != 0u &&
                    bluewake_coop_progress_switch_is_latching(
                        s->stage_name,
                        (uint8_t)(0xC0u + w * 16u + b), (uint8_t)room))
                    return true;
    return false;
}

static void write_switch_stage(StoreWriter* w,
                               const BlueWakeCoopStageSwitchState* s) {
    put_bytes(w, s->stage_name, sizeof(s->stage_name)); put_u8(w, s->save_slot);
    for (uint32_t k = 0u; k < 2u; ++k) {
        uint32_t value = 0u;
        for (uint32_t b = 0u; b < 32u; ++b)
            if ((s->dan_switches[k] & (UINT32_C(1) << b)) != 0u &&
                bluewake_coop_progress_switch_is_latching(
                    s->stage_name, (uint8_t)(0x80u + k * 32u + b), 0u))
                value |= UINT32_C(1) << b;
        put_u32(w, value);
    }
    for (uint32_t room = 0u; room < 64u; ++room)
        for (uint32_t k = 0u; k < 3u; ++k) {
            uint16_t value = 0u;
            for (uint32_t b = 0u; b < 16u; ++b)
                if ((s->zone_switches[room][k] & (uint16_t)(1u << b)) != 0u &&
                    bluewake_coop_progress_switch_is_latching(
                        s->stage_name,
                        (uint8_t)(0xC0u + k * 16u + b), (uint8_t)room))
                    value |= (uint16_t)(1u << b);
            put_u16(w, value);
        }
}

static void write_progress(StoreWriter* w, const BlueWakeCoopProgress* p) {
    put_bytes(w, p->or_bytes, sizeof(p->or_bytes));
    put_bytes(w, p->item_ownership_flags, sizeof(p->item_ownership_flags));
    put_bytes(w, p->collectible_flags, sizeof(p->collectible_flags));
    put_u8(w, p->tact_flags); put_u8(w, p->triforce_flags);
    put_u8(w, p->symbol_flags);
    put_bytes(w, p->letter_registers, sizeof(p->letter_registers));
    put_bytes(w, p->shared_event_registers,
              sizeof(p->shared_event_registers));
    put_bytes(w, p->item_slots, sizeof(p->item_slots));
    put_u16(w, p->maximum_health);
    put_bytes(w, p->capacities, sizeof(p->capacities));
    put_bytes(w, p->stage_keys, sizeof(p->stage_keys));
    put_u16(w, p->rupees);
    put_bytes(w, p->bag_items, sizeof(p->bag_items));
    put_bytes(w, p->bag_counts, sizeof(p->bag_counts));
    put_bytes(w, p->bag_ever_owned, sizeof(p->bag_ever_owned));
    put_bytes(w, p->resources, sizeof(p->resources));
}

static void read_progress(StoreReader* r, BlueWakeCoopProgress* p,
                          uint8_t version) {
    get_bytes(r, p->or_bytes, sizeof(p->or_bytes));
    get_bytes(r, p->item_ownership_flags, sizeof(p->item_ownership_flags));
    get_bytes(r, p->collectible_flags, sizeof(p->collectible_flags));
    p->tact_flags = get_u8(r); p->triforce_flags = get_u8(r);
    p->symbol_flags = get_u8(r);
    get_bytes(r, p->letter_registers, sizeof(p->letter_registers));
    if (version >= STORE_VERSION_20)
        get_bytes(r, p->shared_event_registers,
                  sizeof(p->shared_event_registers));
    else
        memset(p->shared_event_registers, 0,
               sizeof(p->shared_event_registers));
    get_bytes(r, p->item_slots, sizeof(p->item_slots));
    p->maximum_health = get_u16(r);
    get_bytes(r, p->capacities, sizeof(p->capacities));
    get_bytes(r, p->stage_keys, sizeof(p->stage_keys));
    p->rupees = get_u16(r);
    get_bytes(r, p->bag_items, sizeof(p->bag_items));
    get_bytes(r, p->bag_counts, sizeof(p->bag_counts));
    get_bytes(r, p->bag_ever_owned, sizeof(p->bag_ever_owned));
    get_bytes(r, p->resources, sizeof(p->resources));
    p->ready = 1u;
}

static bool stable_world_kind(const BlueWakeCoopWorldObject* o) {
    if (o->entity_id == 0u || o->revision == 0u) return false;
    switch (o->kind) {
    case BLUEWAKE_COOP_WORLD_TBOX_OPEN:
    case BLUEWAKE_COOP_WORLD_MUTABLE_STATE:
    case BLUEWAKE_COOP_WORLD_PICKUP_CLAIM:
    case BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED:
    case BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE:
    case BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE:
        return true;
    default:
        return false;
    }
}

static bool session_pending_matches_object(
    const BlueWakeCoopPendingPickupCommit* pending,
    const BlueWakeCoopWorldObject* object) {
    return pending != NULL && object != NULL && pending->active &&
        object->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
        pending->event.entity_id == object->entity_id &&
        pending->event.room == object->room &&
        memcmp(pending->event.stage_name, object->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        pending->slot < BLUEWAKE_COOP_PLAYERS &&
        ((object->value >> 8u) & 0xFFu) == (uint32_t)pending->slot + 1u &&
        BLUEWAKE_COOP_PICKUP_ITEM_VALUE(object->value) ==
            BLUEWAKE_COOP_PICKUP_ITEM_VALUE(pending->event.value);
}

static bool session_world_kind(const BlueWakeCoopWorldState* world,
                               const BlueWakeCoopWorldObject* object) {
    if (world == NULL || object == NULL)
        return false;
    if (stable_world_kind(object))
        return true;
    if (object->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED)
        return false;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i)
        if (session_pending_matches_object(
                &world->pending_pickup_commits[i], object))
            return true;
    return false;
}

static bool committed_world_receipts_valid(const BlueWakeCoopWorldObject* o) {
    if (o->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
        ((o->value >> 8) & 0xFFu) > BLUEWAKE_COOP_PLAYERS) return false;
    if ((o->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM ||
         o->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED) &&
        ((o->value >> 8) & 0xFFu) > BLUEWAKE_COOP_PLAYERS) return false;
    if (o->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED &&
        ((o->value >> 8) & 0xFFu) > BLUEWAKE_COOP_PLAYERS) return false;
    if (o->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED &&
        o->source_parameters != 0u &&
        !BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID_VALUE(
            o->source_parameters)) return false;
    if (o->kind == BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE &&
        (o->value > 1u ||
         ((o->source_parameters >> 24u) & 3u) != 2u ||
         ((o->source_parameters >> 8u) & 0xFFu) >= 0xF0u ||
         ((((o->source_parameters >> 8u) & 0xFFu) >= 0xC0u) &&
          (o->room < 0 || o->room >= 64)) ||
         !bluewake_coop_progress_switch_is_toggle(
             o->stage_name, (uint8_t)(o->source_parameters >> 8u),
             (uint8_t)o->room))) return false;
    if (o->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN) {
        const uint8_t item = BLUEWAKE_COOP_TBOX_ITEM_VALUE(o->value);
        if (o->tbox_dungeon_item_receipt_pending &&
            (!o->tbox_dungeon_item_baseline_valid || item < 0x4Cu ||
             item > 0x4Eu || o->tbox_dungeon_item_baseline_save_slot >=
                 BLUEWAKE_COOP_PROGRESS_STAGES)) return false;
        if (o->tbox_heart_receipt_pending &&
            (!o->tbox_heart_baseline_valid ||
             !bluewake_coop_world_heart_pickup_item_supported(item) ||
             o->tbox_heart_item_number != item)) return false;
        if (o->tbox_exact_receipt_pending &&
            (!o->tbox_exact_baseline_valid ||
             !bluewake_coop_tbox_reward_exact_receipt_supported(item) ||
             o->tbox_exact_item_number != item ||
             o->tbox_exact_kind ==
                 BLUEWAKE_COOP_PICKUP_RECEIPT_DUNGEON_ITEM ||
             o->tbox_exact_kind <
                 BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_HISTORY ||
             o->tbox_exact_kind >
                 BLUEWAKE_COOP_PICKUP_RECEIPT_EVENT_FLAG)) return false;
    }
    return true;
}

static bool pending_pickup_commit_valid(
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopPendingPickupCommit* pending) {
    if (world == NULL || pending == NULL || !pending->active ||
        pending->slot >= BLUEWAKE_COOP_PLAYERS ||
        pending->connection_generation == 0u ||
        pending->event.event_id == 0u || pending->event.entity_id == 0u ||
        pending->event.origin_slot != pending->slot ||
        pending->event.value > UINT8_MAX ||
        (pending->event.kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
         pending->event.kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM) ||
        !bluewake_coop_stage_name_valid(pending->event.stage_name) ||
        pending->pickup_award_receipt_required !=
            bluewake_coop_world_pickup_award_receipt_required(
                (uint8_t)pending->event.value))
        return false;
    // A fail-closed pickup can be reserved before the player has supplied a
    // sequenced progress baseline. Persist that pending reservation with no
    // typed receipt; it cannot finalize because receipt matching rejects an
    // inactive receipt. If a receipt is present, it must belong to this exact
    // pending reward.
    if (pending->typed_receipt.active &&
        (!pending->typed_receipt_required ||
         pending->typed_receipt.owner_slot != pending->slot ||
         pending->typed_receipt.item_id != pending->event.value))
        return false;
    if (pending->rupee_receipt_required &&
        (pending->rupee_item_id != pending->event.value ||
         !bluewake_coop_world_rupee_pickup_amount(
             pending->rupee_item_id, NULL) ||
         (pending->rupee_baseline_valid &&
          (pending->rupee_wallet_cap == 0u ||
           pending->rupee_baseline > pending->rupee_wallet_cap))))
        return false;
    if (pending->resource_receipt_required &&
        (pending->resource_item_id != pending->event.value ||
         !bluewake_coop_world_resource_pickup_amount(
             pending->resource_item_id, NULL, NULL) ||
         (pending->resource_baseline_valid &&
          (pending->resource_capacity == 0u ||
           pending->resource_baseline > pending->resource_capacity))))
        return false;
    if (pending->heart_receipt_required &&
        (pending->heart_item_id != pending->event.value ||
         !bluewake_coop_world_heart_pickup_item_supported(
             pending->heart_item_id)))
        return false;
    uint16_t object_index = 0u;
    while (object_index < world->object_count &&
           !session_pending_matches_object(
               pending, &world->objects[object_index]))
        ++object_index;
    if (object_index == world->object_count)
        return false;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const BlueWakeCoopPendingPickupCommit* prior =
            &world->pending_pickup_commits[i];
        if (prior == pending || !prior->active)
            continue;
        if (prior->event.entity_id == pending->event.entity_id &&
            prior->event.room == pending->event.room &&
            memcmp(prior->event.stage_name, pending->event.stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return false;
    }
    return true;
}

static bool key_auth_valid(const BlueWakeCoopSessionKeyAuth* auth) {
    if (auth == NULL) return false;
    if (auth->bomb_transaction_count >
        BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY) return false;
    for (uint16_t i = 0u; i < auth->bomb_transaction_count; ++i) {
        const BlueWakeCoopBombTxnRecord* txn =
            &auth->bomb_transactions[i];
        if (txn->operation_id == 0u || txn->slot >= BLUEWAKE_COOP_PLAYERS ||
            txn->before_sequence == 0u || txn->before_count == 0u ||
            (txn->state != BLUEWAKE_COOP_BOMB_TXN_RESERVED &&
             txn->state != BLUEWAKE_COOP_BOMB_TXN_COMMITTED &&
             txn->state != BLUEWAKE_COOP_BOMB_TXN_CANCELLED &&
             txn->state != BLUEWAKE_COOP_BOMB_TXN_REJECTED) ||
            (txn->state == BLUEWAKE_COOP_BOMB_TXN_COMMITTED &&
             (txn->after_sequence <= txn->before_sequence ||
              txn->after_count + 1u != txn->before_count)) ||
            (txn->state != BLUEWAKE_COOP_BOMB_TXN_COMMITTED &&
             (txn->after_sequence != 0u || txn->after_count != 0u)))
            return false;
        for (uint16_t j = 0u; j < i; ++j)
            if (auth->bomb_transactions[j].slot == txn->slot &&
                auth->bomb_transactions[j].operation_id == txn->operation_id)
                return false;
    }
    if (auth->beedle_transaction_count >
        BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY) return false;
    for (uint16_t i = 0u; i < auth->beedle_transaction_count; ++i) {
        const BlueWakeCoopBeedleTxnRecord* txn =
            &auth->beedle_transactions[i];
        if (txn->operation_id == 0u || txn->slot >= BLUEWAKE_COOP_PLAYERS ||
            (txn->kind != BLUEWAKE_COOP_BEEDLE_OPERATION_BUY &&
             txn->kind != BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) ||
            txn->item_id == 0u || txn->quantity == 0u || txn->price == 0u ||
            txn->price > 5000u || txn->before_rupees > 5000u ||
            txn->unit_price > 5000u ||
            (txn->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_BUY &&
             txn->unit_price != 0u) ||
            txn->after_rupees > 5000u ||
            !bluewake_coop_beedle_trade_message_valid(txn->message_id) ||
            (bluewake_coop_beedle_trade_message_is_sale(txn->message_id) !=
             (txn->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL)) ||
            (txn->state != BLUEWAKE_COOP_BEEDLE_TXN_RESERVED &&
             txn->state != BLUEWAKE_COOP_BEEDLE_TXN_COMMITTED &&
             txn->state != BLUEWAKE_COOP_BEEDLE_TXN_CANCELLED &&
             txn->state != BLUEWAKE_COOP_BEEDLE_TXN_REJECTED) ||
            (txn->state == BLUEWAKE_COOP_BEEDLE_TXN_COMMITTED &&
             txn->after_rupees == txn->before_rupees) ||
            (txn->state != BLUEWAKE_COOP_BEEDLE_TXN_COMMITTED &&
             txn->after_rupees != 0u))
            return false;
        const bool sale_item = txn->item_id == 0x1Fu ||
            (txn->item_id >= 0x45u && txn->item_id <= 0x4Bu);
        if (sale_item !=
            (txn->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL))
            return false;
        for (uint16_t j = 0u; j < i; ++j)
            if (auth->beedle_transactions[j].slot == txn->slot &&
                auth->beedle_transactions[j].operation_id ==
                    txn->operation_id)
                return false;
    }
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        for (uint8_t stage = 0u; stage < BLUEWAKE_COOP_PROGRESS_STAGES;
             ++stage) {
            const uint16_t count = auth->reward_counts[slot][stage];
            const uint8_t* name = auth->reward_stage_names[slot][stage];
            const uint64_t after_sequence =
                auth->reward_after_sequences[slot][stage];
            const uint8_t after_keys =
                auth->reward_after_stage_keys[slot][stage];
            const bool has_stage_name = count != 0u ||
                auth->door_spend_counts[slot][stage] != 0u;
            if ((count == 0u) != (after_sequence == 0u)) return false;
            if (count == 0u && after_keys != 0u) return false;
            if (!has_stage_name) {
                static const uint8_t empty[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
                if (memcmp(name, empty, sizeof(empty)) != 0) return false;
                continue;
            }
            if (!bluewake_coop_stage_name_valid(name)) return false;
            for (uint8_t prior = 0u; prior < stage; ++prior)
                if ((auth->reward_counts[slot][prior] != 0u ||
                     auth->door_spend_counts[slot][prior] != 0u) &&
                    memcmp(name, auth->reward_stage_names[slot][prior],
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
                    return false;
        }
    }
    return true;
}

static bool pig_feed_store_valid(const BlueWakeCoopPigFeedTxnStore* store) {
    if (store->count > BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY) return false;
    for (uint32_t i = 0u; i < store->count; ++i) {
        const BlueWakeCoopPigFeedRecord* r = &store->records[i];
        if (r->pig_actor_id == 0u || r->pig_actor_id == UINT64_MAX ||
            r->bait_actor_id == 0u || r->bait_actor_id == UINT64_MAX ||
            r->pig_actor_id == r->bait_actor_id || r->revision == 0u ||
            !bluewake_coop_stage_name_valid(r->stage_name) || r->room_id < 0 ||
            (r->state != 1u && r->state != 2u) || r->authority_slot == 0u ||
            r->authority_slot > BLUEWAKE_COOP_PLAYERS ||
            (r->state == 1u && (r->completion_mode_before != 0u ||
                                r->completion_mode_after != 0u)) ||
            (r->state == 2u && (r->completion_mode_before != 0x2Bu ||
                                r->completion_mode_after != 0x2Cu)))
            return false;
        for (uint32_t j = 0u; j < i; ++j) {
            const BlueWakeCoopPigFeedRecord* p = &store->records[j];
            if (p->bait_actor_id == r->bait_actor_id ||
                (p->pig_actor_id == r->pig_actor_id &&
                 r->revision <= p->revision) ||
                (p->pig_actor_id == r->pig_actor_id &&
                 p->state == 1u && r->state == 1u))
                return false;
        }
    }
    for (uint32_t i = store->count; i < BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY;
         ++i) {
        static const BlueWakeCoopPigFeedRecord empty = {0};
        if (memcmp(&store->records[i], &empty, sizeof(empty)) != 0)
            return false;
    }
    if (store->combat_receipt_count >
        BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY) return false;
    for (uint32_t i = 0u; i < store->combat_receipt_count; ++i) {
        const BlueWakeCoopPigCombatEvidence* e =
            &store->combat_receipts[i].evidence;
        if (e->pig_actor_id == 0u || e->pig_actor_id == UINT64_MAX ||
            e->target_player_actor_id == 0u ||
            e->target_player_actor_id == UINT64_MAX ||
            e->pig_actor_id == e->target_player_actor_id ||
            e->event_sequence == 0u ||
            !bluewake_coop_stage_name_valid(e->stage_name) ||
            e->room_id < 0 ||
            (e->outcome != BLUEWAKE_COOP_PIG_COMBAT_HIT &&
             e->outcome != BLUEWAKE_COOP_PIG_COMBAT_BLOCK) ||
            e->pig_authority_slot == 0u ||
            e->pig_authority_slot > BLUEWAKE_COOP_PLAYERS ||
            e->target_player_slot == 0u ||
            e->target_player_slot > BLUEWAKE_COOP_PLAYERS) return false;
        for (uint32_t j = 0u; j < i; ++j) {
            const BlueWakeCoopPigCombatEvidence* prior =
                &store->combat_receipts[j].evidence;
            if (prior->pig_actor_id == e->pig_actor_id &&
                prior->event_sequence >= e->event_sequence) return false;
        }
    }
    for (uint32_t i = store->combat_receipt_count;
         i < BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY; ++i) {
        static const BlueWakeCoopPigCombatReceiptRecord empty = {0};
        if (memcmp(&store->combat_receipts[i], &empty, sizeof(empty)) != 0)
            return false;
    }
    return true;
}

static void write_pig_feed_record(StoreWriter* w,
                                  const BlueWakeCoopPigFeedRecord* r) {
    put_u64(w, r->pig_actor_id); put_u64(w, r->bait_actor_id);
    put_u32(w, r->revision);
    put_bytes(w, r->stage_name, sizeof(r->stage_name));
    put_u32(w, (uint32_t)r->room_id);
    put_u8(w, r->state); put_u8(w, r->authority_slot);
    put_u8(w, r->completion_mode_before); put_u8(w, r->completion_mode_after);
}

static void read_pig_feed_record(StoreReader* r,
                                 BlueWakeCoopPigFeedRecord* record) {
    record->pig_actor_id = get_u64(r); record->bait_actor_id = get_u64(r);
    record->revision = get_u32(r);
    get_bytes(r, record->stage_name, sizeof(record->stage_name));
    record->room_id = (int32_t)get_u32(r);
    record->state = get_u8(r); record->authority_slot = get_u8(r);
    record->completion_mode_before = get_u8(r);
    record->completion_mode_after = get_u8(r);
}

static void write_pig_combat_receipt(StoreWriter* w,
                                     const BlueWakeCoopPigCombatReceiptRecord* record) {
    const BlueWakeCoopPigCombatEvidence* e = &record->evidence;
    put_u64(w, e->pig_actor_id);
    put_u64(w, e->target_player_actor_id);
    put_u32(w, e->event_sequence);
    put_bytes(w, e->stage_name, sizeof(e->stage_name));
    put_u32(w, (uint32_t)e->room_id);
    put_u8(w, e->outcome);
    put_u8(w, e->pig_authority_slot);
    put_u8(w, e->target_player_slot);
}

static void read_pig_combat_receipt(StoreReader* r,
                                    BlueWakeCoopPigCombatReceiptRecord* record) {
    BlueWakeCoopPigCombatEvidence* e = &record->evidence;
    e->pig_actor_id = get_u64(r);
    e->target_player_actor_id = get_u64(r);
    e->event_sequence = get_u32(r);
    get_bytes(r, e->stage_name, sizeof(e->stage_name));
    e->room_id = (int32_t)get_u32(r);
    e->outcome = get_u8(r);
    e->pig_authority_slot = get_u8(r);
    e->target_player_slot = get_u8(r);
}

static void write_world(StoreWriter* w, const BlueWakeCoopWorldObject* o) {
    uint8_t receipts = 0u;
    if (o->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN) {
        if (o->tbox_small_key_receipt_committed) receipts |= 1u;
        if (o->tbox_dungeon_item_receipt_committed) receipts |= 2u;
        if (o->tbox_heart_receipt_committed) receipts |= 4u;
        if (o->tbox_dungeon_item_receipt_pending) receipts |= 0x10u;
        if (o->tbox_heart_receipt_pending) receipts |= 0x20u;
        if (o->tbox_dungeon_item_baseline_valid) receipts |= 0x40u;
        if (o->tbox_heart_baseline_valid) receipts |= 0x80u;
    } else if ((o->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM ||
                o->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED) &&
               o->pickup_award_receipt_committed) {
        receipts = 8u;
    }
    put_u32(w, (uint32_t)(o->entity_id >> 32));
    put_u32(w, (uint32_t)o->entity_id);
    put_u32(w, o->revision); put_u32(w, o->value);
    put_u8(w, o->kind); put_u8(w, (uint8_t)o->room);
    put_bytes(w, o->stage_name, sizeof(o->stage_name));
    put_u32(w, (o->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
                o->kind == BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE ||
                o->kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE ||
                o->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED)
                   ? o->source_parameters : 0u);
    put_u8(w, receipts);
    if (o->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN) {
        put_u64(w, o->tbox_dungeon_item_baseline_sequence);
        put_u8(w, o->tbox_dungeon_item_baseline_save_slot);
        put_u64(w, o->tbox_heart_baseline_sequence);
        put_u16(w, o->tbox_heart_baseline_maximum_health);
        put_u8(w, o->tbox_heart_item_number);
        uint8_t exact_receipts = 0u;
        if (o->tbox_exact_receipt_pending) exact_receipts |= 1u;
        if (o->tbox_exact_receipt_committed) exact_receipts |= 2u;
        if (o->tbox_exact_baseline_valid) exact_receipts |= 4u;
        put_u8(w, exact_receipts);
        put_u64(w, o->tbox_exact_baseline_sequence);
        put_u8(w, o->tbox_exact_item_number);
        put_u8(w, o->tbox_exact_flag_byte);
        put_u8(w, o->tbox_exact_flag_mask);
        put_u8(w, o->tbox_exact_kind);
        put_u8(w, o->tbox_exact_baseline_item_slot);
        put_u8(w, o->tbox_exact_baseline_count);
        put_bytes(w, o->tbox_exact_baseline_bottle_slots,
                  sizeof(o->tbox_exact_baseline_bottle_slots));
    }
}

static void write_pending_pickup(StoreWriter* w,
                                const BlueWakeCoopPendingPickupCommit* p) {
    uint8_t flags = (p->active ? 1u : 0u) |
        (p->typed_receipt_required ? 2u : 0u) |
        (p->pickup_award_receipt_required ? 4u : 0u) |
        (p->key_receipt_context_valid ? 8u : 0u) |
        (p->rupee_receipt_required ? 0x10u : 0u) |
        (p->rupee_baseline_valid ? 0x20u : 0u) |
        (p->resource_receipt_required ? 0x40u : 0u) |
        (p->resource_baseline_valid ? 0x80u : 0u);
    uint8_t flags2 = (p->heart_receipt_required ? 1u : 0u) |
        (p->heart_baseline_valid ? 2u : 0u);
    put_u8(w, flags); put_u8(w, flags2); put_u8(w, p->slot);
    put_u64(w, p->connection_generation);
    put_u8(w, p->key_receipt_stage); put_u8(w, p->key_receipt_baseline);
    put_u64(w, p->key_receipt_sequence);
    put_u8(w, p->rupee_item_id); put_u16(w, p->rupee_baseline);
    put_u16(w, p->rupee_wallet_cap); put_u64(w, p->rupee_baseline_sequence);
    put_u8(w, p->resource_item_id); put_u8(w, p->resource_baseline);
    put_u8(w, p->resource_capacity); put_u64(w, p->resource_baseline_sequence);
    put_u8(w, p->heart_item_id);
    put_u16(w, p->heart_baseline_maximum_health);
    put_u64(w, p->heart_baseline_sequence);
    const BlueWakeCoopPickupReceipt* t = &p->typed_receipt;
    put_u64(w, t->baseline_sequence); put_u8(w, t->item_id);
    put_u8(w, t->owner_slot); put_u8(w, t->flag_byte);
    put_u8(w, t->flag_mask); put_u8(w, t->kind);
    put_u8(w, t->baseline_count); put_u8(w, t->baseline_item_slot);
    put_bytes(w, t->baseline_bottle_slots, sizeof(t->baseline_bottle_slots));
    put_u8(w, t->baseline_capacity); put_u8(w, t->active ? 1u : 0u);
    const BlueWakeCoopWorldEvent* e = &p->event;
    put_u64(w, e->event_id); put_u64(w, e->entity_id);
    put_u32(w, e->observed_revision); put_u8(w, e->origin_slot);
    put_u8(w, e->kind); put_bytes(w, e->stage_name, sizeof(e->stage_name));
    put_u8(w, (uint8_t)e->room); put_u32(w, e->value);
    put_u32(w, e->source_parameters);
    put_u64(w, e->award_before_sequence); put_u64(w, e->award_after_sequence);
    put_u16(w, e->award_before_rupees); put_u16(w, e->award_after_rupees);
    put_bytes(w, e->award_before_resources, sizeof(e->award_before_resources));
    put_bytes(w, e->award_after_resources, sizeof(e->award_after_resources));
    put_u8(w, e->award_stage_slot); put_u8(w, e->award_before_stage_keys);
    put_u8(w, e->award_after_stage_keys);
}

static void read_pending_pickup(StoreReader* r,
                               BlueWakeCoopPendingPickupCommit* p) {
    const uint8_t flags = get_u8(r), flags2 = get_u8(r);
    if ((flags2 & 0xFCu) != 0u) { r->ok = false; return; }
    p->active = (flags & 1u) != 0u;
    p->typed_receipt_required = (flags & 2u) != 0u;
    p->pickup_award_receipt_required = (flags & 4u) != 0u;
    p->key_receipt_context_valid = (flags & 8u) != 0u;
    p->rupee_receipt_required = (flags & 0x10u) != 0u;
    p->rupee_baseline_valid = (flags & 0x20u) != 0u;
    p->resource_receipt_required = (flags & 0x40u) != 0u;
    p->resource_baseline_valid = (flags & 0x80u) != 0u;
    p->heart_receipt_required = (flags2 & 1u) != 0u;
    p->heart_baseline_valid = (flags2 & 2u) != 0u;
    p->slot = get_u8(r); p->connection_generation = get_u64(r);
    p->key_receipt_stage = get_u8(r); p->key_receipt_baseline = get_u8(r);
    p->key_receipt_sequence = get_u64(r);
    p->rupee_item_id = get_u8(r); p->rupee_baseline = get_u16(r);
    p->rupee_wallet_cap = get_u16(r); p->rupee_baseline_sequence = get_u64(r);
    p->resource_item_id = get_u8(r); p->resource_baseline = get_u8(r);
    p->resource_capacity = get_u8(r); p->resource_baseline_sequence = get_u64(r);
    p->heart_item_id = get_u8(r);
    p->heart_baseline_maximum_health = get_u16(r);
    p->heart_baseline_sequence = get_u64(r);
    BlueWakeCoopPickupReceipt* t = &p->typed_receipt;
    t->baseline_sequence = get_u64(r); t->item_id = get_u8(r);
    t->owner_slot = get_u8(r); t->flag_byte = get_u8(r);
    t->flag_mask = get_u8(r); t->kind = get_u8(r);
    t->baseline_count = get_u8(r); t->baseline_item_slot = get_u8(r);
    get_bytes(r, t->baseline_bottle_slots, sizeof(t->baseline_bottle_slots));
    t->baseline_capacity = get_u8(r);
    const uint8_t typed_receipt_active = get_u8(r);
    if (!r->ok || typed_receipt_active > 1u) {
        r->ok = false;
        return;
    }
    t->active = typed_receipt_active != 0u;
    BlueWakeCoopWorldEvent* e = &p->event;
    e->event_id = get_u64(r); e->entity_id = get_u64(r);
    e->observed_revision = get_u32(r); e->origin_slot = get_u8(r);
    e->kind = get_u8(r); get_bytes(r, e->stage_name, sizeof(e->stage_name));
    e->room = (int8_t)get_u8(r); e->value = get_u32(r);
    e->source_parameters = get_u32(r);
    e->award_before_sequence = get_u64(r); e->award_after_sequence = get_u64(r);
    e->award_before_rupees = get_u16(r); e->award_after_rupees = get_u16(r);
    get_bytes(r, e->award_before_resources, sizeof(e->award_before_resources));
    get_bytes(r, e->award_after_resources, sizeof(e->award_after_resources));
    e->award_stage_slot = get_u8(r); e->award_before_stage_keys = get_u8(r);
    e->award_after_stage_keys = get_u8(r);
}

size_t bluewake_coop_session_store_max_size(void) {
    const size_t progress_size = BLUEWAKE_COOP_PROGRESS_OR_BYTES +
        BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES +
        BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES + 3u +
        BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS +
        BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS + 2u +
        BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES +
        BLUEWAKE_COOP_PROGRESS_STAGES + 2u +
        BLUEWAKE_COOP_PROGRESS_BAG_ITEMS * 2u +
        BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES +
        BLUEWAKE_COOP_PROGRESS_RESOURCES;
    return STORE_HEADER_SIZE + progress_size + 4u * 16u +
           STORE_MAX_STAGES * 401u + STORE_MAX_WORLD * 70u +
           STORE_KEY_AUTH_SIZE + 2u +
           BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY *
               STORE_BOMB_TRANSACTION_SIZE +
           2u + BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY *
               STORE_BEEDLE_TRANSACTION_SIZE +
           BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY * STORE_PIG_FEED_RECORD_SIZE +
           2u + BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY *
               STORE_PIG_COMBAT_RECEIPT_SIZE +
           2u + BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY * 18u +
           BLUEWAKE_COOP_PLAYERS * 8u + 16u + 2u +
           BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS * STORE_PICKUP_COMMIT_SIZE +
           2u + BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY *
               STORE_TERMINAL_ENEMY_RECORD_SIZE;
}

size_t bluewake_coop_session_store_encode(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    uint8_t* output, size_t capacity) {
    const BlueWakeCoopRuntimeIdentityLedger empty_identities = {0};
    return bluewake_coop_session_store_encode_with_runtime_identities(
        reducer, world, key_auth, &empty_identities, output, capacity);
}

static bool runtime_identity_ledger_valid(
    const BlueWakeCoopRuntimeIdentityLedger* identities) {
    if (identities == NULL ||
        identities->count > BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY)
        return false;
    for (uint16_t i = 0u; i < identities->count; ++i) {
        const BlueWakeCoopRuntimeIdentityRecord* record =
            &identities->records[i];
        if (record->signature_id == 0u || record->actor_id == 0u ||
            record->actor_id != bluewake_coop_runtime_actor_instance_id(
                record->signature_id, record->spawn_ordinal)) return false;
        for (uint16_t j = 0u; j < i; ++j) {
            const BlueWakeCoopRuntimeIdentityRecord* prior =
                &identities->records[j];
            if (prior->actor_id == record->actor_id ||
                (prior->signature_id == record->signature_id &&
                 prior->spawn_ordinal == record->spawn_ordinal)) return false;
        }
    }
    return true;
}

static void terminal_enemy_to_snapshot(
    const BlueWakeCoopTerminalEnemyTombstone* record,
    BlueWakeCoopActorSnapshot* actor) {
    memset(actor, 0, sizeof(*actor));
    actor->actor_id = record->actor_id;
    actor->parameters = record->parameters;
    memcpy(actor->stage_name, record->stage_name, sizeof(actor->stage_name));
    memcpy(actor->spawn_position_bits, record->spawn_position_bits,
           sizeof(actor->spawn_position_bits));
    actor->spawn_angles[2] = record->spawn_angle_z;
    actor->room = record->room;
    actor->spawn_room = record->spawn_room;
    actor->profile_name = record->profile_name;
    actor->max_health = record->max_health;
    actor->health = record->health;
    actor->state_flags = record->state_flags;
    actor->bokoblin_action = record->bokoblin_action;
    actor->moblin_action = record->moblin_action;
    actor->darknut_action = record->darknut_action;
    actor->bokoblin_death_reaction_state =
        record->bokoblin_death_reaction_state;
    actor->stalfos_death_switch_proof =
        record->stalfos_death_switch_proof;
    actor->stalfos_death_switch_id = record->stalfos_death_switch_id;
    actor->stalfos_death_switch_room = record->stalfos_death_switch_room;
    actor->active = 0u;
    actor->runtime_created = record->runtime_created;
    actor->runtime_spawn_ordinal = record->runtime_spawn_ordinal;
    actor->parent_actor_id = record->parent_actor_id;
    actor->parent_is_root = record->runtime_created != 0u
        ? record->parent_is_root : 1u;
}

static bool terminal_enemy_record_valid(
    const BlueWakeCoopTerminalEnemyTombstone* record) {
    if (record == NULL || record->actor_id == 0u ||
        !bluewake_coop_stage_name_valid(record->stage_name) ||
        record->room < 0 || record->room >= 64 ||
        record->max_health <= 0 || record->health != 0)
        return false;
    if (record->runtime_created > 1u) return false;
    if (record->runtime_created != 0u) {
        if (record->parent_is_root != 1u || record->parent_actor_id != 0u)
            return false;
        if (record->profile_name != BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
            record->profile_name != BLUEWAKE_COOP_KEESE_PROFILE &&
            record->profile_name != BLUEWAKE_COOP_MOBLIN_PROFILE &&
            record->profile_name != BLUEWAKE_COOP_DARKNUT_PROFILE)
            return false;
        const uint64_t signature = bluewake_coop_runtime_actor_id(
            record->stage_name, record->spawn_room, record->profile_name,
            record->parameters, record->spawn_position_bits);
        if (signature == 0u || record->actor_id !=
                bluewake_coop_runtime_actor_instance_id(
                    signature, record->runtime_spawn_ordinal))
            return false;
    } else if (record->parent_actor_id != 0u ||
               record->runtime_spawn_ordinal != 0u ||
               record->parent_is_root != 0u) {
        return false;
    }
    if (record->death_proof_kind == 2u)
        return bluewake_coop_actor_profile_has_shared_enemy_state(
                   record->profile_name) &&
            record->state_flags == 0u && record->bokoblin_action == 0 &&
            record->moblin_action == 0 && record->darknut_action == 0 &&
            record->bokoblin_death_reaction_state == 0u &&
            record->stalfos_death_switch_proof == 0u &&
            record->stalfos_death_switch_id == 0u &&
            record->stalfos_death_switch_room == 0u;
    if (record->death_proof_kind > 1u) return false;
    BlueWakeCoopActorSnapshot actor;
    terminal_enemy_to_snapshot(record, &actor);
    uint8_t death_switch = 0u;
    switch (record->profile_name) {
    case BLUEWAKE_COOP_MOBLIN_PROFILE:
        return bluewake_coop_moblin_tombstone_has_terminal_death(&actor) &&
            bluewake_coop_enemy_death_switch(
                actor.profile_name, actor.health, actor.state_flags,
                actor.bokoblin_action, actor.moblin_action,
                actor.darknut_action, actor.spawn_angles[2], &death_switch);
    case BLUEWAKE_COOP_BOKOBLIN_PROFILE:
        return actor.runtime_created == 0u && actor.active == 0u &&
            (actor.state_flags & BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION) &&
            (actor.bokoblin_action == 20 || actor.bokoblin_action == 22) &&
            (actor.state_flags & BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH) &&
            (actor.bokoblin_death_reaction_state == 1u ||
             actor.bokoblin_death_reaction_state == 2u) &&
            bluewake_coop_enemy_death_switch(
                actor.profile_name, actor.health, actor.state_flags,
                actor.bokoblin_action, actor.moblin_action,
                actor.darknut_action, actor.spawn_angles[2], &death_switch);
    case BLUEWAKE_COOP_DARKNUT_PROFILE:
        return bluewake_coop_darknut_tombstone_has_terminal_death(&actor) &&
            bluewake_coop_enemy_death_switch(
                actor.profile_name, actor.health, actor.state_flags,
                actor.bokoblin_action, actor.moblin_action,
                actor.darknut_action, actor.spawn_angles[2], &death_switch);
    case BLUEWAKE_COOP_STALFOS_PROFILE:
        return bluewake_coop_stalfos_switch_proof_valid(&actor);
    default:
        return false;
    }
}

static bool terminal_enemy_ledger_valid(
    const BlueWakeCoopTerminalEnemyLedger* ledger,
    const BlueWakeCoopRuntimeIdentityLedger* identities) {
    if (ledger == NULL || ledger->count >
            BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY)
        return false;
    for (uint16_t i = 0u; i < ledger->count; ++i) {
        const BlueWakeCoopTerminalEnemyTombstone* record =
            &ledger->records[i];
        if (!terminal_enemy_record_valid(record)) return false;
        if (record->runtime_created != 0u) {
            const uint64_t signature = bluewake_coop_runtime_actor_id(
                record->stage_name, record->spawn_room, record->profile_name,
                record->parameters, record->spawn_position_bits);
            bool issued_identity = false;
            for (uint16_t k = 0u; identities != NULL &&
                    k < identities->count; ++k) {
                const BlueWakeCoopRuntimeIdentityRecord* identity =
                    &identities->records[k];
                if (identity->signature_id == signature &&
                    identity->actor_id == record->actor_id &&
                    identity->spawn_ordinal == record->runtime_spawn_ordinal) {
                    issued_identity = true;
                    break;
                }
            }
            if (!issued_identity) return false;
        }
        for (uint16_t j = 0u; j < i; ++j) {
            const BlueWakeCoopTerminalEnemyTombstone* prior =
                &ledger->records[j];
            if (prior->actor_id == record->actor_id &&
                prior->profile_name == record->profile_name &&
                prior->room == record->room &&
                memcmp(prior->stage_name, record->stage_name,
                       sizeof(record->stage_name)) == 0)
                return false;
        }
    }
    return true;
}

BlueWakeCoopSessionStoreEncodeError bluewake_coop_session_store_validate(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    const BlueWakeCoopRuntimeIdentityLedger* identities) {
    if (reducer == NULL || world == NULL)
        return BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_ARGUMENT;
    if (!key_auth_valid(key_auth))
        return BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_KEY_AUTH;
    if (!runtime_identity_ledger_valid(identities))
        return BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_IDENTITIES;
    if (reducer->switch_stage_count > STORE_MAX_STAGES)
        return BLUEWAKE_COOP_SESSION_STORE_ENCODE_TOO_MANY_SWITCH_STAGES;
    if (world->object_count > STORE_MAX_WORLD)
        return BLUEWAKE_COOP_SESSION_STORE_ENCODE_TOO_MANY_WORLD_OBJECTS;
    if (!pig_feed_store_valid(&world->pig_feed_txns))
        return BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_PIG_FEED;
    uint16_t pending_count = 0u;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const BlueWakeCoopPendingPickupCommit* pending =
            &world->pending_pickup_commits[i];
        if (pending->active) {
            if (!pending_pickup_commit_valid(world, pending))
                return BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_WORLD_RECEIPT;
            ++pending_count;
        }
    }
    if (pending_count > world->object_count)
        return BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_WORLD_RECEIPT;
    for (uint16_t i = 0u; i < world->object_count; ++i) {
        const BlueWakeCoopWorldObject* o = &world->objects[i];
        if (!session_world_kind(world, o)) continue;
        if (o->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
            !committed_world_receipts_valid(o))
            return BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_WORLD_RECEIPT;
        if (!stable_world_kind(o)) continue;
        if (!committed_world_receipts_valid(o))
            return BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_WORLD_RECEIPT;
        for (uint16_t j = 0u; j < i; ++j) {
            const BlueWakeCoopWorldObject* prior = &world->objects[j];
            if (session_world_kind(world, prior) &&
                prior->entity_id == o->entity_id &&
                prior->room == o->room &&
                memcmp(prior->stage_name, o->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
                return BLUEWAKE_COOP_SESSION_STORE_ENCODE_DUPLICATE_WORLD_OBJECT;
        }
    }
    for (uint16_t i = 0u; i < reducer->switch_stage_count; ++i) {
        if (!switch_stage_has_latching_state(&reducer->switch_stages[i]))
            continue;
        for (uint16_t j = 0u; j < i; ++j)
            if (switch_stage_has_latching_state(&reducer->switch_stages[j]) &&
                memcmp(reducer->switch_stages[i].stage_name,
                       reducer->switch_stages[j].stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
                return BLUEWAKE_COOP_SESSION_STORE_ENCODE_DUPLICATE_SWITCH_STAGE;
    }
    return BLUEWAKE_COOP_SESSION_STORE_ENCODE_OK;
}

size_t bluewake_coop_session_store_encode_with_runtime_identities(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    const BlueWakeCoopRuntimeIdentityLedger* identities,
    uint8_t* output, size_t capacity) {
    const BlueWakeCoopTerminalEnemyLedger empty_tombstones = {0};
    return bluewake_coop_session_store_encode_with_enemy_tombstones(
        reducer, world, key_auth, identities, &empty_tombstones,
        output, capacity);
}

size_t bluewake_coop_session_store_encode_with_enemy_tombstones(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    const BlueWakeCoopRuntimeIdentityLedger* identities,
    const BlueWakeCoopTerminalEnemyLedger* enemy_tombstones,
    uint8_t* output, size_t capacity) {
    const BlueWakeCoopRuntimeRewardLedger empty_rewards = {0};
    return bluewake_coop_session_store_encode_with_runtime_rewards(
        reducer, world, key_auth, identities, enemy_tombstones,
        &empty_rewards, output, capacity);
}

size_t bluewake_coop_session_store_encode_with_runtime_rewards(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    const BlueWakeCoopRuntimeIdentityLedger* identities,
    const BlueWakeCoopTerminalEnemyLedger* enemy_tombstones,
    const BlueWakeCoopRuntimeRewardLedger* runtime_rewards,
    uint8_t* output, size_t capacity) {
    static const uint8_t magic[8] = {'B','W','C','O','O','P','S','T'};
    if (bluewake_coop_session_store_validate(
            reducer, world, key_auth, identities) !=
        BLUEWAKE_COOP_SESSION_STORE_ENCODE_OK ||
        !terminal_enemy_ledger_valid(enemy_tombstones, identities) ||
        !runtime_reward_ledger_valid(runtime_rewards)) return 0u;
    uint16_t world_count = 0u;
    uint16_t stage_count = 0u;
    for (uint16_t i = 0u; i < world->object_count; ++i) {
        const BlueWakeCoopWorldObject* o = &world->objects[i];
        if (!session_world_kind(world, o)) continue;
        ++world_count;
    }
    for (uint16_t i = 0u; i < reducer->switch_stage_count; ++i) {
        if (switch_stage_has_latching_state(&reducer->switch_stages[i])) {
            ++stage_count;
        }
    }

    if (output != NULL && capacity < STORE_HEADER_SIZE) return 0u;
    StoreWriter w = {output, capacity, STORE_HEADER_SIZE, true};
    write_progress(&w, &reducer->canonical);
    for (uint32_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        put_u64(&w, world->connection_generation[slot]);
        put_u64(&w, reducer->last_inventory_key_sequence[slot]);
    }
    // Keep the v3 sequence-membership byte at its original position. New
    // optional ledgers must follow it so old versioned readers retain the
    // same payload offsets.
    put_u8(&w, reducer->inventory_key_sequence_seen_mask);
    for (uint32_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        put_u64(&w, world->beedle_last_operation_id[slot]);
    put_bytes(&w, world->campaign_id, sizeof(world->campaign_id));
    for (uint16_t i = 0u, written = 0u;
         i < reducer->switch_stage_count && written < stage_count; ++i) {
        const BlueWakeCoopStageSwitchState* s = &reducer->switch_stages[i];
        if (!switch_stage_has_latching_state(s)) continue;
        write_switch_stage(&w, s);
        ++written;
    }
    for (uint16_t i = 0u; i < world->object_count; ++i)
        if (session_world_kind(world, &world->objects[i]))
            write_world(&w, &world->objects[i]);
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        for (uint8_t stage = 0u; stage < BLUEWAKE_COOP_PROGRESS_STAGES;
             ++stage) {
            put_bytes(&w, key_auth->reward_stage_names[slot][stage],
                      BLUEWAKE_COOP_STAGE_NAME_SIZE);
            put_u16(&w, key_auth->reward_counts[slot][stage]);
            put_u8(&w, key_auth->door_spend_counts[slot][stage]);
            put_u64(&w,
                key_auth->reward_after_sequences[slot][stage]);
            put_u8(&w,
                key_auth->reward_after_stage_keys[slot][stage]);
        }
    for (uint32_t i = 0u; i < world->pig_feed_txns.count; ++i)
        write_pig_feed_record(&w, &world->pig_feed_txns.records[i]);
    put_u16(&w, (uint16_t)world->pig_feed_txns.combat_receipt_count);
    for (uint32_t i = 0u; i < world->pig_feed_txns.combat_receipt_count; ++i)
        write_pig_combat_receipt(&w,
            &world->pig_feed_txns.combat_receipts[i]);
    put_u16(&w, identities->count);
    for (uint16_t i = 0u; i < identities->count; ++i) {
        const BlueWakeCoopRuntimeIdentityRecord* record =
            &identities->records[i];
        put_u64(&w, record->signature_id);
        put_u64(&w, record->actor_id);
        put_u16(&w, record->spawn_ordinal);
    }
    uint16_t pending_count = 0u;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i)
        if (world->pending_pickup_commits[i].active) ++pending_count;
    put_u16(&w, pending_count);
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i)
        if (world->pending_pickup_commits[i].active)
            write_pending_pickup(&w, &world->pending_pickup_commits[i]);
    put_u16(&w, enemy_tombstones->count);
    for (uint16_t i = 0u; i < enemy_tombstones->count; ++i) {
        const BlueWakeCoopTerminalEnemyTombstone* record =
            &enemy_tombstones->records[i];
        put_u64(&w, record->actor_id);
        put_u32(&w, record->parameters);
        put_bytes(&w, record->stage_name, sizeof(record->stage_name));
        for (uint8_t axis = 0u; axis < 3u; ++axis)
            put_u32(&w, record->spawn_position_bits[axis]);
        put_u16(&w, (uint16_t)record->spawn_angle_z);
        put_u8(&w, (uint8_t)record->room);
        put_u8(&w, (uint8_t)record->spawn_room);
        put_u16(&w, record->profile_name);
        put_u8(&w, (uint8_t)record->max_health);
        put_u8(&w, (uint8_t)record->health);
        put_u8(&w, record->state_flags);
        put_u16(&w, (uint16_t)record->bokoblin_action);
        put_u16(&w, (uint16_t)record->moblin_action);
        put_u16(&w, (uint16_t)record->darknut_action);
        put_u16(&w, record->bokoblin_death_reaction_state);
        put_u8(&w, record->stalfos_death_switch_proof);
        put_u8(&w, record->stalfos_death_switch_id);
        put_u8(&w, record->stalfos_death_switch_room);
        put_u8(&w, record->death_proof_kind == 0u
            ? 1u : record->death_proof_kind);
        put_u64(&w, record->parent_actor_id);
        put_u16(&w, record->runtime_spawn_ordinal);
        put_u8(&w, record->runtime_created);
        put_u8(&w, record->parent_is_root);
    }
    put_u16(&w, key_auth->bomb_transaction_count);
    for (uint16_t i = 0u; i < key_auth->bomb_transaction_count; ++i) {
        const BlueWakeCoopBombTxnRecord* txn =
            &key_auth->bomb_transactions[i];
        put_u64(&w, txn->operation_id);
        put_u64(&w, txn->before_sequence);
        put_u64(&w, txn->after_sequence);
        put_u8(&w, txn->before_count);
        put_u8(&w, txn->after_count);
        put_u8(&w, txn->slot);
        put_u8(&w, txn->state);
    }
    put_u16(&w, key_auth->beedle_transaction_count);
    for (uint16_t i = 0u; i < key_auth->beedle_transaction_count; ++i) {
        const BlueWakeCoopBeedleTxnRecord* txn =
            &key_auth->beedle_transactions[i];
        put_u64(&w, txn->operation_id);
        put_u16(&w, txn->price);
        put_u16(&w, txn->before_rupees);
        put_u16(&w, txn->after_rupees);
        put_u16(&w, txn->message_id);
        put_u16(&w, txn->unit_price);
        put_u8(&w, txn->item_id);
        put_u8(&w, txn->quantity);
        put_u8(&w, txn->kind);
        put_u8(&w, txn->slot);
        put_u8(&w, txn->state);
    }
    put_u16(&w, runtime_rewards->count);
    for (uint16_t i = 0u; i < runtime_rewards->count; ++i)
        write_runtime_reward(&w, &runtime_rewards->records[i]);
    // Version 24 appends stable player IDs so every legacy payload offset,
    // including the version-23 runtime-reward ledger, stays unchanged.
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        put_bytes(&w, key_auth->player_identity[slot],
                  sizeof(key_auth->player_identity[slot]));
    if (!w.ok || w.offset > BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES ||
        w.offset - STORE_HEADER_SIZE > UINT32_MAX ||
        (output != NULL && capacity < w.offset)) return 0u;
    if (output == NULL) return w.offset;
    memcpy(output, magic, sizeof(magic));
    // Header byte 8 was reserved in versions 1-10. Version 11 stores the
    // reducer's session-lifetime initialized-player mask here, avoiding a
    // payload-layout shift while preserving all older offsets.
    output[8] = (uint8_t)(reducer->player_initialized_mask & 0x0Fu);
    output[9] = BLUEWAKE_COOP_SESSION_STORE_VERSION;
    output[10] = (uint8_t)(stage_count >> 8);
    output[11] = (uint8_t)stage_count;
    output[12] = (uint8_t)(world_count >> 8); output[13] = (uint8_t)world_count;
    const uint32_t payload = (uint32_t)(w.offset - STORE_HEADER_SIZE);
    output[14] = (uint8_t)(payload >> 24); output[15] = (uint8_t)(payload >> 16);
    output[16] = (uint8_t)(payload >> 8); output[17] = (uint8_t)payload;
    const uint32_t crc = crc32_bytes(output + STORE_HEADER_SIZE, payload);
    output[18] = (uint8_t)(crc >> 24); output[19] = (uint8_t)(crc >> 16);
    output[20] = (uint8_t)(crc >> 8); output[21] = (uint8_t)crc;
    output[22] = (uint8_t)(world->pig_feed_txns.count >> 8);
    output[23] = (uint8_t)world->pig_feed_txns.count;
    return w.offset;
}

bool bluewake_coop_session_store_decode(
    const uint8_t* data, size_t size,
    BlueWakeCoopProgressReducer* reducer_out,
    BlueWakeCoopWorldState* world_out,
    BlueWakeCoopSessionKeyAuth* key_auth_out) {
    BlueWakeCoopRuntimeIdentityLedger* ignored_identities =
        malloc(sizeof(*ignored_identities));
    if (ignored_identities == NULL)
        return false;
    const bool decoded =
        bluewake_coop_session_store_decode_with_runtime_identities(
            data, size, reducer_out, world_out, key_auth_out,
            ignored_identities);
    free(ignored_identities);
    return decoded;
}

static bool decode_session_store_into(
    const uint8_t* data, size_t size,
    BlueWakeCoopProgressReducer* reducer_out,
    BlueWakeCoopWorldState* world_out,
    BlueWakeCoopSessionKeyAuth* key_auth_out,
    BlueWakeCoopRuntimeIdentityLedger* identities_out,
    BlueWakeCoopTerminalEnemyLedger* enemy_tombstones_out,
    BlueWakeCoopRuntimeRewardLedger* runtime_rewards_out) {
    static const uint8_t magic[8] = {'B','W','C','O','O','P','S','T'};
    if (data == NULL || reducer_out == NULL || world_out == NULL ||
        key_auth_out == NULL || identities_out == NULL ||
        enemy_tombstones_out == NULL || runtime_rewards_out == NULL ||
        size < STORE_HEADER_SIZE || size > bluewake_coop_session_store_max_size() ||
        memcmp(data, magic, sizeof(magic)) != 0 ||
        (data[9] != STORE_VERSION_1 && data[9] != STORE_VERSION_2 &&
         data[9] != STORE_VERSION_3 && data[9] != STORE_VERSION_4 &&
         data[9] != STORE_VERSION_5 && data[9] != STORE_VERSION_6 &&
         data[9] != STORE_VERSION_7 && data[9] != STORE_VERSION_8 &&
         data[9] != STORE_VERSION_9 && data[9] != STORE_VERSION_10 &&
         data[9] != STORE_VERSION_11 && data[9] != STORE_VERSION_12 &&
        data[9] != STORE_VERSION_13 && data[9] != STORE_VERSION_14 &&
        data[9] != STORE_VERSION_15 && data[9] != STORE_VERSION_16 &&
         data[9] != STORE_VERSION_17 &&
         data[9] != STORE_VERSION_18 && data[9] != STORE_VERSION_19 &&
         data[9] != STORE_VERSION_20 && data[9] != STORE_VERSION_21 &&
         data[9] != STORE_VERSION_22 && data[9] != STORE_VERSION_23 &&
         data[9] != STORE_VERSION_24) ||
        (data[9] < STORE_VERSION_11 && data[8] != 0u) ||
        (data[9] >= STORE_VERSION_11 && (data[8] & 0xF0u) != 0u) ||
        (data[9] < STORE_VERSION_5 &&
         (data[22] != 0u || data[23] != 0u))) return false;
    const uint16_t stage_count = (uint16_t)(((uint16_t)data[10] << 8) | data[11]);
    const uint16_t world_count = (uint16_t)(((uint16_t)data[12] << 8) | data[13]);
    const uint16_t pig_feed_count = data[9] >= STORE_VERSION_5
        ? (uint16_t)(((uint16_t)data[22] << 8) | data[23]) : 0u;
    const uint32_t payload = ((uint32_t)data[14] << 24) | ((uint32_t)data[15] << 16) |
                             ((uint32_t)data[16] << 8) | data[17];
    if (stage_count > STORE_MAX_STAGES || world_count > STORE_MAX_WORLD ||
        pig_feed_count > BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY ||
        payload != size - STORE_HEADER_SIZE) return false;
    const uint32_t expected_crc = ((uint32_t)data[18] << 24) |
        ((uint32_t)data[19] << 16) | ((uint32_t)data[20] << 8) | data[21];
    if (crc32_bytes(data + STORE_HEADER_SIZE, payload) != expected_crc)
        return false;
    memset(reducer_out, 0, sizeof(*reducer_out));
    memset(world_out, 0, sizeof(*world_out));
    memset(key_auth_out, 0, sizeof(*key_auth_out));
    memset(identities_out, 0, sizeof(*identities_out));
    memset(enemy_tombstones_out, 0, sizeof(*enemy_tombstones_out));
    memset(runtime_rewards_out, 0, sizeof(*runtime_rewards_out));
    bluewake_coop_progress_reducer_init(reducer_out);
    bluewake_coop_world_state_init(world_out);
    StoreReader r = {data, size, STORE_HEADER_SIZE, true};
    read_progress(&r, &reducer_out->canonical, data[9]);
    if (data[9] >= STORE_VERSION_3) {
        for (uint32_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
            world_out->connection_generation[slot] = get_u64(&r);
            reducer_out->last_inventory_key_sequence[slot] = get_u64(&r);
        }
        reducer_out->inventory_key_sequence_seen_mask = get_u8(&r);
        if ((reducer_out->inventory_key_sequence_seen_mask & 0xF0u) != 0u)
            return false;
    }
    if (data[9] >= STORE_VERSION_12) {
        for (uint32_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
            world_out->beedle_last_operation_id[slot] = get_u64(&r);
    }
    if (data[9] >= STORE_VERSION_13)
        get_bytes(&r, world_out->campaign_id, sizeof(world_out->campaign_id));
    if (data[9] >= STORE_VERSION_11) {
        reducer_out->player_initialized_mask = data[8];
    } else if (data[9] >= STORE_VERSION_3) {
        // Prior stores persisted source-sequence membership but not the
        // separate lifetime marker. Use that membership as the migration
        // baseline so a returning player cannot re-add cleared starting gear.
        reducer_out->player_initialized_mask =
            reducer_out->inventory_key_sequence_seen_mask;
    } else {
        // The oldest formats have no per-player membership metadata. Treat
        // all slots as initialized conservatively: otherwise any stale save
        // could be mistaken for a first contribution after migration.
        reducer_out->player_initialized_mask = 0x0Fu;
    }
    reducer_out->switch_stage_count = stage_count;
    for (uint16_t i = 0u; i < stage_count; ++i) {
        BlueWakeCoopStageSwitchState* s = &reducer_out->switch_stages[i];
        get_bytes(&r, s->stage_name, sizeof(s->stage_name)); s->save_slot = get_u8(&r);
        for (uint32_t k = 0u; k < 2u; ++k) s->dan_switches[k] = get_u32(&r);
        for (uint32_t room = 0u; room < 64u; ++room)
            for (uint32_t k = 0u; k < 3u; ++k)
                s->zone_switches[room][k] = get_u16(&r);
        if (!r.ok || !switch_stage_valid(s) ||
            !switch_stage_has_latching_state(s)) return false;
        for (uint16_t j = 0u; j < i; ++j)
            if (memcmp(s->stage_name, reducer_out->switch_stages[j].stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) return false;
    }
    for (uint16_t i = 0u; i < world_count; ++i) {
        BlueWakeCoopWorldObject* o = &world_out->objects[i];
        uint64_t entity = ((uint64_t)get_u32(&r) << 32) | get_u32(&r);
        o->entity_id = entity; o->revision = get_u32(&r); o->value = get_u32(&r);
        o->kind = get_u8(&r); o->room = (int8_t)get_u8(&r);
        get_bytes(&r, o->stage_name, sizeof(o->stage_name));
        o->source_parameters = get_u32(&r);
        const uint8_t receipts = get_u8(&r);
        if (!r.ok ||
            !(stable_world_kind(o) ||
              (data[9] >= STORE_VERSION_14 && o->kind ==
                   BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
               o->entity_id != 0u && o->revision != 0u)) ||
            (data[9] < STORE_VERSION_3 &&
             (receipts & 0xF0u) != 0u) ||
            !committed_world_receipts_valid(o))
            return false;
        if (o->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
            o->kind != BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE &&
            o->kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
            o->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED && receipts != 0u)
            return false;
        if (o->kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE &&
            (data[9] < STORE_VERSION_16 ||
             o->source_parameters == 0u || o->value > 7u))
            return false;
        if (o->kind == BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE &&
            (o->value > 1u ||
             ((o->source_parameters >> 24u) & 3u) != 2u ||
             ((o->source_parameters >> 8u) & 0xFFu) >= 0xF0u ||
             ((((o->source_parameters >> 8u) & 0xFFu) >= 0xC0u) &&
              (o->room < 0 || o->room >= 64)) ||
             !bluewake_coop_progress_switch_is_toggle(
                 o->stage_name, (uint8_t)(o->source_parameters >> 8u),
                 (uint8_t)o->room)))
            return false;
        if (o->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED &&
            o->source_parameters != 0u &&
            !BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID_VALUE(
                o->source_parameters))
            return false;
        if (o->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN) {
            if ((receipts & 8u) != 0u) return false;
            o->tbox_small_key_receipt_committed = (receipts & 1u) != 0u;
            o->tbox_dungeon_item_receipt_committed = (receipts & 2u) != 0u;
            o->tbox_heart_receipt_committed = (receipts & 4u) != 0u;
            if (data[9] >= STORE_VERSION_3) {
                o->tbox_dungeon_item_receipt_pending =
                    (receipts & 0x10u) != 0u;
                o->tbox_heart_receipt_pending =
                    (receipts & 0x20u) != 0u;
                o->tbox_dungeon_item_baseline_valid =
                    (receipts & 0x40u) != 0u;
                o->tbox_heart_baseline_valid = (receipts & 0x80u) != 0u;
                o->tbox_dungeon_item_baseline_sequence = get_u64(&r);
                o->tbox_dungeon_item_baseline_save_slot = get_u8(&r);
                o->tbox_heart_baseline_sequence = get_u64(&r);
                o->tbox_heart_baseline_maximum_health = get_u16(&r);
                o->tbox_heart_item_number = get_u8(&r);
                if (data[9] >= STORE_VERSION_7) {
                    const uint8_t exact_receipts = get_u8(&r);
                    if ((exact_receipts & 0xF8u) != 0u) return false;
                    o->tbox_exact_receipt_pending =
                        (exact_receipts & 1u) != 0u;
                    o->tbox_exact_receipt_committed =
                        (exact_receipts & 2u) != 0u;
                    o->tbox_exact_baseline_valid =
                        (exact_receipts & 4u) != 0u;
                    o->tbox_exact_baseline_sequence = get_u64(&r);
                    o->tbox_exact_item_number = get_u8(&r);
                    o->tbox_exact_flag_byte = get_u8(&r);
                    o->tbox_exact_flag_mask = get_u8(&r);
                    o->tbox_exact_kind = get_u8(&r);
                    o->tbox_exact_baseline_item_slot = get_u8(&r);
                    if (data[9] >= STORE_VERSION_10) {
                        o->tbox_exact_baseline_count = get_u8(&r);
                        get_bytes(&r, o->tbox_exact_baseline_bottle_slots,
                                  sizeof(o->tbox_exact_baseline_bottle_slots));
                    }
                }
                const uint8_t claimant = (uint8_t)((o->value >> 8u) & 0xFFu);
                if (claimant != 0u && claimant <= BLUEWAKE_COOP_PLAYERS) {
                    const uint8_t slot = (uint8_t)(claimant - 1u);
                    if (reducer_out->last_inventory_key_sequence[slot] >
                        o->tbox_dungeon_item_baseline_sequence)
                        o->tbox_dungeon_item_baseline_sequence =
                            reducer_out->last_inventory_key_sequence[slot];
                    if (reducer_out->last_inventory_key_sequence[slot] >
                        o->tbox_heart_baseline_sequence)
                        o->tbox_heart_baseline_sequence =
                            reducer_out->last_inventory_key_sequence[slot];
                    if (reducer_out->last_inventory_key_sequence[slot] >
                        o->tbox_exact_baseline_sequence)
                        o->tbox_exact_baseline_sequence =
                            reducer_out->last_inventory_key_sequence[slot];
                }
            }
            if (!r.ok || !committed_world_receipts_valid(o)) return false;
        }
        if (o->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM ||
            o->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED) {
            o->pickup_award_receipt_committed = (receipts & 8u) != 0u;
            if ((receipts & 7u) != 0u) return false;
        }
        for (uint16_t j = 0u; j < i; ++j)
            if (world_out->objects[j].entity_id == o->entity_id &&
                world_out->objects[j].room == o->room &&
                memcmp(world_out->objects[j].stage_name, o->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) return false;
        ++world_out->object_count;
    }
    if (data[9] >= STORE_VERSION_4) {
        for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
            for (uint8_t stage = 0u; stage < BLUEWAKE_COOP_PROGRESS_STAGES;
                 ++stage) {
                get_bytes(&r, key_auth_out->reward_stage_names[slot][stage],
                          BLUEWAKE_COOP_STAGE_NAME_SIZE);
                key_auth_out->reward_counts[slot][stage] = get_u16(&r);
                key_auth_out->door_spend_counts[slot][stage] = get_u8(&r);
                if (data[9] >= STORE_VERSION_8) {
                    key_auth_out->reward_after_sequences[slot][stage] =
                        get_u64(&r);
                    key_auth_out->reward_after_stage_keys[slot][stage] =
                        get_u8(&r);
                } else {
                    // Generic legacy reward credits lack an exact transition
                    // binding and cannot safely authorize a future key delta.
                    key_auth_out->reward_counts[slot][stage] = 0u;
                }
            }
        if (data[9] < STORE_VERSION_8) {
            // Keep a stage name only where a durable door spend still needs it.
            for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
                for (uint8_t stage = 0u;
                     stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage)
                    if (key_auth_out->door_spend_counts[slot][stage] == 0u)
                        memset(key_auth_out->reward_stage_names[slot][stage], 0,
                               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        }
        if (!r.ok || !key_auth_valid(key_auth_out))
            return false;
    }
    world_out->pig_feed_txns.count = pig_feed_count;
    for (uint32_t i = 0u; i < pig_feed_count; ++i)
        read_pig_feed_record(&r, &world_out->pig_feed_txns.records[i]);
    if (!r.ok || !pig_feed_store_valid(&world_out->pig_feed_txns))
        return false;
    if (data[9] >= STORE_VERSION_9) {
        world_out->pig_feed_txns.combat_receipt_count = get_u16(&r);
        if (!r.ok || world_out->pig_feed_txns.combat_receipt_count >
                         BLUEWAKE_COOP_PIG_COMBAT_RECEIPT_CAPACITY)
            return false;
        for (uint32_t i = 0u;
             i < world_out->pig_feed_txns.combat_receipt_count; ++i)
            read_pig_combat_receipt(&r,
                &world_out->pig_feed_txns.combat_receipts[i]);
        if (!r.ok || !pig_feed_store_valid(&world_out->pig_feed_txns))
            return false;
    }
    if (data[9] >= STORE_VERSION_6) {
        identities_out->count = get_u16(&r);
        if (!r.ok || identities_out->count >
                         BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY)
            return false;
        for (uint16_t i = 0u; i < identities_out->count; ++i) {
            BlueWakeCoopRuntimeIdentityRecord* record =
                &identities_out->records[i];
            record->signature_id = get_u64(&r);
            record->actor_id = get_u64(&r);
            record->spawn_ordinal = get_u16(&r);
        }
        if (!r.ok || !runtime_identity_ledger_valid(identities_out))
            return false;
    }
    if (data[9] >= STORE_VERSION_14) {
        const uint16_t pending_count = get_u16(&r);
        if (!r.ok || pending_count > BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS)
            return false;
        for (uint16_t i = 0u; i < pending_count; ++i) {
            BlueWakeCoopPendingPickupCommit* pending =
                &world_out->pending_pickup_commits[i];
            read_pending_pickup(&r, pending);
            if (!r.ok || !pending_pickup_commit_valid(world_out, pending))
                return false;
        }
        for (uint16_t i = 0u; i < world_out->object_count; ++i) {
            const BlueWakeCoopWorldObject* object = &world_out->objects[i];
            if (object->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED)
                continue;
            uint16_t matches = 0u;
            for (uint16_t j = 0u; j < pending_count; ++j)
                if (session_pending_matches_object(
                    &world_out->pending_pickup_commits[j], object))
                    ++matches;
            if (matches != 1u) return false;
        }
    }
    if (data[9] >= STORE_VERSION_15) {
        enemy_tombstones_out->count = get_u16(&r);
        if (!r.ok || enemy_tombstones_out->count >
                BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY)
            return false;
        for (uint16_t i = 0u; i < enemy_tombstones_out->count; ++i) {
            BlueWakeCoopTerminalEnemyTombstone* record =
                &enemy_tombstones_out->records[i];
            record->actor_id = get_u64(&r);
            record->parameters = get_u32(&r);
            get_bytes(&r, record->stage_name, sizeof(record->stage_name));
            for (uint8_t axis = 0u; axis < 3u; ++axis)
                record->spawn_position_bits[axis] = get_u32(&r);
            record->spawn_angle_z = (int16_t)get_u16(&r);
            record->room = (int8_t)get_u8(&r);
            record->spawn_room = (int8_t)get_u8(&r);
            record->profile_name = get_u16(&r);
            record->max_health = (int8_t)get_u8(&r);
            record->health = (int8_t)get_u8(&r);
            record->state_flags = get_u8(&r);
            record->bokoblin_action = (int16_t)get_u16(&r);
            record->moblin_action = (int16_t)get_u16(&r);
            record->darknut_action = (int16_t)get_u16(&r);
            record->bokoblin_death_reaction_state = get_u16(&r);
            record->stalfos_death_switch_proof = get_u8(&r);
            record->stalfos_death_switch_id = get_u8(&r);
            record->stalfos_death_switch_room = get_u8(&r);
            record->death_proof_kind = data[9] >= STORE_VERSION_21
                ? get_u8(&r) : 0u;
            if (data[9] >= STORE_VERSION_23) {
                record->parent_actor_id = get_u64(&r);
                record->runtime_spawn_ordinal = get_u16(&r);
                record->runtime_created = get_u8(&r);
                record->parent_is_root = get_u8(&r);
            }
        }
        if (!r.ok || !terminal_enemy_ledger_valid(
                enemy_tombstones_out, identities_out))
            return false;
    }
    if (data[9] >= STORE_VERSION_17) {
        key_auth_out->bomb_transaction_count = get_u16(&r);
        if (!r.ok || key_auth_out->bomb_transaction_count >
                BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY)
            return false;
        for (uint16_t i = 0u; i < key_auth_out->bomb_transaction_count; ++i) {
            BlueWakeCoopBombTxnRecord* txn =
                &key_auth_out->bomb_transactions[i];
            txn->operation_id = get_u64(&r);
            txn->before_sequence = get_u64(&r);
            txn->after_sequence = get_u64(&r);
            txn->before_count = get_u8(&r);
            txn->after_count = get_u8(&r);
            txn->slot = get_u8(&r);
            txn->state = get_u8(&r);
        }
        if (!r.ok || !key_auth_valid(key_auth_out)) return false;
    }
    if (data[9] >= STORE_VERSION_18) {
        key_auth_out->beedle_transaction_count = get_u16(&r);
        if (!r.ok || key_auth_out->beedle_transaction_count >
                BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY)
            return false;
        for (uint16_t i = 0u; i < key_auth_out->beedle_transaction_count; ++i) {
            BlueWakeCoopBeedleTxnRecord* txn =
                &key_auth_out->beedle_transactions[i];
            txn->operation_id = get_u64(&r);
            txn->price = get_u16(&r);
            txn->before_rupees = get_u16(&r);
            txn->after_rupees = get_u16(&r);
            txn->message_id = get_u16(&r);
            if (data[9] >= STORE_VERSION_19)
                txn->unit_price = get_u16(&r);
            txn->item_id = get_u8(&r);
            txn->quantity = get_u8(&r);
            txn->kind = get_u8(&r);
            txn->slot = get_u8(&r);
            txn->state = get_u8(&r);
        }
        if (!r.ok || !key_auth_valid(key_auth_out)) return false;
    }
    if (data[9] >= STORE_VERSION_22) {
        runtime_rewards_out->count = get_u16(&r);
        if (!r.ok || runtime_rewards_out->count >
                BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY)
            return false;
        for (uint16_t i = 0u; i < runtime_rewards_out->count; ++i) {
            read_runtime_reward(&r, &runtime_rewards_out->records[i]);
            if (!r.ok || !runtime_reward_record_valid(
                    &runtime_rewards_out->records[i]))
                return false;
        }
        if (!runtime_reward_ledger_valid(runtime_rewards_out)) return false;
    }
    if (data[9] >= STORE_VERSION_24) {
        for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
            get_bytes(&r, key_auth_out->player_identity[slot],
                      sizeof(key_auth_out->player_identity[slot]));
    }
    if (!r.ok || r.offset != size)
        return false;
    return true;
}

bool bluewake_coop_session_store_decode_with_runtime_identities(
    const uint8_t* data, size_t size,
    BlueWakeCoopProgressReducer* reducer_out,
    BlueWakeCoopWorldState* world_out,
    BlueWakeCoopSessionKeyAuth* key_auth_out,
    BlueWakeCoopRuntimeIdentityLedger* identities_out) {
    BlueWakeCoopTerminalEnemyLedger* ignored_tombstones =
        malloc(sizeof(*ignored_tombstones));
    if (ignored_tombstones == NULL) return false;
    const bool decoded = bluewake_coop_session_store_decode_with_enemy_tombstones(
        data, size, reducer_out, world_out, key_auth_out, identities_out,
        ignored_tombstones);
    free(ignored_tombstones);
    return decoded;
}

bool bluewake_coop_session_store_decode_with_enemy_tombstones(
    const uint8_t* data, size_t size,
    BlueWakeCoopProgressReducer* reducer_out,
    BlueWakeCoopWorldState* world_out,
    BlueWakeCoopSessionKeyAuth* key_auth_out,
    BlueWakeCoopRuntimeIdentityLedger* identities_out,
    BlueWakeCoopTerminalEnemyLedger* enemy_tombstones_out) {
    BlueWakeCoopRuntimeRewardLedger* ignored_rewards =
        malloc(sizeof(*ignored_rewards));
    if (ignored_rewards == NULL) return false;
    const bool decoded = bluewake_coop_session_store_decode_with_runtime_rewards(
        data, size, reducer_out, world_out, key_auth_out, identities_out,
        enemy_tombstones_out, ignored_rewards);
    free(ignored_rewards);
    return decoded;
}

bool bluewake_coop_session_store_decode_with_runtime_rewards(
    const uint8_t* data, size_t size,
    BlueWakeCoopProgressReducer* reducer_out,
    BlueWakeCoopWorldState* world_out,
    BlueWakeCoopSessionKeyAuth* key_auth_out,
    BlueWakeCoopRuntimeIdentityLedger* identities_out,
    BlueWakeCoopTerminalEnemyLedger* enemy_tombstones_out,
    BlueWakeCoopRuntimeRewardLedger* runtime_rewards_out) {
    if (reducer_out == NULL || world_out == NULL || key_auth_out == NULL ||
        identities_out == NULL || enemy_tombstones_out == NULL ||
        runtime_rewards_out == NULL)
        return false;
    BlueWakeCoopProgressReducer* reducer_tmp = malloc(sizeof(*reducer_tmp));
    BlueWakeCoopWorldState* world_tmp = malloc(sizeof(*world_tmp));
    BlueWakeCoopSessionKeyAuth* key_auth_tmp = malloc(sizeof(*key_auth_tmp));
    BlueWakeCoopRuntimeIdentityLedger* identities_tmp =
        malloc(sizeof(*identities_tmp));
    BlueWakeCoopTerminalEnemyLedger* tombstones_tmp =
        malloc(sizeof(*tombstones_tmp));
    BlueWakeCoopRuntimeRewardLedger* rewards_tmp =
        malloc(sizeof(*rewards_tmp));
    if (reducer_tmp == NULL || world_tmp == NULL || key_auth_tmp == NULL ||
        identities_tmp == NULL || tombstones_tmp == NULL ||
        rewards_tmp == NULL) {
        free(reducer_tmp);
        free(world_tmp);
        free(key_auth_tmp);
        free(identities_tmp);
        free(tombstones_tmp);
        free(rewards_tmp);
        return false;
    }
    const bool decoded = decode_session_store_into(
        data, size, reducer_tmp, world_tmp, key_auth_tmp, identities_tmp,
        tombstones_tmp, rewards_tmp);
    if (decoded) {
        *reducer_out = *reducer_tmp;
        *world_out = *world_tmp;
        *key_auth_out = *key_auth_tmp;
        *identities_out = *identities_tmp;
        *enemy_tombstones_out = *tombstones_tmp;
        *runtime_rewards_out = *rewards_tmp;
    }
    free(reducer_tmp);
    free(world_tmp);
    free(key_auth_tmp);
    free(identities_tmp);
    free(tombstones_tmp);
    free(rewards_tmp);
    return decoded;
}
