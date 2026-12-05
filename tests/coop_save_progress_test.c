// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_save_progress.h"
#include "coop_actor_lifecycle.h"

#include <assert.h>
#include <string.h>

// Keep this test within the save-progress test's allowed source scope while
// exercising the actual shared protocol serializer/deserializer.
#include "../runtime/host/src/coop_protocol.c"
#include "../runtime/host/src/coop_world_state.c"

#if defined(__has_include)
#if __has_include("coop_memory_switch_exclusions.h")
#include "coop_memory_switch_exclusions.h"
#endif
#endif

#ifndef BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED
static const uint8_t bluewake_coop_memory_switch_exclusions[16][16] = {{0}};
#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED 0
#endif

#if defined(BLUEWAKE_TEST_REQUIRE_GENERATED_STAGE_SWITCHES)
#if !defined(BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED) || \
    !BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED
#error "Windows save-progress tests require the generated GZLE01 stage-switch table"
#endif
#endif

enum { BASE = 0x803C0000u, MEMORY_SIZE = 0x10000u };
typedef struct FakeMemory {
    uint8_t bytes[MEMORY_SIZE];
    uint32_t write_count;
} FakeMemory;

typedef struct FakeGameplayGate {
    bool idle;
    uint32_t checks;
} FakeGameplayGate;

static uint8_t read8(void* context, uint32_t address) {
    assert(address >= BASE && address < BASE + MEMORY_SIZE);
    return ((FakeMemory*)context)->bytes[address - BASE];
}

static void write8(void* context, uint32_t address, uint8_t value) {
    assert(address >= BASE && address < BASE + MEMORY_SIZE);
    FakeMemory* memory = (FakeMemory*)context;
    memory->bytes[address - BASE] = value;
    ++memory->write_count;
}

static bool gameplay_idle_check(void* context) {
    FakeGameplayGate* gate = (FakeGameplayGate*)context;
    ++gate->checks;
    return gate->idle;
}

static void test_beedle_trade_reducer(void) {
    BlueWakeCoopProgressReducer reducer;
    bluewake_coop_progress_reducer_init(&reducer);
    reducer.canonical.ready = 1u;
    reducer.canonical.capacities[0] = 2u;
    reducer.canonical.rupees = 800u;
    reducer.canonical.bag_items[0] = 0x45u;
    reducer.canonical.bag_counts[0] = 3u;
    reducer.last_rupees[0] = 800u;
    reducer.rupees_seen_mask = 1u;
    reducer.last_bag_items[0][0] = 0x45u;
    reducer.last_bag_counts[0][0] = 3u;
    reducer.bag_seen_mask[0] |= 1u;

    assert(bluewake_coop_progress_reducer_apply_beedle_trade(
        &reducer, 0u, true, 0x45u, 1u, 75u, 800u));
    assert(reducer.canonical.rupees == 875u);
    assert(reducer.canonical.bag_counts[0] == 2u);
    assert(reducer.last_rupees[0] == 875u);
    assert(reducer.last_bag_counts[0][0] == 2u);
    // A normal Beedle purchase is not a spoil-bag item. The shop's normal
    // item-get/save-progress path synchronizes the item; this event debits
    // the shared wallet without mutating the spoil bag.
    assert(bluewake_coop_progress_reducer_apply_beedle_trade(
        &reducer, 0u, false, 0x31u, 1u, 200u, 875u));
    assert(reducer.canonical.rupees == 675u);
    assert(reducer.canonical.bag_counts[0] == 2u);
    assert(reducer.last_rupees[0] == 675u);
    const BlueWakeCoopProgress before_reject = reducer.canonical;
    assert(!bluewake_coop_progress_reducer_apply_beedle_trade(
        &reducer, 1u, true, 0x45u, 5u, 75u, 800u));
    assert(memcmp(&before_reject, &reducer.canonical, sizeof(before_reject)) == 0);
    assert(!bluewake_coop_progress_reducer_apply_beedle_trade(
        &reducer, 0u, false, 0x31u, 1u, 700u, 675u));
}

static void test_reserved_beedle_sale_does_not_double_remove_bag_item(void) {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress baseline = {0};
    memset(baseline.bag_items, 0xFF, sizeof(baseline.bag_items));
    memset(baseline.item_slots, 0xFF, sizeof(baseline.item_slots));
    baseline.ready = 1u;
    baseline.inventory_key_sequence[0] = 1u;
    baseline.capacities[0] = 2u;
    baseline.rupees = 500u;
    baseline.bag_items[0] = 0x45u;
    baseline.bag_counts[0] = 3u;
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &baseline);
    assert(reducer.canonical.bag_counts[0] == 3u);

    // Retail has already removed one pendant and credited the local wallet,
    // but this progress sample races ahead of the reserved sale's finish event.
    BlueWakeCoopProgress in_flight_sale = baseline;
    in_flight_sale.inventory_key_sequence[0] = 2u;
    in_flight_sale.rupees = 575u;
    in_flight_sale.rupees_dirty = 1u;
    in_flight_sale.bag_counts[0] = 2u;
    in_flight_sale.bag_dirty_mask = 1u;

    BlueWakeCoopProgress merge_sample = in_flight_sale;
    merge_sample.rupees_dirty = 0u; // existing reserved-trade behavior
    bluewake_coop_progress_suppress_reserved_beedle_sale(
        &reducer, 0u, 0x45u, &merge_sample);
    assert(merge_sample.bag_items[0] == 0x45u);
    assert(merge_sample.bag_counts[0] == 3u);
    assert((merge_sample.bag_dirty_mask & 1u) == 0u);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &merge_sample);
    assert(reducer.canonical.rupees == 500u);
    assert(reducer.canonical.bag_counts[0] == 3u);
    assert(reducer.last_bag_counts[0][0] == 3u);

    // The committed transaction owns both halves of the sale exactly once.
    assert(bluewake_coop_progress_reducer_apply_beedle_trade(
        &reducer, 0u, true, 0x45u, 1u, 75u, 500u));
    assert(reducer.canonical.rupees == 575u);
    assert(reducer.canonical.bag_counts[0] == 2u);
    assert(reducer.last_bag_counts[0][0] == 2u);

    // The next ordinary sample must not replay the sale delta.
    BlueWakeCoopProgress after_finish = in_flight_sale;
    after_finish.inventory_key_sequence[0] = 3u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &after_finish);
    assert(reducer.canonical.rupees == 575u);
    assert(reducer.canonical.bag_counts[0] == 2u);
}

static void test_progress_apply_skips_unchanged_memory_writes(void) {
    static FakeMemory memory;
    BlueWakeCoopProgress canonical = {0};
    canonical.ready = 1u;
    canonical.maximum_health = 0x60u;
    canonical.rupees = 0x0123u;
    canonical.stage_keys[0] = 1u;
    canonical.bag_items[0] = 0x42u;
    canonical.bag_counts[0] = 2u;
    canonical.resources[0] = 7u;
    canonical.letter_registers[0] = 3u;

    memset(&memory, 0, sizeof(memory));
    bluewake_coop_progress_apply(&canonical, &memory, read8, write8);
    bluewake_coop_progress_apply_letter_registers(
        &canonical, true, &memory, read8, write8);
    const uint32_t first_apply_writes = memory.write_count;
    assert(first_apply_writes > 0u);

    bluewake_coop_progress_apply(&canonical, &memory, read8, write8);
    bluewake_coop_progress_apply_letter_registers(
        &canonical, true, &memory, read8, write8);
    assert(memory.write_count == first_apply_writes);
}

static void test_shared_progress_projection_waits_for_gameplay_idle(void) {
    static FakeMemory memory;
    BlueWakeCoopProgress canonical = {0};
    BlueWakeCoopProgress local = {0};
    FakeGameplayGate gate = {0};
    canonical.ready = 1u;
    canonical.item_ownership_flags[0] = 0x20u;
    canonical.rupees = 0x0123u;
    canonical.stage_keys[12] = 2u;
    local.ready = 1u;

    memset(&memory, 0, sizeof(memory));
    memory.bytes[0x53A4u] = 12u;
    assert(!bluewake_coop_progress_reconcile_when_idle(
        &local, &canonical, gameplay_idle_check, &gate, &memory,
        read8, write8));
    assert(gate.checks == 1u);
    assert(memory.write_count == 0u);
    assert(memory.bytes[0x4C59u] == 0u);
    assert(memory.bytes[0x4C0Cu] == 0u);
    assert(memory.bytes[0x4F88u + 12u * 36u + 32u] == 0u);
    assert(memory.bytes[0x5380u + 32u] == 0u);

    gate.idle = true;
    assert(bluewake_coop_progress_reconcile_when_idle(
        &local, &canonical, gameplay_idle_check, &gate, &memory,
        read8, write8));
    assert(gate.checks == 2u);
    assert(memory.bytes[0x4C59u] == 0x20u);
    assert(memory.bytes[0x4C0Cu] == 0x01u);
    assert(memory.bytes[0x4C0Du] == 0x23u);
    assert(memory.bytes[0x4F88u + 12u * 36u + 32u] == 2u);
    assert(memory.bytes[0x5380u + 32u] == 2u);

    local = canonical;
    const uint32_t writes_after_apply = memory.write_count;
    assert(!bluewake_coop_progress_reconcile_when_idle(
        &local, &canonical, gameplay_idle_check, &gate, &memory,
        read8, write8));
    assert(gate.checks == 2u);
    assert(memory.write_count == writes_after_apply);
}

static void test_boss_key_stage_flag_shared_and_stage_local(void) {
    // dSv_memBit_c::mDungeonItem is byte +0x21 of each stage record;
    // bit 2 denotes boss-key ownership. The active-stage working copy is at
    // 0x5380 + 0x21 and must converge alongside the saved stage table.
    const uint8_t owner_stage = 3u;
    const uint8_t other_stage = 4u;
    const uint32_t owner_saved_item = 0x4F88u +
        (uint32_t)owner_stage * 36u + 0x21u;
    const uint32_t other_saved_item = 0x4F88u +
        (uint32_t)other_stage * 36u + 0x21u;
    const uint32_t active_item = 0x5380u + 0x21u;
    const uint8_t boss_key_mask = 1u << 2;

    static FakeMemory owner = {0};
    static FakeMemory peer = {0};
    static BlueWakeCoopProgress stale_owner_snapshot;
    static BlueWakeCoopProgress fresh_owner_snapshot;
    static BlueWakeCoopProgress peer_snapshot;
    static BlueWakeCoopProgressReducer reducer;

    memset(&owner, 0, sizeof(owner));
    memset(&peer, 0, sizeof(peer));
    owner.bytes[0x53A4u] = owner_stage;
    peer.bytes[0x53A4u] = owner_stage;

    // Capture the owner's pre-acquisition state and establish both players'
    // baselines before the key is acquired.
    memset(&stale_owner_snapshot, 0, sizeof(stale_owner_snapshot));
    bluewake_coop_progress_collect(&stale_owner_snapshot, &owner, read8);
    memset(&peer_snapshot, 0, sizeof(peer_snapshot));
    bluewake_coop_progress_collect(&peer_snapshot, &peer, read8);
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_progress_reducer_merge(&reducer, 0u,
                                         &stale_owner_snapshot);
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &peer_snapshot);

    // Player 1 acquires the boss key before the game has copied its working
    // record back into the persistent stage table.
    owner.bytes[active_item] = boss_key_mask;
    memset(&fresh_owner_snapshot, 0, sizeof(fresh_owner_snapshot));
    bluewake_coop_progress_collect(&fresh_owner_snapshot, &owner, read8);
    bluewake_coop_progress_reducer_merge(&reducer, 0u,
                                         &fresh_owner_snapshot);
    assert((reducer.canonical.or_bytes[BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
            (uint32_t)owner_stage * 33u + 32u] & boss_key_mask) != 0u);

    // A delayed pre-acquisition snapshot arrives after the newer one. The
    // monotonic dungeon-item bit must remain in canonical progress.
    bluewake_coop_progress_reducer_merge(&reducer, 0u,
                                         &stale_owner_snapshot);
    assert((reducer.canonical.or_bytes[BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
            (uint32_t)owner_stage * 33u + 32u] & boss_key_mask) != 0u);

    // Applying to player 2 persists the key in the saved stage and the
    // currently loaded stage working copy.
    bluewake_coop_progress_apply(&reducer.canonical, &peer, read8, write8);
    assert((peer.bytes[owner_saved_item] & boss_key_mask) != 0u);
    assert((peer.bytes[active_item] & boss_key_mask) != 0u);
    assert((peer.bytes[other_saved_item] & boss_key_mask) == 0u);

    // Loading a different dungeon must not copy the previous stage's key bit
    // into its active working record; the original stage's ownership remains.
    peer.bytes[0x53A4u] = other_stage;
    peer.bytes[active_item] = 0u;
    bluewake_coop_progress_apply(&reducer.canonical, &peer, read8, write8);
    assert((peer.bytes[active_item] & boss_key_mask) == 0u);
    assert((peer.bytes[owner_saved_item] & boss_key_mask) != 0u);
    assert((peer.bytes[other_saved_item] & boss_key_mask) == 0u);
}

static void test_dungeon_map_and_compass_stage_flags_share(void) {
    // dSv_memBit_c::MAP and COMPASS are bits 0 and 1 of mDungeonItem
    // (+0x21 in each 36-byte stage record). They use the same per-stage
    // reducer/apply path as the boss-key bit tested above.
    const uint8_t stage = 5u;
    const uint32_t saved_item = 0x4F88u + (uint32_t)stage * 36u + 0x21u;
    const uint32_t active_item = 0x5380u + 0x21u;
    const uint32_t canonical_item =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        (uint32_t)stage * 33u + 32u;
    static const uint8_t masks[] = {1u << 0, 1u << 1};
    static FakeMemory owner;
    static FakeMemory peer;
    static BlueWakeCoopProgress owner_sample;
    static BlueWakeCoopProgress peer_sample;
    static BlueWakeCoopProgressReducer reducer;

    memset(&owner, 0, sizeof(owner));
    memset(&peer, 0, sizeof(peer));
    memset(&owner_sample, 0, sizeof(owner_sample));
    memset(&peer_sample, 0, sizeof(peer_sample));
    bluewake_coop_progress_reducer_init(&reducer);
    owner.bytes[0x53A4u] = stage;
    peer.bytes[0x53A4u] = stage;
    bluewake_coop_progress_collect(&owner_sample, &owner, read8);
    bluewake_coop_progress_collect(&peer_sample, &peer, read8);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &owner_sample);
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &peer_sample);

    for (size_t i = 0u; i < sizeof(masks) / sizeof(masks[0]); ++i) {
        // Retail updates the active working copy before saving this stage.
        owner.bytes[active_item] |= masks[i];
        bluewake_coop_progress_collect(&owner_sample, &owner, read8);
        bluewake_coop_progress_reducer_merge(&reducer, 0u, &owner_sample);
        assert((reducer.canonical.or_bytes[canonical_item] & masks[i]) != 0u);

        bluewake_coop_progress_apply(&reducer.canonical, &peer, read8, write8);
        assert((peer.bytes[active_item] & masks[i]) != 0u);
        assert((peer.bytes[saved_item] & masks[i]) != 0u);
    }
}

static void test_inventory_key_sequence_protocol_round_trip(void) {
    static BlueWakeCoopFrame sent;
    static BlueWakeCoopFrame received;
    static uint8_t packet[BLUEWAKE_COOP_FRAME_BASE_PACKET_SIZE];
    sent.progress.ready = 1u;
    sent.progress.inventory_key_sequence[0] = UINT64_C(0x0102030405060708);
    sent.progress.inventory_key_sequence[1] = UINT64_C(0x1112131415161718);
    sent.progress.inventory_key_sequence[2] = UINT64_C(0x2122232425262728);
    sent.progress.inventory_key_sequence[3] = UINT64_C(0x3132333435363738);
    const uint32_t beedle_points_wire_index =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        BLUEWAKE_COOP_PROGRESS_STAGES * 33u + 68u + 1u + 6u;
    sent.progress.or_bytes[beedle_points_wire_index] = 47u;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i)
        sent.progress.letter_registers[i] = (uint8_t)(i % 4u);
    for (uint32_t i = 0;
         i < BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS; ++i)
        sent.progress.shared_event_registers[i] = (uint8_t)(i * 3u + 1u);
    const size_t size = bluewake_coop_encode_frame(
        packet, sizeof(packet), &sent);
    assert(size == BLUEWAKE_COOP_FRAME_BASE_PACKET_SIZE);
    assert(bluewake_coop_decode_frame(packet, size, &received));
    for (uint32_t slot = 0u; slot < 4u; ++slot)
        assert(received.progress.inventory_key_sequence[slot] ==
               sent.progress.inventory_key_sequence[slot]);
    assert(memcmp(received.progress.letter_registers,
                  sent.progress.letter_registers,
                  BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS) == 0);
    assert(memcmp(received.progress.shared_event_registers,
                  sent.progress.shared_event_registers,
                  BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS) == 0);
    assert(received.progress.or_bytes[beedle_points_wire_index] == 47u);
}

static void test_beedle_points_are_operation_based_and_applied(void) {
    static FakeMemory memory;
    static BlueWakeCoopProgress first, second;
    static BlueWakeCoopProgressReducer reducer;
    const uint32_t wire_index = BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        BLUEWAKE_COOP_PROGRESS_STAGES * 33u + 68u + 1u + 6u;
    const uint32_t event_register_address = 0x522Cu + 0x86u;
    memset(&memory, 0, sizeof(memory));
    memset(&first, 0, sizeof(first));
    memset(&second, 0, sizeof(second));

    memory.bytes[event_register_address] = 1u;
    bluewake_coop_progress_collect(&first, &memory, read8);
    // Save snapshots never imply an award. The relay must receive the
    // authenticated award operation separately.
    assert(first.or_bytes[wire_index] == 0u);
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);

    // Different game clients can have different local save counters; neither
    // value is safe to max-merge as a shared award history.
    memory.bytes[event_register_address] = 2u;
    bluewake_coop_progress_collect(&second, &memory, read8);
    assert(second.or_bytes[wire_index] == 0u);
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    assert(reducer.canonical.or_bytes[wire_index] == 0u);

    bluewake_coop_progress_reducer_add_beedle_points(&reducer, 2u);
    bluewake_coop_progress_reducer_add_beedle_points(&reducer, 1u);
    assert(reducer.canonical.or_bytes[wire_index] == 3u);

    memory.bytes[event_register_address] = 0u;
    bluewake_coop_progress_apply(
        &reducer.canonical, &memory, read8, write8);
    assert(memory.bytes[event_register_address] == 3u);
    memory.bytes[event_register_address] = 7u;
    bluewake_coop_progress_apply(
        &reducer.canonical, &memory, read8, write8);
    assert(memory.bytes[event_register_address] == 7u);
}

static void test_typed_letter_registers_merge_apply_and_wire(void) {
    static const uint8_t register_ids[BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS] = {
        0x7Au, 0x7Bu, 0x7Cu, 0x7Du, 0x8Bu, 0x9Du,
        0xACu, 0xAEu, 0xAFu, 0xB0u, 0xB2u, 0xB5u,
    };
    static FakeMemory memory;
    static BlueWakeCoopProgress first, newer, stale;
    static BlueWakeCoopProgressReducer reducer;
    memset(&memory, 0, sizeof(memory));
    memset(&first, 0, sizeof(first));
    memset(&newer, 0, sizeof(newer));
    memset(&stale, 0, sizeof(stale));
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        const uint32_t offset = 0x522Cu + register_ids[i];
        memory.bytes[offset] = (uint8_t)(0xA0u | (i & 3u));
    }
    bluewake_coop_progress_collect(&first, &memory, read8);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i)
        assert(first.letter_registers[i] == (i & 3u));

    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i)
        memory.bytes[0x522Cu + register_ids[i]] =
            (uint8_t)(0x50u | ((i + 2u) & 3u));
    bluewake_coop_progress_collect(&newer, &memory, read8);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &newer);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    stale = first;
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        const uint8_t expected = (uint8_t)(((i & 3u) > ((i + 2u) & 3u))
            ? (i & 3u) : ((i + 2u) & 3u));
        assert(reducer.canonical.letter_registers[i] == expected);
        stale.letter_registers[i] = (uint8_t)(0xFCu | (i & 3u));
    }
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &stale);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        const uint8_t expected = (uint8_t)(((i & 3u) > ((i + 2u) & 3u))
            ? (i & 3u) : ((i + 2u) & 3u));
        assert(reducer.canonical.letter_registers[i] == expected);
    }

    // Applying during a cutscene/reward interaction is explicitly a no-op.
    static BlueWakeCoopProgress canonical;
    memset(&canonical, 0, sizeof(canonical));
    canonical.ready = 1u;
    memset(memory.bytes, 0, sizeof(memory.bytes));
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i) {
        canonical.letter_registers[i] = 3u;
        memory.bytes[0x522Cu + register_ids[i]] = 0xA1u;
    }
    memory.bytes[0x522Cu + 0x7Eu] = 0xD2u; // neighboring non-letter register
    bluewake_coop_progress_apply_letter_registers(
        &canonical, false, &memory, read8, write8);
    for (uint32_t i = 0; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i)
        assert(memory.bytes[0x522Cu + register_ids[i]] == 0xA1u);

    // Idle application max-merges only the low two bits and preserves every
    // unrelated high bit in each byte (including states already further on).
    memory.bytes[0x522Cu + register_ids[0]] = 0xB3u;
    bluewake_coop_progress_apply_letter_registers(
        &canonical, true, &memory, read8, write8);
    assert(memory.bytes[0x522Cu + register_ids[0]] == 0xB3u);
    for (uint32_t i = 1; i < BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS; ++i)
        assert(memory.bytes[0x522Cu + register_ids[i]] == 0xA3u);
    assert(memory.bytes[0x522Cu + 0x7Eu] == 0xD2u);
}

static void test_audited_monotonic_event_registers_sync(void) {
    enum { EVENT_BASE = 0x522Cu };
    static FakeMemory memory;
    static BlueWakeCoopProgress first, second, canonical;
    static BlueWakeCoopProgressReducer reducer;
    memset(&memory, 0, sizeof(memory));
    memset(&first, 0, sizeof(first));
    memset(&second, 0, sizeof(second));
    memset(&canonical, 0, sizeof(canonical));

    // Representative audited policies: figurine/pig bitfields OR together;
    // quest counters max-merge and mask out unrelated bits.
    memory.bytes[EVENT_BASE + 0x80u] = 0x01u;
    memory.bytes[EVENT_BASE + 0x88u] = 0xF1u;
    memory.bytes[EVENT_BASE + 0xC0u] = 5u;
    memory.bytes[EVENT_BASE + 0xBFu] = 0x10u;
    bluewake_coop_progress_collect(&first, &memory, read8);
    assert(first.shared_event_registers[0] == 0x01u);
    assert(first.shared_event_registers[17] == 0x01u);

    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    memory.bytes[EVENT_BASE + 0x80u] = 0x80u;
    memory.bytes[EVENT_BASE + 0x88u] = 0xF2u;
    memory.bytes[EVENT_BASE + 0xC0u] = 3u;
    memory.bytes[EVENT_BASE + 0xBFu] = 0x20u;
    bluewake_coop_progress_collect(&second, &memory, read8);
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    assert(reducer.canonical.shared_event_registers[0] == 0x81u);
    assert(reducer.canonical.shared_event_registers[17] == 0x02u);
    assert(reducer.canonical.shared_event_registers[19] == 5u);
    assert(reducer.canonical.shared_event_registers[23] == 0x30u);

    canonical.ready = 1u;
    canonical.shared_event_registers[0] = 0x81u;
    canonical.shared_event_registers[17] = 0x02u;
    canonical.shared_event_registers[19] = 5u;
    canonical.shared_event_registers[23] = 0x30u;
    memset(&memory, 0, sizeof(memory));
    memory.bytes[EVENT_BASE + 0x80u] = 0x01u;
    memory.bytes[EVENT_BASE + 0x88u] = 0xF1u;
    memory.bytes[EVENT_BASE + 0xC0u] = 3u;
    memory.bytes[EVENT_BASE + 0xBFu] = 0x10u;
    assert(bluewake_coop_progress_apply_when_idle(
        &canonical, false, &memory, read8, write8) == false);
    assert(memory.write_count == 0u);
    assert(bluewake_coop_progress_apply_when_idle(
        &canonical, true, &memory, read8, write8));
    assert(memory.bytes[EVENT_BASE + 0x80u] == 0x81u);
    assert(memory.bytes[EVENT_BASE + 0x88u] == 0xF2u);
    assert(memory.bytes[EVENT_BASE + 0xC0u] == 5u);
    assert(memory.bytes[EVENT_BASE + 0xBFu] == 0x30u);
}

static void test_reordered_mutable_progress_snapshots(void) {
    static BlueWakeCoopProgressReducer reducer;
    bluewake_coop_progress_reducer_init(&reducer);
    static BlueWakeCoopProgress snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    memset(snapshot.item_slots, 0xFF, sizeof(snapshot.item_slots));
    memset(snapshot.bag_items, 0xFF, sizeof(snapshot.bag_items));
    snapshot.ready = 1u;
    snapshot.inventory_key_sequence[0] = 1u;
    snapshot.rupees = 100u;
    snapshot.stage_keys[2] = 2u;
    snapshot.resources[0] = 10u;
    snapshot.capacities[2] = 30u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);

    // This later state includes a key spend, rupee spend, and arrow use.
    snapshot.inventory_key_sequence[0] = 3u;
    snapshot.rupees = 90u;
    snapshot.rupees_dirty = 1u;
    snapshot.stage_keys[2] = 1u;
    snapshot.stage_key_dirty_mask = (uint16_t)(1u << 2);
    snapshot.resources[0] = 8u;
    snapshot.resource_dirty_mask = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.rupees == 90u);
    assert(reducer.canonical.stage_keys[2] == 1u);
    assert(reducer.canonical.resources[0] == 8u);

    // A delayed older snapshot and a retransmission of the newest snapshot
    // must not replay either spend or restore the pre-spend values.
    snapshot.inventory_key_sequence[0] = 2u;
    snapshot.rupees = 120u;
    snapshot.stage_keys[2] = 3u;
    snapshot.resources[0] = 12u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    snapshot.inventory_key_sequence[0] = 3u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.rupees == 90u);
    assert(reducer.canonical.stage_keys[2] == 1u);
    assert(reducer.canonical.resources[0] == 8u);

    // A second player's first sample is an independent baseline, not a
    // duplicate grant of the same starting balance/counts. Its later delta
    // then combines with player one's spend exactly once.
    static BlueWakeCoopProgress other;
    memset(&other, 0, sizeof(other));
    memset(other.item_slots, 0xFF, sizeof(other.item_slots));
    memset(other.bag_items, 0xFF, sizeof(other.bag_items));
    other.ready = 1u;
    other.inventory_key_sequence[1] = 1u;
    other.rupees = 100u;
    other.stage_keys[2] = 2u;
    other.resources[0] = 10u;
    other.capacities[2] = 30u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &other);
    assert(reducer.canonical.rupees == 90u);
    assert(reducer.canonical.stage_keys[2] == 1u);
    assert(reducer.canonical.resources[0] == 8u);

    other.inventory_key_sequence[1] = 2u;
    other.rupees = 110u;
    other.rupees_dirty = 1u;
    other.stage_keys[2] = 3u;
    other.stage_key_dirty_mask = (uint16_t)(1u << 2);
    other.resources[0] = 13u;
    other.resource_dirty_mask = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &other);
    assert(reducer.canonical.rupees == 100u);
    assert(reducer.canonical.stage_keys[2] == 2u);
    assert(reducer.canonical.resources[0] == 11u);
}

static void test_rupee_wallet_cap_does_not_turn_rejected_pickup_into_spend(void) {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress snapshot;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&snapshot, 0, sizeof(snapshot));
    memset(snapshot.item_slots, 0xFF, sizeof(snapshot.item_slots));
    memset(snapshot.bag_items, 0xFF, sizeof(snapshot.bag_items));
    snapshot.ready = 1u;
    snapshot.inventory_key_sequence[0] = 1u;
    snapshot.capacities[0] = 2u; // 5,000 rupee wallet
    snapshot.rupees = 4990u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.rupees == 4990u);

    // Only ten of this twenty-rupee increase fit in the shared wallet.
    snapshot.inventory_key_sequence[0] = 2u;
    snapshot.rupees = 5010u;
    snapshot.rupees_dirty = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.rupees == 5000u);
    assert(reducer.last_rupees[0] == 5000u);

    // Spending the ten accepted rupees must reduce the shared balance by ten,
    // not by twenty including the pickup amount that was rejected at the cap.
    snapshot.inventory_key_sequence[0] = 3u;
    snapshot.rupees = 4990u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.rupees == 4990u);
    assert(reducer.last_rupees[0] == 4990u);
}

static void test_resource_delta_uses_capacity_from_same_snapshot(void) {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress snapshot;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&snapshot, 0, sizeof(snapshot));
    memset(snapshot.item_slots, 0xFF, sizeof(snapshot.item_slots));
    memset(snapshot.bag_items, 0xFF, sizeof(snapshot.bag_items));
    snapshot.ready = 1u;
    snapshot.inventory_key_sequence[0] = 1u;
    snapshot.capacities[2] = 10u;
    snapshot.resources[0] = 8u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);

    // The same sample carries a quiver upgrade and an arrow pickup. Preserve
    // the full count under the upgraded capacity instead of clamping against
    // the prior capacity (10).
    snapshot.inventory_key_sequence[0] = 2u;
    snapshot.capacities[2] = 15u;
    snapshot.resources[0] = 13u;
    snapshot.resource_dirty_mask = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.capacities[2] == 15u);
    assert(reducer.canonical.resources[0] == 13u);

    // Counts above the new limit still clamp to that merged limit.
    snapshot.inventory_key_sequence[0] = 3u;
    snapshot.resources[0] = 20u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.capacities[2] == 15u);
    assert(reducer.canonical.resources[0] == 15u);
}

static void test_first_key_baseline_consumes_duplicate_door_refund(void) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopProgress snapshot;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&snapshot, 0, sizeof(snapshot));
    memset(snapshot.item_slots, 0xFF, sizeof(snapshot.item_slots));
    memset(snapshot.bag_items, 0xFF, sizeof(snapshot.bag_items));
    snapshot.ready = 1u;
    snapshot.inventory_key_sequence[0] = 1u;
    snapshot.stage_keys[2] = 2u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);

    // Player 2 raced the same locked door before the server had a key
    // baseline for that slot. Its first dirty snapshot already reflects the
    // locally spent key, so the baseline suppresses the delta and must also
    // retire the matching pending refund.
    bluewake_coop_progress_reducer_refund_door_key_spend(
        &reducer, 1u, 2u, 1u);
    snapshot.inventory_key_sequence[1] = 1u;
    snapshot.stage_keys[2] = 1u;
    snapshot.stage_key_dirty_mask = (uint16_t)(1u << 2);
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &snapshot);
    assert(reducer.canonical.stage_keys[2] == 2u);
    assert(reducer.pending_door_key_refunds[1][2] == 0u);

    // A later, genuine spend must still decrement the shared key pool.
    snapshot.inventory_key_sequence[1] = 2u;
    snapshot.stage_keys[2] = 0u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &snapshot);
    assert(reducer.canonical.stage_keys[2] == 1u);
}

static void test_zero_and_replayed_sequences_cannot_restore_mutable_state(void) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopProgress snapshot;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&snapshot, 0, sizeof(snapshot));
    memset(snapshot.item_slots, 0xFF, sizeof(snapshot.item_slots));
    memset(snapshot.bag_items, 0xFF, sizeof(snapshot.bag_items));
    snapshot.ready = 1u;
    snapshot.stage_keys[2] = 3u;
    snapshot.rupees = 100u;
    snapshot.resources[0] = 10u;
    snapshot.capacities[2] = 30u;
    // Legacy unsequenced baseline remains valid before sequencing begins.
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.stage_keys[2] == 3u);
    assert(reducer.canonical.rupees == 100u);
    assert(reducer.canonical.resources[0] == 10u);

    snapshot.inventory_key_sequence[0] = 10u;
    snapshot.stage_keys[2] = 3u;
    snapshot.rupees = 100u;
    snapshot.resources[0] = 10u;
    snapshot.capacities[2] = 30u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    snapshot.inventory_key_sequence[0] = 11u;
    snapshot.stage_keys[2] = 2u;
    snapshot.stage_key_dirty_mask = (uint16_t)(1u << 2);
    snapshot.rupees = 90u;
    snapshot.rupees_dirty = 1u;
    snapshot.resources[0] = 8u;
    snapshot.resource_dirty_mask = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.stage_keys[2] == 2u);
    assert(reducer.canonical.rupees == 90u);
    assert(reducer.canonical.resources[0] == 8u);

    // Both a replayed baseline (N) and the legacy zero sequence are stale
    // after N+1. None may restore keys or other sequence-gated mutable fields.
    snapshot.inventory_key_sequence[0] = 10u;
    snapshot.stage_keys[2] = 3u;
    snapshot.rupees = 140u;
    snapshot.resources[0] = 15u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    snapshot.inventory_key_sequence[0] = 0u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.stage_keys[2] == 2u);
    assert(reducer.canonical.rupees == 90u);
    assert(reducer.canonical.resources[0] == 8u);
    assert(reducer.last_inventory_key_sequence[0] == 11u);
}

static void test_reconnect_rejects_delayed_prior_epoch_resource_sample(void) {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress snapshot;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&snapshot, 0, sizeof(snapshot));
    memset(snapshot.item_slots, 0xFF, sizeof(snapshot.item_slots));
    memset(snapshot.bag_items, 0xFF, sizeof(snapshot.bag_items));
    snapshot.ready = 1u;
    snapshot.inventory_key_sequence[0] = (UINT64_C(7) << 32u) | 20u;
    snapshot.capacities[2] = 30u;
    snapshot.resources[0] = 10u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);

    bluewake_coop_progress_reducer_reset_player(&reducer, 0u);

    // A delayed frame from the disconnected process arrives after reset. Its
    // old epoch must not be accepted as the new connection's baseline/delta.
    snapshot.inventory_key_sequence[0] = (UINT64_C(6) << 32u) | 0xFFFFFFFEu;
    snapshot.resources[0] = 18u;
    snapshot.resource_dirty_mask = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.resources[0] == 10u);
    assert(reducer.last_inventory_key_sequence[0] ==
           ((UINT64_C(7) << 32u) | 20u));

    // The new relay epoch establishes a fresh local baseline; only the next
    // real resource change contributes a delta to shared inventory.
    snapshot.inventory_key_sequence[0] = (UINT64_C(8) << 32u) | 1u;
    snapshot.resources[0] = 20u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.resources[0] == 10u);
    snapshot.inventory_key_sequence[0] = (UINT64_C(8) << 32u) | 2u;
    snapshot.resources[0] = 21u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.resources[0] == 11u);
}

static void test_reconnect_baseline_cannot_resurrect_cleared_inventory(void) {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress snapshot;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&snapshot, 0, sizeof(snapshot));
    memset(snapshot.item_slots, 0xFF, sizeof(snapshot.item_slots));
    memset(snapshot.bag_items, 0xFF, sizeof(snapshot.bag_items));
    snapshot.ready = 1u;
    snapshot.item_slots[0] = 0x20u;
    snapshot.item_slots[14] = 0x51u;
    snapshot.bag_items[0] = 0x10u;
    snapshot.bag_counts[0] = 1u;
    snapshot.inventory_key_sequence[0] = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.item_slots[0] == 0x20u);
    assert(reducer.canonical.item_slots[14] == 0x51u);
    assert(reducer.canonical.bag_items[0] == 0x10u);

    // Shared gameplay clears/replaces these mutable slots while player 1 is
    // away. A reconnect starts a fresh packet sequence but has an old save.
    reducer.canonical.item_slots[0] = 0xFFu;
    reducer.canonical.item_slots[14] = 0xFFu;
    reducer.canonical.bag_items[0] = 0xFFu;
    reducer.canonical.bag_counts[0] = 0u;
    bluewake_coop_progress_reducer_reset_player(&reducer, 0u);
    snapshot.inventory_key_sequence[0] = 3u;
    snapshot.item_slot_dirty_mask = (1u << 0) | (1u << 14);
    snapshot.bag_dirty_mask = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.item_slots[0] == 0xFFu);
    assert(reducer.canonical.item_slots[14] == 0xFFu);
    assert(reducer.canonical.bag_items[0] == 0xFFu);

    // Once the reconnect baseline is recorded, an actual subsequent change
    // is still merged normally.
    snapshot.inventory_key_sequence[0] = 4u;
    snapshot.item_slots[14] = 0x52u;
    snapshot.item_slot_dirty_mask = 1u << 14;
    snapshot.bag_items[0] = 0x11u;
    snapshot.bag_counts[0] = 1u;
    snapshot.bag_dirty_mask = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.item_slots[14] == 0x52u);
    assert(reducer.canonical.bag_items[0] == 0x11u);
}

static void test_joining_bag_baseline_spend_does_not_subtract_shared_stack(void) {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress owner;
    BlueWakeCoopProgress joiner;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&owner, 0, sizeof(owner));
    memset(&joiner, 0, sizeof(joiner));
    memset(owner.bag_items, 0xFF, sizeof(owner.bag_items));
    memset(joiner.bag_items, 0xFF, sizeof(joiner.bag_items));
    owner.ready = joiner.ready = 1u;
    owner.bag_items[0] = 0x31u;
    owner.bag_counts[0] = 2u;
    owner.inventory_key_sequence[0] = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &owner);

    // The joining save has the same starting stack already represented in
    // canonical inventory. The baseline is not counted a second time.
    joiner.bag_items[0] = 0x31u;
    joiner.bag_counts[0] = 2u;
    joiner.inventory_key_sequence[1] = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &joiner);
    assert(reducer.canonical.bag_items[0] == 0x31u);
    assert(reducer.canonical.bag_counts[0] == 2u);
    assert(reducer.bag_excluded_baseline[1][0] == 0u);

    // A post-admission spend changes the shared stack immediately; identical
    // starting inventory on the joining save is not a private reserve.
    joiner.bag_counts[0] = 1u;
    joiner.bag_dirty_mask = 1u;
    joiner.inventory_key_sequence[1] = 2u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &joiner);
    assert(reducer.canonical.bag_counts[0] == 1u);
    assert(reducer.bag_excluded_baseline[1][0] == 0u);

    // Replacing the remaining shared stack removes it before adding the new
    // item, so a peer cannot retain a stale copy of the old stack.
    joiner.bag_items[0] = 0x32u;
    joiner.bag_counts[0] = 3u;
    joiner.inventory_key_sequence[1] = 3u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &joiner);
    assert(reducer.canonical.bag_items[0] == 0x32u);
    assert(reducer.canonical.bag_counts[0] == 3u);

    // Subsequent spending of the newly acquired item merges as a real delta.
    joiner.bag_counts[0] = 1u;
    joiner.bag_dirty_mask = 1u;
    joiner.inventory_key_sequence[1] = 4u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &joiner);
    assert(reducer.canonical.bag_items[0] == 0x32u);
    assert(reducer.canonical.bag_counts[0] == 1u);
}

static void test_late_join_bag_baseline_preserves_larger_shared_stack(void) {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress owner;
    BlueWakeCoopProgress joiner;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&owner, 0, sizeof(owner));
    memset(&joiner, 0, sizeof(joiner));
    memset(owner.bag_items, 0xFF, sizeof(owner.bag_items));
    memset(joiner.bag_items, 0xFF, sizeof(joiner.bag_items));
    owner.ready = joiner.ready = 1u;

    owner.bag_items[0] = 0x31u;
    owner.bag_counts[0] = 2u;
    owner.inventory_key_sequence[0] = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &owner);

    // The joining save has the same item identity but a larger stack. The
    // canonical maximum must preserve the extra units instead of treating
    // the whole baseline as an already-shared duplicate.
    joiner.bag_items[0] = 0x31u;
    joiner.bag_counts[0] = 5u;
    joiner.inventory_key_sequence[1] = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &joiner);

    assert(reducer.canonical.bag_items[0] == 0x31u);
    assert(reducer.canonical.bag_counts[0] == 5u);

    // After admission the canonical quantity is the shared baseline. A spend
    // from that larger stack must reduce the shared count exactly once.
    joiner.bag_counts[0] = 4u;
    joiner.bag_dirty_mask = 1u;
    joiner.inventory_key_sequence[1] = 2u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &joiner);
    assert(reducer.canonical.bag_items[0] == 0x31u);
    assert(reducer.canonical.bag_counts[0] == 4u);
}

static void test_live_equipment_upgrade_is_shared_but_reconnect_is_baseline(void) {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress snapshot;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&snapshot, 0, sizeof(snapshot));
    memset(snapshot.item_slots, 0xFF, sizeof(snapshot.item_slots));
    snapshot.ready = 1u;
    snapshot.inventory_key_sequence[0] = 1u;
    snapshot.item_slots[8] = 0x23u; // regular Picto Box
    snapshot.item_slot_dirty_mask = 1u << 8;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.item_slots[8] == 0x23u);

    // Only the known Picto Box upgrade transition is accepted as a replacement.
    snapshot.inventory_key_sequence[0] = 2u;
    snapshot.item_slots[8] = 0x26u; // Deluxe Picto Box
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.item_slots[8] == 0x26u);

    // Reconnecting with the old local save must establish a baseline rather
    // than rolling the shared upgrade back.
    bluewake_coop_progress_reducer_reset_player(&reducer, 0u);
    snapshot.inventory_key_sequence[0] = 3u;
    snapshot.item_slots[8] = 0x23u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.item_slots[8] == 0x26u);

    // Numeric ordering in an unrelated slot is not proof of an upgrade.
    snapshot.inventory_key_sequence[0] = 4u;
    snapshot.item_slots[8] = 0x25u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &snapshot);
    assert(reducer.canonical.item_slots[8] == 0x26u);
}

static void test_late_join_first_equipment_upgrade_reaches_both_players(void) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopProgress player1;
    static BlueWakeCoopProgress player2;
    static FakeMemory player1_memory;
    static FakeMemory player2_memory;
    bluewake_coop_progress_reducer_init(&reducer);
    memset(&player1_memory, 0, sizeof(player1_memory));
    memset(&player2_memory, 0, sizeof(player2_memory));
    memset(&player1, 0, sizeof(player1));
    memset(&player2, 0, sizeof(player2));
    memset(player1.item_slots, 0xFF, sizeof(player1.item_slots));
    memset(player2.item_slots, 0xFF, sizeof(player2.item_slots));
    memset(player1_memory.bytes + 0x4C44u, 0xFF,
           BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);
    memset(player2_memory.bytes + 0x4C44u, 0xFF,
           BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);

    player1.ready = 1u;
    player1.inventory_key_sequence[0] = 1u;
    player1.item_slots[8] = 0x23u; // regular Picto Box
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &player1);
    assert(reducer.canonical.item_slots[8] == 0x23u);

    // Player 2's first equipment sample is an upgrade, even though Player 1
    // already initialized the reducer and established a different baseline.
    player2.ready = 1u;
    player2.inventory_key_sequence[1] = 1u;
    player2.item_slots[8] = 0x26u; // Deluxe Picto Box
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &player2);
    assert(reducer.canonical.item_slots[8] == 0x26u);

    // Applying the canonical state projects the late joiner's upgrade back
    // to both local saves.
    bluewake_coop_progress_apply(&reducer.canonical, &player1_memory,
                                 read8, write8);
    bluewake_coop_progress_apply(&reducer.canonical, &player2_memory,
                                 read8, write8);
    assert(player1_memory.bytes[0x4C44u + 8u] == 0x26u);
    assert(player2_memory.bytes[0x4C44u + 8u] == 0x26u);

    // A reconnecting Player 1 with the older local box is still only a
    // baseline; it cannot roll the shared Deluxe Picto Box back.
    bluewake_coop_progress_reducer_reset_player(&reducer, 0u);
    player1.inventory_key_sequence[0] = 2u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &player1);
    assert(reducer.canonical.item_slots[8] == 0x26u);
}

static void test_item_ownership_and_monotonic_collectibles(void) {
    static FakeMemory owner, peer;
    static BlueWakeCoopProgress first, second;
    static BlueWakeCoopProgressReducer reducer;
    bluewake_coop_progress_reducer_init(&reducer);

    // These addresses follow the retail dSv_player_c layout from save base
    // 0x803C4C08: mGetItem +0x51, mCollect +0xB4, then Tact/Triforce/Symbol.
    owner.bytes[0x4C59u] = 0x01u;
    owner.bytes[0x4C5Du] = 0x80u;
    owner.bytes[0x4CBCu] = 0x02u;
    owner.bytes[0x4CC0u] = 0x04u;
    owner.bytes[0x4CC5u] = 0x01u;
    owner.bytes[0x4CC6u] = 0x02u;
    owner.bytes[0x4CC7u] = 0x04u;
    bluewake_coop_progress_collect(&first, &owner, read8);
    assert(first.item_ownership_flags[0] == 0x01u);
    assert(first.item_ownership_flags[4] == 0x80u);
    assert(first.collectible_flags[0] == 0x02u);
    assert(first.collectible_flags[4] == 0x04u);
    assert(first.tact_flags == 0x01u && first.triforce_flags == 0x02u &&
           first.symbol_flags == 0x04u);

    // Another player contributes independent monotonic ownership bits.
    second = first;
    second.item_ownership_flags[0] = 0x08u;
    // The raw sample may contain the transient sword receipt bit. The
    // canonical shared reducer must still ignore that reversible bit.
    first.collectible_flags[0] |= 0x01u;
    second.collectible_flags[0] = 0x09u;
    second.tact_flags = 0x10u;
    second.triforce_flags = 0x20u;
    second.symbol_flags = 0x40u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    assert(reducer.canonical.item_ownership_flags[0] == 0x09u);
    assert(reducer.canonical.item_ownership_flags[4] == 0x80u);
    assert(reducer.canonical.collectible_flags[0] == 0x0Au);
    assert(reducer.canonical.collectible_flags[4] == 0x04u);
    assert(reducer.canonical.tact_flags == 0x11u);
    assert(reducer.canonical.triforce_flags == 0x22u);
    assert(reducer.canonical.symbol_flags == 0x44u);

    // Preserve each player's local reversible bits; never resurrect them
    // from a peer's historical sample through OR-merging.
    peer.bytes[0x4CBCu] = 0x01u; // mCollect[0].bit0 is cleared in gameplay
    peer.bytes[0x4CC0u] = 0x02u; // mCollect[4].bit1 is a menu toggle
    bluewake_coop_progress_apply(&reducer.canonical, &peer, read8, write8);
    assert(peer.bytes[0x4C59u] == 0x09u);
    assert(peer.bytes[0x4C5Du] == 0x80u);
    assert(peer.bytes[0x4CBCu] == 0x0Bu);
    assert(peer.bytes[0x4CC0u] == 0x06u);
    assert(peer.bytes[0x4CC5u] == 0x11u);
    assert(peer.bytes[0x4CC6u] == 0x22u);
    assert(peer.bytes[0x4CC7u] == 0x44u);
}

static void test_power_bracelet_pickup_is_shared_to_peer_save(void) {
    static BlueWakeCoopProgress baseline, after_pickup;
    static BlueWakeCoopProgressReducer reducer;
    static FakeMemory peer_memory;
    memset(&baseline, 0, sizeof(baseline));
    memset(&peer_memory, 0, sizeof(peer_memory));
    baseline.ready = 1u;
    baseline.inventory_key_sequence[0] = 40u;
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &baseline);

    BlueWakeCoopPickupReceipt receipt;
    assert(bluewake_coop_world_pickup_receipt_begin(
        0x28u, 0u, 0u, &baseline, &receipt));
    assert(receipt.kind == BLUEWAKE_COOP_PICKUP_RECEIPT_COLLECT_FLAG);
    assert(receipt.flag_byte == 2u && receipt.flag_mask == 0x01u);

    after_pickup = baseline;
    after_pickup.collectible_flags[2] = 0x01u;
    after_pickup.inventory_key_sequence[0] = 41u;
    assert(bluewake_coop_world_pickup_receipt_matches(
        &receipt, &after_pickup, 0u));
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &after_pickup);
    assert((reducer.canonical.collectible_flags[2] & 0x01u) != 0u);

    // The joining save has neither the Bracelet ownership bit nor a selected
    // Bracelet. Shared progress must grant both on its first reconciliation.
    // dSv_player_collect_c::mCollect starts at save offset 0x4CBC.
    assert((peer_memory.bytes[0x4CBEu] & 0x01u) == 0u);
    peer_memory.bytes[0x4C18u] = 0xFFu;
    assert(peer_memory.bytes[0x4C18u] == 0xFFu);
    bluewake_coop_progress_apply(&reducer.canonical, &peer_memory,
                                 read8, write8);
    assert((peer_memory.bytes[0x4CBEu] & 0x01u) != 0u);
    assert(peer_memory.bytes[0x4C18u] == 0x28u);

    // After ownership exists, later syncs preserve the player's equipment
    // choice instead of re-equipping the Bracelet.
    peer_memory.bytes[0x4C18u] = 0x2Eu; // bare hand
    bluewake_coop_progress_apply(&reducer.canonical, &peer_memory,
                                 read8, write8);
    assert(peer_memory.bytes[0x4C18u] == 0x2Eu);

    // No shared bracelet means no equipment grant.
    BlueWakeCoopProgress no_bracelet = {0};
    no_bracelet.ready = 1u;
    peer_memory.bytes[0x4CBEu] = 0u;
    peer_memory.bytes[0x4C18u] = 0xFFu;
    bluewake_coop_progress_apply(&no_bracelet, &peer_memory,
                                 read8, write8);
    assert(peer_memory.bytes[0x4C18u] == 0xFFu);
}

static void test_pickup_receipt_late_join_apply_report_and_reconnect(void) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopProgress owner_baseline;
    static BlueWakeCoopProgress owner_after_pickup;
    static BlueWakeCoopProgress late_joiner;
    static BlueWakeCoopProgress late_joiner_report;
    static FakeMemory late_joiner_save;
    FakeGameplayGate idle_gate = {.idle = true, .checks = 0u};

    memset(&owner_baseline, 0, sizeof(owner_baseline));
    memset(&owner_after_pickup, 0, sizeof(owner_after_pickup));
    memset(&late_joiner, 0, sizeof(late_joiner));
    memset(&late_joiner_report, 0, sizeof(late_joiner_report));
    memset(&late_joiner_save, 0, sizeof(late_joiner_save));
    memset(owner_baseline.item_slots, 0xFF,
           sizeof(owner_baseline.item_slots));
    memset(owner_after_pickup.item_slots, 0xFF,
           sizeof(owner_after_pickup.item_slots));
    memset(late_joiner.item_slots, 0xFF, sizeof(late_joiner.item_slots));
    memset(late_joiner_report.item_slots, 0xFF,
           sizeof(late_joiner_report.item_slots));
    memset(late_joiner_save.bytes + 0x4C44u, 0xFF,
           BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);

    bluewake_coop_progress_reducer_init(&reducer);
    owner_baseline.ready = 1u;
    owner_baseline.inventory_key_sequence[0] = 100u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &owner_baseline);

    // Player 1's earned Bracelet must be backed by a matching pickup receipt
    // before it can become canonical shared ownership.
    BlueWakeCoopPickupReceipt receipt;
    assert(bluewake_coop_world_pickup_receipt_begin(
        0x28u, 0u, 0u, &owner_baseline, &receipt));
    owner_after_pickup = owner_baseline;
    owner_after_pickup.collectible_flags[2] = 0x01u;
    owner_after_pickup.inventory_key_sequence[0] = 101u;
    assert(bluewake_coop_world_pickup_receipt_matches(
        &receipt, &owner_after_pickup, 0u));
    bluewake_coop_progress_reducer_merge(
        &reducer, 0u, &owner_after_pickup);
    assert((reducer.canonical.collectible_flags[2] & 0x01u) != 0u);

    // A genuinely late Player 3 has neither ownership nor equipment. Its
    // first canonical reconciliation grants the persistent gear locally.
    late_joiner.ready = 1u;
    late_joiner.inventory_key_sequence[2] = 1u;
    late_joiner_save.bytes[0x4C18u] = 0xFFu;
    assert((late_joiner_save.bytes[0x4CBEu] & 0x01u) == 0u);
    bluewake_coop_progress_reconcile_when_idle(
        &late_joiner, &reducer.canonical, gameplay_idle_check, &idle_gate,
        &late_joiner_save, read8, write8);
    assert((late_joiner_save.bytes[0x4CBEu] & 0x01u) != 0u);
    assert(late_joiner_save.bytes[0x4C18u] == 0x28u);

    // The joining client reports the now-applied save back to the reducer.
    // It must neither withdraw the owner's receipt nor add a duplicate.
    bluewake_coop_progress_collect(
        &late_joiner_report, &late_joiner_save, read8);
    late_joiner_report.inventory_key_sequence[2] = 2u;
    bluewake_coop_progress_reducer_merge(
        &reducer, 2u, &late_joiner_report);
    assert((reducer.canonical.collectible_flags[2] & 0x01u) != 0u);

    // Simulate the late joiner's reconnect with its persisted local save.
    // Resetting its reducer baseline must preserve canonical ownership and
    // the local equipment selection after the first grant has occurred.
    late_joiner_save.bytes[0x4C18u] = 0x2Eu;
    bluewake_coop_progress_reducer_reset_player(&reducer, 2u);
    late_joiner = late_joiner_report;
    late_joiner.inventory_key_sequence[2] = 3u;
    bluewake_coop_progress_reducer_merge(&reducer, 2u, &late_joiner);
    bluewake_coop_progress_apply(
        &reducer.canonical, &late_joiner_save, read8, write8);
    assert((reducer.canonical.collectible_flags[2] & 0x01u) != 0u);
    assert((late_joiner_save.bytes[0x4CBEu] & 0x01u) != 0u);
    assert(late_joiner_save.bytes[0x4C18u] == 0x2Eu);
}

static void test_persistent_inventory_and_collectibles_apply_to_all_four_players(void) {
    static BlueWakeCoopProgress samples[BLUEWAKE_COOP_PLAYERS];
    static BlueWakeCoopProgressReducer reducer;
    static FakeMemory local_saves[BLUEWAKE_COOP_PLAYERS];
    memset(samples, 0, sizeof(samples));
    memset(local_saves, 0, sizeof(local_saves));
    bluewake_coop_progress_reducer_init(&reducer);

    // Each player's save contributes a different monotonic ownership or
    // collectible bit. The transient mCollect[0].bit0 is deliberately set in
    // player 2's sample and must not become shared progress.
    static const uint8_t ownership_bits[BLUEWAKE_COOP_PLAYERS] = {
        0x01u, 0x08u, 0x10u, 0x20u,
    };
    static const uint8_t collectible_bits[BLUEWAKE_COOP_PLAYERS] = {
        0x02u, 0x09u, 0x10u, 0x20u,
    };
    for (uint8_t player = 0u; player < BLUEWAKE_COOP_PLAYERS; ++player) {
        samples[player].ready = 1u;
        samples[player].inventory_key_sequence[player] =
            (uint64_t)player + 1u;
        samples[player].item_ownership_flags[0] = ownership_bits[player];
        samples[player].collectible_flags[0] = collectible_bits[player];
        bluewake_coop_progress_reducer_merge(
            &reducer, player, &samples[player]);
    }

    assert(reducer.canonical.item_ownership_flags[0] == 0x39u);
    assert(reducer.canonical.collectible_flags[0] == 0x3Au);

    // Every independent PC's save receives the same persistent union, while
    // each preserves its own reversible sword/menu bits.
    for (uint8_t player = 0u; player < BLUEWAKE_COOP_PLAYERS; ++player) {
        local_saves[player].bytes[0x4CBCu] =
            (player & 1u) != 0u ? 0x01u : 0u;
        local_saves[player].bytes[0x4CC0u] = 0x02u;
        bluewake_coop_progress_apply(
            &reducer.canonical, &local_saves[player], read8, write8);
        assert(local_saves[player].bytes[0x4C59u] == 0x39u);
        assert(local_saves[player].bytes[0x4CBCu] ==
               (uint8_t)(0x3Au | ((player & 1u) != 0u ? 0x01u : 0u)));
        assert(local_saves[player].bytes[0x4CC0u] == 0x02u);
    }
}

static void test_sea_map_merge_excludes_clearable_and_unknown_fields(void) {
    static FakeMemory owner = {0};
    static FakeMemory peer = {0};
    static FakeMemory direct_peer = {0};
    static BlueWakeCoopProgress owner_sample;
    static BlueWakeCoopProgress raw_sample;
    static BlueWakeCoopProgressReducer reducer;
    memset(&owner, 0, sizeof(owner));
    memset(&peer, 0, sizeof(peer));
    memset(&direct_peer, 0, sizeof(direct_peer));
    memset(&owner_sample, 0, sizeof(owner_sample));
    memset(&raw_sample, 0, sizeof(raw_sample));
    bluewake_coop_progress_reducer_init(&reducer);

    owner.bytes[0x4CDCu] = 0x80u; // onGetMap(0), acquired chart bit
    owner.bytes[0x4CECu] = 0x80u; // onOpenMap; retail can clear this row
    owner.bytes[0x4CFCu] = 0x40u; // onCompleteMap; retail can clear this row
    owner.bytes[0x4D0Cu] = 0x02u; // mFmapBits: set-only per-island map flag
    owner.bytes[0x4D3Du] = 0x80u; // field_0x71: unknown semantics
    owner.bytes[0x4D4Du] = 0x80u; // field_0x81: retail can clear Triforce bits
    bluewake_coop_progress_collect(&owner_sample, &owner, read8);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &owner_sample);

    // Sanitize at the reducer boundary too: a stale or older peer may send
    // nonzero values in these bytes despite the current collector masking
    // them before serialization.
    raw_sample = owner_sample;
    raw_sample.or_bytes[16u] = 0x80u;
    raw_sample.or_bytes[32u] = 0x40u;
    raw_sample.or_bytes[97u] = 0x80u;
    raw_sample.or_bytes[113u] = 0x80u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &raw_sample);

    // The acquired-chart and island-map bits are monotonic, while explicitly
    // clearable or undocumented fields are excluded from OR canonical state.
    assert(reducer.canonical.or_bytes[0u] == 0x80u);
    assert(reducer.canonical.or_bytes[48u] == 0x02u);
    assert(reducer.canonical.or_bytes[16u] == 0u);
    assert(reducer.canonical.or_bytes[32u] == 0u);
    assert(reducer.canonical.or_bytes[97u] == 0u);
    assert(reducer.canonical.or_bytes[113u] == 0u);

    // Applying a raw incoming structure directly is guarded as well.
    bluewake_coop_progress_apply(&raw_sample, &direct_peer, read8, write8);
    assert(direct_peer.bytes[0x4CECu] == 0u);
    assert(direct_peer.bytes[0x4CFCu] == 0u);
    assert(direct_peer.bytes[0x4D3Du] == 0u);
    assert(direct_peer.bytes[0x4D4Du] == 0u);

    // Applying shared progress leaves local clearable state intact, but adds
    // the acquired chart and island-map flag to this peer.
    peer.bytes[0x4CECu] = 0x04u;
    bluewake_coop_progress_apply(&reducer.canonical, &peer, read8, write8);
    assert(peer.bytes[0x4CDCu] == 0x80u);
    assert(peer.bytes[0x4D0Cu] == 0x02u);
    assert(peer.bytes[0x4CECu] == 0x04u);
    assert(peer.bytes[0x4CFCu] == 0u);
    assert(peer.bytes[0x4D3Du] == 0u);
    assert(peer.bytes[0x4D4Du] == 0u);
}

static void test_syncable_event_bits_keep_korl_spawn_state_local(void) {
    static FakeMemory owner = {0};
    static FakeMemory peer = {0};
    static BlueWakeCoopProgress owner_sample;
    static BlueWakeCoopProgress peer_sample;
    static BlueWakeCoopProgressReducer reducer;
    memset(&owner, 0, sizeof(owner));
    memset(&peer, 0, sizeof(peer));
    memset(&owner_sample, 0, sizeof(owner_sample));
    memset(&peer_sample, 0, sizeof(peer_sample));
    bluewake_coop_progress_reducer_init(&reducer);

    // Event ids encode the save-byte index in the high byte and bit mask in
    // the low byte. RODE_KORL (0x2A08) is per-player ship/spawn state, while
    // the THROWSTONE visibility gate (0x0310) is safe shared progression.
    owner.bytes[0x522Cu + 0x2Au] = 0x08u;
    owner.bytes[0x522Cu + 0x03u] = 0x10u;
    bluewake_coop_progress_collect(&owner_sample, &owner, read8);
    bluewake_coop_progress_collect(&peer_sample, &peer, read8);
    const uint32_t event_index =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        BLUEWAKE_COOP_PROGRESS_STAGES * 33u + 0x2Au;
    assert((owner_sample.or_bytes[event_index] & 0x08u) == 0u);
    const uint32_t throwstone_event_index = event_index - 0x2Au + 0x03u;
    assert((owner_sample.or_bytes[throwstone_event_index] & 0x10u) != 0u);

    bluewake_coop_progress_reducer_merge(&reducer, 0u, &owner_sample);
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &peer_sample);
    bluewake_coop_progress_apply(&reducer.canonical, &peer, read8, write8);
    assert((peer.bytes[0x522Cu + 0x2Au] & 0x08u) == 0u);
    assert((peer.bytes[0x522Cu + 0x03u] & 0x10u) != 0u);

    // A player's own first-ride flag remains intact when shared progress is
    // projected back into that player's save.
    peer.bytes[0x522Cu + 0x2Au] = 0x08u;
    bluewake_coop_progress_apply(&reducer.canonical, &peer, read8, write8);
    assert((peer.bytes[0x522Cu + 0x2Au] & 0x08u) != 0u);
}

static void test_event_flag_mask_matches_audited_full_sync_catalog(void) {
    // Snapshot of the upstream GZLE01 Full-sync mask. This guards every bit,
    // including the LocalOnly RODE_KORL bit, against accidental mask drift.
    static const uint8_t expected_mask[66] = {
        0xBFu, 0xEFu, 0xF9u, 0xDFu, 0xA7u, 0xFFu, 0x4Fu, 0xF7u, 0xFFu, 0x7Fu,
        0xFDu, 0xEFu, 0xFEu, 0xFEu, 0xFFu, 0xFFu, 0xFFu, 0x3Fu, 0xFFu, 0xF8u,
        0xFFu, 0xFFu, 0xFFu, 0xFDu, 0xFFu, 0xFFu, 0xBFu, 0xF5u, 0xEFu, 0xFFu,
        0xFFu, 0xFFu, 0x79u, 0xFFu, 0xFFu, 0x7Fu, 0xFFu, 0xFFu, 0x6Fu, 0xDFu,
        0xF8u, 0x3Fu, 0xF7u, 0xFCu, 0xEFu, 0xFFu, 0xFFu, 0xFEu, 0x7Fu, 0xE7u,
        0xFFu, 0xFFu, 0xEFu, 0xFFu, 0xFFu, 0xFFu, 0xDFu, 0xFFu, 0xFFu, 0xDEu,
        0x01u, 0x0Fu, 0xE6u, 0xF2u, 0x07u, 0x80u,
    };
    static FakeMemory memory;
    static BlueWakeCoopProgress snapshot;
    memset(&memory, 0, sizeof(memory));
    memset(&snapshot, 0, sizeof(snapshot));
    memset(&memory.bytes[0x522Cu], 0xFF, 68u);
    bluewake_coop_progress_collect(&snapshot, &memory, read8);

    const uint32_t event_index =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        BLUEWAKE_COOP_PROGRESS_STAGES * 33u;
    for (uint32_t byte = 0; byte < sizeof(expected_mask); ++byte)
        assert(snapshot.or_bytes[event_index + byte] == expected_mask[byte]);
    assert(snapshot.or_bytes[event_index + 66u] == 0u);
    assert(snapshot.or_bytes[event_index + 67u] == 0u);
}

static void test_shared_boat_boarding_story_flags_converge(void) {
    // The Red Lions boarding event condition is
    // 0x0908 && (0x1980 || !0x0902) || 0x0A80. Seed each required save bit
    // on a different player to prove the reducer can build the condition
    // from independently progressing clients and apply it to every save.
    static FakeMemory players[4];
    static BlueWakeCoopProgress snapshots[4];
    static BlueWakeCoopProgressReducer reducer;
    static const struct { uint8_t event_byte, mask; } flags[4] = {
        {0x09u, 0x08u}, {0x19u, 0x80u}, {0x09u, 0x02u}, {0x0Au, 0x80u},
    };
    memset(players, 0, sizeof(players));
    memset(snapshots, 0, sizeof(snapshots));
    bluewake_coop_progress_reducer_init(&reducer);

    for (uint8_t player = 0; player < 4u; ++player) {
        players[player].bytes[0x522Cu + flags[player].event_byte] =
            flags[player].mask;
        bluewake_coop_progress_collect(&snapshots[player], &players[player],
                                       read8);
        bluewake_coop_progress_reducer_merge(&reducer, player,
                                              &snapshots[player]);
    }

    for (uint8_t player = 0; player < 4u; ++player) {
        bluewake_coop_progress_apply(&reducer.canonical, &players[player],
                                     read8, write8);
        for (uint8_t flag = 0; flag < 4u; ++flag)
            assert((players[player].bytes[0x522Cu + flags[flag].event_byte] &
                    flags[flag].mask) != 0u);
    }
}

static void test_met_korl_is_shared_to_unlock_ship_creation(void) {
    static FakeMemory local;
    static BlueWakeCoopProgress canonical;
    memset(&local, 0, sizeof(local));
    memset(&canonical, 0, sizeof(canonical));
    canonical.ready = 1u;
    const uint32_t event_flags_start =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        BLUEWAKE_COOP_PROGRESS_STAGES * 33u;
    canonical.or_bytes[event_flags_start + 0x08u] = 0x0Fu;
    canonical.or_bytes[event_flags_start + 0x0Fu] = 0xA0u;
    canonical.or_bytes[event_flags_start + 0x24u] = 0x01u;

    // MET_KORL must propagate so the local Red Lions actor's retail create
    // guard can succeed. Other risky story flags remain gated until the local
    // save reaches that prerequisite.
    local.bytes[0x522C + 0x08u] = 0x08u;
    local.bytes[0x522C + 0x0Fu] = 0x01u;
    local.bytes[0x522C + 0x24u] = 0x40u;
    bluewake_coop_progress_apply(&canonical, &local, read8, write8);
    assert((local.bytes[0x522C + 0x0Fu] & 0x80u) != 0u);
    assert((local.bytes[0x522C + 0x08u] & 0x01u) == 0u);
    assert((local.bytes[0x522C + 0x08u] & 0x08u) != 0u);
    assert(local.bytes[0x522C + 0x0Fu] == 0xA1u);
    assert(local.bytes[0x522C + 0x08u] == 0x0Eu);
    assert(local.bytes[0x522C + 0x24u] == 0x40u);

    // Once MET_KORL has propagated, the other gated story bits release too.
    bluewake_coop_progress_apply(&canonical, &local, read8, write8);
    assert(local.bytes[0x522C + 0x0Fu] == 0xA1u);
    assert(local.bytes[0x522C + 0x08u] == 0x0Fu);
    assert(local.bytes[0x522C + 0x24u] == 0x41u);
}

static void test_master_sword_story_flag_waits_for_equipped_master_sword(void) {
    static const uint8_t master_swords[] = {0x39u, 0x3Au, 0x3Eu};
    static FakeMemory local;
    static BlueWakeCoopProgress canonical;
    memset(&local, 0, sizeof(local));
    memset(&canonical, 0, sizeof(canonical));
    canonical.ready = 1u;
    const uint32_t event_flags_start =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        BLUEWAKE_COOP_PROGRESS_STAGES * 33u;
    canonical.or_bytes[event_flags_start + 0x2Du] = 0xB0u;

    // Hero's Sword is not a prerequisite. Keep any locally set event bits,
    // but do not apply the remote 0x2D10 bit or unrelated clear bits.
    local.bytes[0x4C16u] = 0x38u;
    local.bytes[0x522C + 0x2Du] = 0x42u;
    bluewake_coop_progress_apply(&canonical, &local, read8, write8);
    assert(local.bytes[0x522C + 0x2Du] == 0xE2u);

    // Each Master Sword form qualifies when actually equipped.
    for (uint32_t i = 0; i < sizeof(master_swords); ++i) {
        local.bytes[0x4C16u] = master_swords[i];
        bluewake_coop_progress_apply(&canonical, &local, read8, write8);
        assert(local.bytes[0x522C + 0x2Du] == 0xF2u);
    }
}

static void test_ganon_story_flag_waits_for_local_zelda_awakened(void) {
    static FakeMemory local;
    static BlueWakeCoopProgress canonical;
    memset(&local, 0, sizeof(local));
    memset(&canonical, 0, sizeof(canonical));
    canonical.ready = 1u;
    const uint32_t event_flags_start =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        BLUEWAKE_COOP_PROGRESS_STAGES * 33u;
    canonical.or_bytes[event_flags_start + 0x38u] = 0xA4u;

    // Without local ZELDA_AWAKENED, hold back only 0x3804 and preserve local
    // bits plus unrelated canonical bits in the same byte.
    local.bytes[0x522C + 0x38u] = 0x11u;
    bluewake_coop_progress_apply(&canonical, &local, read8, write8);
    assert(local.bytes[0x522C + 0x38u] == 0xB1u);

    // A local ZELDA_AWAKENED bit releases the remote 0x3804 flag.
    local.bytes[0x522C + 0x2Du] = 0x02u;
    bluewake_coop_progress_apply(&canonical, &local, read8, write8);
    assert(local.bytes[0x522C + 0x38u] == 0xB5u);
}

static void test_content_hash_ignores_per_client_metadata(void) {
    BlueWakeCoopProgress first = {0};
    first.ready = 1u;
    first.or_bytes[10] = 0x20u;
    first.item_slots[3] = 0x27u;
    first.stage_keys[4] = 2u;
    first.rupees = 123u;
    first.switch_stage_name[0] = 'D';
    first.switch_save_slot = 4u;
    first.zone_switches[2][1] = 0x0100u;

    BlueWakeCoopProgress second = first;
    second.item_slot_dirty_mask = 1u << 3;
    second.stage_key_dirty_mask = 1u << 4;
    second.inventory_key_sequence[0] = 42u;
    second.inventory_key_sequence[2] = 109u;
    second.rupees_dirty = 1u;
    second.bag_dirty_mask = 0x100u;
    second.resource_dirty_mask = 0x03u;
    second.switch_sample_ready = 1u;

    assert(bluewake_coop_progress_content_hash(&first) != 0u);
    assert(bluewake_coop_progress_content_hash(&first) ==
           bluewake_coop_progress_content_hash(&second));
    assert(bluewake_coop_progress_content_equal(&first, &second));

    second = first;
    second.or_bytes[10] ^= 0x01u;
    assert(bluewake_coop_progress_content_hash(&first) !=
           bluewake_coop_progress_content_hash(&second));
    assert(!bluewake_coop_progress_content_equal(&first, &second));
    second = first;
    second.zone_switches[2][1] ^= 0x0001u;
    assert(bluewake_coop_progress_content_hash(&first) !=
           bluewake_coop_progress_content_hash(&second));
    assert(!bluewake_coop_progress_content_equal(&first, &second));
    second = first;
    second.ready = 0u;
    assert(!bluewake_coop_progress_content_equal(&first, &second));
    assert(!bluewake_coop_progress_content_equal(NULL, &first));
}

static void test_progress_sequence_restarts_with_new_connection_epoch(void) {
    static FakeMemory memory;
    static BlueWakeCoopProgress before_restart;
    static BlueWakeCoopProgress after_restart;
    memset(&memory, 0, sizeof(memory));
    memset(&before_restart, 0, sizeof(before_restart));
    memset(&after_restart, 0, sizeof(after_restart));

    bluewake_coop_progress_set_source_epoch(41u);
    bluewake_coop_progress_collect(&before_restart, &memory, read8);
    bluewake_coop_progress_set_source_epoch(42u);
    bluewake_coop_progress_collect(&after_restart, &memory, read8);
    assert(before_restart.inventory_key_sequence[0] != 0u);
    assert(after_restart.inventory_key_sequence[0] >
           before_restart.inventory_key_sequence[0]);
    assert((before_restart.inventory_key_sequence[0] >> 32u) == 41u);
    assert((after_restart.inventory_key_sequence[0] >> 32u) == 42u);

    // Restore the standalone-test default for callers that follow this test.
    bluewake_coop_progress_set_source_epoch(0u);
}

static void test_authoritative_latching_switch_enters_canonical_stage_state(void) {
    static const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] =
        {'M', '_', 'N', 'e', 'w', 'D', '2', 0};
    static BlueWakeCoopProgressReducer reducer;
    bluewake_coop_progress_reducer_init(&reducer);

    uint8_t switch_id = 0xFFu;
    uint8_t room = 0xFFu;
    for (uint16_t candidate = 0x80u; candidate < 0xC0u &&
         switch_id == 0xFFu; ++candidate) {
        for (uint8_t candidate_room = 0u; candidate_room < 64u;
             ++candidate_room) {
            if (bluewake_coop_progress_switch_is_latching(
                    stage, (uint8_t)candidate, candidate_room)) {
                switch_id = (uint8_t)candidate;
                room = candidate_room;
                break;
            }
        }
    }
    assert(switch_id != 0xFFu && room < 64u);
    assert(bluewake_coop_progress_reducer_project_latching_switch(
        &reducer, stage, switch_id, room));

    BlueWakeCoopProgress projected = {0};
    bluewake_coop_progress_reducer_select_stage_switches(
        &reducer, stage, &projected);
    assert(bluewake_coop_progress_switch_is_set(
        &projected, switch_id, room));
    assert(reducer.switch_stage_count == 1u);
    assert(!bluewake_coop_progress_reducer_project_latching_switch(
        &reducer, stage, 0xF0u, room));
    assert(!bluewake_coop_progress_reducer_project_latching_switch(
        &reducer, (const uint8_t*)"Unknown", switch_id, room));
    assert(bluewake_coop_progress_reducer_project_latching_switch(
        &reducer, stage, switch_id, room));
    assert(reducer.switch_stage_count == 1u);

    uint8_t memory_switch_id = 0xFFu;
    for (uint16_t candidate = 1u; candidate < 0x80u &&
         memory_switch_id == 0xFFu; ++candidate) {
        if (bluewake_coop_progress_switch_is_latching(
                stage, (uint8_t)candidate, 0u))
            memory_switch_id = (uint8_t)candidate;
    }
    assert(memory_switch_id != 0xFFu);
    assert(bluewake_coop_progress_reducer_project_latching_switch(
        &reducer, stage, memory_switch_id, 0u));
    const uint32_t memory_switch_index =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET + 3u * 33u + 4u +
        (memory_switch_id >> 3u);
    assert((reducer.canonical.or_bytes[memory_switch_index] &
            (uint8_t)(1u << (7u - (memory_switch_id & 7u)))) != 0u);
}

static void test_stale_progress_frame_cannot_reassert_latching_switch(void) {
    static const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] =
        {'M', '_', 'N', 'e', 'w', 'D', '2', 0};
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress newest = {0};
    BlueWakeCoopProgress stale = {0};
    bluewake_coop_progress_reducer_init(&reducer);

    uint8_t switch_id = 0xFFu;
    uint8_t room = 0u;
    for (uint16_t candidate = 0x80u; candidate < 0xC0u; ++candidate) {
        for (uint8_t candidate_room = 0u; candidate_room < 64u;
             ++candidate_room) {
            if (bluewake_coop_progress_switch_is_latching(
                    stage, (uint8_t)candidate, candidate_room)) {
                switch_id = (uint8_t)candidate;
                room = candidate_room;
                break;
            }
        }
        if (switch_id != 0xFFu)
            break;
    }
    assert(switch_id != 0xFFu);

    newest.ready = 1u;
    newest.inventory_key_sequence[0] = 2u;
    newest.switch_sample_ready = 1u;
    newest.switch_save_slot = 3u;
    memcpy(newest.switch_stage_name, stage, sizeof(stage));
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &newest);

    stale = newest;
    stale.inventory_key_sequence[0] = 1u;
    assert(bluewake_coop_progress_project_authoritative_switch(
        &stale, switch_id, room));
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &stale);

    BlueWakeCoopProgress selected = {0};
    bluewake_coop_progress_reducer_select_stage_switches(
        &reducer, stage, &selected);
    assert(!bluewake_coop_progress_switch_is_set(
        &selected, switch_id, room));
}

static void test_loaded_save_seeds_first_canonical_progress(void) {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopProgress loaded_save = {0};
    BlueWakeCoopTransform scene = {.active = 1u, .room = 0};
    bluewake_coop_progress_reducer_init(&reducer);
    loaded_save.ready = 1u;
    loaded_save.stage_keys[3] = 2u;
    loaded_save.rupees = 100u;

    memcpy(scene.stage_name, "Name", 4u);
    if (bluewake_coop_transform_has_gameplay_scene(&scene))
        bluewake_coop_progress_reducer_merge(&reducer, 0u, &loaded_save);
    assert(reducer.canonical.ready == 0u);

    memset(scene.stage_name, 0, sizeof(scene.stage_name));
    memcpy(scene.stage_name, "M_NewD2", 7u);
    if (bluewake_coop_transform_has_gameplay_scene(&scene))
        bluewake_coop_progress_reducer_merge(&reducer, 0u, &loaded_save);
    assert(reducer.canonical.ready == 1u);
    assert(reducer.canonical.stage_keys[3] == 2u);
    assert(reducer.canonical.rupees == 100u);

    // A title-screen transition sends a temporary zeroed save with dirty
    // rupees. It must not be merged into an already seeded canonical wallet.
    BlueWakeCoopProgress title_save = {0};
    title_save.ready = 1u;
    title_save.rupees_dirty = 1u;
    memset(scene.stage_name, 0, sizeof(scene.stage_name));
    memcpy(scene.stage_name, "Name", 4u);
    if (bluewake_coop_transform_has_gameplay_scene(&scene))
        bluewake_coop_progress_reducer_merge(&reducer, 0u, &title_save);
    assert(reducer.canonical.rupees == 100u);

    // A late joiner's first title sample must not establish a zero baseline;
    // their loaded 100-rupee save is a baseline, not a +100 pickup delta.
    if (bluewake_coop_transform_has_gameplay_scene(&scene))
        bluewake_coop_progress_reducer_merge(&reducer, 1u, &title_save);
    assert((reducer.rupees_seen_mask & (1u << 1u)) == 0u);
    memset(scene.stage_name, 0, sizeof(scene.stage_name));
    memcpy(scene.stage_name, "sea", 4u);
    BlueWakeCoopProgress late_joiner = {0};
    late_joiner.ready = 1u;
    late_joiner.rupees = 100u;
    late_joiner.rupees_dirty = 1u;
    late_joiner.stage_keys[3] = 0u;
    if (bluewake_coop_transform_has_gameplay_scene(&scene))
        bluewake_coop_progress_reducer_merge(&reducer, 1u, &late_joiner);
    assert(reducer.canonical.rupees == 100u);

    assert(reducer.canonical.stage_keys[3] == 2u);
}

int main(void) {
    test_loaded_save_seeds_first_canonical_progress();
    test_beedle_trade_reducer();
    test_resource_delta_uses_capacity_from_same_snapshot();
    test_content_hash_ignores_per_client_metadata();
    test_item_ownership_and_monotonic_collectibles();
    test_power_bracelet_pickup_is_shared_to_peer_save();
    test_pickup_receipt_late_join_apply_report_and_reconnect();
    test_boss_key_stage_flag_shared_and_stage_local();
    test_dungeon_map_and_compass_stage_flags_share();
    test_sea_map_merge_excludes_clearable_and_unknown_fields();
    test_syncable_event_bits_keep_korl_spawn_state_local();
    test_event_flag_mask_matches_audited_full_sync_catalog();
    test_shared_boat_boarding_story_flags_converge();
    test_met_korl_is_shared_to_unlock_ship_creation();
    test_master_sword_story_flag_waits_for_equipped_master_sword();
    test_ganon_story_flag_waits_for_local_zelda_awakened();
    static BlueWakeCoopProgress switch_probe;
    switch_probe.switch_sample_ready = 1u;
    switch_probe.switch_save_slot = 3u;
    const uint8_t dragon_roost_switch_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] =
        {'M', '_', 'N', 'e', 'w', 'D', '2', 0};
    memcpy(switch_probe.switch_stage_name, dragon_roost_switch_stage,
           sizeof(dragon_roost_switch_stage));
    assert(bluewake_coop_progress_stage_mapping_is_valid(
        dragon_roost_switch_stage, 3u));
    assert(!bluewake_coop_progress_stage_mapping_is_valid(
        dragon_roost_switch_stage, 4u));
    const uint32_t memory_switch_index =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET + 3u * 33u + 4u +
        (0x3Fu >> 3);
    switch_probe.or_bytes[memory_switch_index] = 0x01u;
    assert(bluewake_coop_progress_switch_is_set(&switch_probe, 0x3Fu, 0u));
    assert(!bluewake_coop_progress_switch_is_set(&switch_probe, 0x3Eu, 0u));
    // A matching save slot alone is insufficient: every query must be
    // qualified by the sample's exact generated stage and switch mask.
    switch_probe.dan_switches[0] = 1u << 31;
    assert(!bluewake_coop_progress_switch_is_set(&switch_probe, 0x9Fu, 0u));
    switch_probe.zone_switches[6][0] = 1u;
    assert(!bluewake_coop_progress_switch_is_set(&switch_probe, 0xC0u, 6u));
    assert(!bluewake_coop_progress_switch_is_set(&switch_probe, 0xEFu, 64u));
    assert(!bluewake_coop_progress_switch_is_set(&switch_probe, 0xF0u, 0u));
    memset(switch_probe.switch_stage_name, 0, sizeof(switch_probe.switch_stage_name));
    assert(!bluewake_coop_progress_switch_is_set(&switch_probe, 0x3Fu, 0u));
    const uint8_t unknown_switch_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] =
        {'N', 'o', 'S', 't', 'a', 'g', 'e', 0};
    assert(!bluewake_coop_progress_stage_mapping_is_valid(
        unknown_switch_stage, 0u));
    assert(!bluewake_coop_progress_switch_is_latching(
        unknown_switch_stage, 0x10u, 0u));
    assert(!bluewake_coop_progress_switch_is_latching(
        unknown_switch_stage, 0xC0u, 64u));
    assert(!bluewake_coop_progress_switch_is_latching(
        unknown_switch_stage, 0xF0u, 0u));

    static FakeMemory source, peer;
    memset(&source.bytes[0x4C44], 0xFF, BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);
    memset(&peer.bytes[0x4C44], 0xFF, BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);
    memset(&source.bytes[0x4C7E], 0xFF,
           BLUEWAKE_COOP_PROGRESS_BAG_ITEMS);
    memset(&peer.bytes[0x4C7E], 0xFF,
           BLUEWAKE_COOP_PROGRESS_BAG_ITEMS);
    source.bytes[0x4C44] = 0x20u;
    source.bytes[0x4C4C] = 0x23u; // standard Picto Box
    source.bytes[0x4C50] = 0x27u; // basic Bow
    source.bytes[0x4C52] = 0x51u; // bottle 1 contains red potion
    source.bytes[0x4C5B] = 0x01;       // Wind Waker ownership bit
    source.bytes[0x4C59] = 0x01u;      // mGetItem ownership-history byte
    source.bytes[0x4CBC] = 0xFFu;      // mCollect[0], one bit is non-monotonic
    source.bytes[0x4CC0] = 0xFFu;      // mCollect[4], one bit is a menu toggle
    source.bytes[0x4CC5] = 0x12u;      // mTact
    source.bytes[0x4CC6] = 0x34u;      // mTriforce
    source.bytes[0x4CC7] = 0x56u;      // mSymbol
    source.bytes[0x4D0C] = 0x01;       // sea-sector visited
    source.bytes[0x4F88 + 3 * 36] = 0x02; // static stage mTbox chest-open bits
    source.bytes[0x53A4] = 3;          // active stage ID
    source.bytes[0x5380] = 0x04;       // unsaved active-stage mTbox chest bit
    source.bytes[0x5380 + 33] = 0x08;  // active-stage important flag
    source.bytes[0x4C08] = 0;
    source.bytes[0x4C09] = 0x0C;       // max health
    source.bytes[0x4C1A] = 1;          // wallet capacity
    source.bytes[0x4C0A] = 5;          // current health: intentionally local
    source.bytes[0x4C0C] = 0x00;
    source.bytes[0x4C0D] = 250;        // shared rupee baseline
    source.bytes[0x4C7E] = 0x10u;      // spoils-bag item in slot zero
    source.bytes[0x4CA4] = 2u;
    source.bytes[0x4C7F] = 0x45u;      // second bag-0 trade-good slot
    source.bytes[0x4CA5] = 3u;
    source.bytes[0x4C9C] = 0x01u;      // ever owned a spoils item
    source.bytes[0x4C71] = 20u;        // arrows
    source.bytes[0x4C72] = 10u;        // bombs
    source.bytes[0x4C1C] = 8u;         // magic
    source.bytes[0x4C1B] = 16u;        // maximum magic
    source.bytes[0x4C77] = 40u;        // maximum arrows
    source.bytes[0x4C78] = 30u;        // maximum bombs
    source.bytes[0x4F88 + 3 * 36 + 32] = 2; // small keys: not monotonic
    source.bytes[0x4F88 + 2 * 36 + 32] = 1;
    source.bytes[0x5380 + 32] = 3; // active stage working key count
    for (uint8_t stage = 0; stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
        for (uint8_t switch_byte = 0; switch_byte < 16u; ++switch_byte)
            source.bytes[0x4F88 + (uint32_t)stage * 36u + 4u + switch_byte] = 0xFFu;
    }
    for (uint8_t switch_byte = 0; switch_byte < 16u; ++switch_byte)
        source.bytes[0x5380 + 4u + switch_byte] = 0xFFu;
    source.bytes[0x522C] = 0x41u; // safe story bit plus LocalOnly bit
    source.bytes[0x522C + 0x0Au] = 0x02u; // LocalOnly: endless night
    source.bytes[0x522C + 0x0Fu] = 0x80u; // risky Story flag remains shared
    source.bytes[0x522C + 0x42u] = 0xFFu; // unnamed event-bit gap
    source.bytes[0x522C + 0x43u] = 0xFFu; // unnamed event-bit gap
    source.bytes[0x5296] = 0xFFu; // unclassified byte in the event-bit gap
    memset(&source.bytes[0x52CB], 0xFF, 6u); // warp-jar registers, mask 0x07
    memset(&source.bytes[0x5D60], 0xFF, 8u); // temporary event state: local

    static BlueWakeCoopProgress first, second, canonical;
    static BlueWakeCoopProgressReducer reducer;
    bluewake_coop_progress_reducer_init(&reducer);
#if defined(BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED) && \
    BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED
    // Retail dSv_info_c layout: mDan at +0x79C, mZone[32] at +0x7A8;
    // each zone carries roomNo then three big-endian 16-bit switch words.
    const uint8_t cave01_name[8] = {'C','a','v','e','0','1',0,0};
    const uint8_t cave02_name[8] = {'C','a','v','e','0','2',0,0};
    const uint8_t dragon_roost_name[8] = {'M','_','N','e','w','D','2',0};
    static FakeMemory switch_source, switch_peer;
    const uint32_t dan_address = 0x53A4u;
    switch_source.bytes[dan_address] = 12u; // Cave01's save slot
    switch_source.bytes[dan_address + 4u + 3u] = 0x01u; // safe dan bit 0
    const uint32_t zone0 = 0x53B0u;
    switch_source.bytes[zone0] = 0u;
    switch_source.bytes[zone0 + 2u + 4u] = 0x00u;
    switch_source.bytes[zone0 + 2u + 5u] = 0x10u; // allowed room switch
    static BlueWakeCoopProgress switch_sample;
    bluewake_coop_progress_collect_stage_switches(
        &switch_sample, cave01_name, &switch_source, read8);
    assert(switch_sample.switch_sample_ready == 1u);
    assert(switch_sample.switch_save_slot == 12u);
    assert(switch_sample.dan_switches[0] == 1u);
    switch_sample.ready = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &switch_sample);
    bluewake_coop_progress_reducer_select_stage_switches(
        &reducer, cave01_name, &canonical);
    assert(canonical.switch_sample_ready == 1u);
    assert(canonical.dan_switches[0] == 1u);
    assert(bluewake_coop_progress_switch_is_set(&canonical, 0x80u, 0u));
    switch_peer.bytes[dan_address] = 12u;
    bluewake_coop_progress_apply_stage_switches(
        &canonical, cave01_name, &switch_peer, read8, write8);
    assert(switch_peer.bytes[dan_address + 7u] == 1u);

    static BlueWakeCoopProgress zone_sample;
    bluewake_coop_progress_collect_stage_switches(
        &zone_sample, cave02_name, &switch_source, read8);
    assert(zone_sample.switch_sample_ready == 1u);
    assert(zone_sample.switch_save_slot == 12u);
    assert(zone_sample.zone_switches[0][2] == 0x10u);
    assert(bluewake_coop_progress_switch_is_set(&zone_sample, 0xE4u, 0u));
    assert(!bluewake_coop_progress_switch_is_set(&zone_sample, 0xE4u, 1u));
    zone_sample.ready = 1u;
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &zone_sample);
    bluewake_coop_progress_reducer_select_stage_switches(
        &reducer, cave02_name, &canonical);
    switch_peer.bytes[zone0] = 0u;
    bluewake_coop_progress_apply_stage_switches(
        &canonical, cave02_name, &switch_peer, read8, write8);
    assert(switch_peer.bytes[zone0 + 7u] == 0x10u);

    // A shared room switch must be projected even if the receiving save has
    // never allocated that room. Retail dSv_zone_c::init clears the entire
    // 0x4C-byte slot before assigning mRoomNo.
    static FakeMemory missing_room_peer;
    memset(&missing_room_peer, 0xA5, sizeof(missing_room_peer));
    for (uint32_t entry = 0; entry < 32u; ++entry)
        missing_room_peer.bytes[zone0 + entry * 0x4Cu] = 0xFFu;
    missing_room_peer.bytes[zone0 + 1u] = 0xFFu;
    bluewake_coop_progress_apply_stage_switches(
        &canonical, cave02_name, &missing_room_peer, read8, write8);
    assert(missing_room_peer.bytes[zone0] == 0u);
    assert(missing_room_peer.bytes[zone0 + 7u] == 0x10u);
    assert(missing_room_peer.bytes[zone0 + 1u] == 0u);
    assert(missing_room_peer.bytes[zone0 + 8u] == 0u);
    assert(missing_room_peer.bytes[zone0 + 0x4Bu] == 0u);

    // If the save's 32 zone slots are occupied, preserve every existing
    // room rather than evicting one to make room for a projected switch.
    static FakeMemory full_zone_peer;
    memset(&full_zone_peer, 0x5A, sizeof(full_zone_peer));
    for (uint32_t entry = 0; entry < 32u; ++entry)
        full_zone_peer.bytes[zone0 + entry * 0x4Cu] = (uint8_t)(entry + 1u);
    uint8_t original_full_zone[32];
    for (uint32_t entry = 0; entry < 32u; ++entry)
        original_full_zone[entry] =
            full_zone_peer.bytes[zone0 + entry * 0x4Cu];
    assert(!bluewake_coop_progress_apply_stage_switches(
        &canonical, cave02_name, &full_zone_peer, read8, write8));
    for (uint32_t entry = 0; entry < 32u; ++entry)
        assert(full_zone_peer.bytes[zone0 + entry * 0x4Cu] ==
               original_full_zone[entry]);

    // The canonical frame remains the retry source. If retail later frees a
    // record, the next per-frame projection must allocate it and apply the
    // still-missing room switch without disturbing the other 31 rooms.
    const uint32_t newly_free_entry = 31u;
    const uint32_t newly_free_base = zone0 + newly_free_entry * 0x4Cu;
    memset(full_zone_peer.bytes + newly_free_base, 0, 0x4Cu);
    full_zone_peer.bytes[newly_free_base] = 0xFFu;
    assert(bluewake_coop_progress_apply_stage_switches(
        &canonical, cave02_name, &full_zone_peer, read8, write8));
    assert((int8_t)full_zone_peer.bytes[newly_free_base] == 0);
    assert(full_zone_peer.bytes[newly_free_base + 7u] == 0x10u);
    for (uint32_t entry = 0; entry < newly_free_entry; ++entry)
        assert(full_zone_peer.bytes[zone0 + entry * 0x4Cu] ==
               original_full_zone[entry]);

    // The retail M_NewD2 room-6 Door10 shutter uses memory switch 0x3F.
    // Confirm the ISO-derived save-slot table and the normal progress sampler
    // preserve it in the correct stage/bit order for door synchronization.
    switch_source.bytes[0x53A4u] = 3u;
    switch_source.bytes[0x5380u + 4u + (0x3Fu >> 3)] |= 0x01u;
    static BlueWakeCoopProgress projected_door_switch;
    projected_door_switch.switch_sample_ready = 1u;
    projected_door_switch.switch_save_slot = 3u;
    projected_door_switch.ready = 1u;
    memcpy(projected_door_switch.switch_stage_name, dragon_roost_name,
           sizeof(dragon_roost_name));
    assert(bluewake_coop_progress_project_authoritative_switch(
        &projected_door_switch, 0x3Cu, 0u));
    assert(bluewake_coop_progress_switch_is_set(
        &projected_door_switch, 0x3Cu, 0u));
    assert(!bluewake_coop_progress_project_authoritative_switch(
        &projected_door_switch, 0xF0u, 0u));
    static FakeMemory projected_door_peer;
    projected_door_peer.bytes[0x53A4u] = 3u;
    bluewake_coop_progress_apply(&projected_door_switch,
                                 &projected_door_peer, read8, write8);
    assert((projected_door_peer.bytes[0x5380u + 4u + (0x3Cu >> 3)] &
            (1u << (7u - (0x3Cu & 7u)))) != 0u);
    assert((projected_door_peer.bytes[0x4F88u + 3u * 36u + 4u +
                                      (0x3Cu >> 3)] &
            (1u << (7u - (0x3Cu & 7u)))) != 0u);

    // SWHEAVY type-2 placements have a distinct stage-scoped allowlist.
    // Their absolute value must clear both saved and active state, while the
    // same switch number in an unrelated stage remains rejected.
    static FakeMemory toggled_peer;
    const uint32_t toggle_saved =
        0x4F88u + 15u * 36u + 4u + (0x08u >> 3);
    const uint32_t toggle_live = 0x5380u + 4u + (0x08u >> 3);
    const uint8_t toggle_mask = (uint8_t)(1u << (7u - (0x08u & 7u)));
    const uint8_t k_test2_name[BLUEWAKE_COOP_STAGE_NAME_SIZE] =
        {'K', '_', 'T', 'e', 's', 't', '2', 0};
    assert(bluewake_coop_progress_switch_is_toggle(
        k_test2_name, 0x08u, 0u));
    assert(bluewake_coop_progress_switch_is_toggle(
        k_test2_name, 0x09u, 0u));
    assert(!bluewake_coop_progress_switch_is_latching(
        k_test2_name, 0x08u, 0u));
    assert(!bluewake_coop_progress_switch_is_toggle(
        dragon_roost_name, 0x08u, 0u));
    toggled_peer.bytes[0x53A4u] = 15u;
    toggled_peer.bytes[toggle_saved] = toggle_mask;
    toggled_peer.bytes[toggle_live] = toggle_mask;
    assert(bluewake_coop_progress_apply_authoritative_switch_value(
        k_test2_name, 0x08u, 0u, false, &toggled_peer, read8, write8));
    assert((toggled_peer.bytes[toggle_saved] & toggle_mask) == 0u);
    assert((toggled_peer.bytes[toggle_live] & toggle_mask) == 0u);
    assert(bluewake_coop_progress_apply_authoritative_switch_value(
        k_test2_name, 0x08u, 0u, true, &toggled_peer, read8, write8));
    assert((toggled_peer.bytes[toggle_saved] & toggle_mask) != 0u);
    assert((toggled_peer.bytes[toggle_live] & toggle_mask) != 0u);
    assert(!bluewake_coop_progress_apply_authoritative_switch_value(
        dragon_roost_name, 0x08u, 0u, false, &toggled_peer, read8, write8));

    // Movebox submits memory and room bits as one actor-bound pair. Exercise
    // switch1=0x15 with the retail room switch2=0xD2 in room 6.
    static FakeMemory movebox_peer;
    memset(&movebox_peer, 0, sizeof(movebox_peer));
    movebox_peer.bytes[0x53A4u] = 12u;
    const uint32_t movebox_saved_memory = 0x4F88u + 12u * 36u + 4u;
    const uint32_t movebox_live_memory = 0x5384u;
    const uint32_t movebox_zone = 0x53B0u;
    for (uint32_t entry = 0; entry < 32u; ++entry)
        movebox_peer.bytes[movebox_zone + entry * 0x4Cu] = 0xFFu;
    movebox_peer.bytes[movebox_zone] = 6u;
    assert(bluewake_coop_progress_apply_movebox_path_switch_pair(
        cave01_name, 0x15u, true, 0xD2u, true, true, 6u,
        &movebox_peer, read8, write8));
    const uint8_t movebox_memory_mask =
        (uint8_t)(1u << (7u - (0x15u & 7u)));
    assert((movebox_peer.bytes[movebox_saved_memory + (0x15u >> 3u)] &
            movebox_memory_mask) != 0u);
    assert((movebox_peer.bytes[movebox_live_memory + (0x15u >> 3u)] &
            movebox_memory_mask) != 0u);
    assert((movebox_peer.bytes[movebox_zone + 5u] & 0x04u) != 0u);

    // A missing room record represents false. Clearing switch2 must still
    // apply switch1 instead of rejecting the entire atomic pair.
    static FakeMemory absent_movebox_room;
    memset(&absent_movebox_room, 0, sizeof(absent_movebox_room));
    absent_movebox_room.bytes[0x53A4u] = 12u;
    for (uint32_t entry = 0; entry < 32u; ++entry)
        absent_movebox_room.bytes[movebox_zone + entry * 0x4Cu] = 0xFFu;
    assert(bluewake_coop_progress_apply_movebox_path_switch_pair(
        cave01_name, 0x15u, true, 0xD2u, false, true, 6u,
        &absent_movebox_room, read8, write8));
    assert((absent_movebox_room.bytes[movebox_saved_memory + (0x15u >> 3u)] &
            movebox_memory_mask) != 0u);
    assert((absent_movebox_room.bytes[movebox_live_memory + (0x15u >> 3u)] &
            movebox_memory_mask) != 0u);
    for (uint32_t entry = 0; entry < 32u; ++entry)
        assert(absent_movebox_room.bytes[movebox_zone + entry * 0x4Cu] ==
               0xFFu);

    static BlueWakeCoopProgress dragon_roost_sample;
    bluewake_coop_progress_collect(&dragon_roost_sample, &switch_source, read8);
    bluewake_coop_progress_collect_stage_switches(
        &dragon_roost_sample, dragon_roost_name, &switch_source, read8);
    assert(dragon_roost_sample.switch_save_slot == 3u);
    assert(bluewake_coop_progress_switch_is_set(
        &dragon_roost_sample, 0x3Fu, 6u));
    assert(!bluewake_coop_progress_switch_is_set(
        &dragon_roost_sample, 0x3Eu, 6u));
    bluewake_coop_progress_reducer_init(&reducer);
#endif
    bluewake_coop_progress_collect(&first, &source, read8);
    // The reducer's Beedle sale goods live in bag 0; assert the actual save
    // capture path carries the selected item and its count into that bag.
    assert(first.bag_items[1] == 0x45u && first.bag_counts[1] == 3u);
    assert(first.inventory_key_sequence[0] != 0u &&
           first.inventory_key_sequence[0] == first.inventory_key_sequence[3]);
    // The legacy reducer cases below deliberately mutate a captured snapshot
    // in place; keep them unversioned and exercise ordering in its own test.
    memset(first.inventory_key_sequence, 0,
           sizeof(first.inventory_key_sequence));
    assert(first.item_ownership_flags[0] == 0x01u);
    assert(first.item_ownership_flags[2] == 0x01u);
    assert(first.collectible_flags[0] == 0xFEu);
    assert(first.collectible_flags[4] == 0xFDu);
    assert(first.tact_flags == 0x12u);
    assert(first.triforce_flags == 0x34u);
    assert(first.symbol_flags == 0x56u);
    assert(first.or_bytes[48] == 0x01); // 4D0C sea-sector byte
    const uint32_t event_flags_start =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET + 16u * 33u;
    assert(first.or_bytes[event_flags_start] == 0x01u);
    assert(first.or_bytes[event_flags_start + 0x0Au] == 0u);
    assert(first.or_bytes[event_flags_start + 0x0Fu] == 0x80u);
    assert(first.or_bytes[event_flags_start + 0x42u] == 0u);
    assert(first.or_bytes[event_flags_start + 0x43u] == 0u);
    assert(first.or_bytes[event_flags_start + 68u] == 0u);
    for (uint32_t i = 0; i < 6u; ++i)
        assert(first.or_bytes[event_flags_start + 69u + i] == 0x07u);
    for (uint32_t i = 0; i < 8u; ++i)
        assert(first.or_bytes[event_flags_start + 75u + i] == 0u);
    const uint32_t stage3_start =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET + 3u * 33u;
    assert(first.or_bytes[stage3_start] == 0x06);
    // Treasure-chest opened bits are dSv_memBit_c::mTbox in each stage's
    // 36-byte record. Keep an explicit assertion separate from the active
    // stage working-copy bit so future masks cannot silently drop chest state.
    assert((first.or_bytes[stage3_start] & 0x02u) != 0u);
    assert((first.or_bytes[stage3_start] & 0x04u) != 0u);
    assert(first.or_bytes[stage3_start + 32u] == 0x08);
    for (uint8_t stage = 0; stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
        const uint32_t stage_start =
            BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
            (uint32_t)stage * 33u;
        for (uint8_t switch_byte = 0; switch_byte < 16u; ++switch_byte) {
            uint8_t expected = 0xFFu;
            for (uint8_t bit = 0; bit < 8u; ++bit) {
                const uint8_t switch_id = (uint8_t)(switch_byte * 8u + bit);
                if ((bluewake_coop_memory_switch_exclusions[stage][switch_id >> 3] &
                     (uint8_t)(1u << (switch_id & 7u))) != 0u)
                    expected &= (uint8_t)~(0x80u >> bit);
            }
            assert(first.or_bytes[stage_start + 4u + switch_byte] == expected);
        }
    }
    assert(first.stage_keys[2] == 1u && first.stage_keys[3] == 3u);
    assert(first.maximum_health == 12u && first.capacities[0] == 1u);

    peer.bytes[0x4C5C] = 0x04;
    peer.bytes[0x4D0C] = 0x02;
    peer.bytes[0x4C08] = 0;
    peer.bytes[0x4C09] = 0x10;
    peer.bytes[0x4C0C] = 0;
    peer.bytes[0x4C0D] = 250;
    peer.bytes[0x4C7E] = 0x10u;
    peer.bytes[0x4CA4] = 2u;
    peer.bytes[0x4C9D] = 0x04u;        // ever owned bait
    peer.bytes[0x4C71] = 20u;
    peer.bytes[0x4C72] = 10u;
    peer.bytes[0x4C1C] = 8u;
    peer.bytes[0x4C1B] = 16u;
    peer.bytes[0x4C77] = 40u;
    peer.bytes[0x4C78] = 30u;
    peer.bytes[0x4C1A] = 2;
    peer.bytes[0x4C4C] = 0x26u; // Deluxe Picto Box
    peer.bytes[0x4C50] = 0x36u; // Bow with Light Arrows
    peer.bytes[0x4C52] = 0x51u; // same starting bottle contents as player 1
    peer.bytes[0x53A4] = 3;
    peer.bytes[0x4F88 + 2 * 36 + 32] = 2;
    peer.bytes[0x5380 + 32] = 4;
    bluewake_coop_progress_collect(&second, &peer, read8);
    memset(second.inventory_key_sequence, 0,
           sizeof(second.inventory_key_sequence));
    second.item_slot_dirty_mask = (1u << 12) | (1u << 14);
    second.stage_key_dirty_mask = (1u << 2) | (1u << 3);
    // Both clients initially have the same save. Their first snapshots seed
    // independent baselines instead of double-counting the starting keys.
    second.stage_keys[2] = first.stage_keys[2];
    second.stage_keys[3] = first.stage_keys[3];
    second.rupees = first.rupees;
    second.bag_items[0] = first.bag_items[0];
    second.bag_counts[0] = first.bag_counts[0];
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    assert(reducer.canonical.item_slots[14] == 0x51u);
    // A real post-admission bottle-content change becomes shared state.
    second.item_slots[14] = 0x55u; // full Elixir Soup
    second.item_slot_dirty_mask = 1u << 14;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    // Two clients independently acquire one key in each dungeon; deltas add.
    second.stage_keys[2]++;
    second.stage_keys[3]++;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    // Another client independently gains the same count from the same base.
    first.stage_keys[2]++;
    first.stage_keys[3]++;
    first.stage_key_dirty_mask = (1u << 2) | (1u << 3);
    second.rupees = 300u; // client 2 earns 50 rupees
    second.rupees_dirty = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    first.rupees = 230u; // client 1 spends 20 from its own observed balance
    first.rupees_dirty = 1u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    canonical = reducer.canonical;
    assert((canonical.or_bytes[stage3_start] & 0x02u) != 0u);
    assert((canonical.or_bytes[stage3_start] & 0x04u) != 0u);
    assert(canonical.item_ownership_flags[3] == 0x04);
    assert(canonical.or_bytes[48] == 0x03);
    assert(canonical.maximum_health == 16u && canonical.capacities[0] == 2u);
    assert(canonical.item_slots[0] == 0x20u);
    assert(canonical.item_slots[8] == 0x26u);
    assert(canonical.item_slots[12] == 0x36u);
    assert(canonical.item_slots[14] == 0x55u);

    // On reconnect, a stale local bottle is a baseline rather than a write.
    // If that stale client changes it before seeing the canonical contents,
    // preserve both values instead of overwriting the already shared bottle.
    static BlueWakeCoopProgressReducer bottle_clear;
    bottle_clear = reducer;
    bluewake_coop_progress_reducer_reset_player(&bottle_clear, 0u);
    first.item_slots[14] = 0x51u;
    first.item_slot_dirty_mask = 1u << 14;
    bluewake_coop_progress_reducer_merge(&bottle_clear, 0u, &first);
    assert(bottle_clear.canonical.item_slots[14] == 0x55u);
    first.item_slots[14] = 0x52u;
    first.item_slot_dirty_mask = 1u << 14;
    bluewake_coop_progress_reducer_merge(&bottle_clear, 0u, &first);
    assert(bottle_clear.canonical.item_slots[14] == 0x55u);
    assert(bottle_clear.canonical.item_slots[15] == 0x52u);
    first.item_slots[14] = 0xFFu;
    first.item_slot_dirty_mask = 1u << 14;
    bluewake_coop_progress_reducer_merge(&bottle_clear, 0u, &first);
    assert(bottle_clear.canonical.item_slots[14] == 0x55u);
    assert(bottle_clear.canonical.item_slots[15] == 0x52u);
    FakeMemory cleared_bottle_peer = {0};
    cleared_bottle_peer.bytes[0x4C52] = 0x55u;
    BlueWakeCoopProgress bottle_clear_snapshot = bottle_clear.canonical;
    bluewake_coop_progress_apply(&bottle_clear_snapshot,
                                 &cleared_bottle_peer, read8, write8);
    assert(cleared_bottle_peer.bytes[0x4C52] == 0x55u);
    assert(cleared_bottle_peer.bytes[0x4C53] == 0x52u);

    // A late joiner's distinct bottle content survives when the same slot is
    // already occupied in shared inventory; identical starting contents are
    // not duplicated into another bottle.
    BlueWakeCoopProgressReducer bottle_join;
    bluewake_coop_progress_reducer_init(&bottle_join);
    BlueWakeCoopProgress bottle_owner = {0};
    BlueWakeCoopProgress bottle_joiner = {0};
    bottle_owner.ready = 1u;
    bottle_joiner.ready = 1u;
    memset(bottle_owner.item_slots, 0xFF, sizeof(bottle_owner.item_slots));
    memset(bottle_joiner.item_slots, 0xFF,
           sizeof(bottle_joiner.item_slots));
    bottle_owner.inventory_key_sequence[0] = 1u;
    bottle_joiner.inventory_key_sequence[1] = 1u;
    bottle_owner.item_slots[14] = 0x51u;
    bottle_joiner.item_slots[14] = 0x55u;
    bluewake_coop_progress_reducer_merge(&bottle_join, 0u, &bottle_owner);
    bluewake_coop_progress_reducer_merge(&bottle_join, 1u, &bottle_joiner);
    assert(bottle_join.canonical.item_slots[14] == 0x51u);
    assert(bottle_join.canonical.item_slots[15] == 0x55u);

    bottle_joiner.item_slots[14] = 0x51u;
    bottle_joiner.item_slots[15] = 0xFFu;
    bluewake_coop_progress_reducer_merge(&bottle_join, 2u, &bottle_joiner);
    assert(bottle_join.canonical.item_slots[14] == 0x51u);
    assert(bottle_join.canonical.item_slots[15] == 0x55u);

    // Bottle slots are separate inventory entries even when their contents
    // match. A joining save with two red potions must retain the second bottle
    // when only the first corresponding shared slot was already occupied.
    static BlueWakeCoopProgressReducer duplicate_bottle_join;
    bluewake_coop_progress_reducer_init(&duplicate_bottle_join);
    static BlueWakeCoopProgress duplicate_bottle_owner;
    static BlueWakeCoopProgress duplicate_bottle_joiner;
    memset(&duplicate_bottle_owner, 0, sizeof(duplicate_bottle_owner));
    memset(&duplicate_bottle_joiner, 0, sizeof(duplicate_bottle_joiner));
    duplicate_bottle_owner.ready = 1u;
    duplicate_bottle_joiner.ready = 1u;
    memset(duplicate_bottle_owner.item_slots, 0xFF,
           sizeof(duplicate_bottle_owner.item_slots));
    memset(duplicate_bottle_joiner.item_slots, 0xFF,
           sizeof(duplicate_bottle_joiner.item_slots));
    duplicate_bottle_owner.item_slots[14] = 0x51u;
    duplicate_bottle_joiner.item_slots[14] = 0x51u;
    duplicate_bottle_joiner.item_slots[15] = 0x51u;
    bluewake_coop_progress_reducer_merge(
        &duplicate_bottle_join, 0u, &duplicate_bottle_owner);
    bluewake_coop_progress_reducer_merge(
        &duplicate_bottle_join, 1u, &duplicate_bottle_joiner);
    assert(duplicate_bottle_join.canonical.item_slots[14] == 0x51u);
    assert(duplicate_bottle_join.canonical.item_slots[15] == 0x51u);

    // Concurrent bottle pickups can target the same locally empty slot. Keep
    // the first canonical content and move the second reward to another free
    // bottle slot, so reconciling both PCs cannot silently lose either item.
    BlueWakeCoopProgressReducer bottle_race;
    bluewake_coop_progress_reducer_init(&bottle_race);
    BlueWakeCoopProgress bottle_player_a = {0};
    BlueWakeCoopProgress bottle_player_b = {0};
    bottle_player_a.ready = 1u;
    memset(bottle_player_a.item_slots, 0xFF,
           sizeof(bottle_player_a.item_slots));
    bottle_player_a.inventory_key_sequence[0] = 1u;
    bottle_player_b.ready = 1u;
    memset(bottle_player_b.item_slots, 0xFF,
           sizeof(bottle_player_b.item_slots));
    bottle_player_b.inventory_key_sequence[1] = 1u;
    bluewake_coop_progress_reducer_merge(
        &bottle_race, 0u, &bottle_player_a);
    bluewake_coop_progress_reducer_merge(
        &bottle_race, 1u, &bottle_player_b);
    bottle_player_a.item_slots[14] = 0x51u; // red potion
    bottle_player_a.item_slot_dirty_mask = 1u << 14;
    bottle_player_a.inventory_key_sequence[0] = 2u;
    bluewake_coop_progress_reducer_merge(
        &bottle_race, 0u, &bottle_player_a);
    bottle_player_b.item_slots[14] = 0x55u; // Elixir Soup
    bottle_player_b.item_slot_dirty_mask = 1u << 14;
    bottle_player_b.inventory_key_sequence[1] = 2u;
    bluewake_coop_progress_reducer_merge(
        &bottle_race, 1u, &bottle_player_b);
    assert(bottle_race.canonical.item_slots[14] == 0x51u);
    assert(bottle_race.canonical.item_slots[15] == 0x55u);

    // A newer reconciled sample from the second PC must leave the canonical
    // slot assignment stable, including when it resubmits after projection.
    bottle_player_b.item_slots[14] = 0x51u;
    bottle_player_b.item_slots[15] = 0x55u;
    bottle_player_b.item_slot_dirty_mask = (1u << 14) | (1u << 15);
    bottle_player_b.inventory_key_sequence[1] = 3u;
    bluewake_coop_progress_reducer_merge(
        &bottle_race, 1u, &bottle_player_b);
    assert(bottle_race.canonical.item_slots[14] == 0x51u);
    assert(bottle_race.canonical.item_slots[15] == 0x55u);

    // Two players can also replace the same previously occupied bottle with
    // different confirmed contents before either receives the other's update.
    // Preserve the first canonical replacement and relocate the second.
    BlueWakeCoopProgressReducer bottle_replace_race;
    bluewake_coop_progress_reducer_init(&bottle_replace_race);
    BlueWakeCoopProgress bottle_replace_a = {0};
    BlueWakeCoopProgress bottle_replace_b = {0};
    bottle_replace_a.ready = 1u;
    bottle_replace_b.ready = 1u;
    memset(bottle_replace_a.item_slots, 0xFF,
           sizeof(bottle_replace_a.item_slots));
    memset(bottle_replace_b.item_slots, 0xFF,
           sizeof(bottle_replace_b.item_slots));
    bottle_replace_a.inventory_key_sequence[0] = 1u;
    bottle_replace_b.inventory_key_sequence[1] = 1u;
    bottle_replace_a.item_slots[14] = 0x53u;
    bottle_replace_b.item_slots[14] = 0x53u;
    bluewake_coop_progress_reducer_merge(
        &bottle_replace_race, 0u, &bottle_replace_a);
    bluewake_coop_progress_reducer_merge(
        &bottle_replace_race, 1u, &bottle_replace_b);
    bottle_replace_a.item_slots[14] = 0x52u;
    bottle_replace_a.item_slot_dirty_mask = 1u << 14;
    bottle_replace_a.inventory_key_sequence[0] = 2u;
    bluewake_coop_progress_reducer_merge(
        &bottle_replace_race, 0u, &bottle_replace_a);
    bottle_replace_b.item_slots[14] = 0x55u;
    bottle_replace_b.item_slot_dirty_mask = 1u << 14;
    bottle_replace_b.inventory_key_sequence[1] = 2u;
    bluewake_coop_progress_reducer_merge(
        &bottle_replace_race, 1u, &bottle_replace_b);
    assert(bottle_replace_race.canonical.item_slots[14] == 0x52u);
    assert(bottle_replace_race.canonical.item_slots[15] == 0x55u);
    FakeMemory bottle_replace_peer = {0};
    BlueWakeCoopProgress bottle_replace_snapshot =
        bottle_replace_race.canonical;
    bluewake_coop_progress_apply(&bottle_replace_snapshot,
                                 &bottle_replace_peer, read8, write8);
    assert(bottle_replace_peer.bytes[0x4C52u] == 0x52u);
    assert(bottle_replace_peer.bytes[0x4C53u] == 0x55u);

    // If all four bottles are occupied, a concurrent conflicting replacement
    // cannot be relocated. Keep the first canonical value and project it back
    // to the losing player so both clients converge to the server's decision.
    static BlueWakeCoopProgressReducer bottle_full_race;
    bluewake_coop_progress_reducer_init(&bottle_full_race);
    static BlueWakeCoopProgress bottle_full_a;
    static BlueWakeCoopProgress bottle_full_b;
    memset(&bottle_full_a, 0, sizeof(bottle_full_a));
    memset(&bottle_full_b, 0, sizeof(bottle_full_b));
    bottle_full_a.ready = 1u;
    bottle_full_b.ready = 1u;
    memset(bottle_full_a.item_slots, 0xFF,
           sizeof(bottle_full_a.item_slots));
    memset(bottle_full_b.item_slots, 0xFF,
           sizeof(bottle_full_b.item_slots));
    bottle_full_a.inventory_key_sequence[0] = 1u;
    bottle_full_b.inventory_key_sequence[1] = 1u;
    static const uint8_t bottle_full_initial[4] = {
        0x50u, 0x51u, 0x53u, 0x54u
    };
    for (uint32_t bottle = 0u; bottle < 4u; ++bottle) {
        bottle_full_a.item_slots[14u + bottle] = bottle_full_initial[bottle];
        bottle_full_b.item_slots[14u + bottle] = bottle_full_initial[bottle];
    }
    bluewake_coop_progress_reducer_merge(
        &bottle_full_race, 0u, &bottle_full_a);
    bluewake_coop_progress_reducer_merge(
        &bottle_full_race, 1u, &bottle_full_b);
    bottle_full_a.item_slots[14] = 0x52u;
    bottle_full_a.item_slot_dirty_mask = 1u << 14;
    bottle_full_a.inventory_key_sequence[0] = 2u;
    bluewake_coop_progress_reducer_merge(
        &bottle_full_race, 0u, &bottle_full_a);
    bottle_full_b.item_slots[14] = 0x55u;
    bottle_full_b.item_slot_dirty_mask = 1u << 14;
    bottle_full_b.inventory_key_sequence[1] = 2u;
    bluewake_coop_progress_reducer_merge(
        &bottle_full_race, 1u, &bottle_full_b);
    assert(bottle_full_race.canonical.item_slots[14] == 0x52u);
    assert(bottle_full_race.canonical.item_slots[15] == 0x51u);
    assert(bottle_full_race.canonical.item_slots[16] == 0x53u);
    assert(bottle_full_race.canonical.item_slots[17] == 0x54u);
    static FakeMemory bottle_full_loser;
    memset(&bottle_full_loser, 0, sizeof(bottle_full_loser));
    bottle_full_loser.bytes[0x4C52u] = 0x55u;
    bottle_full_loser.bytes[0x4C53u] = 0x51u;
    bottle_full_loser.bytes[0x4C54u] = 0x53u;
    bottle_full_loser.bytes[0x4C55u] = 0x54u;
    bluewake_coop_progress_apply(&bottle_full_race.canonical,
                                 &bottle_full_loser, read8, write8);
    assert(bottle_full_loser.bytes[0x4C52u] == 0x52u);
    assert(bottle_full_loser.bytes[0x4C53u] == 0x51u);
    assert(bottle_full_loser.bytes[0x4C54u] == 0x53u);
    assert(bottle_full_loser.bytes[0x4C55u] == 0x54u);
    bottle_full_b.item_slots[14] = 0x52u;
    bottle_full_b.item_slot_dirty_mask = 1u << 14;
    bottle_full_b.inventory_key_sequence[1] = 3u;
    bluewake_coop_progress_reducer_merge(
        &bottle_full_race, 1u, &bottle_full_b);
    assert(bottle_full_race.canonical.item_slots[14] == 0x52u);
    assert(bottle_full_race.canonical.item_slots[15] == 0x51u);
    assert(bottle_full_race.canonical.item_slots[16] == 0x53u);
    assert(bottle_full_race.canonical.item_slots[17] == 0x54u);

    // A stale clear from player B cannot erase a newer replacement from A.
    bottle_player_a.item_slots[14] = 0x52u;
    bottle_player_a.item_slot_dirty_mask = 1u << 14;
    bottle_player_a.inventory_key_sequence[0] = 3u;
    bluewake_coop_progress_reducer_merge(
        &bottle_race, 0u, &bottle_player_a);
    bottle_player_b.item_slots[14] = 0xFFu;
    bottle_player_b.item_slot_dirty_mask = 1u << 14;
    bottle_player_b.inventory_key_sequence[1] = 4u;
    bluewake_coop_progress_reducer_merge(
        &bottle_race, 1u, &bottle_player_b);
    assert(bottle_race.canonical.item_slots[14] == 0x52u);
    assert(bottle_race.canonical.item_slots[15] == 0x55u);

    first.item_slots[14] = 0x55u;
    first.item_slot_dirty_mask = 0u;
    assert(canonical.stage_keys[2] == 3u && canonical.stage_keys[3] == 5u);
    assert(canonical.rupees == 280u);

    // A spoils type can occupy different local slots on different PCs. Merge
    // quantities by item identity, not array index, including later spending.
    second.bag_items[1] = 0x11u;
    second.bag_counts[1] = 3u;
    second.bag_dirty_mask = 1u << 1;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    first.bag_items[2] = 0x11u;
    first.bag_counts[2] = 4u;
    first.bag_dirty_mask = 1u << 2;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    second.bag_counts[1] = 1u;
    second.bag_dirty_mask = 1u << 1;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    canonical = reducer.canonical;
    assert(canonical.bag_items[0] == 0x10u && canonical.bag_counts[0] == 2u);
    assert(canonical.bag_items[1] == 0x45u && canonical.bag_counts[1] == 3u);
    assert(canonical.bag_items[2] == 0x11u && canonical.bag_counts[2] == 5u);
    assert(canonical.bag_ever_owned[4] == 0x01u);
    assert(canonical.bag_ever_owned[5] == 0x04u);

    // Reserve flags (mGetBagItem +0x00..+0x03) are clearable state. A
    // joining player's old save establishes a baseline, while a later
    // per-player bit change can set or clear the canonical bit.
    BlueWakeCoopProgressReducer reserve_reducer;
    BlueWakeCoopProgress reserve_player_a = {0};
    BlueWakeCoopProgress reserve_player_b = {0};
    bluewake_coop_progress_reducer_init(&reserve_reducer);
    reserve_player_a.ready = 1u;
    reserve_player_a.inventory_key_sequence[0] = 1u;
    reserve_player_a.bag_ever_owned[0] = 0x01u;
    bluewake_coop_progress_reducer_merge(
        &reserve_reducer, 0u, &reserve_player_a);
    reserve_player_b.ready = 1u;
    reserve_player_b.inventory_key_sequence[1] = 1u;
    reserve_player_b.bag_ever_owned[0] = 0x03u;
    bluewake_coop_progress_reducer_merge(
        &reserve_reducer, 1u, &reserve_player_b);
    assert(reserve_reducer.canonical.bag_ever_owned[0] == 0x01u);

    reserve_player_a.bag_ever_owned[0] = 0u;
    reserve_player_a.inventory_key_sequence[0] = 2u;
    bluewake_coop_progress_reducer_merge(
        &reserve_reducer, 0u, &reserve_player_a);
    assert(reserve_reducer.canonical.bag_ever_owned[0] == 0u);
    reserve_player_b.bag_ever_owned[0] = 0x07u;
    reserve_player_b.inventory_key_sequence[1] = 2u;
    bluewake_coop_progress_reducer_merge(
        &reserve_reducer, 1u, &reserve_player_b);
    assert(reserve_reducer.canonical.bag_ever_owned[0] == 0x04u);

    // Delayed old samples cannot resurrect a cleared reserve bit. After a
    // reconnect the first sample is only a baseline; a subsequent change is
    // accepted against that new baseline.
    reserve_player_a.bag_ever_owned[0] = 0x01u;
    reserve_player_a.inventory_key_sequence[0] = 1u;
    bluewake_coop_progress_reducer_merge(
        &reserve_reducer, 0u, &reserve_player_a);
    assert(reserve_reducer.canonical.bag_ever_owned[0] == 0x04u);
    bluewake_coop_progress_reducer_reset_player(&reserve_reducer, 0u);
    reserve_player_a.bag_ever_owned[0] = 0xF7u;
    reserve_player_a.inventory_key_sequence[0] = 3u;
    bluewake_coop_progress_reducer_merge(
        &reserve_reducer, 0u, &reserve_player_a);
    assert(reserve_reducer.canonical.bag_ever_owned[0] == 0x04u);
    reserve_player_a.bag_ever_owned[0] = 0xFFu;
    reserve_player_a.inventory_key_sequence[0] = 4u;
    bluewake_coop_progress_reducer_merge(
        &reserve_reducer, 0u, &reserve_player_a);
    assert(reserve_reducer.canonical.bag_ever_owned[0] == 0x0Cu);
    reserve_reducer.canonical.bag_ever_owned[4] = 0x01u;
    reserve_reducer.canonical.bag_ever_owned[5] = 0x04u;
    FakeMemory reserve_apply_memory = {0};
    reserve_apply_memory.bytes[0x4C98u] = 0xFFu;
    reserve_apply_memory.bytes[0x4C9Cu] = 0x80u;
    bluewake_coop_progress_apply(&reserve_reducer.canonical,
                                 &reserve_apply_memory, read8, write8);
    assert(reserve_apply_memory.bytes[0x4C98u] == 0x0Cu);
    assert(reserve_apply_memory.bytes[0x4C9Cu] == 0x81u);
    assert(reserve_apply_memory.bytes[0x4C9Du] == 0x04u);

    // Replacing the last unit of an item in an otherwise full bag must free
    // that canonical slot before the new item identity is inserted.
    BlueWakeCoopProgressReducer full_bag_reducer;
    static BlueWakeCoopProgress full_bag;
    memset(full_bag.item_slots, 0xFF, sizeof(full_bag.item_slots));
    memset(full_bag.bag_items, 0xFF, sizeof(full_bag.bag_items));
    full_bag.ready = 1u;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot) {
        full_bag.bag_items[slot] = (uint8_t)(0x20u + slot);
        full_bag.bag_counts[slot] = 1u;
    }
    bluewake_coop_progress_reducer_init(&full_bag_reducer);
    bluewake_coop_progress_reducer_merge(
        &full_bag_reducer, 0u, &full_bag);
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot)
        assert(full_bag_reducer.canonical.bag_items[slot] ==
                   (uint8_t)(0x20u + slot) &&
               full_bag_reducer.canonical.bag_counts[slot] == 1u);
    full_bag.bag_items[0] = 0x71u;
    full_bag.bag_dirty_mask = 1u;
    bluewake_coop_progress_reducer_merge(
        &full_bag_reducer, 0u, &full_bag);
    assert(full_bag_reducer.canonical.bag_items[0] == 0x71u);
    assert(full_bag_reducer.canonical.bag_counts[0] == 1u);
    for (uint8_t slot = 1u; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot)
        assert(full_bag_reducer.canonical.bag_items[slot] ==
                   (uint8_t)(0x20u + slot) &&
               full_bag_reducer.canonical.bag_counts[slot] == 1u);

    // A later slot can free capacity for a new item replacing an earlier
    // slot. All removals must be reduced before additions, even when the bag
    // starts full, or the new identity is lost depending on slot order.
    full_bag.bag_items[0] = 0x70u;
    full_bag.bag_counts[0] = 1u;
    full_bag.bag_items[7] = 0xFFu;
    full_bag.bag_counts[7] = 0u;
    full_bag.bag_dirty_mask = (1u << 0) | (1u << 7);
    bluewake_coop_progress_reducer_merge(
        &full_bag_reducer, 0u, &full_bag);
    assert(full_bag_reducer.canonical.bag_items[0] == 0x70u);
    assert(full_bag_reducer.canonical.bag_counts[0] == 1u);
    for (uint8_t slot = 1u; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS - 1u; ++slot)
        assert(full_bag_reducer.canonical.bag_items[slot] ==
                   (uint8_t)(0x20u + slot) &&
               full_bag_reducer.canonical.bag_counts[slot] == 1u);
    assert(full_bag_reducer.canonical.bag_items[7] == 0xFFu);
    assert(full_bag_reducer.canonical.bag_counts[7] == 0u);

    // A joining player's distinct item must not be lost forever when its bag
    // is initially full. Retry the unchanged admission baseline after a
    // different player's spend frees a canonical slot.
    static BlueWakeCoopProgressReducer deferred_bag_reducer;
    static BlueWakeCoopProgress deferred_bag_a;
    static BlueWakeCoopProgress deferred_bag_b;
    memset(&deferred_bag_a, 0, sizeof(deferred_bag_a));
    memset(&deferred_bag_b, 0, sizeof(deferred_bag_b));
    memset(deferred_bag_a.item_slots, 0xFF,
           sizeof(deferred_bag_a.item_slots));
    memset(deferred_bag_a.bag_items, 0xFF,
           sizeof(deferred_bag_a.bag_items));
    memset(deferred_bag_b.item_slots, 0xFF,
           sizeof(deferred_bag_b.item_slots));
    memset(deferred_bag_b.bag_items, 0xFF,
           sizeof(deferred_bag_b.bag_items));
    deferred_bag_a.ready = 1u;
    deferred_bag_a.inventory_key_sequence[0] = 1u;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot) {
        deferred_bag_a.bag_items[slot] = (uint8_t)(0x30u + slot);
        deferred_bag_a.bag_counts[slot] = 1u;
    }
    bluewake_coop_progress_reducer_init(&deferred_bag_reducer);
    bluewake_coop_progress_reducer_merge(
        &deferred_bag_reducer, 0u, &deferred_bag_a);
    deferred_bag_b.ready = 1u;
    deferred_bag_b.inventory_key_sequence[1] = 1u;
    deferred_bag_b.bag_items[0] = 0x75u;
    deferred_bag_b.bag_counts[0] = 3u;
    bluewake_coop_progress_reducer_merge(
        &deferred_bag_reducer, 1u, &deferred_bag_b);
    bool deferred_item_present = false;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot)
        deferred_item_present |=
            deferred_bag_reducer.canonical.bag_items[slot] == 0x75u;
    assert(!deferred_item_present);
    assert(deferred_bag_reducer.bag_excluded_baseline[1][0] == 3u);
    deferred_bag_a.bag_items[7] = 0xFFu;
    deferred_bag_a.bag_counts[7] = 0u;
    deferred_bag_a.bag_dirty_mask = 1u << 7;
    deferred_bag_a.inventory_key_sequence[0] = 2u;
    bluewake_coop_progress_reducer_merge(
        &deferred_bag_reducer, 0u, &deferred_bag_a);
    deferred_bag_b.inventory_key_sequence[1] = 2u;
    bluewake_coop_progress_reducer_merge(
        &deferred_bag_reducer, 1u, &deferred_bag_b);
    int deferred_bag_slot = -1;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++slot)
        if (deferred_bag_reducer.canonical.bag_items[slot] == 0x75u)
            deferred_bag_slot = (int)slot;
    assert(deferred_bag_slot >= 0);
    assert(deferred_bag_reducer.canonical.bag_counts[
               (uint32_t)deferred_bag_slot] == 3u);
    assert(deferred_bag_reducer.bag_excluded_baseline[1][0] == 0u);

    // Arrow, bomb, and magic pickups/spending merge as independent signed
    // deltas, bounded by the shared quiver, bomb bag, and magic capacities.
    second.resources[0] = 25u;
    second.resources[1] = 7u;
    second.resources[2] = 6u;
    second.resource_dirty_mask = 0x07u;
    bluewake_coop_progress_reducer_merge(&reducer, 1u, &second);
    first.resources[0] = 18u;
    first.resources[2] = 12u;
    first.resource_dirty_mask = 0x05u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    canonical = reducer.canonical;
    assert(canonical.resources[0] == 23u);
    assert(canonical.resources[1] == 7u);
    assert(canonical.resources[2] == 10u);

    // A canonical update echoed back by a client is a baseline refresh, not
    // another key pickup.
    first.stage_keys[2] = canonical.stage_keys[2];
    first.stage_keys[3] = canonical.stage_keys[3];
    first.stage_key_dirty_mask = 0u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    assert(reducer.canonical.stage_keys[2] == 3u &&
           reducer.canonical.stage_keys[3] == 5u);
    first.rupees = canonical.rupees;
    first.rupees_dirty = 0u;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    assert(reducer.canonical.rupees == 280u);
    // Spending one key subtracts exactly one from the shared pool.
    first.stage_keys[2]--;
    first.stage_key_dirty_mask = 1u << 2;
    bluewake_coop_progress_reducer_merge(&reducer, 0u, &first);
    assert(reducer.canonical.stage_keys[2] == 2u);
    BlueWakeCoopProgressReducer reconnect = reducer;
    bluewake_coop_progress_reducer_reset_player(&reconnect, 0u);
    first.stage_keys[2] = 1u; // reconnecting client's local save is behind
    first.stage_keys[3] = 3u;
    first.stage_key_dirty_mask = UINT16_MAX;
    first.rupees = 100u;
    first.rupees_dirty = 1u;
    bluewake_coop_progress_reducer_merge(&reconnect, 0u, &first);
    assert(reconnect.canonical.stage_keys[2] == 2u &&
           reconnect.canonical.stage_keys[3] == 5u);
    assert(reconnect.canonical.rupees == 280u);

    // A late replay of an older per-player key snapshot must not undo a
    // subsequent spend, even though its key value is greater than current.
    static BlueWakeCoopProgressReducer reordered_keys;
    static BlueWakeCoopProgress key_snapshot;
    memset(key_snapshot.item_slots, 0xFF, sizeof(key_snapshot.item_slots));
    memset(key_snapshot.bag_items, 0xFF, sizeof(key_snapshot.bag_items));
    key_snapshot.ready = 1u;
    key_snapshot.stage_keys[2] = 3u;
    key_snapshot.stage_key_dirty_mask = 1u << 2;
    key_snapshot.inventory_key_sequence[0] = 1u;
    bluewake_coop_progress_reducer_init(&reordered_keys);
    bluewake_coop_progress_reducer_merge(
        &reordered_keys, 0u, &key_snapshot);
    key_snapshot.stage_keys[2] = 2u;
    key_snapshot.inventory_key_sequence[0] = 2u;
    bluewake_coop_progress_reducer_merge(
        &reordered_keys, 0u, &key_snapshot);
    key_snapshot.stage_keys[2] = 1u;
    key_snapshot.inventory_key_sequence[0] = 3u;
    bluewake_coop_progress_reducer_merge(
        &reordered_keys, 0u, &key_snapshot);
    assert(reordered_keys.canonical.stage_keys[2] == 1u);
    key_snapshot.stage_keys[2] = 2u;
    key_snapshot.inventory_key_sequence[0] = 2u;
    bluewake_coop_progress_reducer_merge(
        &reordered_keys, 0u, &key_snapshot);
    assert(reordered_keys.canonical.stage_keys[2] == 1u);

    static FakeMemory fresh;
    memset(&fresh.bytes[0x4C44], 0xFF, BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);
    memset(&fresh.bytes[0x4C7E], 0xFF,
           BLUEWAKE_COOP_PROGRESS_BAG_ITEMS);
    fresh.bytes[0x53A4] = 3;
    fresh.bytes[0x4C0A] = 7;
    fresh.bytes[0x4C0C] = 0;
    fresh.bytes[0x4C0D] = 50;
    fresh.bytes[0x522C] = 0x40u; // local-only bit stays local
    fresh.bytes[0x522C + 0x0Au] = 0x02u;
    fresh.bytes[0x5D60] = 0x12u; // local temporary state is untouched
    fresh.bytes[0x5296] = 0xA5u; // unknown gap byte is untouched
    fresh.bytes[0x52CB] = 0xF8u; // preserve non-warp register bits
    // Reserve flags are current/clearable state and are projected exactly;
    // beast and bait ownership flags below remain monotonic.
    fresh.bytes[0x4C98] = 0x80u;
    fresh.bytes[0x4F88 + 3 * 36 + 32] = 1;
    fresh.bytes[0x4F88 + 2 * 36 + 32] = 0;
    fresh.bytes[0x5380 + 32] = 0;
    canonical = reducer.canonical;
    bluewake_coop_progress_apply(&canonical, &fresh, read8, write8);
    assert(fresh.bytes[0x4C5B] == 0x01 && fresh.bytes[0x4C5C] == 0x04);
    assert(fresh.bytes[0x4D0C] == 0x03);
    assert(fresh.bytes[0x4F88 + 3 * 36] == 0x06);
    assert(fresh.bytes[0x5380] == 0x06); // merged active mTbox chest state
    assert(fresh.bytes[0x5380 + 33] == 0x08);
    assert(fresh.bytes[0x4C08] == 0 && fresh.bytes[0x4C09] == 16);
    assert(fresh.bytes[0x4C1A] == 2);
    assert(fresh.bytes[0x4C44] == 0x20u);
    assert(fresh.bytes[0x4C4C] == 0x26u);
    assert(fresh.bytes[0x4C50] == 0x36u);
    assert(fresh.bytes[0x4C52] == 0x55u);
    assert(fresh.bytes[0x4C98] == canonical.bag_ever_owned[0]);
    assert(fresh.bytes[0x4C0A] == 7);
    assert(fresh.bytes[0x522C] == 0x41u);
    assert(fresh.bytes[0x522C + 0x0Au] == 0x02u);
    assert(fresh.bytes[0x522C + 0x0Fu] ==
           (canonical.or_bytes[BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
               BLUEWAKE_COOP_PROGRESS_STAGES * 33u + 0x0Fu] & 0x80u));
    assert(fresh.bytes[0x522C + 0x42u] == 0u);
    assert(fresh.bytes[0x5296] == 0xA5u);
    assert(fresh.bytes[0x52CB] == 0xFFu);
    assert(fresh.bytes[0x5D60] == 0x12u);
    assert(fresh.bytes[0x4C0C] == 1 && fresh.bytes[0x4C0D] == 24);
    assert(fresh.bytes[0x4C7E] == 0x10u && fresh.bytes[0x4C7F] == 0x45u &&
           fresh.bytes[0x4C80] == 0x11u);
    assert(fresh.bytes[0x4CA4] == 2u && fresh.bytes[0x4CA5] == 3u &&
           fresh.bytes[0x4CA6] == 5u);
    assert(fresh.bytes[0x4C9C] == 0x01u && fresh.bytes[0x4C9D] == 0x04u);
    assert(fresh.bytes[0x4C71] == 23u && fresh.bytes[0x4C72] == 7u);
    assert(fresh.bytes[0x4C1C] == 10u);
    assert(fresh.bytes[0x4F88 + 3 * 36 + 32] == 5);
    assert(fresh.bytes[0x4F88 + 2 * 36 + 32] == 2);
    assert(fresh.bytes[0x5380 + 32] == 5);
    for (uint8_t stage = 0; stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
        for (uint8_t switch_byte = 0; switch_byte < 16u; ++switch_byte) {
            uint8_t expected = 0xFFu;
            for (uint8_t bit = 0; bit < 8u; ++bit) {
                const uint8_t switch_id = (uint8_t)(switch_byte * 8u + bit);
                if ((bluewake_coop_memory_switch_exclusions[stage][switch_id >> 3] &
                     (uint8_t)(1u << (switch_id & 7u))) != 0u)
                    expected &= (uint8_t)~(0x80u >> bit);
            }
            assert(fresh.bytes[0x4F88 + (uint32_t)stage * 36u + 4u + switch_byte] ==
                   expected);
            if (stage == 3u)
                assert(fresh.bytes[0x5380 + 4u + switch_byte] == expected);
        }
    }

    // End-to-end persistent chest-state path: Player 1's active-stage working
    // copy is collected, reduced to canonical progress, and applied to the
    // peer. The peer's loaded TBOX then resolves that same save bit as open.
    static FakeMemory chest_owner, chest_peer;
    memset(&chest_owner.bytes[0x4C44], 0xFF,
           BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);
    memset(&chest_peer.bytes[0x4C44], 0xFF,
           BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);
    chest_owner.bytes[0x53A4] = 3u;
    chest_peer.bytes[0x53A4] = 3u;
    chest_owner.bytes[0x5380 + 2u] = 0x10u; // chest 12: bit 12 in mTbox
    chest_owner.bytes[0x4C44] = 0x20u; // reward item gained by the opener
    static BlueWakeCoopProgress chest_sample;
    static BlueWakeCoopProgressReducer chest_reducer;
    bluewake_coop_progress_reducer_init(&chest_reducer);
    bluewake_coop_progress_collect(&chest_sample, &chest_owner, read8);
    assert(chest_sample.ready == 1u);
    bluewake_coop_progress_reducer_merge(&chest_reducer, 0u,
                                         &chest_sample);
    bluewake_coop_progress_apply(&chest_reducer.canonical, &chest_peer,
                                 read8, write8);
    const uint32_t peer_active_tbox_bits =
        ((uint32_t)chest_peer.bytes[0x5380] << 24) |
        ((uint32_t)chest_peer.bytes[0x5381] << 16) |
        ((uint32_t)chest_peer.bytes[0x5382] << 8) |
        (uint32_t)chest_peer.bytes[0x5383];
    bool peer_chest_open = false;
    assert(bluewake_coop_tbox_is_open(
        BLUEWAKE_COOP_TBOX_PROFILE, 12u << 7,
        peer_active_tbox_bits, 0u, &peer_chest_open));
    assert(peer_chest_open);
    assert(chest_peer.bytes[0x4C44] == 0x20u);

    // Simultaneous local copies of one locked door must not consume a shared
    // small key twice. The second client's local negative delta is refunded;
    // a later spend on another real door still decrements the pool.
    static BlueWakeCoopProgressReducer door_keys;
    bluewake_coop_progress_reducer_init(&door_keys);
    static BlueWakeCoopProgress keys;
    keys.ready = 1u;
    keys.stage_keys[2] = 2u;
    bluewake_coop_progress_reducer_merge(&door_keys, 0u, &keys);
    bluewake_coop_progress_reducer_merge(&door_keys, 1u, &keys);
    bluewake_coop_progress_reducer_refund_door_key_spend(
        &door_keys, 1u, 2u, 1u);
    keys.stage_keys[2] = 1u;
    keys.stage_key_dirty_mask = (uint16_t)(1u << 2);
    bluewake_coop_progress_reducer_merge(&door_keys, 1u, &keys);
    assert(door_keys.canonical.stage_keys[2] == 2u);
    keys.stage_key_dirty_mask = (uint16_t)(1u << 2);
    bluewake_coop_progress_reducer_merge(&door_keys, 0u, &keys);
    assert(door_keys.canonical.stage_keys[2] == 1u);
    test_progress_apply_skips_unchanged_memory_writes();
    test_reserved_beedle_sale_does_not_double_remove_bag_item();
    test_shared_progress_projection_waits_for_gameplay_idle();
    test_reordered_mutable_progress_snapshots();
    test_rupee_wallet_cap_does_not_turn_rejected_pickup_into_spend();
    test_first_key_baseline_consumes_duplicate_door_refund();
    test_zero_and_replayed_sequences_cannot_restore_mutable_state();
    test_reconnect_rejects_delayed_prior_epoch_resource_sample();
    test_reconnect_baseline_cannot_resurrect_cleared_inventory();
    test_joining_bag_baseline_spend_does_not_subtract_shared_stack();
    test_late_join_bag_baseline_preserves_larger_shared_stack();
    test_live_equipment_upgrade_is_shared_but_reconnect_is_baseline();
    test_late_join_first_equipment_upgrade_reaches_both_players();
    test_persistent_inventory_and_collectibles_apply_to_all_four_players();
    test_inventory_key_sequence_protocol_round_trip();
    test_beedle_points_are_operation_based_and_applied();
    test_typed_letter_registers_merge_apply_and_wire();
    test_audited_monotonic_event_registers_sync();
    test_progress_sequence_restarts_with_new_connection_epoch();
    test_authoritative_latching_switch_enters_canonical_stage_state();
    test_stale_progress_frame_cannot_reassert_latching_switch();
    return 0;
}
