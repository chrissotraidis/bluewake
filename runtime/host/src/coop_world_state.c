// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_world_state.h"

#include <string.h>

int8_t bluewake_coop_tbox_scene_room(int8_t actor_room,
                                     int16_t home_angle_x) {
    if (actor_room >= 0)
        return actor_room;
    return (int8_t)((uint16_t)home_angle_x & 0x3Fu);
}

bool bluewake_coop_world_swheavy_toggle_actor_matches(
    const BlueWakeCoopWorldEvent* proposal,
    const BlueWakeCoopActorSnapshot* actor) {
    if (proposal == NULL || actor == NULL ||
        proposal->kind != BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE ||
        proposal->entity_id == 0u || proposal->value > 1u ||
        actor->active == 0u || actor->actor_id != proposal->entity_id ||
        actor->profile_name != BLUEWAKE_COOP_SWHEAVY_PROFILE ||
        actor->runtime_created != 0u || actor->parent_is_root != 1u ||
        actor->parent_actor_id != 0u ||
        actor->parameters != proposal->source_parameters ||
        ((actor->parameters >> 24u) & 3u) != 2u ||
        actor->room != proposal->room ||
        memcmp(actor->stage_name, proposal->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return false;
    const uint8_t switch_id = (uint8_t)(proposal->source_parameters >> 8u);
    if (switch_id >= 0xF0u ||
        (switch_id >= 0xC0u &&
         (proposal->room < 0 || proposal->room >= 64)) ||
        !bluewake_coop_progress_switch_is_toggle(
            proposal->stage_name, switch_id, (uint8_t)proposal->room))
        return false;
    return true;
}

// Internal extension; keep the public receipt structure and enum ABI stable.
#define PICKUP_RECEIPT_RESOURCE_DELTA 15u

static bool resource_capacity_index(uint8_t resource_index,
                                    uint8_t* capacity_index_out) {
    if (capacity_index_out == NULL)
        return false;
    switch (resource_index) {
    case 0u: *capacity_index_out = 2u; return true; // arrows
    case 1u: *capacity_index_out = 3u; return true; // bombs
    case 2u: *capacity_index_out = 1u; return true; // magic
    default: return false;
    }
}

static bool bottle_history_flag(uint8_t item_id, uint8_t* byte_out,
                                uint8_t* mask_out) {
    if (byte_out == NULL || mask_out == NULL)
        return false;
    // GZLE01 d_item_data.h item numbers plus d_save.cpp
    // dSv_player_get_item_c::onBottleItem mapping. Unused 0x5A..0x60 entries
    // call item_func_bin and therefore intentionally have no receipt mapping.
    switch (item_id) {
    case 0x4Fu: *byte_out = 0u; *mask_out = 0x02u; return true; // empty Bship
    case 0x50u: *byte_out = 0u; *mask_out = 0x04u; return true; // empty bottle
    case 0x51u: *byte_out = 0u; *mask_out = 0x08u; return true; // red potion
    case 0x52u: *byte_out = 0u; *mask_out = 0x10u; return true; // green potion
    case 0x53u: *byte_out = 0u; *mask_out = 0x20u; return true; // blue potion
    case 0x54u: *byte_out = 0u; *mask_out = 0x40u; return true; // half soup
    case 0x55u: *byte_out = 0u; *mask_out = 0x80u; return true; // soup
    case 0x56u: *byte_out = 1u; *mask_out = 0x02u; return true; // water
    case 0x57u: *byte_out = 1u; *mask_out = 0x04u; return true; // fairy
    case 0x58u: *byte_out = 1u; *mask_out = 0x08u; return true; // firefly
    case 0x59u: *byte_out = 1u; *mask_out = 0x10u; return true; // forest water
    default: return false;
    }
}

static bool bottle_pickup_item(uint8_t item_id) {
    return item_id >= 0x50u && item_id <= 0x59u;
}

// GZLE01 d_item.cpp item award functions write these exact dInventorySlot_e
// entries. Keep the table limited to awards that call setItem; non-slot gear
// and collectible upgrades use different save fields and need their own proof.
static bool inventory_slot_for_pickup(uint8_t item_id, uint8_t* slot_out) {
    if (slot_out == NULL)
        return false;
    switch (item_id) {
    case 0x20u: *slot_out = 0u; return true;  // telescope
    case 0x78u: *slot_out = 1u; return true;  // sail
    case 0x21u: *slot_out = 7u; return true;  // Tingle Tuner
    case 0x22u: *slot_out = 2u; return true;  // Wind Waker
    case 0x23u: *slot_out = 8u; return true;  // Picto Box
    case 0x24u: *slot_out = 4u; return true;  // Spoils Bag
    case 0x25u: *slot_out = 3u; return true;  // Grappling Hook
    case 0x26u: *slot_out = 8u; return true;  // Deluxe Picto Box
    case 0x27u: *slot_out = 12u; return true; // Bow
    case 0x29u: *slot_out = 9u; return true;  // Iron Boots
    case 0x2Au: *slot_out = 10u; return true; // Magic Armor
    case 0x2Cu: *slot_out = 11u; return true; // Bait Bag
    case 0x2Du: *slot_out = 5u; return true;  // Boomerang
    case 0x2Fu: *slot_out = 19u; return true; // Hookshot
    case 0x30u: *slot_out = 18u; return true; // Delivery Bag
    case 0x31u: *slot_out = 13u; return true; // Bomb Bag
    case 0x33u: *slot_out = 20u; return true; // Skull Hammer
    case 0x34u: *slot_out = 6u; return true;  // Deku Leaf
    case 0x35u: *slot_out = 12u; return true; // Magic Arrows
    case 0x36u: *slot_out = 12u; return true; // Light Arrows
    default: return false;
    }
}

// GZLE01 d_item.cpp item functions call onCollect for these permanent gear
// upgrades. The reducer exposes only mCollect bits that are monotonic.
static bool collectible_flag_for_pickup(uint8_t item_id, uint8_t* byte_out,
                                        uint8_t* mask_out) {
    if (byte_out == NULL || mask_out == NULL)
        return false;
    switch (item_id) {
    case 0x28u: *byte_out = 2u; *mask_out = 0x01u; return true; // bracelets
    case 0x38u: *byte_out = 0u; *mask_out = 0x01u; return true; // sword
    case 0x39u: *byte_out = 0u; *mask_out = 0x02u; return true; // sword 1
    case 0x3Au: *byte_out = 0u; *mask_out = 0x04u; return true; // sword 2
    case 0x3Bu: *byte_out = 1u; *mask_out = 0x01u; return true; // shield
    case 0x3Cu: *byte_out = 1u; *mask_out = 0x02u; return true; // mirror shield
    case 0x3Du: *byte_out = 0u; *mask_out = 0x01u; return true; // dropped sword
    case 0x3Eu: *byte_out = 0u; *mask_out = 0x08u; return true; // sword 3
    case 0x42u: *byte_out = 3u; *mask_out = 0x01u; return true; // pirates charm
    case 0x43u: *byte_out = 4u; *mask_out = 0x01u; return true; // hero charm
    default: return false;
    }
}

// GZLE01 d_item.cpp capacity-upgrade handlers write these exact maximum
// fields. The target values mirror setWalletSize/setBombMax/setArrowMax and
// setItemMaxMagicCount in the corresponding award functions.
static bool capacity_for_pickup(uint8_t item_id, uint8_t* index_out,
                                uint8_t* target_out) {
    if (index_out == NULL || target_out == NULL)
        return false;
    switch (item_id) {
    case 0xABu: *index_out = 0u; *target_out = 1u; return true;  // wallet 1
    case 0xACu: *index_out = 0u; *target_out = 2u; return true;  // wallet 2
    case 0xADu: *index_out = 3u; *target_out = 60u; return true; // bombs 60
    case 0xAEu: *index_out = 3u; *target_out = 99u; return true; // bombs 99
    case 0xAFu: *index_out = 2u; *target_out = 60u; return true; // arrows 60
    case 0xB0u: *index_out = 2u; *target_out = 99u; return true; // arrows 99
    case 0xB2u: *index_out = 1u; *target_out = 32u; return true; // magic
    default: return false;
    }
}

static bool unique_quest_flag(uint8_t item_id, uint8_t* kind_out,
                              uint8_t* mask_out) {
    if (kind_out == NULL || mask_out == NULL)
        return false;
    if (item_id >= 0x61u && item_id <= 0x68u) {
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_TRIFORCE;
        *mask_out = (uint8_t)(1u << (item_id - 0x61u));
        return true;
    }
    if (item_id >= 0x69u && item_id <= 0x6Bu) {
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_SYMBOL;
        *mask_out = (uint8_t)(1u << (item_id - 0x69u));
        return true;
    }
    if (item_id >= 0x6Du && item_id <= 0x72u) {
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_TACT;
        *mask_out = (uint8_t)(1u << (item_id - 0x6Du));
        return true;
    }
    return false;
}

static bool pickup_receipt_flag(const BlueWakeCoopProgress* progress,
                                uint8_t kind, uint8_t flag_byte,
                                uint8_t* value_out) {
    if (progress == NULL || value_out == NULL)
        return false;
    switch (kind) {
    case BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_HISTORY:
        if (flag_byte >= BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES)
            return false;
        *value_out = progress->item_ownership_flags[flag_byte];
        return true;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_COLLECT_FLAG:
        if (flag_byte >= BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES)
            return false;
        *value_out = progress->collectible_flags[flag_byte];
        return true;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_BAG_EVER:
        if (flag_byte != 0u)
            return false;
        *value_out = progress->bag_ever_owned[5u];
        return true;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_RESERVE_FLAG:
        if (flag_byte >= BLUEWAKE_COOP_PROGRESS_RESERVE_FLAG_BYTES)
            return false;
        *value_out = progress->bag_ever_owned[flag_byte];
        return true;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_EVENT_FLAG: {
        // The compact OR projection stores 16*33 stage bytes first, then
        // the 68 persistent event-flag bytes collected from dSv_event_c.
        if (flag_byte >= 68u)
            return false;
        const uint32_t index = BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
            BLUEWAKE_COOP_PROGRESS_STAGES * 33u + flag_byte;
        if (index >= BLUEWAKE_COOP_PROGRESS_OR_BYTES)
            return false;
        *value_out = progress->or_bytes[index];
        return true;
    }
    case BLUEWAKE_COOP_PICKUP_RECEIPT_ACQUIRED_MAP:
        if (flag_byte >= 16u)
            return false;
        // Save-progress OR bytes start at GZLE01 offset 0x4CDC. Within each
        // acquired-map word, memory bytes are big-endian; leave the separately
        // clearable open/complete rows out of this receipt.
        *value_out = progress->or_bytes[flag_byte];
        return true;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_TRIFORCE:
        if (flag_byte != 0u)
            return false;
        *value_out = progress->triforce_flags;
        return true;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_SYMBOL:
        if (flag_byte != 0u)
            return false;
        *value_out = progress->symbol_flags;
        return true;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_TACT:
        if (flag_byte != 0u)
            return false;
        *value_out = progress->tact_flags;
        return true;
    case BLUEWAKE_COOP_PICKUP_RECEIPT_DUNGEON_ITEM: {
        if (flag_byte >= BLUEWAKE_COOP_PROGRESS_STAGES)
            return false;
        // Each stage occupies 33 bytes in the compact OR sample. Field 32 is
        // dSv_memBit_c::mDungeonItem; MAP, COMPASS, and BOSS_KEY are bits 0-2.
        const uint32_t index = BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
            (uint32_t)flag_byte * 33u + 32u;
        if (index >= BLUEWAKE_COOP_PROGRESS_OR_BYTES)
            return false;
        *value_out = progress->or_bytes[index];
        return true;
    }
    default:
        return false;
    }
}

static bool pickup_receipt_mapping(uint8_t item_id, uint8_t stage_save_slot,
                                   uint8_t* kind_out,
                                   uint8_t* byte_out, uint8_t* mask_out) {
    if (kind_out == NULL || byte_out == NULL || mask_out == NULL)
        return false;
    if (bottle_history_flag(item_id, byte_out, mask_out)) {
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_HISTORY;
        return true;
    }
    if (item_id >= 0x4Cu && item_id <= 0x4Eu) {
        if (stage_save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
            return false;
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_DUNGEON_ITEM;
        *byte_out = stage_save_slot;
        *mask_out = (uint8_t)(1u << (item_id - 0x4Cu));
        return true;
    }
    if (collectible_flag_for_pickup(item_id, byte_out, mask_out)) {
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_COLLECT_FLAG;
        return true;
    }
    if (item_id == 0x82u || item_id == 0x83u) {
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_BAG_EVER;
        *byte_out = 0u;
        *mask_out = item_id == 0x82u ? 0x01u : 0x02u;
        return true;
    }
    // Trade goods (0x8C..0x93) call onGetItemReserve with indices 0..7.
    // Reserve-delivered story items (0x94..0x9E) call it with indices 8..18.
    // The progress sampler captures mReserveFlags at save offset 0x4C98 in
    // bag_ever_owned[0..3], so both ranges map directly to its exact bit.
    if (item_id >= 0x8Cu && item_id <= 0x9Eu) {
        const uint8_t reserve_index = (uint8_t)(item_id - 0x8Cu);
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_RESERVE_FLAG;
        *byte_out = (uint8_t)(reserve_index / 8u);
        *mask_out = (uint8_t)(1u << (reserve_index % 8u));
        return true;
    }
    if (item_id >= 0xC2u && item_id <= 0xFEu) {
        // Retail item IDs run opposite chart numbers: C2 awards chart 61,
        // and FE awards chart 1. onGetCollectMap stores bit n in word n >> 5.
        const uint8_t chart = (uint8_t)(0xFFu - item_id);
        const uint8_t word = (uint8_t)(chart >> 5u);
        const uint8_t lane = (uint8_t)((chart & 31u) >> 3u);
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_ACQUIRED_MAP;
        *byte_out = (uint8_t)(word * 4u + 3u - lane);
        *mask_out = (uint8_t)(1u << (chart & 7u));
        return true;
    }
    if (item_id >= 0xB9u && item_id <= 0xC1u) {
        // ZeldaRET d_item.cpp maps 0xB9..0xBE to Lithographs 1..6 and
        // 0xBF..0xC1's collectmap64..62 handlers to Lithographs 7..9.
        // The latter IDs are marked unused in d_item_data.h, but their
        // handlers have these exact save effects if invoked.
        // Event register IDs encode the byte in the high byte and bit mask in
        // the low byte; the progress projection keeps the matching event byte.
        static const uint8_t event_bytes[9] = {
            0x35u, 0x35u, 0x35u, 0x35u, 0x36u, 0x36u, 0x36u, 0x36u, 0x36u};
        static const uint8_t event_masks[9] = {
            0x08u, 0x04u, 0x02u, 0x01u, 0x80u, 0x40u, 0x20u, 0x10u, 0x08u};
        const uint8_t index = (uint8_t)(item_id - 0xB9u);
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_EVENT_FLAG;
        *byte_out = event_bytes[index];
        *mask_out = event_masks[index];
        return true;
    }
    // d_item_data.h maps 0x45-0x4B to Skull Necklace through Blue Jelly;
    // their item award handlers increment mBeastNum[0..6]. 0x1F is
    // JOY_PENDANT and increments mBeastNum[7].
    if (item_id >= 0x45u && item_id <= 0x4Bu) {
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT;
        *byte_out = (uint8_t)(item_id - 0x45u);
        *mask_out = 0u;
        return true;
    }
    if (item_id == 0x1Fu) {
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT;
        *byte_out = 7u;
        *mask_out = 0u;
        return true;
    }
    if (capacity_for_pickup(item_id, byte_out, mask_out)) {
        *kind_out = BLUEWAKE_COOP_PICKUP_RECEIPT_CAPACITY;
        return true;
    }
    *byte_out = 0u;
    return unique_quest_flag(item_id, kind_out, mask_out);
}

bool bluewake_coop_world_pickup_receipt_supported(uint8_t item_id) {
    uint8_t kind = 0u;
    uint8_t byte_index = 0u;
    uint8_t flag_mask = 0u;
    uint8_t slot = 0u;
    uint8_t target = 0u;
    uint16_t resource_amount = 0u;
    return inventory_slot_for_pickup(item_id, &slot) ||
        (item_id >= 0x4Cu && item_id <= 0x4Eu) ||
        capacity_for_pickup(item_id, &slot, &target) ||
        bluewake_coop_world_resource_pickup_amount(
            item_id, &slot, &resource_amount) ||
        pickup_receipt_mapping(item_id, 0u, &kind, &byte_index, &flag_mask);
}

bool bluewake_coop_world_pickup_receipt_fail_closed(uint8_t item_id) {
    uint8_t kind = 0u;
    uint8_t byte = 0u;
    uint8_t mask = 0u;
    uint8_t slot = 0u;
    uint16_t resource_amount = 0u;
    return inventory_slot_for_pickup(item_id, &slot) ||
        capacity_for_pickup(item_id, &byte, &mask) ||
        bluewake_coop_world_resource_pickup_amount(
            item_id, &byte, &resource_amount) ||
        (item_id >= 0x45u && item_id <= 0x4Bu) || item_id == 0x1Fu ||
        item_id == 0x4Fu || (item_id >= 0x50u && item_id <= 0x59u) ||
        (item_id >= 0x4Cu && item_id <= 0x4Eu) ||
        collectible_flag_for_pickup(item_id, &byte, &mask) ||
        item_id == 0x82u || item_id == 0x83u ||
        (item_id >= 0x8Cu && item_id <= 0x9Eu) ||
        (item_id >= 0xB9u && item_id <= 0xC1u) ||
        (item_id >= 0xC2u && item_id <= 0xFEu) ||
        unique_quest_flag(item_id, &kind, &mask);
}

// These placed-pickup classes emit a separate post-award world-event receipt
// before the final claim can consume the shared world object. This is narrower
// than bluewake_coop_world_pickup_receipt_supported(), which also covers typed
// progress receipts used elsewhere (for example chest rewards). Keep this set
// in sync with host_coop_submit_placed_pickup_award_receipt in main.c.
bool bluewake_coop_world_pickup_award_receipt_required(uint8_t item_id) {
    return bluewake_coop_world_rupee_pickup_amount(item_id, NULL) ||
        bluewake_coop_world_heart_pickup_item_supported(item_id) ||
        item_id == 0x1Eu || item_id == 0x16u ||
        bluewake_coop_world_resource_pickup_amount(item_id, NULL, NULL) ||
        (item_id >= 0x4Cu && item_id <= 0x4Eu);
}

bool bluewake_coop_world_pickup_receipt_begin(
    uint8_t item_id, uint8_t owner_slot, uint8_t stage_save_slot,
    const BlueWakeCoopProgress* baseline,
    BlueWakeCoopPickupReceipt* receipt_out) {
    if (receipt_out == NULL)
        return false;
    memset(receipt_out, 0, sizeof(*receipt_out));
    uint8_t kind = 0u;
    uint8_t flag_byte = 0u;
    uint8_t flag_mask = 0u;
    uint8_t baseline_flags = 0u;
    uint8_t inventory_slot = 0u;
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || baseline == NULL ||
        baseline->ready != 1u ||
        baseline->inventory_key_sequence[owner_slot] == 0u)
        return false;

    if (inventory_slot_for_pickup(item_id, &inventory_slot)) {
        if (baseline->item_slots[inventory_slot] == item_id)
            return false;
        kind = BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT;
        flag_byte = inventory_slot;
    } else if (!pickup_receipt_mapping(item_id, stage_save_slot, &kind,
                                       &flag_byte, &flag_mask)) {
        uint16_t resource_amount = 0u;
        if (!bluewake_coop_world_resource_pickup_amount(
                item_id, &flag_byte, &resource_amount) ||
            resource_amount == 0u || resource_amount > UINT8_MAX)
            return false;
        kind = PICKUP_RECEIPT_RESOURCE_DELTA;
        flag_mask = (uint8_t)resource_amount;
    }

    uint8_t baseline_count = 0u;
    if (kind == BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT) {
        receipt_out->baseline_item_slot =
            baseline->item_slots[inventory_slot];
    } else if (item_id != 0x4Fu &&
        kind == BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_HISTORY &&
        pickup_receipt_flag(baseline, kind, flag_byte, &baseline_flags) &&
        (baseline_flags & flag_mask) != 0u) {
        kind = BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT;
        flag_byte = 0u;
        flag_mask = 0u;
        for (uint8_t bottle = 0u; bottle < 4u; ++bottle)
            receipt_out->baseline_bottle_slots[bottle] =
                baseline->item_slots[14u + bottle];
    }
    if (kind == BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT ||
        kind == BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT) {
        // The exact before/after inventory-slot transition is the receipt.
    } else if (kind == BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT) {
        if (flag_byte >= BLUEWAKE_COOP_PROGRESS_BAG_SLOTS)
            return false;
        baseline_count = baseline->bag_counts[flag_byte];
        if (baseline_count == UINT8_MAX)
            return false;
    } else if (kind == BLUEWAKE_COOP_PICKUP_RECEIPT_CAPACITY) {
        uint8_t capacity_index = 0u;
        uint8_t target_capacity = 0u;
        if (flag_byte >= BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES ||
            !capacity_for_pickup(item_id, &capacity_index,
                                 &target_capacity) ||
            capacity_index != flag_byte ||
            baseline->capacities[capacity_index] >= target_capacity)
            return false;
        baseline_count = baseline->capacities[capacity_index];
    } else if (kind == PICKUP_RECEIPT_RESOURCE_DELTA) {
        uint8_t capacity_index = 0u;
        if (!resource_capacity_index(flag_byte, &capacity_index) ||
            flag_byte >= BLUEWAKE_COOP_PROGRESS_RESOURCES ||
            baseline->capacities[capacity_index] == 0u ||
            baseline->resources[flag_byte] >=
                baseline->capacities[capacity_index] ||
            baseline->resources[flag_byte] == UINT8_MAX)
            return false;
        baseline_count = baseline->resources[flag_byte];
        receipt_out->baseline_capacity = baseline->capacities[capacity_index];
    } else if (!pickup_receipt_flag(baseline, kind, flag_byte,
                                    &baseline_flags) ||
               (baseline_flags & flag_mask) != 0u) {
        return false;
    }

    receipt_out->baseline_sequence =
        baseline->inventory_key_sequence[owner_slot];
    receipt_out->item_id = item_id;
    receipt_out->owner_slot = owner_slot;
    receipt_out->flag_byte = flag_byte;
    receipt_out->flag_mask = flag_mask;
    receipt_out->kind = kind;
    receipt_out->baseline_count = baseline_count;
    receipt_out->active = true;
    return true;
}

bool bluewake_coop_world_pickup_receipt_matches(
    const BlueWakeCoopPickupReceipt* receipt,
    const BlueWakeCoopProgress* sample, uint8_t owner_slot) {
    if (receipt == NULL || sample == NULL || !receipt->active ||
        receipt->owner_slot >= BLUEWAKE_COOP_PLAYERS ||
        owner_slot != receipt->owner_slot || sample->ready != 1u ||
        sample->inventory_key_sequence[owner_slot] == 0u ||
        sample->inventory_key_sequence[owner_slot] <=
            receipt->baseline_sequence)
        return false;
    uint8_t expected_kind = 0u;
    uint8_t expected_byte = 0u;
    uint8_t expected_mask = 0u;
    if (receipt->kind == BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT) {
        uint8_t expected_slot = 0u;
        if (!inventory_slot_for_pickup(receipt->item_id, &expected_slot) ||
            expected_slot != receipt->flag_byte || receipt->flag_mask != 0u ||
            expected_slot >= BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS ||
            ((sample->item_slot_dirty_mask >> expected_slot) & 1u) == 0u)
            return false;
        return sample->item_slots[expected_slot] == receipt->item_id &&
            sample->item_slots[expected_slot] != receipt->baseline_item_slot;
    }
    if (receipt->kind == BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT) {
        if (receipt->item_id < 0x50u || receipt->item_id > 0x59u ||
            receipt->flag_byte != 0u || receipt->flag_mask != 0u)
            return false;
        for (uint8_t bottle = 0u; bottle < 4u; ++bottle) {
            const uint8_t slot = (uint8_t)(14u + bottle);
            if (((sample->item_slot_dirty_mask >> slot) & 1u) != 0u &&
                sample->item_slots[slot] == receipt->item_id &&
                sample->item_slots[slot] !=
                    receipt->baseline_bottle_slots[bottle])
                return true;
        }
        return false;
    }
    if (receipt->kind == PICKUP_RECEIPT_RESOURCE_DELTA) {
        uint8_t resource_index = 0u;
        uint8_t capacity_index = 0u;
        uint16_t amount = 0u;
        if (!bluewake_coop_world_resource_pickup_amount(
                receipt->item_id, &resource_index, &amount) ||
            resource_index != receipt->flag_byte || amount == 0u ||
            amount != receipt->flag_mask ||
            !resource_capacity_index(resource_index, &capacity_index) ||
            receipt->baseline_count == UINT8_MAX ||
            receipt->baseline_capacity == 0u ||
            sample->capacities[capacity_index] != receipt->baseline_capacity ||
            ((sample->resource_dirty_mask >> resource_index) & 1u) == 0u)
            return false;
        uint16_t expected = (uint16_t)receipt->baseline_count + amount;
        if (expected > receipt->baseline_capacity)
            expected = receipt->baseline_capacity;
        return sample->resources[resource_index] == expected;
    }
    if (!pickup_receipt_mapping(receipt->item_id, receipt->flag_byte,
                                &expected_kind,
                                &expected_byte, &expected_mask) ||
        expected_kind != receipt->kind ||
        expected_byte != receipt->flag_byte ||
        expected_mask != receipt->flag_mask)
        return false;
    if (receipt->kind == BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT) {
        if (receipt->flag_byte >= BLUEWAKE_COOP_PROGRESS_BAG_SLOTS ||
            receipt->baseline_count == UINT8_MAX ||
            ((sample->bag_dirty_mask >> receipt->flag_byte) & 1u) == 0u)
            return false;
        return sample->bag_counts[receipt->flag_byte] ==
            (uint8_t)(receipt->baseline_count + 1u);
    }
    if (receipt->kind == BLUEWAKE_COOP_PICKUP_RECEIPT_CAPACITY) {
        uint8_t capacity_index = 0u;
        uint8_t target_capacity = 0u;
        return capacity_for_pickup(receipt->item_id, &capacity_index,
                                   &target_capacity) &&
            capacity_index == receipt->flag_byte &&
            receipt->flag_mask == target_capacity &&
            receipt->baseline_count < target_capacity &&
            sample->capacities[capacity_index] == target_capacity;
    }
    uint8_t observed_flags = 0u;
    if (!pickup_receipt_flag(sample, receipt->kind, receipt->flag_byte,
                             &observed_flags))
        return false;
    return (observed_flags & receipt->flag_mask) != 0u;
}

bool bluewake_coop_world_rupee_pickup_amount(uint8_t item_id,
                                            uint16_t* amount_out) {
    uint16_t amount = 0u;
    switch (item_id) {
        case 0x01u: amount = 1u; break;   // Green
        case 0x02u: amount = 5u; break;   // Blue
        case 0x03u: amount = 10u; break;  // Yellow
        case 0x04u: amount = 20u; break;  // Red
        case 0x05u: amount = 50u; break;  // Purple
        case 0x06u: amount = 100u; break; // Orange
        case 0x1Au: amount = 10u; break;  // Sub-dungeon rupee
        case 0x0Fu: amount = 200u; break; // Silver
        case 0xB3u: amount = 50u; break;  // Tingle 50-rupee award
        case 0xB4u: amount = 100u; break; // Tingle 100-rupee award
        case 0xB5u: amount = 150u; break; // Tingle 150-rupee award
        case 0xB6u: amount = 200u; break; // Tingle 200-rupee award
        case 0xB7u: amount = 250u; break; // Tingle 250-rupee award
        case 0xB8u: amount = 500u; break; // Tingle 500-rupee award
        default: return false;
    }
    if (amount_out != NULL)
        *amount_out = amount;
    return true;
}

bool bluewake_coop_world_rupee_receipt_matches(
    uint8_t item_id, uint16_t baseline_rupees, uint16_t wallet_cap,
    uint64_t baseline_sequence, const BlueWakeCoopProgress* sample,
    uint8_t owner_slot) {
    uint16_t reward_amount = 0u;
    if (sample == NULL || owner_slot >= BLUEWAKE_COOP_PLAYERS ||
        sample->ready != 1u ||
        baseline_sequence == 0u ||
        sample->inventory_key_sequence[owner_slot] <= baseline_sequence ||
        wallet_cap == 0u ||
        !bluewake_coop_world_rupee_pickup_amount(item_id, &reward_amount))
        return false;
    if (baseline_rupees >= wallet_cap)
        return baseline_rupees == wallet_cap && sample->rupees == wallet_cap;
    if (sample->rupees_dirty != 1u)
        return false;
    uint32_t expected = (uint32_t)baseline_rupees + reward_amount;
    if (expected > wallet_cap)
        expected = wallet_cap;
    return sample->rupees == expected;
}

bool bluewake_coop_world_resource_pickup_amount(
    uint8_t item_id, uint8_t* resource_index_out, uint16_t* amount_out) {
    uint16_t amount = 0u;
    uint8_t resource_index = 0u;
    switch (item_id) {
        case 0x09u: amount = 4u; resource_index = 2u; break;  // Small magic
        case 0x0Au: amount = 8u; resource_index = 2u; break;  // Large magic
        case 0x0Bu: amount = 5u; resource_index = 1u; break;  // Bomb 5
        case 0x0Cu: amount = 10u; resource_index = 1u; break; // Bomb 10
        case 0x0Du: amount = 20u; resource_index = 1u; break; // Bomb 20
        case 0x0Eu: amount = 30u; resource_index = 1u; break; // Bomb 30
        case 0x10u: amount = 10u; resource_index = 0u; break; // Arrow 10
        case 0x11u: amount = 20u; resource_index = 0u; break; // Arrow 20
        case 0x12u: amount = 30u; resource_index = 0u; break; // Arrow 30
        default: return false;
    }
    if (resource_index_out != NULL)
        *resource_index_out = resource_index;
    if (amount_out != NULL)
        *amount_out = amount;
    return true;
}

bool bluewake_coop_world_resource_receipt_matches(
    uint8_t item_id, uint8_t baseline_resource, uint8_t resource_capacity,
    uint64_t baseline_sequence, const BlueWakeCoopProgress* sample,
    uint8_t owner_slot) {
    uint16_t reward_amount = 0u;
    uint8_t resource_index = 0u;
    if (sample == NULL || owner_slot >= BLUEWAKE_COOP_PLAYERS ||
        sample->ready != 1u || baseline_sequence == 0u ||
        sample->inventory_key_sequence[owner_slot] <= baseline_sequence ||
        resource_capacity == 0u || baseline_resource > resource_capacity ||
        !bluewake_coop_world_resource_pickup_amount(
            item_id, &resource_index, &reward_amount))
        return false;
    // Retail leaves an already-full resource unchanged, so the normal
    // sampler correctly emits no resource dirty bit in that case. The
    // post-award sequence plus unchanged full value is the available proof.
    if (baseline_resource == resource_capacity)
        return sample->resources[resource_index] == resource_capacity;
    if ((sample->resource_dirty_mask & (uint8_t)(1u << resource_index)) == 0u)
        return false;
    uint16_t expected = (uint16_t)(baseline_resource + reward_amount);
    if (expected > resource_capacity)
        expected = resource_capacity;
    return sample->resources[resource_index] == expected;
}

bool bluewake_coop_world_heart_pickup_item_supported(uint8_t item_id) {
    return item_id == 0x07u || item_id == 0x08u || item_id == 0x3Fu;
}

bool bluewake_coop_world_heart_receipt_matches(
    uint8_t item_id, uint16_t baseline_maximum_health,
    uint64_t baseline_sequence, const BlueWakeCoopProgress* sample,
    uint8_t owner_slot) {
    uint16_t expected_increase = 0u;
    if (!bluewake_coop_world_heart_pickup_item_supported(item_id))
        return false;
    if (item_id == 0x07u || item_id == 0x3Fu)
        expected_increase = 1u;
    else if (item_id == 0x08u)
        expected_increase = 4u;
    else
        return false;
    if (sample == NULL || owner_slot >= BLUEWAKE_COOP_PLAYERS ||
        sample->ready != 1u || baseline_sequence == 0u ||
        sample->inventory_key_sequence[owner_slot] <= baseline_sequence ||
        baseline_maximum_health > UINT16_MAX - expected_increase)
        return false;
    return sample->maximum_health ==
        (uint16_t)(baseline_maximum_health + expected_increase);
}

bool bluewake_coop_world_heart_award_event_matches(
    const BlueWakeCoopWorldEvent* event, uint8_t item_id,
    uint16_t baseline_maximum_health, uint64_t baseline_sequence) {
    const uint16_t expected_increase = item_id == 0x08u ? 4u : 1u;
    if (event == NULL ||
        !bluewake_coop_world_heart_pickup_item_supported(item_id) ||
        event->kind != BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT ||
        event->value != item_id || baseline_sequence == 0u ||
        event->award_after_sequence <= baseline_sequence ||
        event->award_after_sequence <= event->award_before_sequence ||
        baseline_maximum_health > UINT16_MAX - expected_increase)
        return false;
    return event->award_before_maximum_health == baseline_maximum_health &&
        event->award_after_maximum_health ==
            (uint16_t)(baseline_maximum_health + expected_increase);
}

bool bluewake_coop_world_tbox_heart_receipt_observe(
    BlueWakeCoopWorldObject* chest, const BlueWakeCoopProgress* sample,
    uint8_t owner_slot) {
    if (chest == NULL || chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
        owner_slot >= BLUEWAKE_COOP_PLAYERS ||
        !chest->tbox_heart_receipt_pending ||
        !chest->tbox_heart_baseline_valid ||
        chest->tbox_heart_item_number !=
            BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value) ||
        ((chest->value >> 8u) & 0xFFu) != (uint32_t)owner_slot + 1u ||
        !bluewake_coop_world_heart_receipt_matches(
            chest->tbox_heart_item_number,
            chest->tbox_heart_baseline_maximum_health,
            chest->tbox_heart_baseline_sequence, sample, owner_slot))
        return false;
    chest->tbox_heart_receipt_pending = false;
    chest->tbox_heart_receipt_committed = true;
    return true;
}

void bluewake_coop_world_state_init(BlueWakeCoopWorldState* state) {
    if (state != NULL)
        memset(state, 0, sizeof(*state));
}

void bluewake_coop_world_state_release_transient_switches(
    BlueWakeCoopWorldState* state, uint8_t slot,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room) {
    if (state == NULL || slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    const uint8_t holder_bit = (uint8_t)(1u << slot);
    for (uint16_t i = 0u; i < state->object_count; ++i) {
        BlueWakeCoopWorldObject* object = &state->objects[i];
        const bool keep_scope = stage_name != NULL && object->room == room &&
            memcmp(object->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
        if (object->kind != BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH ||
            keep_scope ||
            (object->transient_switch_holder_mask & holder_bit) == 0u)
            continue;
        const uint8_t remaining_mask =
            object->transient_switch_holder_mask & (uint8_t)~holder_bit;
        const uint32_t pressed = remaining_mask != 0u ? 1u : 0u;
        if (object->revision == UINT32_MAX)
            continue;
        object->transient_switch_holder_mask = remaining_mask;
        object->value = pressed;
        ++object->revision;
    }
}

void bluewake_coop_world_state_reclaim_unoccupied_transient_switches(
    BlueWakeCoopWorldState* state, uint8_t connected_player_mask,
    const BlueWakeCoopTransform transforms[BLUEWAKE_COOP_PLAYERS]) {
    if (state == NULL || transforms == NULL)
        return;

    for (uint16_t i = 0u; i < state->object_count;) {
        BlueWakeCoopWorldObject* object = &state->objects[i];
        if (object->kind != BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH ||
            object->transient_switch_holder_mask != 0u) {
            ++i;
            continue;
        }

        bool room_occupied = false;
        for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
            if ((connected_player_mask & (uint8_t)(1u << slot)) == 0u ||
                transforms[slot].active == 0u ||
                transforms[slot].room != object->room ||
                memcmp(transforms[slot].stage_name, object->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
                continue;
            room_occupied = true;
            break;
        }
        if (room_occupied) {
            ++i;
            continue;
        }

        --state->object_count;
        if (i < state->object_count)
            memmove(&state->objects[i], &state->objects[i + 1u],
                    (state->object_count - i) * sizeof(state->objects[0]));
        memset(&state->objects[state->object_count], 0,
               sizeof(state->objects[0]));
    }
}

void bluewake_coop_world_state_set_connection_generation(
    BlueWakeCoopWorldState* state, uint8_t slot, uint64_t generation) {
    if (state == NULL || slot >= BLUEWAKE_COOP_PLAYERS || generation == 0u ||
        generation <= state->connection_generation[slot])
        return;
    bluewake_coop_world_state_release_transient_switches(
        state, slot, NULL, 0);
    state->connection_generation[slot] = generation;
    state->last_committed_event_id[slot] = 0u;
    state->door_event_high_watermark[slot] = 0u;
    memset(state->door_event_window[slot], 0,
           sizeof(state->door_event_window[slot]));
    state->committed_event_count[slot] = 0u;
}

static bool remember_door_event(BlueWakeCoopWorldState* state, uint8_t slot,
                                uint64_t event_id) {
    uint64_t* window = state->door_event_window[slot];
    uint64_t* high_watermark =
        &state->door_event_high_watermark[slot];
    if (event_id > *high_watermark) {
        const uint64_t shift = event_id - *high_watermark;
        uint64_t shifted[2] = {0u, 0u};
        if (shift < BLUEWAKE_COOP_WORLD_DEDUP_WINDOW) {
            for (unsigned distance = (unsigned)shift;
                 distance < BLUEWAKE_COOP_WORLD_DEDUP_WINDOW; ++distance) {
                const unsigned source = distance - (unsigned)shift;
                if ((window[source / 64u] &
                     (UINT64_C(1) << (source % 64u))) != 0u)
                    shifted[distance / 64u] |=
                        UINT64_C(1) << (distance % 64u);
            }
        }
        window[0] = shifted[0];
        window[1] = shifted[1];
        *high_watermark = event_id;
    }
    const uint64_t distance = *high_watermark - event_id;
    if (distance >= BLUEWAKE_COOP_WORLD_DEDUP_WINDOW)
        return false;
    const uint64_t mask = UINT64_C(1) << (distance % 64u);
    uint64_t* word = &window[distance / 64u];
    if ((*word & mask) != 0u)
        return false;
    *word |= mask;
    return true;
}

void bluewake_coop_world_state_release_pickup_reservations(
    BlueWakeCoopWorldState* state, uint8_t slot) {
    if (state == NULL || slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    for (uint16_t i = 0u; i < state->object_count;) {
        const BlueWakeCoopWorldObject* object = &state->objects[i];
        const uint32_t claimant = (object->value >> 8) & 0xFFu;
        // An award receipt closes the duplicate-reward window even if the
        // claimant disconnects before the final claim reaches the world.
        if (object->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
            claimant != (uint32_t)slot + 1u ||
            object->pickup_award_receipt_committed) {
            ++i;
            continue;
        }
        --state->object_count;
        if (i < state->object_count)
            memmove(&state->objects[i], &state->objects[i + 1u],
                    (state->object_count - i) * sizeof(state->objects[0]));
        memset(&state->objects[state->object_count], 0,
               sizeof(state->objects[0]));
    }
}

bool bluewake_coop_world_state_cancel_carried_pickup(
    BlueWakeCoopWorldState* state, uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE]) {
    if (state == NULL || entity_id == 0u || stage_name == NULL)
        return false;
    uint16_t reservation_index = state->object_count;
    for (uint16_t i = 0u; i < state->object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &state->objects[i];
        if (object->entity_id != entity_id ||
            memcmp(object->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            object->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
            object->pickup_award_receipt_committed)
            continue;
        if (reservation_index != state->object_count)
            return false;
        reservation_index = i;
    }
    if (reservation_index == state->object_count)
        return false;

    BlueWakeCoopWorldObject* reservation =
        &state->objects[reservation_index];
    const int8_t reservation_room = reservation->room;
    --state->object_count;
    if (reservation_index < state->object_count)
        memmove(reservation, reservation + 1u,
                (state->object_count - reservation_index) *
                    sizeof(*reservation));
    memset(&state->objects[state->object_count], 0, sizeof(*reservation));
    // Pending commits use their own first-free allocation table; their
    // indices do not correspond to world-object indices. Clear only the
    // transaction matching the reservation's original room. The carried
    // actor's reported room may already have changed during a room transition.
    for (uint16_t pending_index = 0u;
         pending_index < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS;
         ++pending_index) {
        BlueWakeCoopPendingPickupCommit* pending =
            &state->pending_pickup_commits[pending_index];
        if (pending->active &&
            pending->event.entity_id == entity_id &&
            pending->event.room == reservation_room &&
            memcmp(pending->event.stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            memset(pending, 0, sizeof(*pending));
    }
    return true;
}

static bool same_scope(const BlueWakeCoopWorldObject* object,
                       const BlueWakeCoopWorldEvent* event) {
    return object->entity_id == event->entity_id &&
           object->room == event->room &&
           memcmp(object->stage_name, event->stage_name,
                  BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
}

static bool world_event_seen(const BlueWakeCoopWorldState* state,
                             uint8_t slot, uint64_t event_id) {
    for (uint32_t i = 0u; i < BLUEWAKE_COOP_WORLD_DEDUP_WINDOW; ++i) {
        const BlueWakeCoopWorldSeenEvent* seen = &state->seen[slot][i];
        if (seen->valid &&
            seen->connection_generation == state->connection_generation[slot] &&
            seen->event_id == event_id)
            return true;
    }
    return false;
}

static void remember_world_event(BlueWakeCoopWorldState* state, uint8_t slot,
                                 uint64_t event_id) {
    BlueWakeCoopWorldSeenEvent* seen =
        &state->seen[slot][state->seen_next[slot] %
                           BLUEWAKE_COOP_WORLD_DEDUP_WINDOW];
    seen->event_id = event_id;
    seen->connection_generation = state->connection_generation[slot];
    seen->valid = true;
    ++state->seen_next[slot];
}

BlueWakeCoopWorldApplyResult bluewake_coop_world_state_apply(
    BlueWakeCoopWorldState* state, uint8_t authenticated_slot,
    uint64_t connection_generation,
    const BlueWakeCoopWorldEvent* proposal,
    BlueWakeCoopWorldEvent* authoritative_event_out) {
    if (state == NULL || proposal == NULL || authoritative_event_out == NULL ||
        authenticated_slot >= BLUEWAKE_COOP_PLAYERS ||
        connection_generation == 0u ||
        state->connection_generation[authenticated_slot] != connection_generation ||
        proposal->origin_slot != authenticated_slot || proposal->event_id == 0u ||
        proposal->entity_id == 0u ||
        (proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
         proposal->kind != BLUEWAKE_COOP_WORLD_MUTABLE_STATE &&
         proposal->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
         proposal->kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
         proposal->kind != BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED &&
         proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT &&
         proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT &&
         proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT &&
         proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT &&
         proposal->kind != BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT &&
         proposal->kind != BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH &&
         proposal->kind != BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE &&
         proposal->kind != BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE &&
         proposal->kind != BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD &&
         proposal->kind != BLUEWAKE_COOP_WORLD_BEEDLE_TRADE) ||
        ((proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
          proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
          proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM ||
          proposal->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED ||
          proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT ||
          proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT ||
          proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT ||
          proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT ||
          proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT) &&
         proposal->value > UINT8_MAX) ||
        (proposal->kind == BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH &&
         proposal->value > 1u) ||
        (proposal->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED &&
         !BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID_VALUE(
             proposal->source_parameters)) ||
        (proposal->kind == BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE &&
         (proposal->value > 1u ||
          ((proposal->source_parameters >> 24u) & 3u) != 2u ||
          ((proposal->source_parameters >> 8u) & 0xFFu) >= 0xF0u ||
          ((((proposal->source_parameters >> 8u) & 0xFFu) >= 0xC0u) &&
           (proposal->room < 0 || proposal->room >= 64)) ||
          !bluewake_coop_progress_switch_is_toggle(
              proposal->stage_name,
              (uint8_t)(proposal->source_parameters >> 8u),
              (uint8_t)proposal->room))) ||
        (proposal->kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE &&
         (proposal->value > 7u ||
          ((proposal->source_parameters >> 8u) & 0xFFu) >= 0xF0u ||
          (((proposal->source_parameters >> 8u) & 0xFFu) >= 0xC0u &&
            (proposal->room < 0 || proposal->room >= 64)))) ||
        (proposal->kind == BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD &&
         (proposal->entity_id == 0u || proposal->value == 0u ||
          proposal->value > UINT8_MAX || proposal->source_parameters != 0u)) ||
        (proposal->kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE &&
         (BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(proposal->value) == 0u ||
          BLUEWAKE_COOP_BEEDLE_TRADE_QUANTITY(proposal->value) == 0u ||
          (proposal->value & 0xFFFF0000u) != 0u ||
          !bluewake_coop_beedle_trade_message_valid(
              BLUEWAKE_COOP_BEEDLE_TRADE_MESSAGE(
                  proposal->source_parameters)) ||
          BLUEWAKE_COOP_BEEDLE_TRADE_RUPEES(
              proposal->source_parameters) == 0u ||
          bluewake_coop_beedle_trade_message_is_sale(
              BLUEWAKE_COOP_BEEDLE_TRADE_MESSAGE(
                  proposal->source_parameters)) !=
              (BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(proposal->value) == 0x1Fu ||
               (BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(proposal->value) >= 0x45u &&
                BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(proposal->value) <= 0x4Bu)) ||
          proposal->award_before_rupees > 5000u ||
          proposal->award_after_rupees != 0u ||
          proposal->award_before_sequence != 0u ||
          proposal->award_after_sequence != 0u ||
          proposal->award_stage_slot != 0u ||
          proposal->award_before_stage_keys != 0u ||
          proposal->award_after_stage_keys != 0u ||
          memcmp(proposal->award_before_resources, "\0\0\0", 3u) != 0 ||
          memcmp(proposal->award_after_resources, "\0\0\0", 3u) != 0 ||
          memcmp(proposal->stage_name, "Beedle", 6u) != 0 ||
          proposal->room != 0)) ||
        !bluewake_coop_stage_name_valid(proposal->stage_name))
        return BLUEWAKE_COOP_WORLD_INVALID;

    // The client allocates event IDs monotonically and sends its pending
    // events in FIFO order. Keep this watermark beyond the bounded seen-event
    // ring, otherwise an evicted request could be replayed against a newer
    // observed revision and mutate the world a second time.
    if (proposal->event_id <=
        state->last_committed_event_id[authenticated_slot])
        return BLUEWAKE_COOP_WORLD_DUPLICATE;

    for (uint32_t i = 0; i < BLUEWAKE_COOP_WORLD_DEDUP_WINDOW; ++i) {
        const BlueWakeCoopWorldSeenEvent* seen =
            &state->seen[authenticated_slot][i];
        if (seen->valid &&
            seen->connection_generation == connection_generation &&
            seen->event_id == proposal->event_id)
            return BLUEWAKE_COOP_WORLD_DUPLICATE;
    }

    if (proposal->kind == BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD ||
        proposal->kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE) {
        if (proposal->entity_id <=
            state->beedle_last_operation_id[authenticated_slot])
            return BLUEWAKE_COOP_WORLD_DUPLICATE;
        state->beedle_last_operation_id[authenticated_slot] =
            proposal->entity_id;
        remember_world_event(state, authenticated_slot, proposal->event_id);
        state->last_committed_event_id[authenticated_slot] = proposal->event_id;
        if (state->committed_event_count[authenticated_slot] != UINT32_MAX)
            ++state->committed_event_count[authenticated_slot];
        *authoritative_event_out = *proposal;
        return BLUEWAKE_COOP_WORLD_APPLIED;
    }

    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT) {
        if (proposal->value != 0x15u)
            return BLUEWAKE_COOP_WORLD_INVALID;
        uint16_t chest_index = 0u;
        while (chest_index < state->object_count &&
               !same_scope(&state->objects[chest_index], proposal))
            ++chest_index;
        if (chest_index == state->object_count)
            return BLUEWAKE_COOP_WORLD_INVALID;
        BlueWakeCoopWorldObject* chest = &state->objects[chest_index];
        if (chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            chest->source_parameters != proposal->source_parameters ||
            BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value) != 0x15u ||
            ((chest->value >> 8u) & 0xFFu) !=
                (uint32_t)authenticated_slot + 1u)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (proposal->observed_revision != chest->revision)
            return BLUEWAKE_COOP_WORLD_CONFLICT;
        if (chest->tbox_small_key_receipt_committed)
            return BLUEWAKE_COOP_WORLD_DUPLICATE;

        chest->tbox_small_key_receipt_committed = true;
        remember_world_event(state, authenticated_slot, proposal->event_id);
        state->last_committed_event_id[authenticated_slot] =
            proposal->event_id;
        if (state->committed_event_count[authenticated_slot] != UINT32_MAX)
            ++state->committed_event_count[authenticated_slot];
        *authoritative_event_out = *proposal;
        authoritative_event_out->observed_revision = chest->revision;
        return BLUEWAKE_COOP_WORLD_APPLIED;
    }

    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT) {
        if (proposal->value < 0x4Cu || proposal->value > 0x4Eu)
            return BLUEWAKE_COOP_WORLD_INVALID;
        uint16_t chest_index = 0u;
        while (chest_index < state->object_count &&
               !same_scope(&state->objects[chest_index], proposal))
            ++chest_index;
        if (chest_index == state->object_count)
            return BLUEWAKE_COOP_WORLD_INVALID;
        BlueWakeCoopWorldObject* chest = &state->objects[chest_index];
        if (chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            chest->source_parameters != proposal->source_parameters ||
            BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value) != proposal->value ||
            ((chest->value >> 8u) & 0xFFu) !=
                (uint32_t)authenticated_slot + 1u)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (proposal->observed_revision != chest->revision)
            return BLUEWAKE_COOP_WORLD_CONFLICT;
        if (!chest->tbox_dungeon_item_baseline_valid)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (chest->tbox_dungeon_item_receipt_pending ||
            chest->tbox_dungeon_item_receipt_committed)
            return BLUEWAKE_COOP_WORLD_DUPLICATE;

        chest->tbox_dungeon_item_receipt_pending = true;
        remember_world_event(state, authenticated_slot, proposal->event_id);
        state->last_committed_event_id[authenticated_slot] =
            proposal->event_id;
        if (state->committed_event_count[authenticated_slot] != UINT32_MAX)
            ++state->committed_event_count[authenticated_slot];
        *authoritative_event_out = *proposal;
        authoritative_event_out->observed_revision = chest->revision;
        return BLUEWAKE_COOP_WORLD_APPLIED;
    }

    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT) {
        if (!bluewake_coop_world_heart_pickup_item_supported(
                (uint8_t)proposal->value))
            return BLUEWAKE_COOP_WORLD_INVALID;
        uint16_t chest_index = 0u;
        while (chest_index < state->object_count &&
               !same_scope(&state->objects[chest_index], proposal))
            ++chest_index;
        if (chest_index == state->object_count)
            return BLUEWAKE_COOP_WORLD_INVALID;
        BlueWakeCoopWorldObject* chest = &state->objects[chest_index];
        if (chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            chest->source_parameters != proposal->source_parameters ||
            BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value) != proposal->value ||
            ((chest->value >> 8u) & 0xFFu) !=
                (uint32_t)authenticated_slot + 1u)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (proposal->observed_revision != chest->revision)
            return BLUEWAKE_COOP_WORLD_CONFLICT;
        if (!chest->tbox_heart_baseline_valid ||
            chest->tbox_heart_item_number != proposal->value)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (chest->tbox_heart_receipt_pending ||
            chest->tbox_heart_receipt_committed)
            return BLUEWAKE_COOP_WORLD_DUPLICATE;

        chest->tbox_heart_receipt_pending = true;
        remember_world_event(state, authenticated_slot, proposal->event_id);
        state->last_committed_event_id[authenticated_slot] =
            proposal->event_id;
        if (state->committed_event_count[authenticated_slot] != UINT32_MAX)
            ++state->committed_event_count[authenticated_slot];
        *authoritative_event_out = *proposal;
        authoritative_event_out->observed_revision = chest->revision;
        return BLUEWAKE_COOP_WORLD_APPLIED;
    }

    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT) {
        // Only exact monotonic/item-slot receipts use this path. Hearts,
        // small keys, and dungeon items have dedicated receipt validators.
        const uint8_t item = (uint8_t)proposal->value;
        if (proposal->value > UINT8_MAX ||
            item == 0x15u || (item >= 0x4Cu && item <= 0x4Eu) ||
            bluewake_coop_world_heart_pickup_item_supported(item) ||
            !bluewake_coop_world_pickup_receipt_supported(item))
            return BLUEWAKE_COOP_WORLD_INVALID;
        uint16_t chest_index = 0u;
        while (chest_index < state->object_count &&
               !same_scope(&state->objects[chest_index], proposal))
            ++chest_index;
        if (chest_index == state->object_count)
            return BLUEWAKE_COOP_WORLD_INVALID;
        BlueWakeCoopWorldObject* chest = &state->objects[chest_index];
        if (chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            chest->source_parameters != proposal->source_parameters ||
            BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value) != proposal->value ||
            ((chest->value >> 8u) & 0xFFu) !=
                (uint32_t)authenticated_slot + 1u)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (proposal->observed_revision != chest->revision)
            return BLUEWAKE_COOP_WORLD_CONFLICT;
        if (!chest->tbox_exact_baseline_valid ||
            chest->tbox_exact_item_number != proposal->value)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (chest->tbox_exact_receipt_pending ||
            chest->tbox_exact_receipt_committed)
            return BLUEWAKE_COOP_WORLD_DUPLICATE;

        chest->tbox_exact_receipt_pending = true;
        remember_world_event(state, authenticated_slot, proposal->event_id);
        state->last_committed_event_id[authenticated_slot] =
            proposal->event_id;
        if (state->committed_event_count[authenticated_slot] != UINT32_MAX)
            ++state->committed_event_count[authenticated_slot];
        *authoritative_event_out = *proposal;
        authoritative_event_out->observed_revision = chest->revision;
        return BLUEWAKE_COOP_WORLD_APPLIED;
    }

    if (proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT) {
        if (!bluewake_coop_world_pickup_award_receipt_required(
                (uint8_t)proposal->value))
            return BLUEWAKE_COOP_WORLD_INVALID;
        uint16_t pickup_index = 0u;
        while (pickup_index < state->object_count &&
               !same_scope(&state->objects[pickup_index], proposal))
            ++pickup_index;
        if (pickup_index == state->object_count)
            return BLUEWAKE_COOP_WORLD_INVALID;
        BlueWakeCoopWorldObject* pickup = &state->objects[pickup_index];
        if (pickup->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
            BLUEWAKE_COOP_PICKUP_ITEM_VALUE(pickup->value) !=
                proposal->value ||
            ((pickup->value >> 8u) & 0xFFu) !=
                (uint32_t)authenticated_slot + 1u)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (proposal->observed_revision != pickup->revision)
            return BLUEWAKE_COOP_WORLD_CONFLICT;
        if (pickup->pickup_award_receipt_committed)
            return BLUEWAKE_COOP_WORLD_DUPLICATE;

        pickup->pickup_award_receipt_committed = true;
        remember_world_event(state, authenticated_slot, proposal->event_id);
        state->last_committed_event_id[authenticated_slot] =
            proposal->event_id;
        if (state->committed_event_count[authenticated_slot] != UINT32_MAX)
            ++state->committed_event_count[authenticated_slot];
        *authoritative_event_out = *proposal;
        authoritative_event_out->observed_revision = pickup->revision;
        return BLUEWAKE_COOP_WORLD_APPLIED;
    }

    if (proposal->kind == BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH) {
        uint16_t index = 0u;
        while (index < state->object_count &&
               !same_scope(&state->objects[index], proposal))
            ++index;
        const bool is_new = index == state->object_count;
        if (is_new && proposal->value == 0u)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (is_new && state->object_count >=
                          BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS)
            return BLUEWAKE_COOP_WORLD_FULL;
        if (!is_new && state->objects[index].kind !=
                           BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (is_new) {
            BlueWakeCoopWorldObject* object = &state->objects[index];
            memset(object, 0, sizeof(*object));
            object->entity_id = proposal->entity_id;
            object->room = proposal->room;
            memcpy(object->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE);
            object->kind = BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH;
            ++state->object_count;
        }
        BlueWakeCoopWorldObject* object = &state->objects[index];
        const uint8_t holder_bit = (uint8_t)(1u << authenticated_slot);
        const uint8_t next_holder_mask = proposal->value != 0u
            ? (uint8_t)(object->transient_switch_holder_mask | holder_bit)
            : (uint8_t)(object->transient_switch_holder_mask &
                        (uint8_t)~holder_bit);
        const uint32_t pressed = next_holder_mask != 0u ? 1u : 0u;
        if (next_holder_mask != object->transient_switch_holder_mask &&
            object->revision == UINT32_MAX)
            return BLUEWAKE_COOP_WORLD_CONFLICT;
        const bool holder_changed =
            next_holder_mask != object->transient_switch_holder_mask;
        object->transient_switch_holder_mask = next_holder_mask;
        object->value = pressed;
        if (holder_changed)
            ++object->revision;
        remember_world_event(state, authenticated_slot, proposal->event_id);
        state->last_committed_event_id[authenticated_slot] =
            proposal->event_id;
        if (state->committed_event_count[authenticated_slot] != UINT32_MAX)
            ++state->committed_event_count[authenticated_slot];
        *authoritative_event_out = *proposal;
        authoritative_event_out->observed_revision = object->revision;
        authoritative_event_out->value = object->value;
        return BLUEWAKE_COOP_WORLD_APPLIED;
    }

    uint16_t index = 0u;
    while (index < state->object_count &&
           !same_scope(&state->objects[index], proposal))
        ++index;
    const bool is_new = index == state->object_count;
    if (is_new && state->object_count >= BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS)
        return BLUEWAKE_COOP_WORLD_FULL;
    if (is_new && proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
        return BLUEWAKE_COOP_WORLD_INVALID;
    if (is_new && proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
        proposal->value <= UINT8_MAX &&
        bottle_pickup_item((uint8_t)proposal->value)) {
        // Bottle contents live in four shared slots. If two PCs can award
        // replacements against the same full baseline concurrently, both
        // receipt checks may pass before the progress reducer arbitrates the
        // slot conflict, consuming one world pickup while dropping its item.
        // Serialize bottle pickups across players; same-player reservations
        // remain independent and their changed-slot receipts are cardinality
        // checked together against that player's progress sample. A competing
        // client retries its pending reservation after the first award is
        // committed and its canonical progress is merged.
        for (uint16_t i = 0u; i < state->object_count; ++i) {
            const BlueWakeCoopWorldObject* object = &state->objects[i];
            if (object->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
                bottle_pickup_item(
                    BLUEWAKE_COOP_PICKUP_ITEM_VALUE(object->value)) &&
                ((object->value >> 8u) & 0xFFu) !=
                    (uint32_t)authenticated_slot + 1u)
                return BLUEWAKE_COOP_WORLD_CONFLICT;
        }
    }
    // Entity IDs identify a particular kind of persistent world object for
    // its whole lifetime. Do not let a later proposal reinterpret a door or
    // chest as another entity type merely because it knows the same ID.
    if (!is_new) {
        const BlueWakeCoopWorldObject* existing = &state->objects[index];
        if (existing->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            existing->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED ||
            existing->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
            return BLUEWAKE_COOP_WORLD_DUPLICATE;
        if (existing->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED) {
            if (proposal->kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
                return BLUEWAKE_COOP_WORLD_DUPLICATE;
            const uint32_t claimant = (existing->value >> 8) & 0xFFu;
            if (claimant != (uint32_t)authenticated_slot + 1u ||
                BLUEWAKE_COOP_PICKUP_ITEM_VALUE(existing->value) !=
                    proposal->value)
                return BLUEWAKE_COOP_WORLD_DUPLICATE;
            if (bluewake_coop_world_pickup_award_receipt_required(
                    BLUEWAKE_COOP_PICKUP_ITEM_VALUE(existing->value)) &&
                !existing->pickup_award_receipt_committed)
                return BLUEWAKE_COOP_WORLD_CONFLICT;
        } else if (existing->kind != proposal->kind) {
            return BLUEWAKE_COOP_WORLD_INVALID;
        }
        if (proposal->kind == BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE &&
            existing->source_parameters != proposal->source_parameters)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (proposal->kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE &&
            existing->source_parameters != proposal->source_parameters)
            return BLUEWAKE_COOP_WORLD_INVALID;
    }
    const uint32_t current_revision = is_new ? 0u : state->objects[index].revision;
    if (proposal->observed_revision != current_revision ||
        current_revision == UINT32_MAX)
        return BLUEWAKE_COOP_WORLD_CONFLICT;

    if (is_new) {
        BlueWakeCoopWorldObject* object = &state->objects[index];
        memset(object, 0, sizeof(*object));
        object->entity_id = proposal->entity_id;
        object->room = proposal->room;
        memcpy(object->stage_name, proposal->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            proposal->kind == BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE ||
            proposal->kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE ||
            proposal->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED)
            object->source_parameters = proposal->source_parameters;
        ++state->object_count;
    }
    BlueWakeCoopWorldObject* object = &state->objects[index];
    object->kind = proposal->kind;
    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN)
        object->value = proposal->value |
            BLUEWAKE_COOP_TBOX_CLAIMANT_ENCODE(authenticated_slot);
    else if (proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
             proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
        object->value = proposal->value |
            BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(authenticated_slot);
    else if (proposal->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED)
        object->value = proposal->value |
            BLUEWAKE_COOP_TBOX_CLAIMANT_ENCODE(authenticated_slot);
    else
        object->value = proposal->value;
    ++object->revision;

    BlueWakeCoopWorldSeenEvent* seen =
        &state->seen[authenticated_slot][
            state->seen_next[authenticated_slot] % BLUEWAKE_COOP_WORLD_DEDUP_WINDOW];
    seen->event_id = proposal->event_id;
    seen->connection_generation = connection_generation;
    seen->valid = true;
    ++state->seen_next[authenticated_slot];
    state->last_committed_event_id[authenticated_slot] = proposal->event_id;
    if (state->committed_event_count[authenticated_slot] != UINT32_MAX)
        ++state->committed_event_count[authenticated_slot];

    *authoritative_event_out = *proposal;
    authoritative_event_out->observed_revision = object->revision;
    authoritative_event_out->value = object->value;
    if (proposal->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED)
        (void)remember_door_event(state, authenticated_slot,
                                  proposal->event_id);
    return BLUEWAKE_COOP_WORLD_APPLIED;
}

BlueWakeCoopWorldApplyResult bluewake_coop_world_state_commit_pickup_claim(
    BlueWakeCoopWorldState* state, uint8_t authenticated_slot,
    const BlueWakeCoopWorldEvent* pending_claim,
    BlueWakeCoopWorldEvent* authoritative_event_out) {
    if (state == NULL || pending_claim == NULL ||
        authoritative_event_out == NULL ||
        authenticated_slot >= BLUEWAKE_COOP_PLAYERS ||
        pending_claim->origin_slot != authenticated_slot ||
        pending_claim->kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM ||
        pending_claim->entity_id == 0u ||
        pending_claim->value > UINT8_MAX ||
        !bluewake_coop_stage_name_valid(pending_claim->stage_name))
        return BLUEWAKE_COOP_WORLD_INVALID;

    uint16_t index = 0u;
    while (index < state->object_count &&
           !same_scope(&state->objects[index], pending_claim))
        ++index;
    if (index >= state->object_count)
        return BLUEWAKE_COOP_WORLD_INVALID;
    BlueWakeCoopWorldObject* object = &state->objects[index];
    if (object->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
        ((object->value >> 8u) & 0xFFu) !=
            (uint32_t)authenticated_slot + 1u ||
        BLUEWAKE_COOP_PICKUP_ITEM_VALUE(object->value) !=
            pending_claim->value)
        return BLUEWAKE_COOP_WORLD_INVALID;
    if (bluewake_coop_world_pickup_award_receipt_required(
            BLUEWAKE_COOP_PICKUP_ITEM_VALUE(object->value)) &&
        !object->pickup_award_receipt_committed)
        return BLUEWAKE_COOP_WORLD_CONFLICT;
    if (pending_claim->observed_revision != object->revision ||
        object->revision == UINT32_MAX)
        return BLUEWAKE_COOP_WORLD_CONFLICT;

    object->kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    object->value = pending_claim->value |
        BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(authenticated_slot);
    ++object->revision;
    *authoritative_event_out = *pending_claim;
    authoritative_event_out->observed_revision = object->revision;
    authoritative_event_out->value = object->value;
    return BLUEWAKE_COOP_WORLD_APPLIED;
}

const BlueWakeCoopWorldObject* bluewake_coop_world_state_object(
    const BlueWakeCoopWorldState* state, uint16_t index) {
    if (state == NULL || index >= state->object_count)
        return NULL;
    return &state->objects[index];
}

BlueWakeCoopWorldApplyResult bluewake_coop_world_state_note_door_spend(
    BlueWakeCoopWorldState* state, uint8_t authenticated_slot,
    const BlueWakeCoopWorldEvent* proposal, bool* refund_out) {
    if (refund_out != NULL)
        *refund_out = false;
    if (state == NULL || proposal == NULL || refund_out == NULL ||
        authenticated_slot >= BLUEWAKE_COOP_PLAYERS ||
        proposal->origin_slot != authenticated_slot ||
        proposal->kind != BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED ||
        proposal->entity_id == 0u || proposal->value > UINT8_MAX ||
        !bluewake_coop_stage_name_valid(proposal->stage_name))
        return BLUEWAKE_COOP_WORLD_INVALID;

    for (uint16_t i = 0u; i < state->object_count; ++i) {
        BlueWakeCoopWorldObject* object = &state->objects[i];
        if (!same_scope(object, proposal))
            continue;
        if (object->kind != BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED)
            return BLUEWAKE_COOP_WORLD_INVALID;
        const uint8_t claimant = (uint8_t)(((object->value >> 8) & 0xFFu) - 1u);
        if (claimant >= BLUEWAKE_COOP_PLAYERS)
            return BLUEWAKE_COOP_WORLD_INVALID;
        const uint8_t old_stage =
            BLUEWAKE_COOP_DOOR_KEY_STAGE(object->value);
        const uint8_t new_stage =
            BLUEWAKE_COOP_DOOR_KEY_STAGE(proposal->value);
        const uint8_t new_spends =
            BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(proposal->value);
        // A stale report is eligible for a refund only if it still describes
        // a real key spend for this door. Validate before the stale-event path
        // so malformed stage/count values cannot mint a key.
        if (old_stage != new_stage)
            return BLUEWAKE_COOP_WORLD_INVALID;
        if (new_spends == 0u)
            return BLUEWAKE_COOP_WORLD_DUPLICATE;
        if (proposal->event_id <=
            state->last_committed_event_id[authenticated_slot]) {
            // An unrecorded stale event may represent a locally consumed key
            // whose unlock lost the race. Retain its refund identity beyond
            // eviction from the general event ring; very old IDs fail closed.
            if (!remember_door_event(
                    state, authenticated_slot, proposal->event_id))
                return BLUEWAKE_COOP_WORLD_DUPLICATE;
            remember_world_event(state, authenticated_slot,
                                 proposal->event_id);
            *refund_out = true;
            return BLUEWAKE_COOP_WORLD_DUPLICATE;
        }

        const uint8_t old_spends =
            BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(object->value);
        // Do not consume the event ID before checking whether its state
        // transition can commit. A retry after this conflict must still be
        // eligible to apply (or be refunded by the caller).
        if (new_spends > old_spends && object->revision == UINT32_MAX)
            return BLUEWAKE_COOP_WORLD_CONFLICT;
        state->last_committed_event_id[authenticated_slot] = proposal->event_id;
        if (state->committed_event_count[authenticated_slot] != UINT32_MAX)
            ++state->committed_event_count[authenticated_slot];
        remember_world_event(state, authenticated_slot, proposal->event_id);
        (void)remember_door_event(state, authenticated_slot,
                                  proposal->event_id);
        if (new_spends > old_spends) {
            object->value = (object->value & 0xFFFF0000u) |
                BLUEWAKE_COOP_DOOR_EVENT_VALUE(new_stage, new_spends) |
                BLUEWAKE_COOP_TBOX_CLAIMANT_ENCODE(claimant);
            ++object->revision;
            return BLUEWAKE_COOP_WORLD_APPLIED;
        }
        *refund_out = true;
        return BLUEWAKE_COOP_WORLD_DUPLICATE;
    }
    return BLUEWAKE_COOP_WORLD_INVALID;
}
