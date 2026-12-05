// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_ACTOR_TRANSFORM_H
#define BLUEWAKE_COOP_ACTOR_TRANSFORM_H

#include "coop_protocol.h"

typedef bool (*BlueWakeCoopGuestRangeCheck)(void* context, uint32_t address,
                                            uint32_t size);
typedef uint8_t (*BlueWakeCoopGuestRead8)(void* context, uint32_t address);
typedef void (*BlueWakeCoopGuestWrite8)(void* context, uint32_t address,
                                        uint8_t value);
typedef void (*BlueWakeCoopGuestWrite16)(void* context, uint32_t address,
                                         uint16_t value);
typedef void (*BlueWakeCoopGuestWrite32)(void* context, uint32_t address,
                                         uint32_t value);

// Applies a relayed GZLE01 fopAc_ac_c transform to guest actor memory.
// Rejects non-finite position/velocity/speedF fields before writing anything.
// The callbacks allow the host emulator's address validation and guest-endian
// writes to remain authoritative while the field mapping is unit-testable.
bool bluewake_coop_actor_transform_apply(
    void* context, uint32_t actor, const BlueWakeCoopTransform* transform,
    BlueWakeCoopGuestRangeCheck range_check,
    BlueWakeCoopGuestWrite8 write8, BlueWakeCoopGuestWrite16 write16,
    BlueWakeCoopGuestWrite32 write32);

// Compose a carrier-local visual attachment with an authoritative Link
// transform. No guest actor pointers or local process IDs are involved.
bool bluewake_coop_actor_attachment_compose(
    const BlueWakeCoopTransform* carrier,
    const uint32_t relative_position_bits[3], int16_t relative_yaw,
    uint32_t world_position_bits_out[3], int16_t* world_yaw_out);

// Capture a world-space actor pose as a bounded carrier-local offset. This is
// the inverse of actor_attachment_compose and is safe at large world coords.
bool bluewake_coop_actor_attachment_capture(
    const uint32_t carrier_position_bits[3], int16_t carrier_yaw,
    const uint32_t actor_position_bits[3], int16_t actor_yaw,
    uint32_t relative_position_bits_out[3], int16_t* relative_yaw_out);

// Compose a carried actor's Link-local pose only for the same active room.
// Its carrier slot and actor stage/room must match the supplied transform.
bool bluewake_coop_actor_carrier_compose(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* carrier,
    uint32_t world_position_bits_out[3], int16_t* world_yaw_out);

// Resolve a carried actor's render pose. Prefer a composed carrier-local pose
// when the matching carrier transform is available; otherwise fall back to
// the carried actor's authoritative world pose from the same snapshot.
bool bluewake_coop_actor_carrier_pose_resolve(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* carrier,
    uint32_t world_position_bits_out[3], int16_t* world_yaw_out,
    bool* used_carrier_transform_out);

// Compose a pig from the carrier transform embedded in the same actor
// snapshot as its Link-local pose. The sample identity must be nonzero; this
// path deliberately does not consult a separately relayed player transform.
bool bluewake_coop_pig_attachment_compose(
    const BlueWakeCoopActorSnapshot* pig,
    uint32_t world_position_bits_out[3], int16_t* world_yaw_out);

// Applies valid shared health fields in GZLE01 fopAc_ac_c (0x284/0x285).
// max_health must be positive and health must be in [0, max_health]. A single
// validated range check protects both adjacent signed-byte fields.
bool bluewake_coop_actor_health_apply(
    void* context, uint32_t actor, int8_t max_health, int8_t health,
    BlueWakeCoopGuestRangeCheck range_check,
    BlueWakeCoopGuestWrite8 write8);

// Applies only damage already accepted by the relay to the scene owner's
// native enemy. It never raises local health or changes authored max health,
// so the owner keeps native AI/combat while shared damage still converges.
bool bluewake_coop_actor_health_reduce_to_canonical(
    void* context, uint32_t actor, int8_t canonical_max_health,
    int8_t canonical_health, BlueWakeCoopGuestRangeCheck range_check,
    BlueWakeCoopGuestRead8 read8, BlueWakeCoopGuestWrite8 write8);

// Produces the deterministic owner transform used to fan four co-located
// network players into distinct nearby world positions. Active peers may be
// in different rooms while joining; empty slots never prevent local spacing.
bool bluewake_coop_actor_spawn_spacing(
    const BlueWakeCoopFrame* frame, uint8_t local_slot,
    BlueWakeCoopTransform* spaced_transform_out);

// Determines the deterministic owner offset when the local Red Lions overlaps
// another owner's authoritative boat snapshot. Ships need their own overlap
// check: player Links may already be spaced while their boats still stack.
bool bluewake_coop_actor_boat_spawn_delta(
    const BlueWakeCoopFrame* frame, uint8_t local_slot,
    const uint32_t local_boat_position_bits[3],
    float* delta_x_out, float* delta_z_out);

// Applies a finite X/Z displacement to a guest actor position while
// preserving its height. Used to keep each sea-session boat beside its owner
// when identical save cards place every player and boat together.
bool bluewake_coop_actor_spawn_translate_xz(
    const uint32_t position_bits[3], float delta_x, float delta_z,
    uint32_t translated_position_bits_out[3]);

// Builds the GZLE01 actor base transform used by mDoMtx_trans followed by
// mDoMtx_stack_c::ZXYrotM. The returned 3x4 matrix is row-major IEEE-754 bits.
bool bluewake_coop_actor_base_matrix(
    const uint32_t position_bits[3], const int16_t shape_angles[3],
    uint32_t matrix_bits_out[12]);

// Reports whether two snapshots for the same placed Movebox require the same
// replica model-matrix and moving-background collision refresh. Snapshot
// revision is intentionally excluded so steady observations do not repeat
// guest-side refresh calls.
bool bluewake_coop_movebox_refresh_state_equal(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second);

// Copies a synchronized world-space rig pose with the player's deterministic
// render-only spawn offset applied to every joint matrix translation.
bool bluewake_coop_pose_spawn_offset(
    const BlueWakeCoopPose* pose, uint8_t player_slot,
    BlueWakeCoopPose* offset_pose_out);

#endif
