// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_WORLD_STATE_H
#define BLUEWAKE_COOP_WORLD_STATE_H

#include "coop_protocol.h"
#include "coop_pig_feed_txn.h"

#include "coop_save_progress.h"

#define BLUEWAKE_COOP_WORLD_DEDUP_WINDOW 128u
// Authoritative records outlive any one scene frame. Keep this larger than
// BLUEWAKE_COOP_WORLD_MAX_ENTITIES (the protocol-v60 per-frame limit); the
// server projects a player's current stage/room into that bounded wire array.
#define BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS 1024u

typedef enum BlueWakeCoopPickupReceiptKind {
    BLUEWAKE_COOP_PICKUP_RECEIPT_NONE = 0,
    // Retail dSv_player_get_item_c::onBottleItem records the first acquisition
    // of these exact bottle item IDs (including Empty Bship) in mItemFlags. Unlike bottle contents,
    // this history bit is monotonic and cannot be caused by a different item.
    BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_HISTORY = 1,
    BLUEWAKE_COOP_PICKUP_RECEIPT_TRIFORCE = 2,
    BLUEWAKE_COOP_PICKUP_RECEIPT_SYMBOL = 3,
    BLUEWAKE_COOP_PICKUP_RECEIPT_TACT = 4,
    // Dungeon MAP/COMPASS ownership is stage-scoped in dSv_memBit_c::mDungeonItem.
    BLUEWAKE_COOP_PICKUP_RECEIPT_DUNGEON_ITEM = 5,
    // Joy Pendants use dSv_player_bag_item_record_c::mBeastNum[7]. The
    // server requires the exact +1 count on a newer sample from the claimant.
    BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT = 6,
    // Repeated bottle items do not set their history bit again. Bind the
    // receipt to a changed bottle slot containing the exact awarded item.
    BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT = 7,
    // Unique tools/upgrades update one known GZLE01 inventory slot.
    BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT = 8,
    // Permanent equipment/status upgrades set a GZLE01 mCollect bit.
    BLUEWAKE_COOP_PICKUP_RECEIPT_COLLECT_FLAG = 9,
    // Capacity upgrades write one exact GZLE01 wallet/resource maximum.
    BLUEWAKE_COOP_PICKUP_RECEIPT_CAPACITY = 10,
    // Bird bait and Hyoi Pear set monotonic dSv_player_bag_item ownership bits.
    BLUEWAKE_COOP_PICKUP_RECEIPT_BAG_EVER = 11,
    // Collectible charts set one monotonic acquired-map bit (not open/complete).
    BLUEWAKE_COOP_PICKUP_RECEIPT_ACQUIRED_MAP = 12,
    // Trade goods and reserve-delivered story items set one exact, mutable
    // mReserveFlags bit.
    BLUEWAKE_COOP_PICKUP_RECEIPT_RESERVE_FLAG = 13,
    // Unused lithograph awards set one exact persistent dSv_event_c bit.
    BLUEWAKE_COOP_PICKUP_RECEIPT_EVENT_FLAG = 14,
} BlueWakeCoopPickupReceiptKind;

typedef struct BlueWakeCoopPickupReceipt {
    uint64_t baseline_sequence;
    uint8_t item_id;
    uint8_t owner_slot;
    uint8_t flag_byte;
    uint8_t flag_mask;
    uint8_t kind;
    uint8_t baseline_count;
    uint8_t baseline_item_slot;
    uint8_t baseline_bottle_slots[4];
    // Resource pickups bind the award calculation to the capacity at claim
    // start; a concurrent capacity upgrade must not change the receipt math.
    uint8_t baseline_capacity;
    bool active;
} BlueWakeCoopPickupReceipt;

// Server-side pickup confirmations remain attached to their reservation until
// the claimant's progress sample proves the reward. These fields are stored in
// the session ledger so a dedicated-server restart cannot forget an accepted
// award/claim transaction.
typedef struct BlueWakeCoopPendingPickupCommit {
    bool active;
    bool typed_receipt_required;
    bool pickup_award_receipt_required;
    uint8_t slot;
    uint64_t connection_generation;
    uint8_t key_receipt_stage;
    uint8_t key_receipt_baseline;
    bool key_receipt_context_valid;
    uint64_t key_receipt_sequence;
    bool rupee_receipt_required;
    bool rupee_baseline_valid;
    uint8_t rupee_item_id;
    uint16_t rupee_baseline;
    uint16_t rupee_wallet_cap;
    uint64_t rupee_baseline_sequence;
    bool resource_receipt_required;
    bool resource_baseline_valid;
    uint8_t resource_item_id;
    uint8_t resource_baseline;
    uint8_t resource_capacity;
    uint64_t resource_baseline_sequence;
    bool heart_receipt_required;
    bool heart_baseline_valid;
    uint8_t heart_item_id;
    uint16_t heart_baseline_maximum_health;
    uint64_t heart_baseline_sequence;
    BlueWakeCoopPickupReceipt typed_receipt;
    BlueWakeCoopWorldEvent event;
} BlueWakeCoopPendingPickupCommit;

typedef struct BlueWakeCoopWorldSeenEvent {
    uint64_t event_id;
    uint64_t connection_generation;
    bool valid;
} BlueWakeCoopWorldSeenEvent;

typedef struct BlueWakeCoopWorldState {
    uint8_t campaign_id[16];
    BlueWakeCoopWorldObject objects[BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS];
    BlueWakeCoopWorldSeenEvent seen[BLUEWAKE_COOP_PLAYERS]
                                    [BLUEWAKE_COOP_WORLD_DEDUP_WINDOW];
    uint32_t seen_next[BLUEWAKE_COOP_PLAYERS];
    uint64_t connection_generation[BLUEWAKE_COOP_PLAYERS];
    // Client event IDs are allocated monotonically within a connection.
    // Keep the committed high-water mark so dedup-window eviction cannot
    // make an old request eligible for replay.
    uint64_t last_committed_event_id[BLUEWAKE_COOP_PLAYERS];
    // Durable deduplication watermark for Beedle operation IDs. These IDs
    // survive reconnects/server restarts independently of frame event IDs.
    uint64_t beedle_last_operation_id[BLUEWAKE_COOP_PLAYERS];
    // Door events can later enter the stale-spend refund path, which bypasses
    // the ordinary event watermark. Track processed door IDs separately so
    // general ring eviction cannot turn an old duplicate into a key refund.
    uint64_t door_event_high_watermark[BLUEWAKE_COOP_PLAYERS];
    uint64_t door_event_window[BLUEWAKE_COOP_PLAYERS][2];
    uint32_t committed_event_count[BLUEWAKE_COOP_PLAYERS];
    uint16_t object_count;
    // Permanent active/completed pig-feed transaction history. This is
    // session state so duplicate feed events and consumed bait remain
    // authoritative after a dedicated-server restart.
    BlueWakeCoopPigFeedTxnStore pig_feed_txns;
    // A claim remains reserved while its exact per-player save delta is
    // pending. Persist these alongside the reservation so a restart retains
    // both the claimant and the captured confirmation baseline.
    BlueWakeCoopPendingPickupCommit pending_pickup_commits[
        BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS];
} BlueWakeCoopWorldState;

typedef enum BlueWakeCoopWorldApplyResult {
    BLUEWAKE_COOP_WORLD_APPLIED = 0,
    BLUEWAKE_COOP_WORLD_DUPLICATE,
    BLUEWAKE_COOP_WORLD_CONFLICT,
    BLUEWAKE_COOP_WORLD_FULL,
    BLUEWAKE_COOP_WORLD_INVALID,
} BlueWakeCoopWorldApplyResult;

void bluewake_coop_world_state_init(BlueWakeCoopWorldState* state);
// Retail TBOX actors encode their authored room in home.angle.x. The runtime
// actor room can remain -1 for a placed chest, so use the authored room as the
// canonical scene room when the live room field is unset.
int8_t bluewake_coop_tbox_scene_room(int8_t actor_room,
                                     int16_t home_angle_x);
// Install a newer server-assigned generation on admission. Older or repeated
// updates are ignored so delayed admission work cannot re-authorize a replaced
// connection. Older event IDs from the replaced connection cannot suppress
// the new connection's events.
void bluewake_coop_world_state_set_connection_generation(
    BlueWakeCoopWorldState* state, uint8_t slot, uint64_t generation);
// Release uncommitted pickup reservations when their claimant disconnects.
void bluewake_coop_world_state_release_pickup_reservations(
    BlueWakeCoopWorldState* state, uint8_t slot);
// Remove the unique uncommitted reservation for an actor/stage when the same
// authoritative actor is confirmed to be carried as a physical prop. Its
// reported room may have changed since reservation. Ambiguous matches and a
// committed reward receipt are preserved.
bool bluewake_coop_world_state_cancel_carried_pickup(
    BlueWakeCoopWorldState* state, uint64_t entity_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE]);
// Drop this player's momentary pressure-switch contribution. With scope set,
// preserve holders only in that stage/room; with a null stage, release all.
void bluewake_coop_world_state_release_transient_switches(
    BlueWakeCoopWorldState* state, uint8_t slot,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room);
// Reclaim released momentary-switch records only after no connected player
// has that room loaded. Peers still in the room need the zero-valued revision
// before the record can disappear; a later room load initializes it released.
void bluewake_coop_world_state_reclaim_unoccupied_transient_switches(
    BlueWakeCoopWorldState* state, uint8_t connected_player_mask,
    const BlueWakeCoopTransform transforms[BLUEWAKE_COOP_PLAYERS]);
// Prepare only for a first-ever receipt-supported pickup whose exact item to
// monotonic progression-bit mapping is known. Returns false for unsupported
// items, an unready/unsequenced baseline, or an item whose bit was already set.
bool bluewake_coop_world_pickup_receipt_begin(
    uint8_t item_id, uint8_t owner_slot, uint8_t stage_save_slot,
    const BlueWakeCoopProgress* baseline,
    BlueWakeCoopPickupReceipt* receipt_out);
// Returns true for bottle-history and unique quest/dungeon progression item
// IDs with exact monotonic receipt mappings. Other pickup classes keep their
// existing commit policy.
bool bluewake_coop_world_pickup_receipt_supported(uint8_t item_id);
bool bluewake_coop_world_pickup_award_receipt_required(uint8_t item_id);
// Unique quest collectibles must not fall back to legacy pickup commit when
// typed proof is unavailable. Bottle-history receipts intentionally retain
// their existing fallback behavior.
bool bluewake_coop_world_pickup_receipt_fail_closed(uint8_t item_id);
// A reward is eligible only on a strictly newer ready progress sample from
// the same slot that contains the receipt's monotonic history bit. Callers
// must keep the world pickup reserved whenever this returns false.
bool bluewake_coop_world_pickup_receipt_matches(
    const BlueWakeCoopPickupReceipt* receipt,
    const BlueWakeCoopProgress* sample, uint8_t owner_slot);
// Rupee pickups are repeatable, so require an exact post-reservation balance
// delta for the item's denomination. At a full wallet, the synchronous award
// callback is the receipt because retail correctly leaves the balance intact.
bool bluewake_coop_world_rupee_pickup_amount(uint8_t item_id,
                                            uint16_t* amount_out);
bool bluewake_coop_world_rupee_receipt_matches(
    uint8_t item_id, uint16_t baseline_rupees, uint16_t wallet_cap,
    uint64_t baseline_sequence, const BlueWakeCoopProgress* sample,
    uint8_t owner_slot);
// Arrow, bomb, and magic pickups are synchronous rewards; the corresponding
// saved resource must show the exact capped increase in a newer sample.
bool bluewake_coop_world_resource_pickup_amount(uint8_t item_id,
                                                uint8_t* resource_index_out,
                                                uint16_t* amount_out);
// Exact item IDs whose award is proven by a maximum-health increase.
bool bluewake_coop_world_heart_pickup_item_supported(uint8_t item_id);
bool bluewake_coop_world_resource_receipt_matches(
    uint8_t item_id, uint8_t baseline_resource, uint8_t resource_capacity,
    uint64_t baseline_sequence, const BlueWakeCoopProgress* sample,
    uint8_t owner_slot);
// Heart Pieces and Heart Containers require the exact monotonic max-health
// increment in a newer sample from the same claimant, in addition to the
// placement-bound reward callback receipt.
bool bluewake_coop_world_heart_receipt_matches(
    uint8_t item_id, uint16_t baseline_maximum_health,
    uint64_t baseline_sequence, const BlueWakeCoopProgress* sample,
    uint8_t owner_slot);
// Validate the placement-bound, event-time health proof before the relay
// accepts a loose heart pickup award receipt. A later progress sample must
// still confirm the same monotonic health increase before claim finalization.
bool bluewake_coop_world_heart_award_event_matches(
    const BlueWakeCoopWorldEvent* event, uint8_t item_id,
    uint16_t baseline_maximum_health, uint64_t baseline_sequence);
// Advance a server-only TBOX heart receipt after the claimant's strictly
// newer progress sample proves the exact +1/+4 maximum-health increase.
bool bluewake_coop_world_tbox_heart_receipt_observe(
    BlueWakeCoopWorldObject* chest, const BlueWakeCoopProgress* sample,
    uint8_t owner_slot);
// A persistent SWHEAVY toggle must bind to an exact live placed type-2 actor
// and a switch explicitly allowlisted for that stage/room.
bool bluewake_coop_world_swheavy_toggle_actor_matches(
    const BlueWakeCoopWorldEvent* proposal,
    const BlueWakeCoopActorSnapshot* actor);
// The caller must hold its world-state lock. The client sends event IDs in
// order; lower IDs are treated as stale even before the bounded dedup window
// fills.
// Accepted events increment the entity revision and return the authoritative
// revision in event_out.
BlueWakeCoopWorldApplyResult bluewake_coop_world_state_apply(
    BlueWakeCoopWorldState* state, uint8_t authenticated_slot,
    uint64_t connection_generation,
    const BlueWakeCoopWorldEvent* proposal,
    BlueWakeCoopWorldEvent* authoritative_event_out);
// Finalize a pickup claim already accepted into the server's pending queue.
// This server-internal transition intentionally does not re-consume its client
// event ID: a later award receipt may have advanced the client's event stream
// while progress confirmation was still pending.
BlueWakeCoopWorldApplyResult bluewake_coop_world_state_commit_pickup_claim(
    BlueWakeCoopWorldState* state, uint8_t authenticated_slot,
    const BlueWakeCoopWorldEvent* pending_claim,
    BlueWakeCoopWorldEvent* authoritative_event_out);
// A duplicate door unlock may still carry evidence that this client spent a
// key locally. Record the first spend for a door and mark later competing
// spends for refund by the progress reducer. Caller holds the world lock.
BlueWakeCoopWorldApplyResult bluewake_coop_world_state_note_door_spend(
    BlueWakeCoopWorldState* state, uint8_t authenticated_slot,
    const BlueWakeCoopWorldEvent* proposal, bool* refund_out);
// Enumerate the current canonical state for a full/late-join snapshot.
const BlueWakeCoopWorldObject* bluewake_coop_world_state_object(
    const BlueWakeCoopWorldState* state, uint16_t index);

#endif
