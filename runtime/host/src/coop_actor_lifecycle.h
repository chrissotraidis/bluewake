// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_ACTOR_LIFECYCLE_H
#define BLUEWAKE_COOP_ACTOR_LIFECYCLE_H

#include <stdbool.h>
#include <stdint.h>
#include "coop_protocol.h"

enum {
    BLUEWAKE_COOP_FAIRY_PROFILE = 0x016A,
    BLUEWAKE_COOP_ITEM_STATUS_IDLE = 0,
    BLUEWAKE_COOP_ITEM_STATUS_IDLE_ALT = 1,
    BLUEWAKE_COOP_ITEM_STATUS_COLLECTING_FIRST = 5,
    BLUEWAKE_COOP_ITEM_STATUS_COLLECTING_LAST = 9,
    BLUEWAKE_COOP_ITEM_BLUE_CHU_JELLY = 0x4B,
    BLUEWAKE_COOP_ITEM_FLAG_BOOMERANG = 0x08,
    BLUEWAKE_COOP_ITEM_FLAG_HOOK = 0x40,
    BLUEWAKE_COOP_ACTOR_FLAG_HOOK_CARRY = 0x00100000,
    BLUEWAKE_COOP_ITEM_FIRST_FLAG_BIT = 0,
    BLUEWAKE_COOP_ITEM_LAST_FLAG_BIT = 31,
    BLUEWAKE_COOP_ACTOR_STATUS_CARRY = 0x00002000,
    BLUEWAKE_COOP_ACTOR_ATTENTION_ACTION_CARRY = 0x00000010,
};

// True only for a normal placed pickup that the merged live save already
// marks collected. Runtime drops and items in active interactions are local.
bool bluewake_coop_item_should_remove_duplicate(
    uint16_t profile_name, uint16_t set_id, uint32_t parameters,
    uint8_t item_bit_number, uint8_t item_number, uint8_t item_status,
    uint8_t item_flags, uint32_t actor_status, uint32_t collected_item_bits);

// True while retail itemGetExecute is in its multi-frame collection sequence.
bool bluewake_coop_item_status_is_collecting(uint8_t item_status);

// Runtime profiles that may be materialized for drawing on a client when the
// headless simulator is absent. These actors remain non-authoritative locally;
// the helper only centralizes the visual-replica admission policy.
bool bluewake_coop_runtime_render_only_profile_allowed(uint16_t profile_name,
                                                       uint16_t bomb_profile);

enum {
    BLUEWAKE_COOP_REMOTE_CARRY_CULL_SCOPE_CAPACITY = 256u,
    BLUEWAKE_COOP_ACTOR_STATUS_CULL = 0x00000100u,
};
typedef struct BlueWakeCoopRemoteCarryCullScope {
    uint32_t actor_address;
    uint32_t process_id;
    uint32_t original_status;
    uint8_t restore_status;
} BlueWakeCoopRemoteCarryCullScope;
typedef struct BlueWakeCoopRemoteCarryCullState {
    BlueWakeCoopRemoteCarryCullScope scopes[
        BLUEWAKE_COOP_REMOTE_CARRY_CULL_SCOPE_CAPACITY];
    uint16_t depth;
    uint16_t overflow_depth;
} BlueWakeCoopRemoteCarryCullState;
// Pair every fopAc_Draw entry with its return. Confirmed remote-carried actors
// have only their CULL bit cleared for that call, then their full original
// status word is restored at return. Inactive markers preserve nested-call
// stack alignment. Entry returns false only when scope capacity is exhausted.
bool bluewake_coop_remote_carry_cull_scope_begin(
    BlueWakeCoopRemoteCarryCullState* state, uint32_t actor_address,
    uint32_t process_id, uint32_t actor_status, bool remotely_carried,
    uint32_t* status_out);
bool bluewake_coop_remote_carry_cull_scope_end(
    BlueWakeCoopRemoteCarryCullState* state, uint32_t* actor_address_out,
    uint32_t* process_id_out, uint32_t* original_status_out,
    bool* restore_status_out);
// Keep entry/return pairing intact if nesting exceeds the fixed scope array.
bool bluewake_coop_remote_carry_cull_scope_overflow_end(
    BlueWakeCoopRemoteCarryCullState* state);

// Link is a replicated player pose, never a carryable world actor.
bool bluewake_coop_actor_profile_can_be_carried(uint16_t profile_name);
// Runtime pickup props can mutate parameters after their stable server actor
// identity has been assigned. This does not authorize identity by itself.
bool bluewake_coop_runtime_pickup_parameters_may_change(
    uint16_t profile_name);
bool bluewake_coop_runtime_actor_parameters_match(
    uint16_t profile_name, uint32_t local_parameters,
    uint32_t snapshot_parameters, uint8_t expected_runtime_created,
    uint8_t snapshot_runtime_created, bool identity_authoritative,
    bool server_rejected_birth, uint64_t bound_actor_id,
    uint64_t snapshot_actor_id);
// Physical carry includes both Link's hand-grab state and the hook/boomerang
// carry state. Such ITEM replicas must not enter synthetic reward pickup.
bool bluewake_coop_actor_is_carry_target(uint16_t profile_name,
                                         uint32_t actor_status);
// A generic ITEM is a physical prop rather than a reward when the retail
// actor is carryable, the snapshot marks it as a prop/carried, or local Link
// is bound to it. Such actors must bypass shared item-get/reward handling.
bool bluewake_coop_item_is_physical_carry_prop(
    uint16_t profile_name, uint32_t actor_status, uint8_t carrier_player,
    bool carry_prop, bool local_link_holds_actor);
// Only placed ITEM pickups may enter the synthetic shared reward path.
// Runtime-created drops and active-interaction items stay local. Recheck
// immediately before retail reward dispatch because pickup and carry reports
// can race.
bool bluewake_coop_item_snapshot_is_rewardable(
    const BlueWakeCoopActorSnapshot* actor);
// Add authenticated runtime reward drops to the shared pickup path only when
// the caller has recognized a supported exact-receipt reward type. Physical
// carry props and mismatched runtime item numbers are never rewards.
bool bluewake_coop_item_snapshot_is_shareable_reward(
    const BlueWakeCoopActorSnapshot* actor, uint8_t item_number,
    bool runtime_reward_supported);
// A generic ITEM with another player's carrier identity needs its own remote
// draw even if the carry_prop flag has not caught up yet, or the owner hides
// the local actor and renders the prop through Link's hand path.
bool bluewake_coop_item_remote_carrier_requires_draw(
    const BlueWakeCoopActorSnapshot* actor, uint8_t local_player);

// Apply replicated visibility only when it was observed on an authoritative
// runtime item/carry prop. Remote carriers need a local model regardless.
bool bluewake_coop_item_replica_visibility_is_authoritative(
    const BlueWakeCoopActorSnapshot* actor, bool remote_carrier);

// Runtime replicas outside the local visual interest radius stay on the
// authoritative simulator and are materialized when a player approaches.
bool bluewake_coop_actor_snapshot_within_horizontal_radius(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* local_player, float radius);
// Rendered peers create only nearby runtime actors. The simulator keeps the
// full authoritative actor set; ships and actors carried by another player
// are always eligible for local materialization.
bool bluewake_coop_actor_snapshot_in_render_interest(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* local_player, float radius,
    bool simulator_authority_active);
// Apply an authoritative ITEM snapshot's retail visibility bit to a remote
// replica while preserving unrelated draw flags. A remotely carried prop may
// force the bit on because the owner can hide its ITEM model while rendering
// the prop through Link's hand path.
uint8_t bluewake_coop_item_replica_draw_flags(
    uint8_t local_draw_flags, bool snapshot_visible,
    bool force_remote_carried_draw);
// Reconcile the retail carry bit on a remote actor replica. Preserve the
// local game's own carry state when its Link is the carrier, but keep the
// native bit clear when another player's Link carries the prop; that remote
// attachment is rendered from carrier_player and carrier-relative pose.
// Clear the local bit on release unless the local Link already holds it.
uint32_t bluewake_coop_actor_reconcile_remote_carry_status(
    uint32_t actor_status, uint8_t carrier_player, uint8_t local_player,
    bool local_link_holds_actor);
// A remote carryable prop must not remain a local carry target while another
// player holds it. When that shared prop is released, restore its carry target
// flag so any player can pick it up again.
uint32_t bluewake_coop_actor_reconcile_remote_carry_attention(
    uint32_t attention_flags, uint8_t carrier_player, uint8_t local_player,
    bool carry_prop);
// A player may publish only actors assigned to its scene shard. A locally
// carried actor is the exception so its pickup and release pose can migrate.
bool bluewake_coop_actor_publisher_may_publish(
    const BlueWakeCoopActorSnapshot* authoritative_actor,
    uint8_t publisher_slot, bool reports_carrier_is_publisher);

// Resolve the canonical save bit for a TBOX actor. Function types 7 and 8
// store their chest bits in the special SEA2 stage record; other TBOX types
// use the currently active stage record. Returns false for non-TBOX actors.
bool bluewake_coop_tbox_is_open(uint16_t profile_name, uint32_t parameters,
                                uint32_t active_stage_tbox_bits,
                                uint32_t sea2_tbox_bits, bool* is_open);
// Clear a cached player rig when its scene transform is inactive, so a room
// transition cannot relay the previous scene's stale avatar pose.
void bluewake_coop_player_pose_clear_if_inactive(
    BlueWakeCoopPose* pose, const BlueWakeCoopTransform* transform);
// Stable key for one persistent treasure chest, independent of process-local
// actor pointers. Stage and room are also carried separately in world events.
uint64_t bluewake_coop_tbox_world_entity_id(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint32_t parameters);

enum {
    BLUEWAKE_COOP_PHASE5_STABLE_RETRACES = 120,
    BLUEWAKE_COOP_SPAWN_TIMEOUT_RETRACES = 600,
    BLUEWAKE_COOP_SPAWN_MAX_WAIT_RETRACES = 900,
    BLUEWAKE_COOP_RUNTIME_SPAWN_STATUS_RETRY_WAIT = 7,
    BLUEWAKE_COOP_RUNTIME_SPAWN_STATUS_FAILED = 3,
    BLUEWAKE_COOP_RUNTIME_SPAWN_MAX_ATTEMPTS = 3,
    BLUEWAKE_COOP_RUNTIME_SPAWN_RETRY_COOLDOWN_RETRACES = 30,
    // A runtime actor must be spatially close to its authoritative instance;
    // beyond this, fail closed rather than bind/delete a distant duplicate.
    BLUEWAKE_COOP_RUNTIME_MATCH_MAX_DISTANCE = 2048,
    BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY = 512,
    // Signature sequence history survives actor deletion and scene changes
    // so runtime IDs are not reused while stale tombstones/events can exist.
    // Keep this substantially larger than the simultaneous actor limit: one
    // long playthrough can create many distinct drops and temporary actors.
    BLUEWAKE_COOP_RUNTIME_SIGNATURE_CAPACITY = 8192,
    // Open-addressed lookup for the session-lifetime signature history. Keep
    // at most 50% load so repeated actor observations do not scan history.
    BLUEWAKE_COOP_RUNTIME_SIGNATURE_INDEX_CAPACITY = 16384,
    BLUEWAKE_COOP_RUNTIME_APPLIED_BIRTH_CAPACITY = 4096,
    // Retired actor IDs stay tracked for the full session so delayed snapshots
    // cannot resurrect them. This is history capacity, not simultaneous actor
    // capacity; the latter remains bounded by ACTOR_MAX_ENTITIES.
    BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY = 8192,
    // Open-addressed index stays at or below 50% load at full history capacity.
    BLUEWAKE_COOP_ACTOR_REVISION_INDEX_CAPACITY = 16384,
};

// A failed runtime create is retryable only a bounded number of times. The
// caller records the failure retrace and uses retry_due before requeueing.
uint8_t bluewake_coop_runtime_spawn_failure_status(uint8_t attempts);
bool bluewake_coop_runtime_spawn_retry_due(
    uint8_t status, uint8_t attempts, uint64_t retrace,
    uint64_t failure_retrace);

typedef struct BlueWakeCoopActorRevisionEntry {
    uint64_t actor_id;
    uint32_t guest_actor;
    uint32_t ownership_epoch;
    uint32_t revision;
    uint8_t active;
    bool initialized;
} BlueWakeCoopActorRevisionEntry;

// Revisions are tracked by network identity, independently of the local guest
// address. Keeping retired identities prevents a reused guest address or a
// recreated local actor from making delayed old snapshots authoritative again.
typedef struct BlueWakeCoopActorRevisionTracker {
    BlueWakeCoopActorRevisionEntry entries[
        BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY];
    // Encodes entry index + 1; zero is an empty bucket. Entries remain the
    // source of truth and are never removed before a session reset.
    uint16_t index[BLUEWAKE_COOP_ACTOR_REVISION_INDEX_CAPACITY];
    uint16_t count;
} BlueWakeCoopActorRevisionTracker;

// Accept an equal revision only when its active/tombstone state agrees with
// the previously accepted state, except that a tombstone may be followed by a
// live incarnation at a different local guest address (same-frame respawn).
// Returns false for stale/conflicting data or when the bounded tracker cannot
// safely record a new identity.
bool bluewake_coop_actor_revision_update(
    BlueWakeCoopActorRevisionTracker* tracker, uint64_t actor_id,
    uint32_t guest_actor, uint32_t ownership_epoch, uint32_t revision,
    uint8_t active);
void bluewake_coop_actor_revision_reset(
    BlueWakeCoopActorRevisionTracker* tracker);
// Return a strictly newer nonzero serial for a new actor-state transition.
// Zero is reserved on the wire, including when the serial wraps.
uint32_t bluewake_coop_actor_next_revision(uint32_t previous_revision);
// A client acknowledges a deletion only if that actor's nonzero-ID tombstone
// was actually present in the exact snapshot whose simulator sequence it sent.
bool bluewake_coop_actor_tombstone_was_sent(
    uint64_t actor_id, const uint64_t* sent_tombstone_ids,
    uint16_t sent_tombstone_count);

// A locally deleted network-created runtime replica is presentation cleanup,
// not proof that the shared-world actor was destroyed. Its source actor's
// publisher remains responsible for the authoritative tombstone.
bool bluewake_coop_runtime_replica_deletion_is_cleanup(
    const BlueWakeCoopActorSnapshot* tombstone,
    bool registered_network_replica);
bool bluewake_coop_runtime_actor_deletion_is_non_authoritative_replica(
    const BlueWakeCoopActorSnapshot* authoritative_actor,
    uint8_t publisher_slot);

typedef enum BlueWakeCoopRuntimeIdentityResult {
    BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID = 0,
    BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE = 1,
    BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY_REACHED = 2,
    // A cached live actor matched the creation signature, but position-based
    // reconciliation could not identify exactly one incarnation.
    BLUEWAKE_COOP_RUNTIME_IDENTITY_AMBIGUOUS = 3,
} BlueWakeCoopRuntimeIdentityResult;

typedef struct BlueWakeCoopRuntimeIdentityEntry {
    uint64_t actor_id;
    uint64_t signature_id;
    uint64_t parent_bind_retry_retrace;
    uint32_t guest_actor;
    uint32_t birth_token;
    uint32_t applied_birth_token;
    uint16_t spawn_ordinal;
    bool authoritative;
    bool server_rejected_birth;
} BlueWakeCoopRuntimeIdentityEntry;

typedef struct BlueWakeCoopRuntimeSignatureSequence {
    uint64_t signature_id;
    uint32_t next_ordinal;
} BlueWakeCoopRuntimeSignatureSequence;

typedef struct BlueWakeCoopRuntimeAppliedBirth {
    uint64_t signature_id;
    uint64_t actor_id;
    uint32_t token;
    uint16_t spawn_ordinal;
} BlueWakeCoopRuntimeAppliedBirth;

// Runtime actors (setID == 0xFFFF) have no stage-placement ID. Their
// signature identifies a spawn sequence; a simulator-assigned ordinal
// distinguishes simultaneous or repeated instances within that sequence.
typedef struct BlueWakeCoopRuntimeIdentityTracker {
    BlueWakeCoopRuntimeIdentityEntry entries[
        BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY];
    uint16_t count;
    // Changes when a lookup key (guest_actor or canonical actor_id) is added
    // or changes. Derived indexes can avoid rebuilding for ordinary metadata.
    uint32_t entries_generation;
    BlueWakeCoopRuntimeSignatureSequence signatures[
        BLUEWAKE_COOP_RUNTIME_SIGNATURE_CAPACITY];
    uint16_t signature_count;
    // Encodes signature-array index + 1; zero is an empty bucket. Entries are
    // append-only until a full tracker reset, so scene resets retain the index.
    uint16_t signature_index[
        BLUEWAKE_COOP_RUNTIME_SIGNATURE_INDEX_CAPACITY];
    // Retain grant receipts after guest actors are deleted or the scene
    // changes, so delayed server snapshot replays stay idempotent.
    BlueWakeCoopRuntimeAppliedBirth applied_births[
        BLUEWAKE_COOP_RUNTIME_APPLIED_BIRTH_CAPACITY];
    uint16_t applied_birth_count;
} BlueWakeCoopRuntimeIdentityTracker;

// Seed per-signature runtime ordinals from authoritative cached snapshots.
// This prevents a reconnected simulator from reusing ordinals already issued
// before its local identity tracker was lost.
bool bluewake_coop_runtime_identity_seed_from_snapshots(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count);

// Select the nearest active Link in an actor's stage and room. Equal-distance
// ties resolve by slot number so clients with the same synchronized transforms
// select the same target.
uint8_t bluewake_coop_actor_target_slot(
    const BlueWakeCoopFrame* frame, const uint8_t stage_name[8],
    int8_t room, const uint32_t actor_position_bits[3]);
// Assign a newly observed Red Lions actor to the nearest active Link in the
// same scene. Returns zero when no player can own it, otherwise slot + 1.
uint8_t bluewake_coop_ship_nearest_owner_player(
    const BlueWakeCoopFrame* frame,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    const uint32_t ship_position_bits[3]);
// Scope a Red Lions placement/runtime ID to its owning player, so separate
// simulator copies of the same scene boat remain distinct network actors.
uint64_t bluewake_coop_ship_owner_actor_id(uint64_t actor_id,
                                           uint8_t owner_player);
// True when an active Red Lions snapshot is owned by this local player slot.
// Unassigned ships and non-ship actors are never treated as locally owned.
bool bluewake_coop_ship_owned_by_slot(
    const BlueWakeCoopActorSnapshot* actor, uint8_t local_slot);
// A cached boat must not be fanned out after its owning player disconnects,
// even if the simulator shard that last reported it remains connected.
bool bluewake_coop_ship_owner_connected(uint8_t connected_player_mask,
                                       uint8_t owner_player);
// Runtime-spawn matching normally requires an actor's room to equal its
// authored spawn room. Open-sea KAMOME and Red Lions (spawn room -1) can be
// replicated into another loaded room of their stage. The caller separately
// verifies the snapshot's stage against the local scene.
bool bluewake_coop_runtime_actor_matches_scene_room(
    const BlueWakeCoopActorSnapshot* actor, int8_t scene_room);
// True only when an actor is eligible for this locally loaded scene. The
// Red Lions additionally require the gameplay sea stage and a water/sea-floor
// location, preventing global room identity from leaking onto island land.
bool bluewake_coop_runtime_actor_matches_scene(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* scene);
// Resolve the client-local room for a remote runtime seagull in the open sea.
// The wire snapshot keeps its authoritative owner's room; only the local actor
// process is rebound so the native room draw/execute pass can include it.
bool bluewake_coop_kamome_process_room_for_viewer(
    const BlueWakeCoopActorSnapshot* actor,
    const uint8_t local_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t local_room, uint8_t local_slot, bool simulator_mode,
    int8_t* process_room_out);
// The fifth-role simulator has no player slot of its own. Its single loaded
// scene can simulate the active players only when their transforms share one
// stage and room; inactive slots do not constrain the scene.
bool bluewake_coop_frame_players_share_room(const BlueWakeCoopFrame* frame);
// Whether one network player belongs to a simulator's currently loaded
// stage/room. A simulator can route its own scene even when other players are
// elsewhere; it cannot simulate those other scenes from this game instance.
bool bluewake_coop_frame_slot_shares_scene(
    const BlueWakeCoopFrame* frame, uint8_t slot,
    const BlueWakeCoopTransform* scene_transform);
// Keep a configured simulator shard bound to its assigned player slot. In
// automatic mode, keep the current player while they remain in a valid game
// scene; otherwise prefer the first valid gameplay scene, then any connection.
// Returns SIMULATOR_SLOT when automatic mode has no connected players.
uint8_t bluewake_coop_simulator_follow_slot(
    const BlueWakeCoopFrame* frame, uint8_t preferred_slot,
    uint8_t current_slot);
// Retire authority for snapshots outside a common active stage. This is a
// cache-scope change, not a gameplay deletion tombstone; actor_id is cleared.
// Do not change split-stage frames.
uint16_t bluewake_coop_prune_stale_actor_stages(
    BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    const BlueWakeCoopFrame* frame);
// Mark snapshots outside the headless simulator's current stage/room as
// unavailable to that shard (actor_id zero), not gameplay deletions. An
// inactive/invalid simulator transform preserves the cache.
uint16_t bluewake_coop_prune_stale_actor_scene(
    BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    const BlueWakeCoopTransform* simulator_scene);
// Tailor a relay frame to one player's loaded stage and room. The relay keeps
// tombstones globally until relevant clients acknowledge them; unrelated scene
// tombstones must not consume this client's actor budget or lookup work.
uint16_t bluewake_coop_frame_filter_actor_stage(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* local_transform);

// Build a stable cross-process key for an actor placement. The spawn
// discriminator must come from deterministic placement data (or a
// server-assigned spawn sequence for runtime-created actors); never pass a
// process-local actor pointer or process ID. Zero means invalid input.
uint64_t bluewake_coop_actor_stable_id(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t home_position_bits[3], uint32_t spawn_discriminator);

uint64_t bluewake_coop_runtime_actor_id(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t home_position_bits[3]);
// Namespace a runtime child actor by its parent's stable network ID and its
// own creation signature. Never use the parent's guest process ID here.
uint64_t bluewake_coop_runtime_child_signature_id(
    uint64_t parent_actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t home_position_bits[3]);
// Give repeated runtime actors with identical creation signatures distinct
// IDs. The ordinal is assigned by first-observation order in the authoritative
// simulator and copied in every actor snapshot. Clients use it to bind their
// corresponding local instance, including server-requested spawns.
uint64_t bluewake_coop_runtime_actor_instance_id(
    uint64_t signature_id, uint16_t spawn_ordinal);
// Recover a child actor's already-published identity when its process-local
// parent mapping is unavailable at deletion time. Placed children match their
// exact stable ID and spawn signature. Runtime children use a unique nearest
// current position; ambiguous or root candidates are rejected.
bool bluewake_coop_actor_cached_child_deletion_identity(
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t spawn_room, int8_t room, uint16_t profile_name,
    uint32_t parameters, const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint8_t runtime_created,
    uint64_t required_actor_id, uint64_t* actor_id_out,
    uint64_t* parent_actor_id_out, uint16_t* spawn_ordinal_out);
BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_assign(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint64_t signature_id,
    uint32_t guest_actor, uint64_t* actor_id_out,
    uint16_t* spawn_ordinal_out);
// Resolve a client-local actor to the server's signature+ordinal identity.
// If the server snapshot arrives before local creation, this also binds the
// authoritative ordinal so later observations find the same actor ID.
BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_resolve(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint64_t signature_id,
    uint32_t guest_actor, uint16_t spawn_ordinal, bool authoritative,
    uint64_t* actor_id_out);
// Match one local runtime actor against all authoritative snapshots with the
// same creation signature. Earlier ordinals may already belong to other local
// instances; keep searching instead of dropping a valid later match. An
// existing authoritative binding for this guest actor takes precedence over a
// nearer tombstone belonging to another instance.
BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_match_actor(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t spawn_room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint32_t guest_actor,
    uint64_t* actor_id_out, uint16_t* spawn_ordinal_out);
// Reconcile a locally provisional identity to the closest live authoritative
// snapshot with the same stored creation signature. This is for actors whose
// mutable retail state changed before the normal signature matcher could run.
BlueWakeCoopRuntimeIdentityResult
bluewake_coop_runtime_identity_reconcile_provisional(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    uint64_t signature_id, const uint32_t current_position_bits[3],
    uint32_t guest_actor, uint64_t* actor_id_out,
    uint16_t* spawn_ordinal_out);
BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_match_child(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    uint64_t parent_actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t spawn_room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint32_t guest_actor,
    uint64_t* actor_id_out, uint16_t* spawn_ordinal_out);
// Reconnect-only matching: unlike normal client reconciliation, inactive
// tombstones cannot bind a newly created simulator actor.
BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_match_live_actor(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t spawn_room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint32_t guest_actor,
    uint64_t* actor_id_out, uint16_t* spawn_ordinal_out);
BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_match_live_child(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    uint64_t parent_actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t spawn_room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint32_t guest_actor,
    uint64_t* actor_id_out, uint16_t* spawn_ordinal_out);
BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_bind(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint64_t signature_id,
    uint32_t guest_actor, uint16_t spawn_ordinal, uint64_t* actor_id_out);
// Resolve a local runtime actor to an identity already authenticated by a
// server snapshot or birth grant. Provisional client-assigned IDs are rejected.
bool bluewake_coop_runtime_identity_authoritative_actor_id(
    const BlueWakeCoopRuntimeIdentityTracker* tracker,
    uint32_t guest_actor, uint64_t* actor_id_out);
// Attach a process-local birth token to the exact guest actor after its
// factory ticket has been verified. Server grants can then rebind this actor
// without relying on local spawn order.
bool bluewake_coop_runtime_identity_set_birth_token(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint32_t guest_actor,
    uint32_t birth_token);
// Record an explicit server rejection for this exact pending birth. The
// caller can then retire that local actor instead of retrying an unshared
// runtime child on every simulator poll.
bool bluewake_coop_runtime_identity_reject_birth(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint32_t birth_token,
    uint64_t signature_id);
bool bluewake_coop_runtime_identity_apply_birth_grant(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint32_t birth_token,
    uint64_t actor_id, uint16_t spawn_ordinal);
BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_observe(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint64_t actor_id,
    uint32_t guest_actor);
// Release an actor at deletion time without reusing its signature ordinal.
// removed_index_out identifies the parallel host-side timestamp entry that
// must be compacted with the tracker.
bool bluewake_coop_runtime_identity_forget(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint32_t guest_actor,
    uint16_t* removed_index_out);
void bluewake_coop_runtime_identity_reset(
    BlueWakeCoopRuntimeIdentityTracker* tracker);
// Drop process-local actor bindings when the simulator changes scenes while
// preserving per-signature ordinals for the lifetime of this process. This
// prevents a return to a previously visited scene from reusing runtime IDs.
void bluewake_coop_runtime_identity_scene_reset(
    BlueWakeCoopRuntimeIdentityTracker* tracker);

// Functional actor ownership must outlive bounded diagnostic traces. Only the
// registered remote actor on its initializing guest thread owns this scope.
typedef struct BlueWakeCoopActorPhase2 {
    uint32_t actor;
    uint32_t thread;
} BlueWakeCoopActorPhase2;

typedef struct BlueWakeCoopActorAngles {
    uint16_t current_yaw;
    uint16_t shape_yaw;
    bool initialized;
} BlueWakeCoopActorAngles;

// Wind Waker keeps the last Link angles in shared globals. Swap a remote
// actor's pair in around its execute pass, then retain its updated pair while
// restoring the values that belonged to the local Link.
bool bluewake_coop_actor_angles_enter(BlueWakeCoopActorAngles* state,
    uint16_t shared_angles[2], const uint16_t actor_angles[2],
    uint16_t previous_angles[2]);
bool bluewake_coop_actor_angles_leave(BlueWakeCoopActorAngles* state,
    uint16_t shared_angles[2], const uint16_t previous_angles[2]);
void bluewake_coop_actor_angles_sync(BlueWakeCoopActorAngles* state,
    uint16_t current_yaw, uint16_t shape_yaw);

bool bluewake_coop_actor_phase2_begin(BlueWakeCoopActorPhase2* scope,
    uint32_t actor, uint32_t thread, uint8_t actor_slot, uint8_t local_slot);
bool bluewake_coop_actor_phase2_on_thread(
    const BlueWakeCoopActorPhase2* scope, uint32_t thread);
void bluewake_coop_actor_phase2_end(BlueWakeCoopActorPhase2* scope,
    uint32_t actor, uint32_t thread);

// Select an alternate parent only for Game-heap allocations owned by the
// initializing remote Link. Other threads, parents and inactive scopes retain
// their requested heap. The caller validates both guest heap pointers first.
uint32_t bluewake_coop_actor_heap_parent(
    const BlueWakeCoopActorPhase2* scope, uint32_t thread,
    uint32_t requested_parent, uint32_t game_heap, uint32_t system_heap);

// Enlarge only the initializing remote Link's estimated solid heap. Keep the
// retail 0xB0000 request for local actors, other threads, and other allocations.
uint32_t bluewake_coop_actor_heap_size(
    const BlueWakeCoopActorPhase2* scope, uint32_t thread, uint32_t actor,
    uint32_t requested_size, bool expanded);

// Bind a pose-clone model to its remote Link only while the guest pointer is
// validated and still carries the recorded process ID. Otherwise use the
// known-valid local Link as a pose-only fallback.
uint32_t bluewake_coop_actor_model_owner(
    uint32_t local_actor, uint32_t remote_actor, uint32_t expected_process_id,
    bool remote_actor_valid, uint32_t observed_process_id);

// Admit multiplayer actor creation only after the local game's control gate
// has remained ready for eight distinct VI retraces. Repeated callbacks within
// one retrace must not advance the debounce.
bool bluewake_coop_control_admission_update(
    bool ready, uint64_t retrace, uint64_t* last_retrace,
    uint8_t* ready_retraces);

// Phase 6 is the normal completed-transition marker. A loaded save can remain
// at phase 5, so admit it only after the real player-control facts have stayed
// ready for two seconds of VI retraces. When no overlap transition has ever
// been observed, stable guest control is also eligible only if the guest has
// no active scene-overlap request.
bool bluewake_coop_control_phase_update(
    bool guest_ready, uint32_t overlap_phase, bool overlap_idle,
    uint64_t retrace,
    uint64_t* last_retrace, uint8_t* phase5_retraces);

// Once a set of remote actors starts spawning, keep the batch admitted until
// all currently eligible spawns finish. Event state does not cancel the batch.
bool bluewake_coop_spawn_batch_update(bool gate_ready, bool work_remaining,
                                      bool* batch_active);
// Even while a batch remains admitted, only enqueue another actor while the
// guest actor manager is available outside a game event.
bool bluewake_coop_spawn_enqueue_allowed(bool batch_active, bool work_remaining,
                                        bool event_idle);

// Stage events can suspend the actor-create manager while a remote actor waits
// for phase 1. Pause its registration timeout during those events.
void bluewake_coop_spawn_registration_observe(
    bool registration_pending, bool game_event_active, uint64_t retrace,
    uint64_t* started_retrace);
bool bluewake_coop_spawn_registration_expired(
    bool registration_pending, uint64_t retrace,
    uint64_t active_started_retrace, uint64_t requested_retrace);

// A remote actor may call restoreCurrentHeap after its nested solid-heap
// allocation failed. With no saved heap, that restore is unmatched; local
// actors and valid saved heaps must retain retail behavior.
bool bluewake_coop_should_skip_unmatched_heap_restore(
    bool remote_phase2_active, uint8_t actor_slot, uint8_t local_slot,
    uint32_t saved_heap);

// Resolve an actor create callback by the process ID returned when that
// actor was scheduled. This remains valid if registration arrives after the
// active spawn request has timed out and a later slot has started.
bool bluewake_coop_actor_find_process_slot(
    const uint32_t process_ids[4], uint32_t candidate_process_id,
    uint8_t* slot_out);
uint8_t bluewake_coop_actor_registration_complete(
    uint8_t failed_spawn_mask, uint8_t registered_slot, uint8_t pending_slot,
    bool* registration_pending);

// Forget one remote actor whose guest pointer no longer contains its recorded
// process ID. The caller must establish that mismatch before using this helper.
// Returns the updated failed-spawn mask.
uint8_t bluewake_coop_actor_recover_stale(
    uint32_t* process_id, uint32_t* actor_pointer,
    bool* controller_initialized, uint8_t failed_spawn_mask, uint8_t slot,
    uint8_t* last_spawn_slot, bool* spawn_gate_open);

// Leaving the local room does not delete a guest actor. Keep ownership/model
// handles so execute/draw guards can suspend it and reuse it on return. Only
// recover_stale may forget an actor after the caller establishes its destruction.
uint8_t bluewake_coop_actor_leave_stage(
    uint32_t* process_id, uint32_t* actor_pointer, uint32_t* model_pointer,
    bool* controller_initialized, uint8_t failed_spawn_mask, uint8_t slot,
    uint8_t* last_spawn_slot, bool* spawn_gate_open);

// Door profiles and safe switch variants locally consume server-merged state
// and run native updates on each rendered client. The caller must verify a
// SWPUSH type-0 instance against the generated stage/room/switch whitelist.
bool bluewake_coop_actor_should_run_local_event_logic(
    uint16_t profile_name, uint32_t parameters,
    bool swpush_latch_is_whitelisted);

// KUI types 2/4 may update their local moving-background pose only after the
// matching persistent switch is present in the canonical replicated state.
bool bluewake_coop_kui_latched_update_allowed(
    uint16_t profile_name, uint32_t parameters,
    bool canonical_switch_is_latched);

enum {
    BLUEWAKE_COOP_DOOR10_SET_KEY_MODULE = 14u,
    BLUEWAKE_COOP_DOOR12_SET_KEY_MODULE = 132u,
    BLUEWAKE_COOP_KDDOOR_SET_KEY_MODULE = 221u,
    BLUEWAKE_COOP_DOOR_SET_KEY_TEXT_SECTION = 1u,
    BLUEWAKE_COOP_DOOR10_SET_KEY_TEXT_OFFSET = 0x00C8u,
    BLUEWAKE_COOP_DOOR12_SET_KEY_TEXT_OFFSET = 0x00C0u,
    BLUEWAKE_COOP_KDDOOR_SET_KEY_TEXT_OFFSET = 0x00A8u,
};

typedef struct BlueWakeCoopDoorRefreshGuard {
    uint16_t profile_name;
    uint16_t alias_module;
    uint16_t alias_text_section;
    uint32_t alias_text_offset;
    uint32_t alias_target;
    bool client_active;
    bool call_idle;
    bool actor_valid;
    bool keyed_door;
    bool authoritative_actor;
    bool world_object_known;
    bool canonical_switch_unlocked;
    bool local_switch_applied;
    bool refresh_not_seen;
    bool refresh_capacity;
    bool alias_target_mapped;
} BlueWakeCoopDoorRefreshGuard;

typedef struct BlueWakeCoopDoorActorUnlockGuard {
    uint16_t profile_name;
    uint32_t parameters;
    uint64_t actor_id;
    uint64_t object_id;
    uint8_t actor_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    uint8_t object_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int8_t actor_room;
    int8_t object_room;
    uint8_t switch_id;
    uint8_t switch_room;
    uint32_t object_source_parameters;
    uint8_t object_revision;
    bool client_active;
    bool actor_valid;
    bool authoritative_actor;
    bool world_object_known;
} BlueWakeCoopDoorActorUnlockGuard;

// Allows the replica to clear only the actor-local small-key lock bit when
// the relay has committed this exact placed Door10/Door12. It does not write
// a global save switch, so unrelated actors that reuse the switch stay local.
bool bluewake_coop_door_actor_unlock_override_allowed(
    const BlueWakeCoopDoorActorUnlockGuard* guard);

// Produces a plan only for a validated keyed Door10/Door12 lock-cache refresh.
// The sole action is calling the matching retail setKey method; this helper
// does not alter actor state, door motion, or collision data.
bool bluewake_coop_door_refresh_plan(
    const BlueWakeCoopDoorRefreshGuard* guard,
    uint16_t* module_out, uint32_t* text_offset_out);

// Compares a target scene with the normalized stage name and room currently
// loaded by retail before running room-local actor operations.
bool bluewake_coop_scene_room_matches(
    const uint8_t target_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t target_room,
    const uint8_t loaded_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t loaded_room);

// Delete statuses 4-6 mean a deletion is already queued, complete, or failed;
// do not queue the same authoritative delete again for those entries.
bool bluewake_coop_actor_delete_already_handled(uint8_t spawn_status);

// Only remote player actors may skip their local execute callback, and only
// while an authoritative remote-player snapshot is available. The local Link
// always executes so this PC retains responsive input and movement, regardless
// of whether remote-player snapshots are available.
bool bluewake_coop_actor_should_skip_local_player_execute(
    bool authoritative_remote_player_snapshot_available,
    bool actor_is_remote_player);

#endif
