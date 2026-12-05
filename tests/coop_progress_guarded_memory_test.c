// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_save_progress.h"
#include "coop_memory_switch_exclusions.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#if !defined(BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED) || \
    !BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED
#error "Guarded progress test requires the generated GZLE01 switch mask"
#endif
#if !defined(BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED) || \
    !BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED
#error "Guarded progress test requires the generated GZLE01 stage table"
#endif

enum {
    GZLE01_BASE = 0x803C0000u,
    FAKE_MEMORY_SIZE = 0x10000u,
    MGETITEM_OFFSET = 0x4C59u,
    MCOLLECT_OFFSET = 0x4CBCu,
    TACT_OFFSET = 0x4CC5u,
    EVENT_REGISTER_BASE = 0x522Cu,
    CANARY = 0xD7u,
};

typedef struct FakeMemory {
    uint8_t bytes[FAKE_MEMORY_SIZE];
} FakeMemory;

static const uint8_t kLetterRegisterIds[BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS] = {
    0x7Au, 0x7Bu, 0x7Cu, 0x7Du, 0x8Bu, 0x9Du,
    0xACu, 0xAEu, 0xAFu, 0xB0u, 0xB2u, 0xB5u,
};

static uint8_t read8(void* context, uint32_t address) {
    assert(address >= GZLE01_BASE);
    assert(address - GZLE01_BASE < FAKE_MEMORY_SIZE);
    return ((FakeMemory*)context)->bytes[address - GZLE01_BASE];
}

static void write8(void* context, uint32_t address, uint8_t value) {
    assert(address >= GZLE01_BASE);
    assert(address - GZLE01_BASE < FAKE_MEMORY_SIZE);
    ((FakeMemory*)context)->bytes[address - GZLE01_BASE] = value;
}

static bool is_letter_register_offset(uint32_t offset) {
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i)
        if (offset == EVENT_REGISTER_BASE + kLetterRegisterIds[i])
            return true;
    return false;
}

static void seed_and_check_letter_guards(FakeMemory* memory) {
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        const uint32_t offset = EVENT_REGISTER_BASE + kLetterRegisterIds[i];
        if (offset > 0u && !is_letter_register_offset(offset - 1u))
            memory->bytes[offset - 1u] = CANARY;
        if (!is_letter_register_offset(offset + 1u))
            memory->bytes[offset + 1u] = CANARY;
    }
}

static void assert_letter_guards(const FakeMemory* memory) {
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        const uint32_t offset = EVENT_REGISTER_BASE + kLetterRegisterIds[i];
        if (offset > 0u && !is_letter_register_offset(offset - 1u))
            assert(memory->bytes[offset - 1u] == CANARY);
        if (!is_letter_register_offset(offset + 1u))
            assert(memory->bytes[offset + 1u] == CANARY);
    }
}

static void test_letter_progress_idle_guard(void) {
    assert(bluewake_coop_progress_gameplay_idle(
        0u, 0u, 0u, 0u, true, false));
    assert(!bluewake_coop_progress_gameplay_idle(
        1u, 0u, 0u, 0u, true, false));
    assert(!bluewake_coop_progress_gameplay_idle(
        0u, 1u, 0u, 0u, true, false));
    assert(!bluewake_coop_progress_gameplay_idle(
        0u, 0u, 1u, 0u, true, false));
    assert(!bluewake_coop_progress_gameplay_idle(
        0u, 0u, 0u, 1u, true, false));
    assert(!bluewake_coop_progress_gameplay_idle(
        0u, 0u, 0u, 0u, false, false));
    assert(!bluewake_coop_progress_gameplay_idle(
        0u, 0u, 0u, 0u, true, true));
}

static void test_guarded_live_save_ranges(void) {
    FakeMemory source = {{0}};
    FakeMemory local = {{0}};
    BlueWakeCoopProgress source_snapshot = {0};
    BlueWakeCoopProgress local_snapshot = {0};
    BlueWakeCoopProgressReducer reducer;

    // mGetItem immediately follows the last inventory slot in the live save
    // layout. 0x4C58 is both a canary and an intentionally synchronized
    // inventory slot; set it to the shared empty-slot sentinel on both peers.
    source.bytes[MGETITEM_OFFSET - 1u] = 0xFFu;
    local.bytes[MGETITEM_OFFSET - 1u] = 0xFFu;
    source.bytes[MGETITEM_OFFSET + BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES] = CANARY;
    local.bytes[MGETITEM_OFFSET + BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES] = CANARY;
    source.bytes[MCOLLECT_OFFSET - 1u] = CANARY;
    local.bytes[MCOLLECT_OFFSET - 1u] = CANARY;
    source.bytes[MCOLLECT_OFFSET + BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES] = CANARY;
    local.bytes[MCOLLECT_OFFSET + BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES] = CANARY;
    source.bytes[TACT_OFFSET - 1u] = CANARY;
    local.bytes[TACT_OFFSET - 1u] = CANARY;
    source.bytes[TACT_OFFSET + 3u] = CANARY;
    local.bytes[TACT_OFFSET + 3u] = CANARY;
    seed_and_check_letter_guards(&source);
    seed_and_check_letter_guards(&local);

    // Distinct ownership bits prove collection, reduction, and application
    // union the intended arrays without touching their guard bytes.
    source.bytes[MGETITEM_OFFSET] = 0x80u;
    local.bytes[MGETITEM_OFFSET] = 0x01u;
    source.bytes[MGETITEM_OFFSET + BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES - 1u] = 0x40u;
    local.bytes[MGETITEM_OFFSET + BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES - 1u] = 0x02u;

    // Forbidden/non-monotonic bits must not transfer from source, while
    // already-local forbidden bits must survive application.
    source.bytes[MCOLLECT_OFFSET] = 0x01u;
    local.bytes[MCOLLECT_OFFSET] = 0x00u;
    source.bytes[MCOLLECT_OFFSET + 1u] = 0x04u;
    local.bytes[MCOLLECT_OFFSET + 1u] = 0x80u;
    source.bytes[MCOLLECT_OFFSET + 4u] = 0x02u;
    local.bytes[MCOLLECT_OFFSET + 4u] = 0x00u;
    source.bytes[MCOLLECT_OFFSET + 5u] = 0x20u;

    source.bytes[TACT_OFFSET] = 0x11u;
    source.bytes[TACT_OFFSET + 1u] = 0x22u;
    source.bytes[TACT_OFFSET + 2u] = 0x44u;
    local.bytes[TACT_OFFSET] = 0x80u;
    local.bytes[TACT_OFFSET + 1u] = 0x08u;
    local.bytes[TACT_OFFSET + 2u] = 0x02u;

    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        const uint32_t offset = EVENT_REGISTER_BASE + kLetterRegisterIds[i];
        source.bytes[offset] = (uint8_t)(0xA0u | (i % 4u));
        local.bytes[offset] = (uint8_t)(0x50u | ((i + 1u) % 4u));
    }

    bluewake_coop_progress_collect(&source_snapshot, &source, read8);
    bluewake_coop_progress_collect(&local_snapshot, &local, read8);
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &source_snapshot);
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &local_snapshot);
    assert((reducer.canonical.collectible_flags[0] & 0x01u) == 0u);
    assert((reducer.canonical.collectible_flags[4] & 0x02u) == 0u);
    // Model local-only state arriving after collection: apply must preserve
    // it even though the source also reported those excluded bits.
    local.bytes[MCOLLECT_OFFSET] |= 0x01u;
    local.bytes[MCOLLECT_OFFSET + 4u] |= 0x02u;
    bluewake_coop_progress_apply(&reducer.canonical, &local, read8, write8);
    bluewake_coop_progress_apply_letter_registers(
        &reducer.canonical, true, &local, read8, write8);

    assert(local.bytes[MGETITEM_OFFSET - 1u] == 0xFFu);
    assert(local.bytes[MGETITEM_OFFSET + BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES] == CANARY);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES; ++i) {
        const uint8_t expected = i == 0u ? 0x81u :
            (i == BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES - 1u ? 0x42u : 0u);
        assert(local.bytes[MGETITEM_OFFSET + i] == expected);
    }

    assert(local.bytes[MCOLLECT_OFFSET - 1u] == CANARY);
    assert(local.bytes[MCOLLECT_OFFSET + BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES] == CANARY);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES; ++i) {
        const uint8_t expected = i == 0u ? 0x01u :
            (i == 1u ? 0x84u : (i == 4u ? 0x02u : (i == 5u ? 0x20u : 0u)));
        assert(local.bytes[MCOLLECT_OFFSET + i] == expected);
    }
    // Forbidden source bits did not enter canonical, while the local copies
    // added after collection survived the apply.
    assert((local.bytes[MCOLLECT_OFFSET] & 0x01u) != 0u);
    assert((local.bytes[MCOLLECT_OFFSET + 4u] & 0x02u) != 0u);

    assert(local.bytes[TACT_OFFSET - 1u] == CANARY);
    assert(local.bytes[TACT_OFFSET] == 0x91u);
    assert(local.bytes[TACT_OFFSET + 1u] == 0x2Au);
    assert(local.bytes[TACT_OFFSET + 2u] == 0x46u);
    assert(local.bytes[TACT_OFFSET + 3u] == CANARY);

    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        const uint32_t offset = EVENT_REGISTER_BASE + kLetterRegisterIds[i];
        const uint8_t expected_state = (uint8_t)(((i % 4u) > ((i + 1u) % 4u))
            ? (i % 4u) : ((i + 1u) % 4u));
        assert((local.bytes[offset] & 0xFCu) == 0x50u);
        assert((local.bytes[offset] & 0x03u) == expected_state);
    }
    assert_letter_guards(&local);
}

int main(void) {
    test_letter_progress_idle_guard();
    test_guarded_live_save_ranges();
    return 0;
}
