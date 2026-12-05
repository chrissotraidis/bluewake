// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_ACTOR_INPUT_H
#define BLUEWAKE_COOP_ACTOR_INPUT_H

#include "coop_protocol.h"

#include <stdint.h>

#define BLUEWAKE_COOP_CPAD_INFO_SIZE 0x3Cu
#define BLUEWAKE_COOP_ACTOR_CURRENT_TRANSFORM_SIZE 0x12u

#define BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY 64u
typedef struct BlueWakeCoopActorInputScope {
    uint32_t actor;
    uint32_t stack_pointer;
} BlueWakeCoopActorInputScope;

// Track guest actor-execute invocations by caller stack pointer. The return
// hook's r30 is not consistently the actor passed at entry, so actor is kept
// for diagnostics while stack identity drives cleanup.
bool bluewake_coop_actor_input_scope_push(
    BlueWakeCoopActorInputScope scopes[
        BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY], uint16_t* count,
    uint32_t actor, uint32_t stack_pointer);
bool bluewake_coop_actor_input_scope_pop(
    BlueWakeCoopActorInputScope scopes[
        BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY], uint16_t* count,
    uint32_t actor, uint32_t stack_pointer, bool* outermost);
// Recover an exact returning stack frame if an inner guest callback skipped
// the normal return hook. Discard it and any nested frames above, preserving
// all still-active parent scopes.
bool bluewake_coop_actor_input_scope_unwind(
    BlueWakeCoopActorInputScope scopes[
        BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY], uint16_t* count,
    uint32_t stack_pointer, bool* outermost);

// Replaces the game-side controller interface record with one player's
// synchronized input. The record is the GZLE01 interface_of_controller_pad
// layout; the return value is the new hold mask for the next frame's edges.
uint16_t bluewake_coop_actor_input_apply(
    uint8_t cpad_info[BLUEWAKE_COOP_CPAD_INFO_SIZE],
    const BlueWakeCoopInput* input);

// Packs the owner transform into fopAc_ac_c::current (position + angle).
// The current angle stores X/Y/Z; shape_angle is a separate actor field.
bool bluewake_coop_actor_spawn_transform_apply(
    uint8_t current[BLUEWAKE_COOP_ACTOR_CURRENT_TRANSFORM_SIZE],
    const BlueWakeCoopTransform* transform);

// A headless scene worker only consumes controls from players currently in
// that worker's stage/room. Other players remain simulated by their own scene
// worker or local game instead of driving an unrelated scene copy.
const BlueWakeCoopInput* bluewake_coop_simulator_scene_input(
    const BlueWakeCoopFrame* frame, uint8_t channel,
    const BlueWakeCoopTransform* simulator_scene);

// Outside a player-Link execute scope, route global gamepad reads to the
// player whose scene this simulator shard follows. This is needed for
// player-owned world actors such as that shard's Red Lions.
const BlueWakeCoopInput* bluewake_coop_simulator_world_input(
    const BlueWakeCoopFrame* frame, uint8_t preferred_slot,
    const BlueWakeCoopTransform* simulator_scene);

// While a headless shard executes another player's Link, the game's pad read
// still uses hardware channel zero. Route by the active actor slot in that
// context; only BLUEWAKE_COOP_SIMULATOR_SLOT falls back to the hardware
// channel. Other invalid actor slots return neutral input. Unscoped reads
// should use simulator_world_input instead.
const BlueWakeCoopInput* bluewake_coop_simulator_actor_input(
    const BlueWakeCoopFrame* frame, uint8_t active_actor_slot,
    uint8_t channel, const BlueWakeCoopTransform* simulator_scene);

// Returns the next unconsumed edge for one player and advances the caller's
// per-player cursor. Keep that cursor across repeated frame snapshots; this
// makes retransmitted batches one-shot at the simulator consumer.
bool bluewake_coop_simulator_consume_input_event(
    const BlueWakeCoopFrame* frame, uint8_t player_slot,
    uint64_t* consumed_sequence, BlueWakeCoopInputEvent* event_out);

#endif
