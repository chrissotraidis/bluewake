// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_SAVE_PROGRESS_H
#define BLUEWAKE_COOP_SAVE_PROGRESS_H

#include <stdbool.h>
#include <stdint.h>

// Compact, mergeable subset of GZLE01 dSv_info_c. Byte fields are explicitly
// enumerated in coop_save_progress.c; live combat state remains local.
#define BLUEWAKE_COOP_PROGRESS_OR_BYTES 725u
#define BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET 114u
#define BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX \
    (BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET + \
     BLUEWAKE_COOP_PROGRESS_STAGES * 33u + 68u + 1u + 6u)
#define BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES 4u
#define BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS 21u
#define BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES 21u
#define BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES 8u
#define BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS 12u
#define BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS 24u
#define BLUEWAKE_COOP_PROGRESS_STAGES 16u
#define BLUEWAKE_COOP_PROGRESS_BAGS 3u
#define BLUEWAKE_COOP_PROGRESS_BAG_SLOTS 8u
#define BLUEWAKE_COOP_PROGRESS_BAG_ITEMS \
    (BLUEWAKE_COOP_PROGRESS_BAGS * BLUEWAKE_COOP_PROGRESS_BAG_SLOTS)
#define BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES 6u
#define BLUEWAKE_COOP_PROGRESS_RESERVE_FLAG_BYTES 4u
#define BLUEWAKE_COOP_PROGRESS_RESOURCES 3u
#define BLUEWAKE_COOP_STAGE_NAME_SIZE 8u
#define BLUEWAKE_COOP_SWITCH_STAGE_CACHE 256u
#define BLUEWAKE_COOP_COLLECT_FLAG0_MONOTONIC_MASK 0xFEu
#define BLUEWAKE_COOP_COLLECT_FLAG4_MONOTONIC_MASK 0xFDu

typedef struct BlueWakeCoopProgress {
    uint8_t or_bytes[BLUEWAKE_COOP_PROGRESS_OR_BYTES];
    // GZLE01 dSv_player_get_item_c::mItemFlags. Retail gameplay only sets
    // these ownership-history bits; no gameplay call site clears them.
    uint8_t item_ownership_flags[BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES];
    // dSv_player_collect_c::mCollect. Two bits are intentionally masked out:
    // the game clears collect[0].bit0 during a special stage transition and
    // collect[4].bit1 is a user-toggleable menu flag.
    uint8_t collectible_flags[BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES];
    // Monotonic song, Triforce-piece, and goddess-symbol ownership masks.
    uint8_t tact_flags;
    uint8_t triforce_flags;
    uint8_t symbol_flags;
    // Typed dSv_event_c registers for postbox letter lifecycle (0..3).
    // These are max-merged as values; they are not bitfields.
    uint8_t letter_registers[BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS];
    // Monotonic GZLE01 event registers with audited OR/max semantics:
    // figurine bits, quest counters/states, and Rose's pig-pen bits.
    uint8_t shared_event_registers[
        BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS];
    uint8_t item_slots[BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS];
    uint32_t item_slot_dirty_mask;
    uint16_t maximum_health;
    uint8_t capacities[BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES];
    // Dungeon key counts are consumable, not monotonic flags. Dirty bits
    // identify stages whose local count changed since the last canonical
    // snapshot; the server adds each client's observed count delta to the
    // shared pool and seeds a fresh baseline on admission/reconnect.
    uint8_t stage_keys[BLUEWAKE_COOP_PROGRESS_STAGES];
    uint16_t stage_key_dirty_mask;
    // Monotonic source-frame version for each player's mutable inventory/key
    // snapshot. Zero is reserved for local, unversioned reducer fixtures.
    uint64_t inventory_key_sequence[4];
    uint16_t rupees;
    uint8_t rupees_dirty;
    // Three eight-slot bags. Each slot carries an item ID and quantity; dirty
    // bits track count/slot changes relative to this client's last sample.
    uint8_t bag_items[BLUEWAKE_COOP_PROGRESS_BAG_ITEMS];
    uint8_t bag_counts[BLUEWAKE_COOP_PROGRESS_BAG_ITEMS];
    uint32_t bag_dirty_mask;
    // GZLE01 mGetBagItem: bytes 0..3 are the clearable mReserveFlags bitset;
    // bytes 4..5 are monotonic beast/bait ownership flags.
    uint8_t bag_ever_owned[BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES];
    // Current arrows, bombs, and magic are consumable pools, not monotonic
    // values. Dirty bits carry per-client signed count changes.
    uint8_t resources[BLUEWAKE_COOP_PROGRESS_RESOURCES];
    uint8_t resource_dirty_mask;
    // Live latching dungeon/room switches for one named stage. The ISO-derived
    // whitelist filters both client samples and server reductions.
    uint8_t switch_stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    uint8_t switch_save_slot;
    uint8_t switch_sample_ready;
    uint32_t dan_switches[2];
    uint16_t zone_switches[64][3];
    uint8_t ready;
} BlueWakeCoopProgress;

typedef struct BlueWakeCoopStageSwitchState {
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    uint8_t save_slot;
    uint32_t dan_switches[2];
    uint16_t zone_switches[64][3];
} BlueWakeCoopStageSwitchState;

typedef struct BlueWakeCoopProgressReducer {
    BlueWakeCoopProgress canonical;
    uint8_t last_stage_keys[4][BLUEWAKE_COOP_PROGRESS_STAGES];
    uint16_t stage_keys_seen[4];
    uint64_t last_inventory_key_sequence[4];
    uint8_t inventory_key_sequence_seen_mask;
    // Player slots may reconnect with stale local saves. Preserve whether a
    // slot has ever contributed its admission baseline across reset_player().
    uint8_t player_initialized_mask;
    // Monotonic equipment is baselined per connection, then only changed
    // slots may advance the canonical upgrade level. This prevents an old
    // reconnect save from resurrecting equipment cleared/replaced in-session.
    uint8_t item_slots_seen_mask;
    // If a second client raced the same locked door, its local game may have
    // spent a key before learning another client already unlocked it. The
    // server refunds only that duplicate door spend when merging its sample.
    uint8_t pending_door_key_refunds[4][BLUEWAKE_COOP_PROGRESS_STAGES];
    uint16_t last_rupees[4];
    uint8_t rupees_seen_mask;
    uint8_t last_bag_items[4][BLUEWAKE_COOP_PROGRESS_BAG_ITEMS];
    uint8_t last_bag_counts[4][BLUEWAKE_COOP_PROGRESS_BAG_ITEMS];
    // Portion of each player's admission bag baseline that was already
    // represented in canonical inventory (and therefore was not added).
    // Spending these units must not subtract another player's contribution.
    uint8_t bag_excluded_baseline[4][BLUEWAKE_COOP_PROGRESS_BAG_ITEMS];
    uint32_t bag_seen_mask[4];
    uint8_t last_reserve_flags[4][BLUEWAKE_COOP_PROGRESS_RESERVE_FLAG_BYTES];
    uint8_t reserve_flags_seen_mask;
    uint8_t last_resources[4][BLUEWAKE_COOP_PROGRESS_RESOURCES];
    uint8_t resources_seen_mask[4];
    // Bomb transactions carry their own source sequence so committing one
    // spend does not advance the ordinary inventory watermark for rupees,
    // keys, or other resources.
    uint64_t last_bomb_sequence[4];
    uint8_t last_bomb_count[4];
    uint8_t bomb_sequence_seen_mask;
    // Bottle contents are mutable slot values rather than monotonic item
    // ownership. Track each player's admission baseline so a late joiner's
    // stale save cannot overwrite canonical bottle contents on first sync.
    uint8_t last_bottle_items[4][4];
    uint8_t bottle_seen_mask[4];
    BlueWakeCoopStageSwitchState switch_stages[BLUEWAKE_COOP_SWITCH_STAGE_CACHE];
    uint16_t switch_stage_count;
} BlueWakeCoopProgressReducer;

typedef uint8_t (*BlueWakeCoopProgressRead8)(void* context, uint32_t address);
typedef void (*BlueWakeCoopProgressWrite8)(void* context, uint32_t address,
                                           uint8_t value);
typedef bool (*BlueWakeCoopProgressIdleCheck)(void* context);

// Read/merge persistent monotonic progress from the GZLE01 memory region
// based at 0x803C0000. read8/write8 are called only for enumerated fields.
// The source epoch is the relay-assigned connection generation. Encoding it
// above the process-local sample counter keeps receipts ordered across game
// process restarts while the server's pending pickup state survives.
void bluewake_coop_progress_set_source_epoch(uint64_t epoch);
void bluewake_coop_progress_collect(BlueWakeCoopProgress* out,
                                    void* context,
                                    BlueWakeCoopProgressRead8 read8);
// Stable fingerprint of shared save/gameplay values. Per-client source
// sequences, dirty masks, and readiness/transport metadata are excluded.
uint64_t bluewake_coop_progress_content_hash(
    const BlueWakeCoopProgress* progress);
// Ready snapshots are content-equal when their shared save values match;
// per-client sequences and dirty masks are intentionally ignored.
bool bluewake_coop_progress_content_equal(
    const BlueWakeCoopProgress* left,
    const BlueWakeCoopProgress* right);
void bluewake_coop_progress_reducer_init(
    BlueWakeCoopProgressReducer* reducer);
// Validate a stage/save-slot pair against the compiled switch allowlist even
// before this reducer has observed a live sample for that stage.
bool bluewake_coop_progress_stage_mapping_is_valid(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t save_slot);
// Apply a relay-authenticated Beedle award operation to canonical points.
// Saturates at the retail byte cap and does not infer awards from snapshots.
void bluewake_coop_progress_reducer_add_beedle_points(
    BlueWakeCoopProgressReducer* reducer, uint8_t positive_delta);
// Apply one validated Beedle trade to canonical shared currency and spoil
// inventory, rebasing the initiating player's local baselines so its next
// ordinary save sample cannot apply the same transaction twice.
bool bluewake_coop_progress_reducer_apply_beedle_trade(
    BlueWakeCoopProgressReducer* reducer, uint8_t player_slot,
    bool sale, uint8_t item_id, uint8_t quantity, uint16_t price,
    uint16_t pre_transaction_rupees);
void bluewake_coop_progress_suppress_reserved_beedle_sale(
    const BlueWakeCoopProgressReducer* reducer, uint8_t player_slot,
    uint8_t item_id, BlueWakeCoopProgress* sample);
void bluewake_coop_progress_reducer_reset_player(
    BlueWakeCoopProgressReducer* reducer, uint8_t player_slot);
void bluewake_coop_progress_reducer_refund_door_key_spend(
    BlueWakeCoopProgressReducer* reducer, uint8_t player_slot,
    uint8_t stage, uint8_t spend_count);
void bluewake_coop_progress_reducer_merge(
    BlueWakeCoopProgressReducer* reducer, uint8_t player_slot,
    const BlueWakeCoopProgress* incoming);
void bluewake_coop_progress_apply(const BlueWakeCoopProgress* canonical,
                                  void* context,
                                  BlueWakeCoopProgressRead8 read8,
                                  BlueWakeCoopProgressWrite8 write8);
// Defer the shared save projection while retail event/demo/message state or
// an actor-driven reward is active. Apply again at the next safe frame.
bool bluewake_coop_progress_apply_when_idle(
    const BlueWakeCoopProgress* canonical, bool gameplay_idle,
    void* context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8);
// Reconcile a returned canonical snapshot into this client's save memory.
// The idle callback is queried only when local content differs, keeping the
// frame loop's unchanged-snapshot path cheap while ensuring deferred updates
// are retried on later frames.
bool bluewake_coop_progress_reconcile_when_idle(
    const BlueWakeCoopProgress* local,
    const BlueWakeCoopProgress* canonical,
    BlueWakeCoopProgressIdleCheck idle_check, void* idle_context,
    void* memory_context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8);
// Letter states must only be applied while gameplay is idle. The current
// generic apply API has no cutscene/reward-interaction signal, so callers must
// explicitly confirm that it is safe before invoking this helper.
void bluewake_coop_progress_apply_letter_registers(
    const BlueWakeCoopProgress* canonical, bool gameplay_idle,
    void* context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8);
// A runtime-safe point for applying shared postbox registers requires the
// retail event/demo/message state to be idle and both asynchronous guest calls
// and actor-driven item rewards to have completed.
bool bluewake_coop_progress_gameplay_idle(
    uint8_t event_mode, uint32_t demo_mode, uint16_t demo_type,
    uint8_t message_status, bool guest_call_idle, bool reward_active);
void bluewake_coop_progress_collect_stage_switches(
    BlueWakeCoopProgress* out, const uint8_t stage_name[8],
    void* context, BlueWakeCoopProgressRead8 read8);
bool bluewake_coop_progress_switch_is_set(
    const BlueWakeCoopProgress* progress, uint8_t switch_id, uint8_t room);
// True only for GZLE01 switches in the generated stage/save-slot latching
// whitelist. Room switches require an exact valid room; transient, unsafe,
// unknown-stage, invalid and out-of-range switches fail closed.
bool bluewake_coop_progress_switch_is_latching(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch_id, uint8_t room);
// True only for an exact generated stage placement of a reversible SWHEAVY
// type-2 memory switch. These switches are deliberately excluded from the
// monotonic latching progress merge.
bool bluewake_coop_progress_switch_is_toggle(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch_id, uint8_t room);
// Project a server-approved, actor-identified persistent interaction into a
// local progress snapshot. Unlike client-collected switches this may include
// a switch excluded from generic merging; callers must authenticate the
// authoritative world object and verify its matching placed actor first.
bool bluewake_coop_progress_project_authoritative_switch(
    BlueWakeCoopProgress* progress, uint8_t switch_id, uint8_t room);
// Apply an absolute value for one actor-authenticated, generated-whitelist
// SWHEAVY type-2 toggle directly to the active retail save and stage working
// copy. This path is separate from monotonic progress merging.
bool bluewake_coop_progress_apply_authoritative_switch_value(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch_id, uint8_t room, bool value, void* context,
    BlueWakeCoopProgressRead8 read8, BlueWakeCoopProgressWrite8 write8);
// Read one memory, DAN, or room-switch bit for an actor-bound Movebox
// transaction. This deliberately bypasses generic switch sharing policy;
// callers must already have authenticated the exact placed Movebox and its
// configured switch ID.
bool bluewake_coop_progress_read_movebox_switch(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch_id, uint8_t room, void* context,
    BlueWakeCoopProgressRead8 read8, bool* value_out);
// Apply the Movebox's path-node switch pair as one validated operation to the
// save record and active stage working copy. Room-switch IDs use the exact
// actor room; callers must authenticate the actor and switch pair first.
bool bluewake_coop_progress_apply_movebox_path_switch_pair(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t switch1, bool value1, uint8_t switch2, bool value2,
    bool has_switch2, uint8_t room, void* context,
    BlueWakeCoopProgressRead8 read8, BlueWakeCoopProgressWrite8 write8);
bool bluewake_coop_progress_apply_stage_switches(
    const BlueWakeCoopProgress* canonical, const uint8_t stage_name[8],
    void* context, BlueWakeCoopProgressRead8 read8,
    BlueWakeCoopProgressWrite8 write8);
void bluewake_coop_progress_reducer_select_stage_switches(
    const BlueWakeCoopProgressReducer* reducer,
    const uint8_t stage_name[8], BlueWakeCoopProgress* progress_out);
// Add one generated-whitelist latching switch to canonical stage state after
// the server validates its actor interaction/death authority.
bool bluewake_coop_progress_reducer_project_latching_switch(
    BlueWakeCoopProgressReducer* reducer, const uint8_t stage_name[8],
    uint8_t switch_id, uint8_t room);
#endif
