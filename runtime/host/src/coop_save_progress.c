// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_save_progress.h"

#include <stddef.h>
#include <string.h>

#if defined(__has_include)
#if __has_include("coop_memory_switch_exclusions.h")
#include "coop_memory_switch_exclusions.h"
#endif
#endif

#ifndef BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED
static const uint8_t bluewake_coop_memory_switch_exclusions[16][16] = {{0}};
#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED 0
#endif

#ifndef BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED
#define BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED 0
#define BLUEWAKE_COOP_SWITCH_STAGE_COUNT 0u
typedef struct BlueWakeCoopStageSwitchTable {
    uint8_t stage_name[8];
    uint8_t save_slot;
    uint32_t memory_words[4];
    uint32_t dan_words[2];
    uint16_t zone_words[64][3];
    uint32_t toggle_memory_words[2];
} BlueWakeCoopStageSwitchTable;
static const BlueWakeCoopStageSwitchTable bluewake_coop_stage_switch_table[1] = {{0}};
#endif


#if defined(BLUEWAKE_REQUIRE_COOP_SWITCH_MASK) && \
    !BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED
#error "Production co-op builds require a generated GZLE01 switch-exclusion mask"
#endif

enum { GZLE01_PROGRESS_BASE = 0x803C0000u };

// dSv_event_c::mFlags is indexed by the high byte of an event register ID.
// The persistent GZLE01 event array begins at 0x522C, confirmed by its
// existing 0x9F register mapping at 0x52CB. Letter registers are scalar
// lifecycle states, not flags: only bits 0-1 are meaningful.
static const uint8_t kLetterRegisterIds[BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS] = {
    0x7Au, 0x7Bu, 0x7Cu, 0x7Du, 0x8Bu, 0x9Du,
    0xACu, 0xAEu, 0xAFu, 0xB0u, 0xB2u, 0xB5u,
};
enum { GZLE01_EVENT_REGISTER_BASE = 0x522Cu, LETTER_REGISTER_MASK = 0x03u };
enum { EVENT_REGISTER_OR = 1u, EVENT_REGISTER_MAX = 2u };
typedef struct SharedEventRegisterPolicy {
    uint8_t id;
    uint8_t mask;
    uint8_t merge;
} SharedEventRegisterPolicy;
// Audited against WW-Online's GZLE01 EventFlagCatalog and event-flags.md.
// Only monotonic registers are admitted; daily counters, random values,
// pedestal item IDs, and unknown registers stay local.
static const SharedEventRegisterPolicy kSharedEventRegisterPolicies[
    BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS] = {
    {0x80u, 0xFFu, EVENT_REGISTER_OR},
    {0x81u, 0xFFu, EVENT_REGISTER_OR},
    {0x82u, 0xFFu, EVENT_REGISTER_OR},
    {0x83u, 0xFFu, EVENT_REGISTER_OR},
    {0x84u, 0xFFu, EVENT_REGISTER_OR},
    {0x8Cu, 0xFFu, EVENT_REGISTER_OR},
    {0x8Du, 0xFFu, EVENT_REGISTER_OR},
    {0x8Eu, 0xFFu, EVENT_REGISTER_OR},
    {0x8Fu, 0xFFu, EVENT_REGISTER_OR},
    {0x90u, 0xFFu, EVENT_REGISTER_OR},
    {0x91u, 0xFFu, EVENT_REGISTER_OR},
    {0x92u, 0xFFu, EVENT_REGISTER_OR},
    {0x93u, 0xFFu, EVENT_REGISTER_OR},
    {0x94u, 0xFFu, EVENT_REGISTER_OR},
    {0x95u, 0xFFu, EVENT_REGISTER_OR},
    {0x9Cu, 0xFFu, EVENT_REGISTER_OR},
    {0xB1u, 0xFFu, EVENT_REGISTER_OR},
    {0x88u, 0x03u, EVENT_REGISTER_MAX},
    {0xB7u, 0x03u, EVENT_REGISTER_MAX},
    {0xC0u, 0xFFu, EVENT_REGISTER_MAX},
    {0xC2u, 0x03u, EVENT_REGISTER_MAX},
    {0xD0u, 0x03u, EVENT_REGISTER_MAX},
    {0xFEu, 0x07u, EVENT_REGISTER_MAX},
    {0xBFu, 0xFFu, EVENT_REGISTER_OR},
};
// The final eight progress bytes were reserved for the unsynchronized
// dSv_info_c::mTmp region. Reuse one of those already-transmitted bytes for
// Beedle's persistent 0x86 event register; it is a max-merged shop point
// counter, not a bitfield. This keeps the progress wire layout unchanged.
enum {
    BEEDLE_POINTS_EVENT_REGISTER = 0x86u,
    BEEDLE_POINTS_WIRE_INDEX =
        BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX,
};

static const struct { uint16_t offset, length; } kLinearOrRanges[] = {
    {0x4CDC, 0x72},
};
static const uint8_t kCollectFlagMasks[BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES] = {
    BLUEWAKE_COOP_COLLECT_FLAG0_MONOTONIC_MASK,
    0xFFu, 0xFFu, 0xFFu, BLUEWAKE_COOP_COLLECT_FLAG4_MONOTONIC_MASK,
    0xFFu, 0xFFu, 0xFFu,
};
static const uint16_t kCapacityOffsets[BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES] = {
    0x4C1A, 0x4C1B, 0x4C77, 0x4C78
};
static const uint16_t kResourceOffsets[BLUEWAKE_COOP_PROGRESS_RESOURCES] = {
    0x4C71, 0x4C72, 0x4C1C
};
static const uint8_t kResourceCapacityIndices[BLUEWAKE_COOP_PROGRESS_RESOURCES] = {
    2u, 3u, 1u
};

// Full-sync mask derived from WW-Online's GZLE01 event-flag audit, itself
// classified against the zeldaret/tww decomp. It includes 448 of the 487
// named save event bits, excluding LocalOnly flags and risky Unknown flags.
// A small set of risky Story flags is held back until the local save reaches
// the prerequisite state, avoiding remote progression from forcing a player
// through an incompatible story sequence.
// RODE_KORL (0x2A08) is intentionally excluded: it records this player's first
// Red Lions ride and controls that player's ship spawn and saved start
// position. Sharing it would couple otherwise independent local game states.
// Source: https://github.com/datstarkey/ww-online/blob/main/docs/event-flags.md
static const uint8_t kEventFlagSyncMask[66] = {
    0xBFu, 0xEFu, 0xF9u, 0xDFu, 0xA7u, 0xFFu, 0x4Fu, 0xF7u, 0xFFu, 0x7Fu,
    0xFDu, 0xEFu, 0xFEu, 0xFEu, 0xFFu, 0xFFu, 0xFFu, 0x3Fu, 0xFFu, 0xF8u,
    0xFFu, 0xFFu, 0xFFu, 0xFDu, 0xFFu, 0xFFu, 0xBFu, 0xF5u, 0xEFu, 0xFFu,
    0xFFu, 0xFFu, 0x79u, 0xFFu, 0xFFu, 0x7Fu, 0xFFu, 0xFFu, 0x6Fu, 0xDFu,
    0xF8u, 0x3Fu, 0xF7u, 0xFCu, 0xEFu, 0xFFu, 0xFFu, 0xFEu, 0x7Fu, 0xE7u,
    0xFFu, 0xFFu, 0xEFu, 0xFFu, 0xFFu, 0xFFu, 0xDFu, 0xFFu, 0xFFu, 0xDEu,
    0x01u, 0x0Fu, 0xE6u, 0xF2u, 0x07u, 0x80u
};

static uint32_t collect_event_flags(BlueWakeCoopProgress* out,
                                    uint32_t index, void* context,
                                    BlueWakeCoopProgressRead8 read8) {
    for (uint16_t i = 0; i < 68u; ++i) {
        const uint8_t mask = i < sizeof(kEventFlagSyncMask)
            ? kEventFlagSyncMask[i] : 0u;
        out->or_bytes[index++] = read8(context,
            GZLE01_PROGRESS_BASE + 0x522Cu + i) & mask;
    }
    // 0x5296 is inside the unnamed event-flag gap. Preserve its slot in the
    // wire-compatible progress array without reading or syncing it.
    out->or_bytes[index++] = 0u;
    // Event registers 0x9F-0xA4 are the six monotonic warp-jar bitfields.
    // Their valid masks are 0x07; do not merge any other register bits.
    for (uint16_t i = 0; i < 6u; ++i)
        out->or_bytes[index++] = read8(context,
            GZLE01_PROGRESS_BASE + 0x52CBu + i) & 0x07u;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i)
        out->letter_registers[i] = read8(context,
            GZLE01_PROGRESS_BASE + GZLE01_EVENT_REGISTER_BASE +
            kLetterRegisterIds[i]) & LETTER_REGISTER_MASK;
    for (uint32_t i = 0;
         i < BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS; ++i) {
        const SharedEventRegisterPolicy* policy =
            &kSharedEventRegisterPolicies[i];
        out->shared_event_registers[i] = read8(
            context, GZLE01_PROGRESS_BASE + GZLE01_EVENT_REGISTER_BASE +
                         policy->id) & policy->mask;
    }
    // 0x5D60 is dSv_info_c::mTmp, a transient event-bit/register structure.
    // Keep the existing wire layout but never collect this local session data.
    // Beedle points are operation-based. Never infer an award from a save
    // snapshot: host-applied canonical points must not be echoed as purchases.
    out->or_bytes[index++] = 0u;
    for (uint16_t i = 1u; i < 8u; ++i)
        out->or_bytes[index++] = 0u;
    return index;
}

static int bag_find_item(const BlueWakeCoopProgress* progress, uint8_t bag,
                         uint8_t item) {
    const uint32_t start = (uint32_t)bag * BLUEWAKE_COOP_PROGRESS_BAG_SLOTS;
    for (uint32_t slot = 0; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot)
        if (progress->bag_items[start + slot] == item)
            return (int)slot;
    return -1;
}

static int bag_find_empty(const BlueWakeCoopProgress* progress, uint8_t bag) {
    const uint32_t start = (uint32_t)bag * BLUEWAKE_COOP_PROGRESS_BAG_SLOTS;
    for (uint32_t slot = 0; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot)
        if (progress->bag_items[start + slot] == 0xFFu)
            return (int)slot;
    return -1;
}

static void bag_apply_delta(BlueWakeCoopProgress* canonical, uint8_t bag,
                            uint8_t item, int delta) {
    if (item == 0xFFu || delta == 0)
        return;
    int slot = bag_find_item(canonical, bag, item);
    if (slot < 0 && delta > 0) {
        slot = bag_find_empty(canonical, bag);
        if (slot >= 0) {
            const uint32_t index = (uint32_t)bag *
                BLUEWAKE_COOP_PROGRESS_BAG_SLOTS + (uint32_t)slot;
            canonical->bag_items[index] = item;
        }
    }
    if (slot < 0)
        return;
    const uint32_t index = (uint32_t)bag *
        BLUEWAKE_COOP_PROGRESS_BAG_SLOTS + (uint32_t)slot;
    int count = (int)canonical->bag_counts[index] + delta;
    if (count < 0)
        count = 0;
    if (count > UINT8_MAX)
        count = UINT8_MAX;
    if (count == 0) {
        canonical->bag_items[index] = 0xFFu;
        canonical->bag_counts[index] = 0u;
    } else {
        canonical->bag_counts[index] = (uint8_t)count;
    }
}

void bluewake_coop_progress_apply_letter_registers(
    const BlueWakeCoopProgress* canonical, bool gameplay_idle,
    void* context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8) {
    if (canonical == NULL || canonical->ready != 1u || !gameplay_idle ||
        read8 == NULL || write8 == NULL)
        return;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        const uint32_t address = GZLE01_PROGRESS_BASE +
            GZLE01_EVENT_REGISTER_BASE + kLetterRegisterIds[i];
        const uint8_t current = read8(context, address);
        const uint8_t local_state = current & LETTER_REGISTER_MASK;
        const uint8_t shared_state = canonical->letter_registers[i] &
                                     LETTER_REGISTER_MASK;
        const uint8_t merged_state = local_state > shared_state
            ? local_state : shared_state;
        const uint8_t merged = (uint8_t)(
            (current & (uint8_t)~LETTER_REGISTER_MASK) | merged_state);
        if (merged != current)
            write8(context, address, merged);
    }
}

static void apply_shared_event_registers(
    const BlueWakeCoopProgress* canonical, void* context,
    BlueWakeCoopProgressRead8 read8, BlueWakeCoopProgressWrite8 write8) {
    for (uint32_t i = 0u;
         i < BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS; ++i) {
        const SharedEventRegisterPolicy* policy =
            &kSharedEventRegisterPolicies[i];
        const uint32_t address = GZLE01_PROGRESS_BASE +
            GZLE01_EVENT_REGISTER_BASE + policy->id;
        const uint8_t current = read8(context, address);
        const uint8_t local_value = current & policy->mask;
        const uint8_t shared_value =
            canonical->shared_event_registers[i] & policy->mask;
        uint8_t merged_value = local_value;
        if (policy->merge == EVENT_REGISTER_OR)
            merged_value |= shared_value;
        else if (shared_value > merged_value)
            merged_value = shared_value;
        const uint8_t merged = (uint8_t)(
            (current & (uint8_t)~policy->mask) | merged_value);
        if (merged != current)
            write8(context, address, merged);
    }
}

bool bluewake_coop_progress_gameplay_idle(
    uint8_t event_mode, uint32_t demo_mode, uint16_t demo_type,
    uint8_t message_status, bool guest_call_idle, bool reward_active) {
    return event_mode == 0u && demo_mode == 0u && demo_type == 0u &&
        message_status == 0u && guest_call_idle && !reward_active;
}

static uint8_t progress_or_byte_mask(uint16_t offset) {
    // dSv_player_map_c starts at live save offset 0x4CCC. The current linear
    // range includes its acquired-map row (0x4CDC-0x4CEB), which is set-only,
    // and mFmapBits (0x4D0C-0x4D3C). Do not treat the intervening open/complete
    // rows or the unknown/Triforce tail as monotonic: retail has explicit
    // offOpenMap, offCompleteMap, and offTriforce methods, and field_0x71 is
    // not semantically identified. A zero canonical byte leaves local state
    // untouched during apply while preventing stale snapshots from reviving
    // a cleared map flag.
    if ((offset >= 0x4CECu && offset <= 0x4D0Bu) ||
        (offset >= 0x4D3Du && offset <= 0x4D4Du))
        return 0u;
    return 0xFFu;
}

static uint8_t progress_or_wire_mask(uint32_t index) {
    if (index == BEEDLE_POINTS_WIRE_INDEX)
        return 0u; // handled with the event register's max policy below
    uint32_t range_start = 0u;
    for (uint32_t range = 0u;
         range < sizeof(kLinearOrRanges) / sizeof(kLinearOrRanges[0]);
         ++range) {
        if (index >= range_start &&
            index - range_start < kLinearOrRanges[range].length) {
            return progress_or_byte_mask((uint16_t)(
                kLinearOrRanges[range].offset + index - range_start));
        }
        range_start += kLinearOrRanges[range].length;
    }
    return 0xFFu;
}

static uint32_t collect_range(BlueWakeCoopProgress* out, uint32_t index,
                              void* context, BlueWakeCoopProgressRead8 read8,
                              uint16_t offset, uint16_t length) {
    for (uint16_t i = 0; i < length; ++i)
        out->or_bytes[index++] = read8(
            context, GZLE01_PROGRESS_BASE + offset + i) &
            progress_or_byte_mask((uint16_t)(offset + i));
    return index;
}

static uint8_t mask_unshared_switches(uint8_t slot, uint8_t switch_byte,
                                      uint8_t value) {
    if (slot >= BLUEWAKE_COOP_PROGRESS_STAGES || switch_byte >= 16u)
        return value;
    for (uint8_t bit = 0; bit < 8u; ++bit) {
        const uint8_t switch_id = (uint8_t)(switch_byte * 8u + bit);
        if ((bluewake_coop_memory_switch_exclusions[slot][switch_id >> 3] &
             (uint8_t)(1u << (switch_id & 7u))) != 0u)
            value &= (uint8_t)~(1u << (7u - bit));
    }
    return value;
}

static const BlueWakeCoopStageSwitchTable* find_switch_stage(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t save_slot) {
#if BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED
    if (stage_name == NULL || save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return NULL;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_SWITCH_STAGE_COUNT; ++i) {
        const BlueWakeCoopStageSwitchTable* entry =
            &bluewake_coop_stage_switch_table[i];
        if (entry->save_slot == save_slot &&
            memcmp(entry->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return entry;
    }
#else
    (void)stage_name;
    (void)save_slot;
#endif
    return NULL;
}

bool bluewake_coop_progress_stage_mapping_is_valid(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t save_slot) {
    return find_switch_stage(stage_name, save_slot) != NULL;
}

static const BlueWakeCoopStageSwitchTable* find_switch_stage_by_name(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE]) {
#if BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED
    if (stage_name == NULL)
        return NULL;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_SWITCH_STAGE_COUNT; ++i) {
        const BlueWakeCoopStageSwitchTable* entry =
            &bluewake_coop_stage_switch_table[i];
        if (memcmp(entry->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return entry;
    }
#else
    (void)stage_name;
#endif
    return NULL;
}

bool bluewake_coop_progress_switch_is_latching(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch_id, uint8_t room) {
    if (stage_name == NULL || switch_id >= 0xF0u)
        return false;
    const BlueWakeCoopStageSwitchTable* table =
        find_switch_stage_by_name(stage_name);
    if (table == NULL || table->save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return false;

    if (switch_id < 0x80u) {
        // Memory switches are shared only when the generated save-slot mask
        // explicitly cleared the default exclusion bit for a known latching
        // use that has no unsafe/path use anywhere in that save slot, and the
        // stage-specific map admits the switch. Multiple stages can share a
        // save slot without sharing the same placed actor writers.
        const uint8_t byte_index = (uint8_t)(switch_id >> 3);
        const uint8_t bit = (uint8_t)(1u << (switch_id & 7u));
        const uint8_t word_index = (uint8_t)(switch_id >> 5u);
        return (table->memory_words[word_index] &
                (UINT32_C(1) << (switch_id & 31u))) != 0u &&
            (bluewake_coop_memory_switch_exclusions[table->save_slot]
                    [byte_index] & bit) == 0u;
    }

    if (switch_id < 0xC0u) {
        const uint8_t bit_index = (uint8_t)(switch_id - 0x80u);
        return (table->dan_words[bit_index >> 5] &
                (UINT32_C(1) << (bit_index & 31u))) != 0u;
    }

    if (room >= 64u)
        return false;
    const uint8_t bit_index = (uint8_t)(switch_id - 0xC0u);
    return (table->zone_words[room][bit_index >> 4] &
            (uint16_t)(1u << (bit_index & 15u))) != 0u;
}

bool bluewake_coop_progress_switch_is_toggle(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch_id, uint8_t room) {
#if !BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED
    (void)stage_name;
    (void)switch_id;
    (void)room;
    return false;
#else
    (void)room;
    if (stage_name == NULL || switch_id >= 0x80u)
        return false;
    const BlueWakeCoopStageSwitchTable* table =
        find_switch_stage_by_name(stage_name);
    if (table == NULL || table->save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return false;
    return (table->toggle_memory_words[switch_id >> 5u] &
            (UINT32_C(1) << (switch_id & 31u))) != 0u;
#endif
}

static uint32_t read_be32(void* context, BlueWakeCoopProgressRead8 read8,
                          uint32_t address) {
    return ((uint32_t)read8(context, address) << 24) |
           ((uint32_t)read8(context, address + 1u) << 16) |
           ((uint32_t)read8(context, address + 2u) << 8) |
           (uint32_t)read8(context, address + 3u);
}

static uint16_t read_be16(void* context, BlueWakeCoopProgressRead8 read8,
                          uint32_t address) {
    return (uint16_t)(((uint16_t)read8(context, address) << 8) |
                      read8(context, address + 1u));
}

static void write_be32(void* context, BlueWakeCoopProgressWrite8 write8,
                       uint32_t address, uint32_t value) {
    write8(context, address, (uint8_t)(value >> 24));
    write8(context, address + 1u, (uint8_t)(value >> 16));
    write8(context, address + 2u, (uint8_t)(value >> 8));
    write8(context, address + 3u, (uint8_t)value);
}

static void write_be16(void* context, BlueWakeCoopProgressWrite8 write8,
                       uint32_t address, uint16_t value) {
    write8(context, address, (uint8_t)(value >> 8));
    write8(context, address + 1u, (uint8_t)value);
}

void bluewake_coop_progress_collect_stage_switches(
    BlueWakeCoopProgress* out, const uint8_t stage_name[8],
    void* context, BlueWakeCoopProgressRead8 read8) {
    if (out == NULL || stage_name == NULL || read8 == NULL)
        return;
    memset(out->switch_stage_name, 0, sizeof(out->switch_stage_name));
    out->switch_save_slot = 0u;
    out->switch_sample_ready = 0u;
    memset(out->dan_switches, 0, sizeof(out->dan_switches));
    memset(out->zone_switches, 0, sizeof(out->zone_switches));
    const BlueWakeCoopStageSwitchTable* table =
        find_switch_stage_by_name(stage_name);
    if (table == NULL)
        return;

    const uint32_t dan = GZLE01_PROGRESS_BASE + 0x53A4u;
    if (read8(context, dan) == table->save_slot) {
        for (uint32_t word = 0; word < 2u; ++word)
            out->dan_switches[word] = read_be32(context, read8,
                dan + 4u + word * 4u) & table->dan_words[word];
    }
    const uint32_t zones = GZLE01_PROGRESS_BASE + 0x53B0u;
    for (uint32_t entry = 0; entry < 32u; ++entry) {
        const uint32_t base = zones + entry * 0x4Cu;
        const int8_t room = (int8_t)read8(context, base);
        if (room < 0 || room >= 64)
            continue;
        for (uint32_t word = 0; word < 3u; ++word)
            out->zone_switches[(uint8_t)room][word] |=
                read_be16(context, read8, base + 2u + word * 2u) &
                table->zone_words[(uint8_t)room][word];
    }
    memcpy(out->switch_stage_name, stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    out->switch_save_slot = table->save_slot;
    out->switch_sample_ready = 1u;
}

bool bluewake_coop_progress_apply_stage_switches(
    const BlueWakeCoopProgress* canonical, const uint8_t stage_name[8],
    void* context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8) {
    if (canonical == NULL || canonical->switch_sample_ready != 1u ||
        stage_name == NULL || read8 == NULL || write8 == NULL ||
        memcmp(canonical->switch_stage_name, stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return false;
    const BlueWakeCoopStageSwitchTable* table = find_switch_stage(
        stage_name, canonical->switch_save_slot);
    if (table == NULL)
        return false;

    const uint32_t dan = GZLE01_PROGRESS_BASE + 0x53A4u;
    if (read8(context, dan) == table->save_slot) {
        for (uint32_t word = 0; word < 2u; ++word) {
            const uint32_t address = dan + 4u + word * 4u;
            const uint32_t shared = canonical->dan_switches[word] &
                                    table->dan_words[word];
            const uint32_t local = read_be32(context, read8, address);
            const uint32_t merged = local | shared;
            if (merged != local)
                write_be32(context, write8, address, merged);
        }
    }
    const uint32_t zones = GZLE01_PROGRESS_BASE + 0x53B0u;
    bool room_present[64] = {false};
    for (uint32_t entry = 0; entry < 32u; ++entry) {
        const uint32_t base = zones + entry * 0x4Cu;
        const int8_t room = (int8_t)read8(context, base);
        if (room < 0 || room >= 64)
            continue;
        room_present[(uint8_t)room] = true;
        for (uint32_t word = 0; word < 3u; ++word) {
            const uint16_t allowed = table->zone_words[(uint8_t)room][word];
            const uint16_t shared = canonical->zone_switches[(uint8_t)room][word] &
                                    allowed;
            const uint32_t address = base + 2u + word * 2u;
            const uint16_t local = read_be16(context, read8, address);
            const uint16_t merged = local | shared;
            if (merged != local)
                write_be16(context, write8, address, merged);
        }
    }

    // GZLE01 dSv_zone_c::mRoomNo uses -1 for an unused room slot. Initialize
    // an unused 0x4C-byte record exactly like the retail init path (clear the
    // zone bits, items, and actor flags) before publishing its room number.
    // Never evict another room if all 32 slots are occupied.
    for (uint32_t room = 0; room < 64u; ++room) {
        if (room_present[room])
            continue;
        uint16_t shared_words[3] = {0u, 0u, 0u};
        bool has_shared_switch = false;
        for (uint32_t word = 0; word < 3u; ++word) {
            shared_words[word] = canonical->zone_switches[room][word] &
                                 table->zone_words[room][word];
            has_shared_switch |= shared_words[word] != 0u;
        }
        if (!has_shared_switch)
            continue;

        uint32_t free_entry = 32u;
        for (uint32_t entry = 0; entry < 32u; ++entry) {
            const uint32_t base = zones + entry * 0x4Cu;
            if ((int8_t)read8(context, base) == -1) {
                free_entry = entry;
                break;
            }
        }
        if (free_entry == 32u)
            return false;

        const uint32_t base = zones + free_entry * 0x4Cu;
        for (uint32_t offset = 0; offset < 0x4Cu; ++offset)
            write8(context, base + offset, 0u);
        write8(context, base, (uint8_t)room);
        for (uint32_t word = 0; word < 3u; ++word)
            write_be16(context, write8, base + 2u + word * 2u,
                       shared_words[word]);
        room_present[room] = true;
    }
    return true;
}

static uint32_t collect_stage_flags(BlueWakeCoopProgress* out,
                                    uint32_t index, void* context,
                                    BlueWakeCoopProgressRead8 read8,
                                    uint16_t base, uint8_t slot) {
    for (uint8_t field = 0; field < 32u; ++field) {
        uint8_t value = read8(context, GZLE01_PROGRESS_BASE + base + field);
        if (field >= 4u && field < 20u)
                value = mask_unshared_switches(slot, (uint8_t)(field - 4u),
                                               value);
        out->or_bytes[index++] = value;
    }
    return index;
}

static uint32_t apply_range(const BlueWakeCoopProgress* state, uint32_t index,
                            void* context, BlueWakeCoopProgressRead8 read8,
                            BlueWakeCoopProgressWrite8 write8,
                            uint16_t offset, uint16_t length) {
    for (uint16_t i = 0; i < length; ++i) {
        const uint32_t address = GZLE01_PROGRESS_BASE + offset + i;
        const uint8_t shared = state->or_bytes[index] &
            progress_or_byte_mask((uint16_t)(offset + i));
        const uint8_t local = read8(context, address);
        const uint8_t merged = local | shared;
        if (merged != local)
            write8(context, address, merged);
        ++index;
    }
    return index;
}

static uint32_t apply_event_flags(const BlueWakeCoopProgress* state,
                                  uint32_t index, void* context,
                                  BlueWakeCoopProgressRead8 read8,
                                  BlueWakeCoopProgressWrite8 write8) {
    const uint32_t event_base = GZLE01_PROGRESS_BASE + 0x522Cu;
    const bool local_met_korl =
        (read8(context, event_base + 0x0Fu) & 0x80u) != 0u;
    const uint8_t local_equipped_sword =
        read8(context, GZLE01_PROGRESS_BASE + 0x4C16u);
    const bool local_master_sword_equipped =
        local_equipped_sword == 0x39u || local_equipped_sword == 0x3Au ||
        local_equipped_sword == 0x3Eu;
    const bool local_zelda_awakened =
        (read8(context, event_base + 0x2Du) & 0x02u) != 0u;
    for (uint8_t event_byte = 0; event_byte < 68u; ++event_byte) {
        const uint32_t address = event_base + event_byte;
        const uint8_t local = read8(context, address);
        uint8_t shared = state->or_bytes[index];
        if (!local_met_korl) {
            if (event_byte == 0x08u)
                shared &= (uint8_t)~0x09u;
            else if (event_byte == 0x24u)
                shared &= (uint8_t)~0x01u;
        }
        if (event_byte == 0x2Du && !local_master_sword_equipped)
            shared &= (uint8_t)~0x10u; // 0x2D10: locally equipped Master Sword
        if (event_byte == 0x38u && !local_zelda_awakened)
            shared &= (uint8_t)~0x04u; // 0x3804: local ZELDA_AWAKENED first
        const uint8_t merged = local | shared;
        if (merged != local)
            write8(context, address, merged);
        ++index;
    }
    return index;
}

static uint32_t stage_field_index(uint8_t stage, uint8_t field) {
    uint32_t index = BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET;
    index += (uint32_t)stage * 33u;
    if (field < 32u)
        return index + field;
    if (field == 33u)
        return index + 32u;
    return BLUEWAKE_COOP_PROGRESS_OR_BYTES;
}

bool bluewake_coop_progress_switch_is_set(
    const BlueWakeCoopProgress* progress, uint8_t switch_id, uint8_t room) {
    if (progress == NULL || progress->switch_sample_ready != 1u ||
        switch_id >= 0xF0u ||
        !bluewake_coop_progress_switch_is_latching(
            progress->switch_stage_name, switch_id, room))
        return false;

    if (switch_id < 0x80u) {
        if (progress->switch_save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
            return false;
        const uint8_t byte_index = (uint8_t)(switch_id >> 3);
        const uint8_t field = (uint8_t)(4u + byte_index);
        const uint8_t bit = (uint8_t)(1u << (7u - (switch_id & 7u)));
        const uint32_t index = stage_field_index(
            progress->switch_save_slot, field);
        return index < BLUEWAKE_COOP_PROGRESS_OR_BYTES &&
               (progress->or_bytes[index] & bit) != 0u;
    }

    if (switch_id < 0xC0u) {
        const uint8_t dan_bit = (uint8_t)(switch_id - 0x80u);
        return (progress->dan_switches[dan_bit >> 5] &
                (UINT32_C(1) << (dan_bit & 31u))) != 0u;
    }

    if (room >= 64u)
        return false;
    const uint8_t zone_bit = (uint8_t)(switch_id - 0xC0u);
    return (progress->zone_switches[room][zone_bit >> 4] &
            (uint16_t)(1u << (zone_bit & 15u))) != 0u;
}

bool bluewake_coop_progress_project_authoritative_switch(
    BlueWakeCoopProgress* progress, uint8_t switch_id, uint8_t room) {
    if (progress == NULL || progress->switch_sample_ready != 1u ||
        progress->switch_save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES ||
        switch_id >= 0xF0u ||
        find_switch_stage(progress->switch_stage_name,
                          progress->switch_save_slot) == NULL ||
        !bluewake_coop_progress_switch_is_latching(
            progress->switch_stage_name, switch_id, room))
        return false;

    if (switch_id < 0x80u) {
        const uint8_t byte_index = (uint8_t)(switch_id >> 3);
        const uint8_t field = (uint8_t)(4u + byte_index);
        const uint8_t bit = (uint8_t)(1u << (7u - (switch_id & 7u)));
        const uint32_t index = stage_field_index(
            progress->switch_save_slot, field);
        if (index >= BLUEWAKE_COOP_PROGRESS_OR_BYTES)
            return false;
        progress->or_bytes[index] |= bit;
        return true;
    }

    if (switch_id < 0xC0u) {
        const uint8_t dan_bit = (uint8_t)(switch_id - 0x80u);
        progress->dan_switches[dan_bit >> 5] |=
            UINT32_C(1) << (dan_bit & 31u);
        return true;
    }

    if (room >= 64u)
        return false;
    const uint8_t zone_bit = (uint8_t)(switch_id - 0xC0u);
    progress->zone_switches[room][zone_bit >> 4] |=
        (uint16_t)(1u << (zone_bit & 15u));
    return true;
}

bool bluewake_coop_progress_apply_authoritative_switch_value(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch_id, uint8_t room, bool value, void* context,
    BlueWakeCoopProgressRead8 read8, BlueWakeCoopProgressWrite8 write8) {
    if (stage_name == NULL || read8 == NULL || write8 == NULL ||
        switch_id >= 0xF0u ||
        !bluewake_coop_progress_switch_is_toggle(
            stage_name, switch_id, room))
        return false;
    const BlueWakeCoopStageSwitchTable* table =
        find_switch_stage_by_name(stage_name);
    if (table == NULL || table->save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return false;

    const uint32_t base = GZLE01_PROGRESS_BASE;
    if (switch_id < 0x80u) {
        const uint8_t byte_index = (uint8_t)(switch_id >> 3u);
        const uint8_t mask = (uint8_t)(1u << (7u - (switch_id & 7u)));
        const uint32_t saved_address = base + 0x4F88u +
            (uint32_t)table->save_slot * 36u + 4u + byte_index;
        const uint8_t saved = read8(context, saved_address);
        const uint8_t saved_next = value ? (uint8_t)(saved | mask)
                                         : (uint8_t)(saved & (uint8_t)~mask);
        if (saved_next != saved)
            write8(context, saved_address, saved_next);

        if (read8(context, base + 0x53A4u) == table->save_slot) {
            const uint32_t live_address = base + 0x5380u + 4u + byte_index;
            const uint8_t live = read8(context, live_address);
            const uint8_t live_next = value ? (uint8_t)(live | mask)
                                            : (uint8_t)(live & (uint8_t)~mask);
            if (live_next != live)
                write8(context, live_address, live_next);
        }
        return true;
    }

    if (read8(context, base + 0x53A4u) != table->save_slot)
        return false;
    if (switch_id < 0xC0u) {
        const uint8_t bit_index = (uint8_t)(switch_id - 0x80u);
        const uint32_t address = base + 0x53A8u +
                                 (uint32_t)(bit_index >> 5u) * 4u;
        uint32_t word = read_be32(context, read8, address);
        const uint32_t mask = UINT32_C(1) << (bit_index & 31u);
        word = value ? word | mask : word & ~mask;
        write_be32(context, write8, address, word);
        return true;
    }

    if (room >= 64u)
        return false;
    const uint32_t zones = base + 0x53B0u;
    uint32_t room_address = 0u;
    uint32_t free_address = 0u;
    for (uint32_t entry = 0u; entry < 32u; ++entry) {
        const uint32_t candidate = zones + entry * 0x4Cu;
        const int8_t candidate_room = (int8_t)read8(context, candidate);
        if (candidate_room == (int8_t)room) {
            room_address = candidate;
            break;
        }
        if (candidate_room == -1 && free_address == 0u)
            free_address = candidate;
    }
    if (room_address == 0u) {
        if (!value)
            return true;
        if (free_address == 0u)
            return false;
        for (uint32_t offset = 0u; offset < 0x4Cu; ++offset)
            write8(context, free_address + offset, 0u);
        write8(context, free_address, room);
        room_address = free_address;
    }
    const uint8_t bit_index = (uint8_t)(switch_id - 0xC0u);
    const uint32_t word_offset = 2u + (uint32_t)(bit_index >> 4u) * 2u;
    const uint32_t address = room_address + word_offset;
    uint16_t word = read_be16(context, read8, address);
    const uint16_t mask = (uint16_t)(1u << (bit_index & 15u));
    word = value ? (uint16_t)(word | mask)
                 : (uint16_t)(word & (uint16_t)~mask);
    write_be16(context, write8, address, word);
    return true;
}

static bool movebox_switch_room_address(
    void* context, BlueWakeCoopProgressRead8 read8, uint8_t room,
    bool create, uint32_t* address_out) {
    if (room >= 64u || address_out == NULL)
        return false;
    const uint32_t zones = GZLE01_PROGRESS_BASE + 0x53B0u;
    uint32_t free_address = 0u;
    for (uint32_t entry = 0u; entry < 32u; ++entry) {
        const uint32_t candidate = zones + entry * 0x4Cu;
        const int8_t candidate_room = (int8_t)read8(context, candidate);
        if (candidate_room == (int8_t)room) {
            *address_out = candidate;
            return true;
        }
        if (candidate_room == -1 && free_address == 0u)
            free_address = candidate;
    }
    if (free_address == 0u || !create)
        return false;
    *address_out = free_address;
    return true;
}

bool bluewake_coop_progress_read_movebox_switch(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch_id, uint8_t room, void* context,
    BlueWakeCoopProgressRead8 read8, bool* value_out) {
    if (stage_name == NULL || read8 == NULL || value_out == NULL ||
        switch_id >= 0xF0u)
        return false;
    const BlueWakeCoopStageSwitchTable* table =
        find_switch_stage_by_name(stage_name);
    if (table == NULL || table->save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return false;
    const uint32_t base = GZLE01_PROGRESS_BASE;
    if (switch_id < 0x80u) {
        const uint8_t byte_index = (uint8_t)(switch_id >> 3u);
        const uint8_t mask = (uint8_t)(1u << (7u - (switch_id & 7u)));
        uint32_t address = base + 0x4F88u +
            (uint32_t)table->save_slot * 36u + 4u + byte_index;
        if (read8(context, base + 0x53A4u) == table->save_slot)
            address = base + 0x5384u + byte_index;
        *value_out = (read8(context, address) & mask) != 0u;
        return true;
    }
    if (read8(context, base + 0x53A4u) != table->save_slot)
        return false;
    if (switch_id < 0xC0u) {
        const uint8_t bit_index = (uint8_t)(switch_id - 0x80u);
        const uint32_t address = base + 0x53A8u +
            (uint32_t)(bit_index >> 5u) * 4u;
        *value_out = (read_be32(context, read8, address) &
                      (UINT32_C(1) << (bit_index & 31u))) != 0u;
        return true;
    }
    uint32_t room_address = 0u;
    if (!movebox_switch_room_address(context, read8, room, false,
                                     &room_address)) {
        *value_out = false;
        return true;
    }
    const uint8_t bit_index = (uint8_t)(switch_id - 0xC0u);
    const uint16_t word = read_be16(context, read8,
        room_address + 2u + (uint32_t)(bit_index >> 4u) * 2u);
    *value_out = (word & (uint16_t)(1u << (bit_index & 15u))) != 0u;
    return true;
}

static void movebox_set_memory_switch(
    void* context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8, uint32_t address,
    uint8_t switch_id, bool value) {
    const uint8_t byte_index = (uint8_t)(switch_id >> 3u);
    const uint8_t mask = (uint8_t)(1u << (7u - (switch_id & 7u)));
    const uint8_t old_value = read8(context, address + byte_index);
    const uint8_t next_value = value ? (uint8_t)(old_value | mask)
                                     : (uint8_t)(old_value & (uint8_t)~mask);
    if (next_value != old_value)
        write8(context, address + byte_index, next_value);
}

static void movebox_set_dan_switch(
    void* context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8, uint32_t address,
    uint8_t switch_id, bool value) {
    const uint8_t bit_index = (uint8_t)(switch_id - 0x80u);
    const uint32_t mask = UINT32_C(1) << (bit_index & 31u);
    uint32_t word = read_be32(context, read8,
        address + (uint32_t)(bit_index >> 5u) * 4u);
    const uint32_t next = value ? word | mask : word & ~mask;
    if (next != word)
        write_be32(context, write8,
            address + (uint32_t)(bit_index >> 5u) * 4u, next);
}

static void movebox_set_room_switch(
    void* context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8, uint32_t room_address,
    uint8_t switch_id, bool value) {
    const uint8_t bit_index = (uint8_t)(switch_id - 0xC0u);
    const uint32_t address = room_address + 2u +
        (uint32_t)(bit_index >> 4u) * 2u;
    const uint16_t mask = (uint16_t)(1u << (bit_index & 15u));
    const uint16_t word = read_be16(context, read8, address);
    const uint16_t next = value ? (uint16_t)(word | mask)
                                : (uint16_t)(word & (uint16_t)~mask);
    if (next != word)
        write_be16(context, write8, address, next);
}

bool bluewake_coop_progress_apply_movebox_path_switch_pair(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch1, bool value1, uint8_t switch2, bool value2,
    bool has_switch2, uint8_t room, void* context,
    BlueWakeCoopProgressRead8 read8, BlueWakeCoopProgressWrite8 write8) {
    if (stage_name == NULL || read8 == NULL || write8 == NULL ||
        switch1 >= 0xF0u ||
        (has_switch2 && (switch2 >= 0xF0u || switch1 == switch2)) ||
        (!has_switch2 && switch2 != 0xFFu) ||
        ((switch1 >= 0xC0u || (has_switch2 && switch2 >= 0xC0u)) &&
         room >= 64u))
        return false;
    const BlueWakeCoopStageSwitchTable* table =
        find_switch_stage_by_name(stage_name);
    if (table == NULL || table->save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return false;
    const uint32_t base = GZLE01_PROGRESS_BASE;
    const uint8_t active_slot = read8(context, base + 0x53A4u);
    const bool has_dan = switch1 >= 0x80u && switch1 < 0xC0u ||
        (has_switch2 && switch2 >= 0x80u && switch2 < 0xC0u);
    const bool has_zone = switch1 >= 0xC0u ||
        (has_switch2 && switch2 >= 0xC0u);
    if ((has_dan || has_zone) && active_slot != table->save_slot)
        return false;

    uint32_t zone_address = 0u;
    if (has_zone) {
        const bool zone_set = (switch1 >= 0xC0u && value1) ||
            (has_switch2 && switch2 >= 0xC0u && value2);
        const bool room_found = movebox_switch_room_address(
            context, read8, room, false, &zone_address);
        if (!room_found && zone_set &&
            !movebox_switch_room_address(context, read8, room, true,
                                         &zone_address))
            return false;
        if (zone_address != 0u &&
            (int8_t)read8(context, zone_address) == -1) {
            for (uint32_t offset = 0u; offset < 0x4Cu; ++offset)
                write8(context, zone_address + offset, 0u);
            write8(context, zone_address, room);
        }
    }

    const uint32_t saved_memory = base + 0x4F88u +
        (uint32_t)table->save_slot * 36u + 4u;
    const uint32_t active_memory = base + 0x5384u;
    for (uint8_t i = 0u; i < (has_switch2 ? 2u : 1u); ++i) {
        const uint8_t id = i == 0u ? switch1 : switch2;
        const bool set = i == 0u ? value1 : value2;
        if (id < 0x80u) {
            movebox_set_memory_switch(context, read8, write8,
                                      saved_memory, id, set);
            if (active_slot == table->save_slot)
                movebox_set_memory_switch(context, read8, write8,
                                          active_memory, id, set);
        } else if (id < 0xC0u) {
            movebox_set_dan_switch(context, read8, write8,
                                   base + 0x53A8u, id, set);
        } else if (zone_address != 0u) {
            movebox_set_room_switch(context, read8, write8,
                                    zone_address, id, set);
        }
    }
    return true;
}

static uint64_t g_progress_snapshot_sequence;
static uint32_t g_progress_source_epoch;

void bluewake_coop_progress_set_source_epoch(uint64_t epoch) {
    // Server generations are 64-bit, but the high half of the progress
    // sequence reserves 32 bits for the epoch and the low half for samples.
    // Saturation fails closed only after billions of reconnects in one server
    // lifetime; it avoids wrapping an epoch back behind an older receipt.
    g_progress_source_epoch = epoch > UINT32_MAX
        ? UINT32_MAX : (uint32_t)epoch;
}

void bluewake_coop_progress_collect(BlueWakeCoopProgress* out,
                                    void* context,
                                    BlueWakeCoopProgressRead8 read8) {
    // Collection runs on the owning game thread. The process-local sample
    // counter is combined with the relay generation so a restarted game
    // process cannot send receipt sequence numbers older than pending work.
    if (out == NULL || read8 == NULL)
        return;
    if (g_progress_snapshot_sequence != UINT32_MAX)
        ++g_progress_snapshot_sequence;
    const uint64_t snapshot_sequence = g_progress_source_epoch == 0u
        ? g_progress_snapshot_sequence
        : ((uint64_t)g_progress_source_epoch << 32u) |
              g_progress_snapshot_sequence;
    for (uint32_t slot = 0; slot < 4u; ++slot)
        out->inventory_key_sequence[slot] = snapshot_sequence;
    out->ready = 1u;
    uint32_t index = 0u;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES; ++i)
        out->item_ownership_flags[i] = read8(
            context, GZLE01_PROGRESS_BASE + 0x4C59u + i);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES; ++i)
        out->collectible_flags[i] = read8(
            context, GZLE01_PROGRESS_BASE + 0x4CBCu + i) &
            kCollectFlagMasks[i];
    out->tact_flags = read8(context, GZLE01_PROGRESS_BASE + 0x4CC5u);
    out->triforce_flags = read8(context, GZLE01_PROGRESS_BASE + 0x4CC6u);
    out->symbol_flags = read8(context, GZLE01_PROGRESS_BASE + 0x4CC7u);
    for (uint32_t i = 0; i < sizeof(kLinearOrRanges) / sizeof(kLinearOrRanges[0]); ++i)
        index = collect_range(out, index, context, read8,
                              kLinearOrRanges[i].offset,
                              kLinearOrRanges[i].length);
    for (uint8_t stage = 0; stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
        const uint32_t base = 0x4F88u + (uint32_t)stage * 36u;
        index = collect_stage_flags(out, index, context, read8,
                                    (uint16_t)base, stage);
        out->stage_keys[stage] = read8(context,
            GZLE01_PROGRESS_BASE + base + 32u);
        index = collect_range(out, index, context, read8,
                              (uint16_t)(base + 33u), 1u);
    }
    index = collect_event_flags(out, index, context, read8);
    (void)index;

    // The game mutates the active stage's working copy before saving it to the
    // static per-stage table. Fold it into the same canonical progress fields.
    const uint8_t active_stage = read8(context, GZLE01_PROGRESS_BASE + 0x53A4u);
    if (active_stage < 16u) {
        for (uint8_t field = 0; field < 32u; ++field) {
            const uint32_t target = stage_field_index(active_stage, field);
            uint8_t value = read8(context,
                GZLE01_PROGRESS_BASE + 0x5380u + field);
            if (field >= 4u && field < 20u)
                value = mask_unshared_switches(
                    active_stage, (uint8_t)(field - 4u), value);
            out->or_bytes[target] |= value;
        }
        const uint32_t target = stage_field_index(active_stage, 33u);
        out->or_bytes[target] |= read8(context,
            GZLE01_PROGRESS_BASE + 0x5380u + 33u);
        out->stage_keys[active_stage] = read8(context,
            GZLE01_PROGRESS_BASE + 0x5380u + 32u);
    }
    out->maximum_health = (uint16_t)(
        (uint16_t)read8(context, GZLE01_PROGRESS_BASE + 0x4C08u) << 8 |
        read8(context, GZLE01_PROGRESS_BASE + 0x4C09u));
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES; ++i)
        out->capacities[i] = read8(context,
            GZLE01_PROGRESS_BASE + kCapacityOffsets[i]);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS; ++i)
        out->item_slots[i] = read8(context, GZLE01_PROGRESS_BASE + 0x4C44u + i);
    for (uint8_t bag = 0; bag < BLUEWAKE_COOP_PROGRESS_BAGS; ++bag) {
        const uint32_t index = (uint32_t)bag *
            BLUEWAKE_COOP_PROGRESS_BAG_SLOTS;
        const uint32_t item_offset = 0x4C7Eu +
            (uint32_t)bag * BLUEWAKE_COOP_PROGRESS_BAG_SLOTS;
        const uint32_t count_offset = 0x4CA4u +
            (uint32_t)bag * BLUEWAKE_COOP_PROGRESS_BAG_SLOTS;
        for (uint8_t slot = 0; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot) {
            out->bag_items[index + slot] = read8(context,
                GZLE01_PROGRESS_BASE + item_offset + slot);
            out->bag_counts[index + slot] = read8(context,
                GZLE01_PROGRESS_BASE + count_offset + slot);
        }
    }
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES; ++i)
        out->bag_ever_owned[i] = read8(context,
            GZLE01_PROGRESS_BASE + 0x4C98u + i);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_RESOURCES; ++i)
        out->resources[i] = read8(context,
            GZLE01_PROGRESS_BASE + kResourceOffsets[i]);
    out->rupees = (uint16_t)(
        (uint16_t)read8(context, GZLE01_PROGRESS_BASE + 0x4C0Cu) << 8 |
        read8(context, GZLE01_PROGRESS_BASE + 0x4C0Du));
}

static uint64_t progress_hash_bytes(uint64_t hash, const uint8_t* bytes,
                                   size_t size) {
    for (size_t i = 0u; i < size; ++i) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static uint64_t progress_hash_u16(uint64_t hash, uint16_t value) {
    const uint8_t bytes[2] = {(uint8_t)value, (uint8_t)(value >> 8u)};
    return progress_hash_bytes(hash, bytes, sizeof(bytes));
}

static uint64_t progress_hash_u32(uint64_t hash, uint32_t value) {
    const uint8_t bytes[4] = {
        (uint8_t)value, (uint8_t)(value >> 8u),
        (uint8_t)(value >> 16u), (uint8_t)(value >> 24u),
    };
    return progress_hash_bytes(hash, bytes, sizeof(bytes));
}

uint64_t bluewake_coop_progress_content_hash(
    const BlueWakeCoopProgress* progress) {
    if (progress == NULL || progress->ready != 1u)
        return 0u;

    // Do not hash the struct wholesale: its source sequences, dirty masks,
    // and padding differ by client even when gameplay values agree.
    uint64_t hash = UINT64_C(14695981039346656037);
#define HASH_PROGRESS_BYTES(field) \
    hash = progress_hash_bytes(hash, progress->field, sizeof(progress->field))
    HASH_PROGRESS_BYTES(or_bytes);
    HASH_PROGRESS_BYTES(item_ownership_flags);
    HASH_PROGRESS_BYTES(collectible_flags);
    hash = progress_hash_bytes(hash, &progress->tact_flags, 1u);
    hash = progress_hash_bytes(hash, &progress->triforce_flags, 1u);
    hash = progress_hash_bytes(hash, &progress->symbol_flags, 1u);
    HASH_PROGRESS_BYTES(letter_registers);
    HASH_PROGRESS_BYTES(shared_event_registers);
    HASH_PROGRESS_BYTES(item_slots);
    hash = progress_hash_u16(hash, progress->maximum_health);
    HASH_PROGRESS_BYTES(capacities);
    HASH_PROGRESS_BYTES(stage_keys);
    hash = progress_hash_u16(hash, progress->rupees);
    HASH_PROGRESS_BYTES(bag_items);
    HASH_PROGRESS_BYTES(bag_counts);
    HASH_PROGRESS_BYTES(bag_ever_owned);
    HASH_PROGRESS_BYTES(resources);
    HASH_PROGRESS_BYTES(switch_stage_name);
    hash = progress_hash_bytes(hash, &progress->switch_save_slot, 1u);
    for (size_t i = 0u; i < 2u; ++i)
        hash = progress_hash_u32(hash, progress->dan_switches[i]);
    for (size_t room = 0u; room < 64u; ++room)
        for (size_t word = 0u; word < 3u; ++word)
            hash = progress_hash_u16(
                hash, progress->zone_switches[room][word]);
#undef HASH_PROGRESS_BYTES
    return hash;
}

bool bluewake_coop_progress_content_equal(
    const BlueWakeCoopProgress* left,
    const BlueWakeCoopProgress* right) {
    if (left == NULL || right == NULL || left->ready != 1u ||
        right->ready != 1u)
        return false;
    return bluewake_coop_progress_content_hash(left) ==
           bluewake_coop_progress_content_hash(right);
}

void bluewake_coop_progress_reducer_init(
    BlueWakeCoopProgressReducer* reducer) {
    if (reducer != NULL)
        memset(reducer, 0, sizeof(*reducer));
}

void bluewake_coop_progress_reducer_add_beedle_points(
    BlueWakeCoopProgressReducer* reducer, uint8_t positive_delta) {
    if (reducer == NULL || positive_delta == 0u) return;
    const uint16_t total = (uint16_t)
        reducer->canonical.or_bytes[BEEDLE_POINTS_WIRE_INDEX] +
        positive_delta;
    reducer->canonical.or_bytes[BEEDLE_POINTS_WIRE_INDEX] =
        total > UINT8_MAX ? UINT8_MAX : (uint8_t)total;
}

bool bluewake_coop_progress_reducer_apply_beedle_trade(
    BlueWakeCoopProgressReducer* reducer, uint8_t player_slot,
    bool sale, uint8_t item_id, uint8_t quantity, uint16_t price,
    uint16_t pre_transaction_rupees) {
    if (reducer == NULL || player_slot >= 4u || item_id == 0u ||
        quantity == 0u || price == 0u || price > 5000u ||
        pre_transaction_rupees > 5000u ||
        reducer->canonical.ready != 1u)
        return false;
    BlueWakeCoopProgress* canonical = &reducer->canonical;
    int wallet_capacity = canonical->capacities[0] == 0u ? 200 :
        canonical->capacities[0] == 1u ? 1000 : 5000;
    if (canonical->rupees > wallet_capacity)
        return false;
    if (sale) {
        const uint8_t bag = (item_id == 0x1Fu ||
            (item_id >= 0x45u && item_id <= 0x4Bu)) ? 0u : UINT8_MAX;
        if (bag == UINT8_MAX)
            return false;
        const int slot = bag_find_item(canonical, bag, item_id);
        if (slot < 0)
            return false;
        const uint32_t index = (uint32_t)bag *
            BLUEWAKE_COOP_PROGRESS_BAG_SLOTS + (uint32_t)slot;
        if (canonical->bag_counts[index] < quantity ||
            (uint32_t)canonical->rupees + price > (uint32_t)wallet_capacity)
            return false;
        bag_apply_delta(canonical, bag, item_id, -(int)quantity);
        canonical->rupees = (uint16_t)(canonical->rupees + price);
        // The sale was already performed locally. Treat the remaining local
        // inventory as the slot baseline and prevent its stale snapshot from
        // subtracting the shared inventory a second time.
        for (uint32_t i = 0u; i < BLUEWAKE_COOP_PROGRESS_BAG_ITEMS; ++i) {
            if (reducer->last_bag_items[player_slot][i] != item_id)
                continue;
            const uint8_t removed = quantity <
                reducer->last_bag_counts[player_slot][i]
                    ? quantity : reducer->last_bag_counts[player_slot][i];
            reducer->last_bag_counts[player_slot][i] = (uint8_t)(
                reducer->last_bag_counts[player_slot][i] - removed);
            uint8_t* excluded =
                &reducer->bag_excluded_baseline[player_slot][i];
            *excluded = removed < *excluded
                ? (uint8_t)(*excluded - removed) : 0u;
        }
    } else {
        if ((uint32_t)price > canonical->rupees)
            return false;
        // Retail Beedle purchases are not the spoil-bag sale goods above.
        // The game's normal item-get path grants the selected purchase and
        // the next per-player progress sample merges that inventory delta.
        // This relay operation owns the shared rupee debit only; attempting
        // to insert every purchased item into the spoil bag both rejects
        // valid shop items and bypasses retail inventory/unique-item rules.
        canonical->rupees = (uint16_t)(canonical->rupees - price);
    }
    reducer->last_rupees[player_slot] = (uint16_t)(sale
        ? (uint32_t)pre_transaction_rupees + price
        : pre_transaction_rupees - price);
    reducer->rupees_seen_mask |= (uint8_t)(1u << player_slot);
    canonical->rupees_dirty = 1u;
    return true;
}

void bluewake_coop_progress_suppress_reserved_beedle_sale(
    const BlueWakeCoopProgressReducer* reducer, uint8_t player_slot,
    uint8_t item_id, BlueWakeCoopProgress* sample) {
    if (reducer == NULL || sample == NULL || player_slot >= 4u ||
        item_id == 0xFFu)
        return;

    for (uint32_t index = 0u;
         index < BLUEWAKE_COOP_PROGRESS_BAG_ITEMS; ++index) {
        const uint32_t bit = (uint32_t)1u << index;
        if ((reducer->bag_seen_mask[player_slot] & bit) == 0u)
            continue;
        if (reducer->last_bag_items[player_slot][index] != item_id &&
            sample->bag_items[index] != item_id)
            continue;

        // The sale transaction owns this slot's before/after transition. Keep
        // the last accepted value in the reducer input so the generic delta
        // path cannot subtract the same sold goods before trade commit.
        sample->bag_items[index] =
            reducer->last_bag_items[player_slot][index];
        sample->bag_counts[index] =
            reducer->last_bag_counts[player_slot][index];
        sample->bag_dirty_mask &= ~bit;
    }
}

static void clear_stage_switch_sample(BlueWakeCoopProgress* progress) {
    memset(progress->switch_stage_name, 0, sizeof(progress->switch_stage_name));
    progress->switch_save_slot = 0u;
    progress->switch_sample_ready = 0u;
    memset(progress->dan_switches, 0, sizeof(progress->dan_switches));
    memset(progress->zone_switches, 0, sizeof(progress->zone_switches));
}

static void merge_stage_switch_sample(BlueWakeCoopProgressReducer* reducer,
                                      const BlueWakeCoopProgress* incoming) {
    if (incoming->switch_sample_ready != 1u)
        return;
    const BlueWakeCoopStageSwitchTable* table = find_switch_stage(
        incoming->switch_stage_name, incoming->switch_save_slot);
    if (table == NULL)
        return;
    uint16_t index = 0u;
    while (index < reducer->switch_stage_count &&
           memcmp(reducer->switch_stages[index].stage_name,
                  incoming->switch_stage_name,
                  BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        ++index;
    if (index == reducer->switch_stage_count) {
        if (reducer->switch_stage_count >= BLUEWAKE_COOP_SWITCH_STAGE_CACHE)
            return;
        BlueWakeCoopStageSwitchState* state =
            &reducer->switch_stages[reducer->switch_stage_count++];
        memset(state, 0, sizeof(*state));
        memcpy(state->stage_name, incoming->switch_stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        state->save_slot = incoming->switch_save_slot;
    }
    BlueWakeCoopStageSwitchState* state = &reducer->switch_stages[index];
    if (state->save_slot != incoming->switch_save_slot)
        return;
    for (uint32_t word = 0; word < 2u; ++word)
        state->dan_switches[word] |= incoming->dan_switches[word] &
                                     table->dan_words[word];
    for (uint32_t room = 0; room < 64u; ++room)
        for (uint32_t word = 0; word < 3u; ++word)
            state->zone_switches[room][word] |=
                incoming->zone_switches[room][word] &
                table->zone_words[room][word];
}

void bluewake_coop_progress_reducer_select_stage_switches(
    const BlueWakeCoopProgressReducer* reducer,
    const uint8_t stage_name[8], BlueWakeCoopProgress* progress_out) {
    if (progress_out == NULL)
        return;
    clear_stage_switch_sample(progress_out);
    if (reducer == NULL || stage_name == NULL)
        return;
    for (uint16_t i = 0; i < reducer->switch_stage_count; ++i) {
        const BlueWakeCoopStageSwitchState* state = &reducer->switch_stages[i];
        if (memcmp(state->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        memcpy(progress_out->switch_stage_name, state->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        progress_out->switch_save_slot = state->save_slot;
        progress_out->switch_sample_ready = 1u;
        memcpy(progress_out->dan_switches, state->dan_switches,
               sizeof(progress_out->dan_switches));
        memcpy(progress_out->zone_switches, state->zone_switches,
               sizeof(progress_out->zone_switches));
        return;
    }
}

bool bluewake_coop_progress_reducer_project_latching_switch(
    BlueWakeCoopProgressReducer* reducer, const uint8_t stage_name[8],
    uint8_t switch_id, uint8_t room) {
    if (reducer == NULL || stage_name == NULL ||
        !bluewake_coop_progress_switch_is_latching(
            stage_name, switch_id, room))
        return false;
    const BlueWakeCoopStageSwitchTable* table =
        find_switch_stage_by_name(stage_name);
    if (table == NULL)
        return false;

    BlueWakeCoopProgress projected = {0};
    bluewake_coop_progress_reducer_select_stage_switches(
        reducer, stage_name, &projected);
    if (projected.switch_sample_ready != 1u) {
        memcpy(projected.switch_stage_name, stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        projected.switch_save_slot = table->save_slot;
        projected.switch_sample_ready = 1u;
    }
    if (projected.switch_save_slot != table->save_slot ||
        !bluewake_coop_progress_project_authoritative_switch(
            &projected, switch_id, room))
        return false;

    if (switch_id < 0x80u) {
        // Memory switches live in the shared save-slot event bytes rather
        // than the stage-local dungeon/room switch cache.
        const uint8_t field = (uint8_t)(4u + (switch_id >> 3u));
        const uint32_t index = stage_field_index(table->save_slot, field);
        if (index >= BLUEWAKE_COOP_PROGRESS_OR_BYTES)
            return false;
        reducer->canonical.or_bytes[index] |= projected.or_bytes[index];
    }
    merge_stage_switch_sample(reducer, &projected);
    if (switch_id < 0x80u) {
        const uint8_t field = (uint8_t)(4u + (switch_id >> 3u));
        const uint32_t index = stage_field_index(table->save_slot, field);
        const uint8_t mask = (uint8_t)(1u << (7u - (switch_id & 7u)));
        return index < BLUEWAKE_COOP_PROGRESS_OR_BYTES &&
            (reducer->canonical.or_bytes[index] & mask) != 0u;
    }
    BlueWakeCoopProgress canonical_stage = {0};
    bluewake_coop_progress_reducer_select_stage_switches(
        reducer, stage_name, &canonical_stage);
    return bluewake_coop_progress_switch_is_set(
        &canonical_stage, switch_id, room);
}

void bluewake_coop_progress_reducer_reset_player(
    BlueWakeCoopProgressReducer* reducer, uint8_t player_slot) {
    if (reducer == NULL || player_slot >= 4u)
        return;
    // Reset connection-local baselines, but keep the accepted sequence
    // watermark. Sequences include the relay-assigned source epoch, so a
    // delayed frame from the prior connection must remain stale after reset.
    reducer->item_slots_seen_mask &= (uint8_t)~(1u << player_slot);
    reducer->stage_keys_seen[player_slot] = 0u;
    memset(reducer->pending_door_key_refunds[player_slot], 0,
           sizeof(reducer->pending_door_key_refunds[player_slot]));
    reducer->rupees_seen_mask &= (uint8_t)~(1u << player_slot);
    reducer->bag_seen_mask[player_slot] = 0u;
    memset(reducer->bag_excluded_baseline[player_slot], 0,
           sizeof(reducer->bag_excluded_baseline[player_slot]));
    memset(reducer->last_reserve_flags[player_slot], 0,
           sizeof(reducer->last_reserve_flags[player_slot]));
    reducer->reserve_flags_seen_mask &= (uint8_t)~(1u << player_slot);
    reducer->resources_seen_mask[player_slot] = 0u;
    reducer->bomb_sequence_seen_mask &= (uint8_t)~(1u << player_slot);
    reducer->last_bomb_sequence[player_slot] = 0u;
    reducer->last_bomb_count[player_slot] = 0u;
    reducer->bottle_seen_mask[player_slot] = 0u;
}

void bluewake_coop_progress_reducer_refund_door_key_spend(
    BlueWakeCoopProgressReducer* reducer, uint8_t player_slot,
    uint8_t stage, uint8_t spend_count) {
    if (reducer == NULL || player_slot >= 4u ||
        stage >= BLUEWAKE_COOP_PROGRESS_STAGES || spend_count == 0u)
        return;
    uint16_t total = (uint16_t)reducer->pending_door_key_refunds[player_slot][stage] +
                     spend_count;
    reducer->pending_door_key_refunds[player_slot][stage] =
        total > UINT8_MAX ? UINT8_MAX : (uint8_t)total;
}

static bool item_slot_has_verified_upgrade(uint32_t slot, uint8_t current,
                                           uint8_t next) {
    // Only these inventory slots contain item-ID upgrades covered by the
    // pickup table: the Picto Box (0x23 -> 0x26) and Bow (0x27 -> 0x35 ->
    // 0x36). Other slots can hold unrelated tools or be rearranged, so a
    // numeric item-ID comparison is not evidence of an upgrade.
    if (slot == 8u)
        return current == 0x23u && next == 0x26u;
    if (slot == 12u)
        return (current == 0x27u && next == 0x35u) ||
               (current == 0x35u && next == 0x36u) ||
               (current == 0x27u && next == 0x36u);
    return false;
}

void bluewake_coop_progress_reducer_merge(
    BlueWakeCoopProgressReducer* reducer, uint8_t player_slot,
    const BlueWakeCoopProgress* incoming) {
    if (reducer == NULL || incoming == NULL || player_slot >= 4u)
        return;
    BlueWakeCoopProgress* canonical = &reducer->canonical;
    if (incoming->ready != 1u)
        return;
    const uint64_t sequence = incoming->inventory_key_sequence[player_slot];
    const uint8_t sequence_bit = (uint8_t)(1u << player_slot);
    const bool first_player_snapshot =
        (reducer->player_initialized_mask & sequence_bit) == 0u;
    const bool sequence_seen =
        (reducer->inventory_key_sequence_seen_mask & sequence_bit) != 0u;
    bool mutable_snapshot_current = true;
    if (sequence_seen &&
        (sequence == 0u ||
         sequence <= reducer->last_inventory_key_sequence[player_slot])) {
        // Sequence zero is accepted only as a legacy baseline. Once this
        // connection has supplied a sequenced snapshot, zero is stale too.
        mutable_snapshot_current = false;
    } else if (sequence != 0u) {
        reducer->last_inventory_key_sequence[player_slot] = sequence;
        reducer->inventory_key_sequence_seen_mask |= sequence_bit;
    }
    // Latching switch samples are part of the player's frame state too. Do
    // not let an out-of-order frame reassert a switch after a newer sample
    // has already been accepted for this connection.
    if (mutable_snapshot_current)
        merge_stage_switch_sample(reducer, incoming);
    if (canonical->ready != 1u) {
        const uint8_t shared_beedle_points =
            canonical->or_bytes[BEEDLE_POINTS_WIRE_INDEX];
        *canonical = *incoming;
        for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_OR_BYTES; ++i)
            canonical->or_bytes[i] &= progress_or_wire_mask(i);
        canonical->or_bytes[BEEDLE_POINTS_WIRE_INDEX] =
            shared_beedle_points;
        for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i)
            canonical->letter_registers[i] &= LETTER_REGISTER_MASK;
        for (uint32_t i = 0;
             i < BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS; ++i)
            canonical->shared_event_registers[i] &=
                kSharedEventRegisterPolicies[i].mask;
        for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES; ++i)
            canonical->collectible_flags[i] &= kCollectFlagMasks[i];
        clear_stage_switch_sample(canonical);
        canonical->item_slot_dirty_mask = 0u;
        canonical->stage_key_dirty_mask = 0u;
        canonical->bag_dirty_mask = 0u;
        canonical->resource_dirty_mask = 0u;
        memcpy(reducer->last_stage_keys[player_slot], incoming->stage_keys,
               BLUEWAKE_COOP_PROGRESS_STAGES);
        reducer->stage_keys_seen[player_slot] = UINT16_MAX;
        reducer->last_rupees[player_slot] = incoming->rupees;
        reducer->rupees_seen_mask |= (uint8_t)(1u << player_slot);
        memcpy(reducer->last_bag_items[player_slot], incoming->bag_items,
               BLUEWAKE_COOP_PROGRESS_BAG_ITEMS);
        memcpy(reducer->last_bag_counts[player_slot], incoming->bag_counts,
               BLUEWAKE_COOP_PROGRESS_BAG_ITEMS);
        reducer->bag_seen_mask[player_slot] = 0x00FFFFFFu;
        memset(reducer->bag_excluded_baseline[player_slot], 0,
               sizeof(reducer->bag_excluded_baseline[player_slot]));
        memcpy(reducer->last_reserve_flags[player_slot],
               incoming->bag_ever_owned,
               BLUEWAKE_COOP_PROGRESS_RESERVE_FLAG_BYTES);
        reducer->reserve_flags_seen_mask |= sequence_bit;
        memcpy(reducer->last_resources[player_slot], incoming->resources,
               BLUEWAKE_COOP_PROGRESS_RESOURCES);
        reducer->resources_seen_mask[player_slot] = 0x07u;
        reducer->last_bomb_sequence[player_slot] = sequence;
        reducer->last_bomb_count[player_slot] = incoming->resources[1];
        reducer->bomb_sequence_seen_mask |= sequence_bit;
        for (uint32_t i = 0; i < 4u; ++i)
            reducer->last_bottle_items[player_slot][i] =
                incoming->item_slots[14u + i];
        reducer->bottle_seen_mask[player_slot] = 0x0Fu;
        reducer->item_slots_seen_mask |= sequence_bit;
        reducer->player_initialized_mask |= sequence_bit;
        if (sequence != 0u) {
            reducer->last_inventory_key_sequence[player_slot] = sequence;
            reducer->inventory_key_sequence_seen_mask |=
                (uint8_t)(1u << player_slot);
        }
        return;
    }
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_OR_BYTES; ++i)
        canonical->or_bytes[i] |= incoming->or_bytes[i] &
                                  progress_or_wire_mask(i);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES; ++i)
        canonical->item_ownership_flags[i] |= incoming->item_ownership_flags[i];
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES; ++i)
        canonical->collectible_flags[i] |= incoming->collectible_flags[i] &
                                           kCollectFlagMasks[i];
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        const uint8_t incoming_state = incoming->letter_registers[i] &
                                      LETTER_REGISTER_MASK;
        if (incoming_state > canonical->letter_registers[i])
            canonical->letter_registers[i] = incoming_state;
    }
    for (uint32_t i = 0;
         i < BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS; ++i) {
        const SharedEventRegisterPolicy* policy =
            &kSharedEventRegisterPolicies[i];
        const uint8_t incoming_value =
            incoming->shared_event_registers[i] & policy->mask;
        const uint8_t current_value =
            canonical->shared_event_registers[i] & policy->mask;
        if (policy->merge == EVENT_REGISTER_OR)
            canonical->shared_event_registers[i] =
                (uint8_t)(current_value | incoming_value);
        else if (incoming_value > current_value)
            canonical->shared_event_registers[i] = incoming_value;
    }
    canonical->tact_flags |= incoming->tact_flags;
    canonical->triforce_flags |= incoming->triforce_flags;
    canonical->symbol_flags |= incoming->symbol_flags;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES; ++i)
        if (incoming->capacities[i] > canonical->capacities[i])
            canonical->capacities[i] = incoming->capacities[i];
    for (uint32_t stage = 0; stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
        if (!mutable_snapshot_current)
            continue;
        const uint16_t bit = (uint16_t)(1u << stage);
        if ((reducer->stage_keys_seen[player_slot] & bit) == 0u) {
            // A joining client establishes its local baseline; it does not
            // retroactively add keys that were already acquired by peers.
            reducer->last_stage_keys[player_slot][stage] =
                incoming->stage_keys[stage];
            reducer->stage_keys_seen[player_slot] |= bit;
            // If this first observed value already includes a duplicate-door
            // spend, the baseline intentionally suppresses its key delta. Do
            // not leave that refund queued to cancel a later real key spend.
            if ((incoming->stage_key_dirty_mask & bit) != 0u)
                reducer->pending_door_key_refunds[player_slot][stage] = 0u;
        } else if ((incoming->stage_key_dirty_mask & bit) != 0u) {
            const int delta = (int)incoming->stage_keys[stage] -
                (int)reducer->last_stage_keys[player_slot][stage];
            reducer->last_stage_keys[player_slot][stage] =
                incoming->stage_keys[stage];
            int adjusted_delta = delta;
            if (adjusted_delta < 0) {
                uint8_t* pending =
                    &reducer->pending_door_key_refunds[player_slot][stage];
                const uint8_t refund = (uint8_t)(
                    (-adjusted_delta) < (int)*pending
                        ? -adjusted_delta : (int)*pending);
                adjusted_delta += refund;
                *pending -= refund;
            }
            int total = (int)canonical->stage_keys[stage] + adjusted_delta;
            if (total < 0)
                total = 0;
            if (total > UINT8_MAX)
                total = UINT8_MAX;
            canonical->stage_keys[stage] = (uint8_t)total;
        } else {
            // Reconcile a client's baseline after canonical state was applied
            // locally, without interpreting that remote write as a pickup or
            // key spend on the next packet.
            reducer->last_stage_keys[player_slot][stage] =
                incoming->stage_keys[stage];
        }
    }
    const uint8_t rupees_bit = (uint8_t)(1u << player_slot);
    if (mutable_snapshot_current) {
        if ((reducer->rupees_seen_mask & rupees_bit) == 0u) {
            reducer->last_rupees[player_slot] = incoming->rupees;
            reducer->rupees_seen_mask |= rupees_bit;
        } else if (incoming->rupees_dirty != 0u) {
            const int delta = (int)incoming->rupees -
                              (int)reducer->last_rupees[player_slot];
            reducer->last_rupees[player_slot] = incoming->rupees;
            int total = (int)canonical->rupees + delta;
            const uint8_t wallet = canonical->capacities[0] > 2u
                ? 2u : canonical->capacities[0];
            const int wallet_limit = wallet == 0u ? 200 :
                                     wallet == 1u ? 1000 : 5000;
            if (total < 0)
                total = 0;
            if (total > wallet_limit) {
                // A positive delta beyond the shared wallet cap was never
                // admitted to the canonical balance. Exclude that clipped
                // portion from this player's baseline, or a later spend of
                // those local-only rupees would debit shared funds that were
                // never credited.
                const int clipped = total - wallet_limit;
                if (delta > 0) {
                    int adjusted_baseline =
                        (int)incoming->rupees - clipped;
                    if (adjusted_baseline < 0)
                        adjusted_baseline = 0;
                    reducer->last_rupees[player_slot] =
                        (uint16_t)adjusted_baseline;
                }
                total = wallet_limit;
            }
            canonical->rupees = (uint16_t)total;
        } else {
            reducer->last_rupees[player_slot] = incoming->rupees;
        }
    }
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_RESOURCES; ++i) {
        if (!mutable_snapshot_current)
            continue;
        const uint8_t bit = (uint8_t)(1u << i);
        if (i == 1u) {
            if ((reducer->bomb_sequence_seen_mask & sequence_bit) == 0u) {
                reducer->last_bomb_sequence[player_slot] = sequence;
                reducer->last_bomb_count[player_slot] = incoming->resources[i];
                reducer->bomb_sequence_seen_mask |= sequence_bit;
                reducer->last_resources[player_slot][i] = incoming->resources[i];
                reducer->resources_seen_mask[player_slot] |= bit;
                continue;
            }
            if (sequence != 0u && sequence <=
                    reducer->last_bomb_sequence[player_slot])
                continue;
            if ((reducer->resources_seen_mask[player_slot] & bit) == 0u) {
                reducer->last_resources[player_slot][i] = incoming->resources[i];
                reducer->resources_seen_mask[player_slot] |= bit;
            } else if ((incoming->resource_dirty_mask & bit) != 0u) {
                const int delta = (int)incoming->resources[i] -
                    (int)reducer->last_bomb_count[player_slot];
                int total = (int)canonical->resources[i] + delta;
                const uint8_t capacity = canonical->capacities[
                    kResourceCapacityIndices[i]];
                if (total < 0) total = 0;
                if (total > capacity) total = capacity;
                canonical->resources[i] = (uint8_t)total;
            }
            reducer->last_bomb_sequence[player_slot] = sequence;
            reducer->last_bomb_count[player_slot] = incoming->resources[i];
            reducer->last_resources[player_slot][i] = incoming->resources[i];
            reducer->resources_seen_mask[player_slot] |= bit;
            continue;
        }
        if ((reducer->resources_seen_mask[player_slot] & bit) == 0u) {
            reducer->last_resources[player_slot][i] = incoming->resources[i];
            reducer->resources_seen_mask[player_slot] |= bit;
            continue;
        }
        if ((incoming->resource_dirty_mask & bit) != 0u) {
            const int delta = (int)incoming->resources[i] -
                (int)reducer->last_resources[player_slot][i];
            int total = (int)canonical->resources[i] + delta;
            const uint8_t capacity = canonical->capacities[
                kResourceCapacityIndices[i]];
            if (total < 0)
                total = 0;
            if (total > capacity)
                total = capacity;
            canonical->resources[i] = (uint8_t)total;
        }
        reducer->last_resources[player_slot][i] = incoming->resources[i];
    }
    if (mutable_snapshot_current) {
        const bool reserve_flags_seen =
            (reducer->reserve_flags_seen_mask & sequence_bit) != 0u;
        if (!reserve_flags_seen) {
            // A joining/reconnecting player's reserve flags establish that
            // player's baseline; an old local save must not restore a shared
            // reserve item already cleared by another player.
            memcpy(reducer->last_reserve_flags[player_slot],
                   incoming->bag_ever_owned,
                   BLUEWAKE_COOP_PROGRESS_RESERVE_FLAG_BYTES);
            reducer->reserve_flags_seen_mask |= sequence_bit;
        } else {
            // mReserveFlags is clearable (retail exposes offReserve), unlike
            // the monotonic beast/bait ownership bytes that follow it. Merge
            // only bits this player changed since its prior accepted sample.
            for (uint32_t i = 0u;
                 i < BLUEWAKE_COOP_PROGRESS_RESERVE_FLAG_BYTES; ++i) {
                const uint8_t previous =
                    reducer->last_reserve_flags[player_slot][i];
                const uint8_t current = incoming->bag_ever_owned[i];
                const uint8_t changed = (uint8_t)(previous ^ current);
                canonical->bag_ever_owned[i] = (uint8_t)(
                    (canonical->bag_ever_owned[i] & (uint8_t)~changed) |
                    (current & changed));
                reducer->last_reserve_flags[player_slot][i] = current;
            }
        }
    }
    for (uint32_t i = BLUEWAKE_COOP_PROGRESS_RESERVE_FLAG_BYTES;
         i < BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES; ++i)
        canonical->bag_ever_owned[i] |= incoming->bag_ever_owned[i];
    // Apply slot removals/replacements before additions. A full canonical bag
    // may have a later slot freeing capacity for a new item in an earlier
    // slot; processing strictly by slot index would otherwise drop that item.
    for (uint32_t index = 0; index < BLUEWAKE_COOP_PROGRESS_BAG_ITEMS; ++index) {
        if (!mutable_snapshot_current)
            continue;
        const uint32_t bit = 1u << index;
        if ((reducer->bag_seen_mask[player_slot] & bit) == 0u ||
            (incoming->bag_dirty_mask & bit) == 0u)
            continue;
        const uint8_t previous_item = reducer->last_bag_items[player_slot][index];
        if (previous_item != incoming->bag_items[index]) {
            const uint8_t bag = (uint8_t)(index /
                BLUEWAKE_COOP_PROGRESS_BAG_SLOTS);
            const uint8_t excluded =
                reducer->bag_excluded_baseline[player_slot][index];
            const uint8_t contributed = reducer->last_bag_counts[player_slot][index] > excluded
                ? (uint8_t)(reducer->last_bag_counts[player_slot][index] - excluded)
                : 0u;
            bag_apply_delta(canonical, bag, previous_item,
                -(int)contributed);
            reducer->bag_excluded_baseline[player_slot][index] = 0u;
        }
    }
    for (uint32_t index = 0; index < BLUEWAKE_COOP_PROGRESS_BAG_ITEMS; ++index) {
        if (!mutable_snapshot_current)
            continue;
        const uint8_t bag = (uint8_t)(index /
            BLUEWAKE_COOP_PROGRESS_BAG_SLOTS);
        const uint32_t bit = 1u << index;
        const uint8_t previous_item = reducer->last_bag_items[player_slot][index];
        const uint8_t previous_count = reducer->last_bag_counts[player_slot][index];
        const uint8_t next_item = incoming->bag_items[index];
        const uint8_t next_count = incoming->bag_counts[index];
        const bool seen = (reducer->bag_seen_mask[player_slot] & bit) != 0u;
        const bool dirty = (incoming->bag_dirty_mask & bit) != 0u;

        if (!seen) {
            // A newly admitted client's current bag is a baseline. Add item
            // identities absent from the shared bag, but don't double-count
            // quantities for identities already held by the session.
            if (first_player_snapshot && next_item != 0xFFu) {
                const bool already_shared =
                    bag_find_item(canonical, bag, next_item) >= 0;
                if (already_shared) {
                    const int shared_slot =
                        bag_find_item(canonical, bag, next_item);
                    const uint32_t shared_index = (uint32_t)bag *
                        BLUEWAKE_COOP_PROGRESS_BAG_SLOTS +
                        (uint32_t)shared_slot;
                    const uint8_t shared_count =
                        canonical->bag_counts[shared_index];
                    if (next_count > shared_count) {
                        // A late joiner's larger starting stack contains
                        // units not represented by the canonical inventory.
                        // Merge the max (rather than adding the whole stale
                        // save baseline). Subsequent changes apply against
                        // the merged shared count.
                        canonical->bag_counts[shared_index] = next_count;
                        reducer->bag_excluded_baseline[player_slot][index] = 0u;
                    } else {
                        // This item is already represented in the canonical
                        // bag. It is shared inventory, so post-admission
                        // spends must decrement it immediately rather than
                        // being hidden by a duplicate-save baseline offset.
                        reducer->bag_excluded_baseline[player_slot][index] = 0u;
                    }
                } else {
                    const int empty = bag_find_empty(canonical, bag);
                    if (empty >= 0) {
                        const uint32_t target = (uint32_t)bag *
                            BLUEWAKE_COOP_PROGRESS_BAG_SLOTS +
                            (uint32_t)empty;
                        canonical->bag_items[target] = next_item;
                        canonical->bag_counts[target] = next_count;
                    } else {
                        // This baseline could not be represented in the full
                        // canonical bag, so later removal must not subtract it.
                        reducer->bag_excluded_baseline[player_slot][index] =
                            next_count;
                    }
                }
            }
            reducer->last_bag_items[player_slot][index] = next_item;
            reducer->last_bag_counts[player_slot][index] = next_count;
            reducer->bag_seen_mask[player_slot] |= bit;
            continue;
        }

        if (dirty) {
            if (previous_item != next_item) {
                bag_apply_delta(canonical, bag, next_item, (int)next_count);
            } else if (next_item != 0xFFu) {
                uint8_t* excluded =
                    &reducer->bag_excluded_baseline[player_slot][index];
                int delta = (int)next_count - (int)previous_count;
                if (delta < 0 && *excluded != 0u) {
                    const uint8_t spent = (uint8_t)(-delta);
                    const uint8_t suppressed = spent < *excluded
                        ? spent : *excluded;
                    *excluded = (uint8_t)(*excluded - suppressed);
                    delta += suppressed;
                }
                bag_apply_delta(canonical, bag, next_item, delta);
            }
        }
        uint8_t* excluded =
            &reducer->bag_excluded_baseline[player_slot][index];
        if (next_item != 0xFFu && *excluded != 0u) {
            // If the admission baseline could not fit in a full canonical
            // bag, retain it as pending shared inventory. Retry when any
            // later merge frees a slot, even if this player's slot is clean.
            const int shared_slot = bag_find_item(canonical, bag, next_item);
            if (shared_slot >= 0) {
                const uint32_t shared_index = (uint32_t)bag *
                    BLUEWAKE_COOP_PROGRESS_BAG_SLOTS +
                    (uint32_t)shared_slot;
                if (next_count > canonical->bag_counts[shared_index])
                    canonical->bag_counts[shared_index] = next_count;
                *excluded = 0u;
            } else if (next_count != 0u) {
                const int empty = bag_find_empty(canonical, bag);
                if (empty >= 0) {
                    const uint32_t target = (uint32_t)bag *
                        BLUEWAKE_COOP_PROGRESS_BAG_SLOTS +
                        (uint32_t)empty;
                    canonical->bag_items[target] = next_item;
                    canonical->bag_counts[target] = next_count;
                    *excluded = 0u;
                }
            }
        }
        reducer->last_bag_items[player_slot][index] = next_item;
        reducer->last_bag_counts[player_slot][index] = next_count;
    }
    const bool first_equipment_sample =
        (reducer->item_slots_seen_mask & sequence_bit) == 0u;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS; ++i) {
        if (!mutable_snapshot_current && i >= 14u && i <= 17u)
            continue;
        const uint8_t current = canonical->item_slots[i];
        const uint8_t next = incoming->item_slots[i];
        if (i >= 14u && i <= 17u) {
            const uint32_t bottle = i - 14u;
            const uint8_t bit = (uint8_t)(1u << bottle);
            const bool seen = (reducer->bottle_seen_mask[player_slot] & bit) != 0u;
            const bool dirty = ((incoming->item_slot_dirty_mask >> i) & 1u) != 0u;
            if (!seen) {
                // Preserve bottle contents from a joining player's starting
                // save when their local slot conflicts with the shared slot.
                // Bottle slots are distinct inventory entries: identical
                // contents in another slot do not make this bottle a duplicate.
                if (first_player_snapshot && next != 0xFFu) {
                    const bool already_shared = current == next;
                    if (!already_shared) {
                        if (current == 0xFFu) {
                            canonical->item_slots[i] = next;
                        } else {
                            for (uint32_t other = 14u; other < 18u; ++other) {
                                if (canonical->item_slots[other] == 0xFFu) {
                                    canonical->item_slots[other] = next;
                                    break;
                                }
                            }
                        }
                    }
                }
                reducer->last_bottle_items[player_slot][bottle] = next;
                reducer->bottle_seen_mask[player_slot] |= bit;
            } else {
                const uint8_t previous =
                    reducer->last_bottle_items[player_slot][bottle];
                if (dirty && next != previous && next != current) {
                    if (current == previous || current == 0xFFu) {
                        // The canonical slot still matches this player's prior
                        // view, or is empty, so this update can safely replace
                        // it (including a clear).
                        canonical->item_slots[i] = next;
                    } else if (next != 0xFFu && current != 0xFFu) {
                        // Another player changed this slot after this player's
                        // baseline. Preserve both confirmed non-empty contents
                        // by relocating the incoming bottle instead of letting
                        // the later packet erase the earlier player's update.
                        // If all four slots are occupied, keep the canonical
                        // incumbent. The outgoing progress frame reconciles
                        // this player, and advancing its baseline below keeps
                        // the rejected value from replaying as a stale update.
                        for (uint32_t other = 14u; other < 18u; ++other) {
                            if (other != i &&
                                canonical->item_slots[other] == 0xFFu) {
                                canonical->item_slots[other] = next;
                                break;
                            }
                        }
                    }
                }
                reducer->last_bottle_items[player_slot][bottle] = next;
            }
        } else {
            if (first_equipment_sample) {
                // Each never-before-admitted player may contribute a
                // monotonic equipment upgrade on their first sample, even
                // after another player initialized the reducer. Keep the
                // per-player admission guard so a reconnect's stale save
                // cannot restore cleared gear. An empty canonical slot can
                // accept that player's item; a conflicting slot requires a
                // specifically verified Picto Box/Bow upgrade transition.
                if (first_player_snapshot && next != 0xFFu &&
                    (current == 0xFFu ||
                     item_slot_has_verified_upgrade(i, current, next)))
                    canonical->item_slots[i] = next;
            } else if (mutable_snapshot_current &&
                       ((incoming->item_slot_dirty_mask >> i) & 1u) != 0u &&
                       next != 0xFFu &&
                       (current == 0xFFu ||
                        item_slot_has_verified_upgrade(i, current, next))) {
                canonical->item_slots[i] = next;
            }
        }
    }
    reducer->item_slots_seen_mask |= sequence_bit;
    canonical->item_slot_dirty_mask = 0u;
    canonical->stage_key_dirty_mask = 0u;
    canonical->resource_dirty_mask = 0u;
    if (incoming->maximum_health > canonical->maximum_health)
        canonical->maximum_health = incoming->maximum_health;
    reducer->player_initialized_mask |= sequence_bit;
}

void bluewake_coop_progress_apply(const BlueWakeCoopProgress* canonical,
                                  void* context,
                                  BlueWakeCoopProgressRead8 read8,
                                  BlueWakeCoopProgressWrite8 write8) {
    if (canonical == NULL || canonical->ready != 1u ||
        read8 == NULL || write8 == NULL)
        return;
    // Retail's Power Bracelet award sets both mCollect[2].bit0 and
    // mSelectEquip[2]. Heavy push/pull checks the selected equipment slot,
    // not the collectible flag, so propagate the equip side effect only when
    // shared progress grants the Bracelet to a save that did not own it yet.
    const uint32_t bracelet_collect_address = GZLE01_PROGRESS_BASE + 0x4CBEu;
    const bool had_bracelets =
        (read8(context, bracelet_collect_address) & 0x01u) != 0u;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES; ++i) {
        const uint32_t address = GZLE01_PROGRESS_BASE + 0x4C59u + i;
        const uint8_t local = read8(context, address);
        const uint8_t merged = local | canonical->item_ownership_flags[i];
        if (merged != local)
            write8(context, address, merged);
    }
    if (!had_bracelets &&
        (canonical->collectible_flags[2] & 0x01u) != 0u) {
        // dSv_player_status_a_c::mSelectEquip[2] is at save offset 0x4C18.
        // Match the retail item_func_pwr_groove award on newly synchronized
        // clients without overriding a player's later local equipment choice.
        write8(context, GZLE01_PROGRESS_BASE + 0x4C18u, 0x28u);
    }
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES; ++i) {
        const uint32_t address = GZLE01_PROGRESS_BASE + 0x4CBCu + i;
        const uint8_t local = read8(context, address);
        const uint8_t merged = local |
            (canonical->collectible_flags[i] & kCollectFlagMasks[i]);
        if (merged != local)
            write8(context, address, merged);
    }
    const uint16_t collect_extra_offsets[3] = {0x4CC5u, 0x4CC6u, 0x4CC7u};
    const uint8_t collect_extra_values[3] = {
        canonical->tact_flags, canonical->triforce_flags,
        canonical->symbol_flags,
    };
    for (uint32_t i = 0; i < 3u; ++i) {
        const uint32_t address = GZLE01_PROGRESS_BASE + collect_extra_offsets[i];
        const uint8_t local = read8(context, address);
        const uint8_t merged = local | collect_extra_values[i];
        if (merged != local)
            write8(context, address, merged);
    }
    uint32_t index = 0u;
    for (uint32_t i = 0; i < sizeof(kLinearOrRanges) / sizeof(kLinearOrRanges[0]); ++i)
        index = apply_range(canonical, index, context, read8, write8,
                            kLinearOrRanges[i].offset,
                            kLinearOrRanges[i].length);
    for (uint8_t stage = 0; stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
        const uint32_t base = 0x4F88u + (uint32_t)stage * 36u;
        index = apply_range(canonical, index, context, read8, write8,
                            (uint16_t)base, 32u);
        index = apply_range(canonical, index, context, read8, write8,
                            (uint16_t)(base + 33u), 1u);
        const uint32_t key_address = GZLE01_PROGRESS_BASE + base + 32u;
        if (read8(context, key_address) != canonical->stage_keys[stage])
            write8(context, key_address, canonical->stage_keys[stage]);
    }
    index = apply_event_flags(canonical, index, context, read8, write8);
    apply_shared_event_registers(canonical, context, read8, write8);
    // The unnamed event-gap byte and remaining transient dSv_info_c::mTmp
    // slots remain in the protocol for compatibility, but are never applied.
    ++index;
    index = apply_range(canonical, index, context, read8, write8, 0x52CB, 6u);
    index += 8u;
    (void)index;

    const uint32_t beedle_points_address = GZLE01_PROGRESS_BASE +
        GZLE01_EVENT_REGISTER_BASE + BEEDLE_POINTS_EVENT_REGISTER;
    const uint8_t local_beedle_points = read8(context, beedle_points_address);
    const uint8_t shared_beedle_points =
        canonical->or_bytes[BEEDLE_POINTS_WIRE_INDEX];
    if (shared_beedle_points > local_beedle_points)
        write8(context, beedle_points_address, shared_beedle_points);

    const uint8_t active_stage = read8(context, GZLE01_PROGRESS_BASE + 0x53A4u);
    if (active_stage < 16u) {
        for (uint8_t field = 0; field < 32u; ++field) {
            const uint32_t source = stage_field_index(active_stage, field);
            const uint32_t address = GZLE01_PROGRESS_BASE + 0x5380u + field;
            const uint8_t local = read8(context, address);
            const uint8_t merged = local | canonical->or_bytes[source];
            if (merged != local)
                write8(context, address, merged);
        }
        const uint32_t source = stage_field_index(active_stage, 33u);
        const uint32_t address = GZLE01_PROGRESS_BASE + 0x5380u + 33u;
        const uint8_t local = read8(context, address);
        const uint8_t merged = local | canonical->or_bytes[source];
        if (merged != local)
            write8(context, address, merged);
        const uint32_t key_address =
            GZLE01_PROGRESS_BASE + 0x5380u + 32u;
        if (read8(context, key_address) != canonical->stage_keys[active_stage])
            write8(context, key_address, canonical->stage_keys[active_stage]);
    }

    const uint32_t health = GZLE01_PROGRESS_BASE + 0x4C08u;
    const uint16_t local_health = (uint16_t)(
        (uint16_t)read8(context, health) << 8 | read8(context, health + 1u));
    if (canonical->maximum_health > local_health) {
        const uint8_t high = (uint8_t)(canonical->maximum_health >> 8);
        const uint8_t low = (uint8_t)canonical->maximum_health;
        if (read8(context, health) != high)
            write8(context, health, high);
        if (read8(context, health + 1u) != low)
            write8(context, health + 1u, low);
    }
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES; ++i) {
        const uint32_t address = GZLE01_PROGRESS_BASE + kCapacityOffsets[i];
        if (canonical->capacities[i] > read8(context, address))
            write8(context, address, canonical->capacities[i]);
    }
    const uint32_t rupees = GZLE01_PROGRESS_BASE + 0x4C0Cu;
    const uint8_t rupees_high = (uint8_t)(canonical->rupees >> 8);
    const uint8_t rupees_low = (uint8_t)canonical->rupees;
    if (read8(context, rupees) != rupees_high)
        write8(context, rupees, rupees_high);
    if (read8(context, rupees + 1u) != rupees_low)
        write8(context, rupees + 1u, rupees_low);
    for (uint8_t bag = 0; bag < BLUEWAKE_COOP_PROGRESS_BAGS; ++bag) {
        const uint32_t index = (uint32_t)bag *
            BLUEWAKE_COOP_PROGRESS_BAG_SLOTS;
        const uint32_t item_offset = 0x4C7Eu +
            (uint32_t)bag * BLUEWAKE_COOP_PROGRESS_BAG_SLOTS;
        const uint32_t count_offset = 0x4CA4u +
            (uint32_t)bag * BLUEWAKE_COOP_PROGRESS_BAG_SLOTS;
        for (uint8_t slot = 0; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot) {
            const uint32_t item_address =
                GZLE01_PROGRESS_BASE + item_offset + slot;
            const uint8_t item = canonical->bag_items[index + slot];
            if (read8(context, item_address) != item)
                write8(context, item_address, item);
            const uint32_t count_address =
                GZLE01_PROGRESS_BASE + count_offset + slot;
            const uint8_t count = canonical->bag_counts[index + slot];
            if (read8(context, count_address) != count)
                write8(context, count_address, count);
        }
    }
    for (uint32_t i = 0;
         i < BLUEWAKE_COOP_PROGRESS_RESERVE_FLAG_BYTES; ++i) {
        const uint32_t address = GZLE01_PROGRESS_BASE + 0x4C98u + i;
        // Reserve ownership can be explicitly cleared by retail gameplay.
        // The reducer filters stale baselines and merges accepted changes, so
        // project the canonical current value exactly.
        if (read8(context, address) != canonical->bag_ever_owned[i])
            write8(context, address, canonical->bag_ever_owned[i]);
    }
    for (uint32_t i = BLUEWAKE_COOP_PROGRESS_RESERVE_FLAG_BYTES;
         i < BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES; ++i) {
        const uint32_t address = GZLE01_PROGRESS_BASE + 0x4C98u + i;
        const uint8_t local = read8(context, address);
        const uint8_t merged = local | canonical->bag_ever_owned[i];
        if (merged != local)
            write8(context, address, merged);
    }
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_RESOURCES; ++i) {
        const uint32_t address =
            GZLE01_PROGRESS_BASE + kResourceOffsets[i];
        if (read8(context, address) != canonical->resources[i])
            write8(context, address, canonical->resources[i]);
    }
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS; ++i) {
        const uint32_t address = GZLE01_PROGRESS_BASE + 0x4C44u + i;
        const uint8_t local = read8(context, address);
        const uint8_t shared = canonical->item_slots[i];
        if (shared == 0xFFu)
        {
            if (i >= 14u && i <= 17u && local != 0xFFu)
                write8(context, address, 0xFFu);
            continue;
        }
        if (i >= 14u && i <= 17u) {
            if (local != shared)
                write8(context, address, shared);
        } else if ((i == 8u || i == 12u) ?
                       (local == 0xFFu || shared > local) :
                       (local == 0xFFu || shared < local)) {
            write8(context, address, shared);
        }
    }
}

bool bluewake_coop_progress_apply_when_idle(
    const BlueWakeCoopProgress* canonical, bool gameplay_idle,
    void* context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8) {
    if (!gameplay_idle || canonical == NULL || canonical->ready != 1u ||
        read8 == NULL || write8 == NULL)
        return false;
    bluewake_coop_progress_apply(canonical, context, read8, write8);
    return true;
}

bool bluewake_coop_progress_reconcile_when_idle(
    const BlueWakeCoopProgress* local,
    const BlueWakeCoopProgress* canonical,
    BlueWakeCoopProgressIdleCheck idle_check, void* idle_context,
    void* memory_context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8) {
    if (canonical == NULL || canonical->ready != 1u || idle_check == NULL ||
        read8 == NULL || write8 == NULL)
        return false;
    if (local != NULL && local->ready == 1u &&
        bluewake_coop_progress_content_equal(local, canonical))
        return false;
    if (!idle_check(idle_context))
        return false;
    bluewake_coop_progress_apply(canonical, memory_context, read8, write8);
    return true;
}
