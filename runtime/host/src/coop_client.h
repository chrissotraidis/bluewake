// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_CLIENT_H
#define BLUEWAKE_COOP_CLIENT_H

#include "coop_protocol.h"
#include "coop_beedle_outbox.h"
#include "coop_tbox_outbox.h"

#include <stdbool.h>
#include <stdint.h>

// Join retries transient transport failures and temporary occupied-slot
// rejection for a short bounded interval. Invalid credentials/build/save
// identity fail immediately. After a live transport drops, the worker performs
// the same bounded rejoin; exchange() keeps local play ticking during that
// interval, suppressing one-shot input/world actions until a fresh snapshot.
bool bluewake_coop_client_connect(const char* address, uint16_t port,
                                  const BlueWakeCoopHello* hello);
// Queue one full local scene-actor snapshot for the relay. The network worker
// sends it as a separate sequenced packet on this player's authenticated TCP
// connection. This is a single-slot, non-waiting queue: false means the client
// is disconnected, the snapshot is invalid/too large, the mailbox was busy,
// or the previous poll has not finished sending. It never overwrites a poll.
bool bluewake_coop_client_publish_actors(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count);
// Fifth-role connection for a headless game simulator. Network polling runs
// on its own worker; snapshot reads only copy the latest cached frame.
bool bluewake_coop_simulator_connect(const char* address, uint16_t port,
                                     const uint8_t session_token[16],
                                     const uint8_t game_build_id[32],
                                     uint8_t simulator_shard);
bool bluewake_coop_simulator_publish_actors(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count);
// Select the player index whose transform/input clock is followed by this
// shard. Must be set before the next simulator poll; shard identity remains
// the connection's assigned cache identity.
bool bluewake_coop_simulator_set_followed_player_slot(uint8_t player_slot);
// Publish the followed player's authoritative boat owner slot (1..4), or 0
// when ashore.
bool bluewake_coop_simulator_publish_boat_owner(uint8_t owner_player);
// Publish a cumulative per-player edge-event acknowledgement with the next
// simulator poll. Values may only move forward.
bool bluewake_coop_simulator_acknowledge_input_events(
    uint8_t player_slot, uint64_t sequence);
bool bluewake_coop_simulator_acknowledge_pig_hits(
    uint8_t player_slot, uint64_t connection_generation,
    uint64_t event_id);
bool bluewake_coop_simulator_acknowledge_pig_hit(uint64_t sequence);
bool bluewake_coop_simulator_snapshot(BlueWakeCoopFrame* frame_out);
bool bluewake_coop_simulator_connected(void);
void bluewake_coop_simulator_stop(void);
const char* bluewake_coop_client_last_error(void);
bool bluewake_coop_client_exchange(uint64_t host_frame,
                                   const BlueWakeCoopInput* local_input,
                                   const BlueWakeCoopTransform* local_transform,
                                   uint64_t game_info_hash,
                                   const BlueWakeCoopPose* local_pose,
                                   const BlueWakeCoopProgress* local_progress,
                                   uint8_t boat_owner_player,
                                   BlueWakeCoopFrame* frame_out);
// Queue a revision-checked world-state proposal for the server. The returned
// frame from exchange contains the canonical world snapshot after processing.
bool bluewake_coop_client_submit_world_event(
    const BlueWakeCoopWorldEvent* event);
bool bluewake_coop_client_submit_world_event_with_id(
    const BlueWakeCoopWorldEvent* event, uint64_t* event_id_out);
// Persist a completed reward receipt before queueing it for the relay.
// Receipts are replayed after reconnect/restart until the relay returns a
// terminal accepted/rejected result.
bool bluewake_coop_client_submit_tbox_reward_receipt(
    const BlueWakeCoopWorldEvent* event);
bool bluewake_coop_client_submit_pickup_award_receipt(
    const BlueWakeCoopWorldEvent* event);
// Read the server's result for one exact event ID. Returns UNKNOWN until that
// event has reached the relay; ACCEPTED/REJECTED are terminal outcomes.
BlueWakeCoopWorldEventResult bluewake_coop_client_world_event_result(
    uint64_t event_id);
// Persist and queue one Beedle membership-point award delta. The outbox write
// completes before this returns true, so the award survives a process restart.
bool bluewake_coop_client_submit_beedle_award(uint8_t positive_delta);
// Persist and queue only the reservation for a typed Beedle buy. The result
// query by operation ID becomes ACCEPTED only after the relay reserves funds
// or inventory; retail code must then call finish with the actual outcome.
// Sales must use the unit-price API below so the relay can validate payout.
bool bluewake_coop_client_submit_beedle_trade(
    uint8_t operation_kind, uint8_t item_id, uint8_t quantity,
    uint16_t message_id, uint16_t total_price,
    uint16_t pre_transaction_rupees, uint64_t* operation_id_out,
    uint64_t* event_id_out);
bool bluewake_coop_client_submit_beedle_trade_with_unit_price(
    uint8_t operation_kind, uint8_t item_id, uint8_t quantity,
    uint16_t message_id, uint16_t total_price, uint16_t unit_price,
    uint16_t pre_transaction_rupees, uint64_t* operation_id_out,
    uint64_t* event_id_out);
// Persist and queue the terminal retail outcome after reservation acceptance.
// Reconnect replay preserves this requested phase and remains idempotent.
bool bluewake_coop_client_finish_beedle_trade(
    uint64_t operation_id, bool committed, uint64_t* event_id_out);
// Query the current reservation or terminal result by durable Beedle
// operation ID. This identity survives transport reconnects.
BlueWakeCoopWorldEventResult bluewake_coop_client_beedle_trade_result(
    uint64_t operation_id);
// Read the durable local phase for a pending trade. This distinguishes an
// accepted reservation from an accepted terminal result while retail code
// advances its asynchronous transaction state machine.
bool bluewake_coop_client_beedle_trade_phase(
    uint64_t operation_id, BlueWakeCoopBeedleTradePhase* phase_out);
// The caller must persist operation_id and reserve before retail creation.
// Retries with the same ID are idempotent; query event_id_out via
// world_event_result() until it reaches an accepted/rejected result.
bool bluewake_coop_client_reserve_bomb(
    uint64_t operation_id, uint64_t before_inventory_sequence,
    uint8_t before_bomb_count, uint64_t* event_id_out);
bool bluewake_coop_client_finish_bomb(
    uint64_t operation_id, bool committed,
    uint64_t before_inventory_sequence, uint8_t before_bomb_count,
    uint64_t after_inventory_sequence, uint8_t after_bomb_count,
    uint64_t* event_id_out);
// Rare authoritative interactions may wait for the network worker to return
// the committed object. This never waits while holding the client mailbox.
bool bluewake_coop_client_wait_for_world_object(
    uint64_t entity_id, uint8_t kind,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint32_t timeout_ms, BlueWakeCoopWorldObject* object_out);
bool bluewake_coop_client_connected(void);
// Server-assigned player connection generation, used to keep local progress
// sample IDs ordered across process restarts while the server stays alive.
uint64_t bluewake_coop_client_connection_generation(void);
// True when unacknowledged input edges filled the bounded queue; later edge
// samples are refused (never overwritten) until an acknowledgement frees room.
bool bluewake_coop_client_input_events_full(void);
uint8_t bluewake_coop_client_slot(void);
void bluewake_coop_client_stop(void);

// Load or atomically create this local player's opaque, stable 16-byte ID.
// Slots are zero-based (0..BLUEWAKE_COOP_PLAYERS-1). The file is stored under
// the existing BlueWake Coop user-data directory. Tests may override that
// directory with BLUEWAKE_COOP_IDENTITY_DIR. This ID is not yet sent by the
// network handshake.
bool bluewake_coop_client_load_or_create_identity(
    uint8_t slot, uint8_t identity_out[16]);

// Deterministic contention seam for the client API regression test. Do not
// call from game code.
void bluewake_coop_client_test_lock_mailbox(void);
void bluewake_coop_client_test_unlock_mailbox(void);

#endif
