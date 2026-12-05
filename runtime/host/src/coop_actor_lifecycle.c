// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_lifecycle.h"

#include <math.h>
#include <string.h>

enum { COOP_PLAYER_COUNT = 4, COOP_NO_SPAWN_SLOT = 0xFF };

uint8_t bluewake_coop_runtime_spawn_failure_status(uint8_t attempts) {
    return attempts < BLUEWAKE_COOP_RUNTIME_SPAWN_MAX_ATTEMPTS
        ? BLUEWAKE_COOP_RUNTIME_SPAWN_STATUS_RETRY_WAIT
        : BLUEWAKE_COOP_RUNTIME_SPAWN_STATUS_FAILED;
}

bool bluewake_coop_runtime_spawn_retry_due(
    uint8_t status, uint8_t attempts, uint64_t retrace,
    uint64_t failure_retrace) {
    return status == BLUEWAKE_COOP_RUNTIME_SPAWN_STATUS_RETRY_WAIT &&
           attempts > 0u &&
           attempts < BLUEWAKE_COOP_RUNTIME_SPAWN_MAX_ATTEMPTS &&
           retrace >= failure_retrace &&
           retrace - failure_retrace >=
               BLUEWAKE_COOP_RUNTIME_SPAWN_RETRY_COOLDOWN_RETRACES;
}

bool bluewake_coop_runtime_replica_deletion_is_cleanup(
    const BlueWakeCoopActorSnapshot* tombstone,
    bool registered_network_replica) {
    return tombstone != NULL && tombstone->active == 0u &&
           tombstone->runtime_created != 0u &&
           tombstone->actor_id != 0u && registered_network_replica;
}

bool bluewake_coop_runtime_actor_deletion_is_non_authoritative_replica(
    const BlueWakeCoopActorSnapshot* authoritative_actor,
    uint8_t publisher_slot) {
    return authoritative_actor != NULL &&
           authoritative_actor->actor_id != 0u &&
           authoritative_actor->runtime_created != 0u &&
           publisher_slot < COOP_PLAYER_COUNT &&
           authoritative_actor->owner_slot < COOP_PLAYER_COUNT &&
           authoritative_actor->owner_slot != publisher_slot;
}

bool bluewake_coop_item_should_remove_duplicate(
    uint16_t profile_name, uint16_t set_id, uint32_t parameters,
    uint8_t item_bit_number, uint8_t item_number, uint8_t item_status,
    uint8_t item_flags, uint32_t actor_status, uint32_t collected_item_bits) {
    if (profile_name != BLUEWAKE_COOP_ITEM_PROFILE || set_id == UINT16_MAX ||
        item_bit_number > BLUEWAKE_COOP_ITEM_LAST_FLAG_BIT ||
        item_bit_number != ((parameters >> 8) & 0x7Fu) ||
        item_number != (parameters & 0xFFu) ||
        item_number == BLUEWAKE_COOP_ITEM_BLUE_CHU_JELLY ||
        (item_status != BLUEWAKE_COOP_ITEM_STATUS_IDLE &&
         item_status != BLUEWAKE_COOP_ITEM_STATUS_IDLE_ALT) ||
        (item_flags & (BLUEWAKE_COOP_ITEM_FLAG_BOOMERANG |
                       BLUEWAKE_COOP_ITEM_FLAG_HOOK)) != 0u ||
        (actor_status & (BLUEWAKE_COOP_ACTOR_FLAG_HOOK_CARRY |
                         BLUEWAKE_COOP_ACTOR_STATUS_CARRY)) != 0u)
        return false;
    return (collected_item_bits & (UINT32_C(1) << item_bit_number)) != 0u;
}

bool bluewake_coop_item_status_is_collecting(uint8_t item_status) {
    return item_status >= BLUEWAKE_COOP_ITEM_STATUS_COLLECTING_FIRST &&
           item_status <= BLUEWAKE_COOP_ITEM_STATUS_COLLECTING_LAST;
}

bool bluewake_coop_runtime_render_only_profile_allowed(
    uint16_t profile_name, uint16_t bomb_profile) {
    return profile_name == BLUEWAKE_COOP_ITEM_PROFILE ||
           profile_name == BLUEWAKE_COOP_DRC_STONE_PROFILE ||
           profile_name == BLUEWAKE_COOP_STONE2_PROFILE ||
           profile_name == bomb_profile ||
           bluewake_coop_actor_profile_has_shared_enemy_state(profile_name);
}

bool bluewake_coop_remote_carry_cull_scope_begin(
    BlueWakeCoopRemoteCarryCullState* state, uint32_t actor_address,
    uint32_t process_id, uint32_t actor_status, bool remotely_carried,
    uint32_t* status_out) {
    if (state == NULL || status_out == NULL)
        return false;
    if (state->depth >= BLUEWAKE_COOP_REMOTE_CARRY_CULL_SCOPE_CAPACITY) {
        if (state->overflow_depth != UINT16_MAX)
            ++state->overflow_depth;
        *status_out = actor_status;
        return false;
    }

    BlueWakeCoopRemoteCarryCullScope* scope =
        &state->scopes[state->depth++];
    memset(scope, 0, sizeof(*scope));
    scope->actor_address = actor_address;
    scope->process_id = process_id;
    scope->restore_status = remotely_carried &&
        (actor_status & BLUEWAKE_COOP_ACTOR_STATUS_CULL) != 0u;
    if (scope->restore_status != 0u) {
        scope->original_status = actor_status;
        *status_out = actor_status & ~BLUEWAKE_COOP_ACTOR_STATUS_CULL;
    } else {
        *status_out = actor_status;
    }
    return true;
}

bool bluewake_coop_remote_carry_cull_scope_end(
    BlueWakeCoopRemoteCarryCullState* state, uint32_t* actor_address_out,
    uint32_t* process_id_out, uint32_t* original_status_out,
    bool* restore_status_out) {
    if (state == NULL || state->overflow_depth != 0u || state->depth == 0u || actor_address_out == NULL ||
        process_id_out == NULL || original_status_out == NULL ||
        restore_status_out == NULL)
        return false;

    const BlueWakeCoopRemoteCarryCullScope scope =
        state->scopes[--state->depth];
    memset(&state->scopes[state->depth], 0,
           sizeof(state->scopes[state->depth]));
    *actor_address_out = scope.actor_address;
    *process_id_out = scope.process_id;
    *original_status_out = scope.original_status;
    *restore_status_out = scope.restore_status != 0u;
    return true;
}

bool bluewake_coop_remote_carry_cull_scope_overflow_end(
    BlueWakeCoopRemoteCarryCullState* state) {
    if (state == NULL || state->overflow_depth == 0u)
        return false;
    --state->overflow_depth;
    return true;
}

bool bluewake_coop_actor_profile_can_be_carried(uint16_t profile_name) {
    // Wind Waker's Link carry state can include generic actors which happen
    // to inherit fopAc carry bits. Admit only known carryable props: normal
    // items, DRC stones, Stone2, and player-created bombs. Bombs keep their
    // dedicated remote fuse/explosion path; this predicate only enables the
    // common carrier identity and attachment-pose replication. Do not admit
    // enemies, doors, or unrelated scenery.
    return profile_name == BLUEWAKE_COOP_ITEM_PROFILE ||
           profile_name == BLUEWAKE_COOP_DRC_STONE_PROFILE ||
           profile_name == BLUEWAKE_COOP_STONE2_PROFILE ||
           profile_name == BLUEWAKE_COOP_BOMB_PROFILE;
}

bool bluewake_coop_runtime_pickup_parameters_may_change(
    uint16_t profile_name) {
    return profile_name == BLUEWAKE_COOP_ITEM_PROFILE ||
           profile_name == BLUEWAKE_COOP_DRC_STONE_PROFILE ||
           profile_name == BLUEWAKE_COOP_STONE2_PROFILE;
}

bool bluewake_coop_runtime_actor_parameters_match(
    uint16_t profile_name, uint32_t local_parameters,
    uint32_t snapshot_parameters, uint8_t expected_runtime_created,
    uint8_t snapshot_runtime_created, bool identity_authoritative,
    bool server_rejected_birth, uint64_t bound_actor_id,
    uint64_t snapshot_actor_id) {
    if (local_parameters == snapshot_parameters)
        return true;
    return expected_runtime_created != 0u &&
        snapshot_runtime_created != 0u && identity_authoritative &&
        !server_rejected_birth && bound_actor_id != 0u &&
        bound_actor_id == snapshot_actor_id &&
        bluewake_coop_runtime_pickup_parameters_may_change(profile_name);
}

bool bluewake_coop_actor_is_carry_target(uint16_t profile_name,
                                         uint32_t actor_status) {
    return bluewake_coop_actor_profile_can_be_carried(profile_name) &&
           (actor_status & (BLUEWAKE_COOP_ACTOR_STATUS_CARRY |
                            BLUEWAKE_COOP_ACTOR_FLAG_HOOK_CARRY)) != 0u;
}

bool bluewake_coop_item_is_physical_carry_prop(
    uint16_t profile_name, uint32_t actor_status, uint8_t carrier_player,
    bool carry_prop, bool local_link_holds_actor) {
    if (profile_name != BLUEWAKE_COOP_ITEM_PROFILE)
        return false;
    return carry_prop || carrier_player != 0u || local_link_holds_actor ||
        bluewake_coop_actor_is_carry_target(profile_name, actor_status);
}

bool bluewake_coop_item_snapshot_is_rewardable(
    const BlueWakeCoopActorSnapshot* actor) {
    return actor != NULL && actor->active != 0u &&
        actor->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
        actor->runtime_created == 0u &&
        actor->carrier_player == 0u && actor->carry_prop == 0u;
}

bool bluewake_coop_item_snapshot_is_shareable_reward(
    const BlueWakeCoopActorSnapshot* actor, uint8_t item_number,
    bool runtime_reward_supported) {
    if (bluewake_coop_item_snapshot_is_rewardable(actor))
        return true;
    return runtime_reward_supported && actor != NULL && actor->active != 0u &&
        actor->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
        actor->runtime_created != 0u && actor->carrier_player == 0u &&
        actor->carry_prop == 0u &&
        (uint8_t)(actor->parameters & 0xFFu) == item_number;
}

bool bluewake_coop_item_remote_carrier_requires_draw(
    const BlueWakeCoopActorSnapshot* actor, uint8_t local_player) {
    return actor != NULL && actor->active != 0u &&
        actor->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
        local_player >= 1u && local_player <= COOP_PLAYER_COUNT &&
        actor->carrier_player >= 1u &&
        actor->carrier_player <= COOP_PLAYER_COUNT &&
        actor->carrier_player != local_player;
}

bool bluewake_coop_item_replica_visibility_is_authoritative(
    const BlueWakeCoopActorSnapshot* actor, bool remote_carrier) {
    if (actor == NULL || actor->active == 0u ||
        actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE)
        return false;
    if (remote_carrier)
        return true;
    // The sampled draw bit belongs to the owner's process. A visible source
    // replica can turn this peer's model on, but a hidden source model alone
    // must not hide an otherwise active peer replica. Shared pickup tombstones
    // carry the authoritative removal state.
    return actor->carry_draw_visible_valid != 0u &&
        actor->carry_draw_visible != 0u;
}

bool bluewake_coop_actor_snapshot_within_horizontal_radius(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* local_player, float radius) {
    if (actor == NULL || local_player == NULL || actor->active == 0u ||
        local_player->active == 0u || !(radius > 0.0f))
        return false;

    uint32_t radius_bits = 0u;
    memcpy(&radius_bits, &radius, sizeof(radius_bits));
    if ((radius_bits & UINT32_C(0x7F800000)) == UINT32_C(0x7F800000))
        return false;
    const uint32_t actor_x_bits = actor->position_bits[0];
    const uint32_t actor_z_bits = actor->position_bits[2];
    const uint32_t player_x_bits = local_player->position_bits[0];
    const uint32_t player_z_bits = local_player->position_bits[2];
    if ((actor_x_bits & UINT32_C(0x7F800000)) == UINT32_C(0x7F800000) ||
        (actor_z_bits & UINT32_C(0x7F800000)) == UINT32_C(0x7F800000) ||
        (player_x_bits & UINT32_C(0x7F800000)) == UINT32_C(0x7F800000) ||
        (player_z_bits & UINT32_C(0x7F800000)) == UINT32_C(0x7F800000))
        return false;

    float actor_x = 0.0f;
    float actor_z = 0.0f;
    float player_x = 0.0f;
    float player_z = 0.0f;
    memcpy(&actor_x, &actor_x_bits, sizeof(actor_x));
    memcpy(&actor_z, &actor_z_bits, sizeof(actor_z));
    memcpy(&player_x, &player_x_bits, sizeof(player_x));
    memcpy(&player_z, &player_z_bits, sizeof(player_z));
    const double dx = (double)actor_x - (double)player_x;
    const double dz = (double)actor_z - (double)player_z;
    return dx * dx + dz * dz <= (double)radius * (double)radius;
}

bool bluewake_coop_actor_snapshot_in_render_interest(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* local_player, float radius,
    bool simulator_authority_active) {
    if (!simulator_authority_active)
        return true;
    if (actor == NULL || actor->active == 0u)
        return false;
    if (actor->runtime_created == 0u ||
        actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE ||
        // Loose ITEM drops remain world objects peers can approach and pick
        // up independently. A headless simulator follows only one player,
        // so its distance must not cull a drop from another player's scene.
        actor->profile_name == BLUEWAKE_COOP_ITEM_PROFILE ||
        actor->carrier_player != 0u)
        return true;
    return bluewake_coop_actor_snapshot_within_horizontal_radius(
        actor, local_player, radius);
}

uint8_t bluewake_coop_item_replica_draw_flags(
    uint8_t local_draw_flags, bool snapshot_visible,
    bool force_remote_carried_draw) {
    return snapshot_visible || force_remote_carried_draw
        ? (uint8_t)(local_draw_flags | 0x01u)
        : (uint8_t)(local_draw_flags & (uint8_t)~0x01u);
}

uint32_t bluewake_coop_actor_reconcile_remote_carry_status(
    uint32_t actor_status, uint8_t carrier_player, uint8_t local_player,
    bool local_link_holds_actor) {
    if (local_player == 0u || local_player > COOP_PLAYER_COUNT ||
        carrier_player > COOP_PLAYER_COUNT)
        return actor_status;
    if (carrier_player == local_player)
        return actor_status;
    const uint32_t carry_flags =
        BLUEWAKE_COOP_ACTOR_STATUS_CARRY |
        BLUEWAKE_COOP_ACTOR_FLAG_HOOK_CARRY;
    if (carrier_player != 0u)
        return actor_status & ~carry_flags;
    return local_link_holds_actor
        ? actor_status
        : actor_status & ~carry_flags;
}

uint32_t bluewake_coop_actor_reconcile_remote_carry_attention(
    uint32_t attention_flags, uint8_t carrier_player, uint8_t local_player,
    bool carry_prop) {
    if (local_player == 0u || local_player > COOP_PLAYER_COUNT ||
        carrier_player > COOP_PLAYER_COUNT ||
        carrier_player == local_player)
        return attention_flags;
    if (carrier_player != 0u)
        return attention_flags &
            ~(uint32_t)BLUEWAKE_COOP_ACTOR_ATTENTION_ACTION_CARRY;
    if (carry_prop)
        return attention_flags |
            BLUEWAKE_COOP_ACTOR_ATTENTION_ACTION_CARRY;
    return attention_flags;
}

bool bluewake_coop_actor_publisher_may_publish(
    const BlueWakeCoopActorSnapshot* authoritative_actor,
    uint8_t publisher_slot, bool reports_carrier_is_publisher) {
    if (publisher_slot >= COOP_PLAYER_COUNT)
        return false;
    if (authoritative_actor == NULL ||
        authoritative_actor->owner_slot ==
            BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED ||
        authoritative_actor->owner_slot == publisher_slot)
        return true;
    return reports_carrier_is_publisher ||
        authoritative_actor->carrier_player == (uint8_t)(publisher_slot + 1u);
}

bool bluewake_coop_tbox_is_open(uint16_t profile_name, uint32_t parameters,
                                uint32_t active_stage_tbox_bits,
                                uint32_t sea2_tbox_bits, bool* is_open) {
    if (profile_name != BLUEWAKE_COOP_TBOX_PROFILE || is_open == NULL)
        return false;

    const uint32_t function_type = parameters & 0x7Fu;
    const uint32_t chest_number = (parameters >> 7) & 0x1Fu;
    const uint32_t stage_bits =
        (function_type == 7u || function_type == 8u)
            ? sea2_tbox_bits
            : active_stage_tbox_bits;
    *is_open = (stage_bits & (UINT32_C(1) << chest_number)) != 0u;
    return true;
}

void bluewake_coop_player_pose_clear_if_inactive(
    BlueWakeCoopPose* pose, const BlueWakeCoopTransform* transform) {
    if (pose != NULL && (transform == NULL || transform->active == 0u))
        memset(pose, 0, sizeof(*pose));
}

uint64_t bluewake_coop_tbox_world_entity_id(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint32_t parameters) {
    if (stage_name == NULL)
        return 0u;
    bool have_stage = false;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++i)
        have_stage = have_stage || stage_name[i] != 0u;
    if (!have_stage)
        return 0u;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned i = 0u; i < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++i)
        hash = (hash ^ stage_name[i]) * UINT64_C(1099511628211);
    hash = (hash ^ (uint8_t)room) * UINT64_C(1099511628211);
    for (unsigned shift = 0u; shift < 32u; shift += 8u)
        hash = (hash ^ (uint8_t)(parameters >> shift)) *
            UINT64_C(1099511628211);
    return hash == 0u ? UINT64_C(1) : hash;
}

static float target_position(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static bool target_stage_valid(const uint8_t stage_name[8]) {
    if (stage_name == NULL)
        return false;
    for (unsigned i = 0; i < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++i)
        if (stage_name[i] != 0u)
            return true;
    return false;
}

static uint64_t actor_id_byte(uint64_t hash, uint8_t byte) {
    return (hash ^ byte) * UINT64_C(1099511628211);
}

static uint64_t actor_id_u16(uint64_t hash, uint16_t value) {
    hash = actor_id_byte(hash, (uint8_t)value);
    return actor_id_byte(hash, (uint8_t)(value >> 8));
}

static uint64_t actor_id_u32(uint64_t hash, uint32_t value) {
    for (unsigned shift = 0u; shift < 32u; shift += 8u)
        hash = actor_id_byte(hash, (uint8_t)(value >> shift));
    return hash;
}

uint64_t bluewake_coop_actor_stable_id(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t home_position_bits[3], uint32_t spawn_discriminator) {
    if (!target_stage_valid(stage_name) || profile_name == UINT16_MAX ||
        home_position_bits == NULL)
        return 0u;
    for (unsigned axis = 0u; axis < 3u; ++axis)
        if (((home_position_bits[axis] >> 23) & 0xFFu) == 0xFFu)
            return 0u; // reject NaN/Inf; preserve finite IEEE bits exactly

    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned i = 0u; i < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++i)
        hash = actor_id_byte(hash, stage_name[i]);
    hash = actor_id_byte(hash, (uint8_t)room);
    hash = actor_id_u16(hash, profile_name);
    hash = actor_id_u32(hash, parameters);
    for (unsigned axis = 0u; axis < 3u; ++axis)
        hash = actor_id_u32(hash, home_position_bits[axis]);
    hash = actor_id_u32(hash, spawn_discriminator);
    // Reserve zero as the invalid/unset ID in the wire protocol.
    return hash == 0u ? UINT64_C(1) : hash;
}

uint64_t bluewake_coop_runtime_actor_id(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t home_position_bits[3]) {
    // Bomb's low parameter byte stores its live PRM_STATE field (the retail
    // actor declares PRM_STATE_W=8, PRM_STATE_S=0). It changes as the bomb
    // progresses from creation through fuse/explosion, so it cannot identify
    // the actor instance. Keep the remaining authored flags in the signature.
    if (profile_name == BLUEWAKE_COOP_BOMB_PROFILE)
        parameters &= ~UINT32_C(0xFF);
    // Distinguish runtime signatures from the 16-bit placement setID space.
    // Red Lions is a moving world actor; retail rewrites its home-position
    // fields while it sails/changes scenes. Those coordinates are not part of
    // its network identity. Owner + runtime ordinal distinguish each player's
    // boat, while stage/room/profile/parameters keep the signature scoped.
    if (profile_name == BLUEWAKE_COOP_SHIP_PROFILE) {
        static const uint32_t ship_identity_position[3] = {0u, 0u, 0u};
        if (home_position_bits == NULL)
            return 0u;
        return bluewake_coop_actor_stable_id(
            stage_name, room, profile_name, parameters,
            ship_identity_position, UINT32_MAX);
    }
    return bluewake_coop_actor_stable_id(stage_name, room, profile_name,
        parameters, home_position_bits, UINT32_MAX);
}

uint64_t bluewake_coop_runtime_child_signature_id(
    uint64_t parent_actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t home_position_bits[3]) {
    if (parent_actor_id == 0u)
        return 0u;
    const uint64_t creation_signature = bluewake_coop_runtime_actor_id(
        stage_name, room, profile_name, parameters, home_position_bits);
    if (creation_signature == 0u)
        return 0u;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned shift = 0u; shift < 64u; shift += 8u)
        hash = actor_id_byte(hash, (uint8_t)(parent_actor_id >> shift));
    for (unsigned shift = 0u; shift < 64u; shift += 8u)
        hash = actor_id_byte(hash, (uint8_t)(creation_signature >> shift));
    hash = actor_id_byte(hash, 0xC1u);
    return hash == 0u ? UINT64_C(1) : hash;
}

uint64_t bluewake_coop_runtime_actor_instance_id(
    uint64_t signature_id, uint16_t spawn_ordinal) {
    if (signature_id == 0u)
        return 0u;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned shift = 0u; shift < 64u; shift += 8u)
        hash = actor_id_byte(hash, (uint8_t)(signature_id >> shift));
    hash = actor_id_u16(hash, spawn_ordinal);
    // Reserve zero and keep the runtime-instance namespace separate from the
    // unqualified signature ID used as the per-profile sequence key.
    hash = actor_id_byte(hash, 0xA7u);
    return hash == 0u ? UINT64_C(1) : hash;
}

static uint32_t runtime_signature_index_hash(uint64_t signature_id) {
    // Mix the complete signature before masking so shared profile/room bits do
    // not cluster in the low bits of the table.
    signature_id ^= signature_id >> 33u;
    signature_id *= UINT64_C(0xFF51AFD7ED558CCD);
    signature_id ^= signature_id >> 33u;
    signature_id *= UINT64_C(0xC4CEB9FE1A85EC53);
    signature_id ^= signature_id >> 33u;
    return (uint32_t)signature_id &
        (BLUEWAKE_COOP_RUNTIME_SIGNATURE_INDEX_CAPACITY - 1u);
}

static BlueWakeCoopRuntimeSignatureSequence* runtime_signature_sequence(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint64_t signature_id,
    bool create) {
    if (tracker == NULL || signature_id == 0u)
        return NULL;
    uint32_t bucket = runtime_signature_index_hash(signature_id);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_RUNTIME_SIGNATURE_INDEX_CAPACITY; ++probe) {
        const uint16_t encoded_index = tracker->signature_index[bucket];
        if (encoded_index == 0u) {
            if (!create || tracker->signature_count >=
                               BLUEWAKE_COOP_RUNTIME_SIGNATURE_CAPACITY)
                return NULL;
            const uint16_t index = tracker->signature_count++;
            tracker->signatures[index] =
                (BlueWakeCoopRuntimeSignatureSequence){
                    .signature_id = signature_id,
                };
            tracker->signature_index[bucket] = (uint16_t)(index + 1u);
            return &tracker->signatures[index];
        }
        const uint16_t index = (uint16_t)(encoded_index - 1u);
        if (index >= tracker->signature_count)
            return NULL;
        if (tracker->signatures[index].signature_id == signature_id)
            return &tracker->signatures[index];
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_RUNTIME_SIGNATURE_INDEX_CAPACITY - 1u);
    }
    return NULL;
}

bool bluewake_coop_runtime_identity_seed_from_snapshots(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count) {
    if (tracker == NULL || (snapshot_count != 0u && snapshots == NULL))
        return false;
    for (uint16_t i = 0u; i < snapshot_count; ++i) {
        const BlueWakeCoopActorSnapshot* snapshot = &snapshots[i];
        if (snapshot->actor_id == 0u || snapshot->runtime_created != 1u ||
            snapshot->parent_is_root > 1u ||
            snapshot->parent_is_root !=
                (snapshot->parent_actor_id == 0u))
            continue;
        const uint64_t signature_id = snapshot->parent_actor_id == 0u
            ? bluewake_coop_runtime_actor_id(snapshot->stage_name,
                  snapshot->spawn_room, snapshot->profile_name,
                  snapshot->parameters, snapshot->spawn_position_bits)
            : bluewake_coop_runtime_child_signature_id(
                  snapshot->parent_actor_id, snapshot->stage_name,
                  snapshot->spawn_room, snapshot->profile_name,
                  snapshot->parameters, snapshot->spawn_position_bits);
        if (signature_id == 0u ||
            snapshot->actor_id != bluewake_coop_runtime_actor_instance_id(
                signature_id, snapshot->runtime_spawn_ordinal))
            continue;
        BlueWakeCoopRuntimeSignatureSequence* sequence =
            runtime_signature_sequence(tracker, signature_id, true);
        if (sequence == NULL)
            return false;
        const uint32_t next_ordinal =
            (uint32_t)snapshot->runtime_spawn_ordinal + 1u;
        if (sequence->next_ordinal < next_ordinal)
            sequence->next_ordinal = next_ordinal;
    }
    return true;
}

BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_bind(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint64_t signature_id,
    uint32_t guest_actor, uint16_t spawn_ordinal, uint64_t* actor_id_out) {
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    if (tracker == NULL || signature_id == 0u || guest_actor == 0u)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
    const uint64_t actor_id = bluewake_coop_runtime_actor_instance_id(
        signature_id, spawn_ordinal);
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        BlueWakeCoopRuntimeIdentityEntry* entry = &tracker->entries[i];
        if (entry->guest_actor == guest_actor) {
            if (entry->signature_id != signature_id ||
                entry->spawn_ordinal != spawn_ordinal)
                return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
            entry->authoritative = true;
            if (actor_id_out != NULL)
                *actor_id_out = entry->actor_id;
            return BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE;
        }
        if (entry->signature_id == signature_id &&
            entry->spawn_ordinal == spawn_ordinal)
            return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
    }
    if (tracker->count >= BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY_REACHED;
    BlueWakeCoopRuntimeSignatureSequence* sequence =
        runtime_signature_sequence(tracker, signature_id, true);
    if (sequence == NULL)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY_REACHED;
    if (sequence->next_ordinal <= spawn_ordinal)
        sequence->next_ordinal = (uint32_t)spawn_ordinal + 1u;
    tracker->entries[tracker->count++] =
        (BlueWakeCoopRuntimeIdentityEntry){
            .actor_id = actor_id,
            .signature_id = signature_id,
            .guest_actor = guest_actor,
            .spawn_ordinal = spawn_ordinal,
            .authoritative = true,
        };
    ++tracker->entries_generation;
    if (actor_id_out != NULL)
        *actor_id_out = actor_id;
    return BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE;
}

bool bluewake_coop_runtime_identity_authoritative_actor_id(
    const BlueWakeCoopRuntimeIdentityTracker* tracker,
    uint32_t guest_actor, uint64_t* actor_id_out) {
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    if (tracker == NULL || guest_actor == 0u || actor_id_out == NULL)
        return false;
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        const BlueWakeCoopRuntimeIdentityEntry* entry =
            &tracker->entries[i];
        if (entry->guest_actor != guest_actor)
            continue;
        if (!entry->authoritative || entry->server_rejected_birth ||
            entry->actor_id == 0u)
            return false;
        *actor_id_out = entry->actor_id;
        return true;
    }
    return false;
}

bool bluewake_coop_runtime_identity_set_birth_token(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint32_t guest_actor,
    uint32_t birth_token) {
    if (tracker == NULL || guest_actor == 0u || birth_token == 0u)
        return false;
    BlueWakeCoopRuntimeIdentityEntry* target = NULL;
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        BlueWakeCoopRuntimeIdentityEntry* entry = &tracker->entries[i];
        if (entry->birth_token == birth_token &&
            entry->guest_actor != guest_actor)
            return false;
        if (entry->guest_actor == guest_actor)
            target = entry;
    }
    if (target == NULL || target->server_rejected_birth ||
        (target->birth_token != 0u &&
                           target->birth_token != birth_token) ||
        (target->applied_birth_token != 0u &&
         target->applied_birth_token != birth_token))
        return false;
    target->birth_token = birth_token;
    return true;
}

bool bluewake_coop_runtime_identity_reject_birth(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint32_t birth_token,
    uint64_t signature_id) {
    if (tracker == NULL || birth_token == 0u || signature_id == 0u)
        return false;
    BlueWakeCoopRuntimeIdentityEntry* target = NULL;
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        BlueWakeCoopRuntimeIdentityEntry* entry = &tracker->entries[i];
        if (entry->birth_token != birth_token)
            continue;
        if (entry->signature_id != signature_id || target != NULL)
            return false;
        target = entry;
    }
    if (target == NULL || target->server_rejected_birth ||
        target->applied_birth_token != 0u)
        return false;
    target->birth_token = 0u;
    target->server_rejected_birth = true;
    return true;
}

bool bluewake_coop_runtime_identity_apply_birth_grant(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint32_t birth_token,
    uint64_t actor_id, uint16_t spawn_ordinal) {
    if (tracker == NULL || birth_token == 0u || actor_id == 0u ||
        tracker->applied_birth_count >
            BLUEWAKE_COOP_RUNTIME_APPLIED_BIRTH_CAPACITY)
        return false;
    BlueWakeCoopRuntimeIdentityEntry* target = NULL;
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        BlueWakeCoopRuntimeIdentityEntry* entry = &tracker->entries[i];
        if (entry->birth_token == birth_token)
            target = entry;
    }
    // The server may repeat an accepted grant after the guest actor was
    // deleted or the scene changed. Keep a session-scoped receipt outside the
    // live actor table so only the exact token/identity pair is idempotent.
    if (target == NULL) {
        for (uint16_t i = 0u; i < tracker->applied_birth_count; ++i) {
            const BlueWakeCoopRuntimeAppliedBirth* prior =
                &tracker->applied_births[i];
            if (prior->token != birth_token)
                continue;
            return prior->signature_id != 0u &&
                prior->actor_id == actor_id &&
                prior->spawn_ordinal == spawn_ordinal &&
                bluewake_coop_runtime_actor_instance_id(
                    prior->signature_id, spawn_ordinal) == actor_id;
        }
    }
    if (target == NULL || target->server_rejected_birth ||
        target->signature_id == 0u ||
        bluewake_coop_runtime_actor_instance_id(
            target->signature_id, spawn_ordinal) != actor_id)
        return false;
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        const BlueWakeCoopRuntimeIdentityEntry* entry = &tracker->entries[i];
        if (entry != target && entry->actor_id == actor_id)
            return false;
        if (entry != target && entry->signature_id == target->signature_id &&
            entry->spawn_ordinal == spawn_ordinal)
            return false;
    }
    if (target->applied_birth_token != 0u &&
        target->applied_birth_token != birth_token)
        return false;
    if (tracker->applied_birth_count ==
        BLUEWAKE_COOP_RUNTIME_APPLIED_BIRTH_CAPACITY)
        return false;
    BlueWakeCoopRuntimeSignatureSequence* sequence =
        runtime_signature_sequence(tracker, target->signature_id, true);
    if (sequence == NULL)
        return false;
    tracker->applied_births[tracker->applied_birth_count++] =
        (BlueWakeCoopRuntimeAppliedBirth){
            .signature_id = target->signature_id,
            .actor_id = actor_id,
            .token = birth_token,
            .spawn_ordinal = spawn_ordinal,
        };
    const bool lookup_key_changed = target->actor_id != actor_id;
    target->actor_id = actor_id;
    target->spawn_ordinal = spawn_ordinal;
    target->authoritative = true;
    target->applied_birth_token = birth_token;
    target->birth_token = 0u;
    if (sequence->next_ordinal <= spawn_ordinal)
        sequence->next_ordinal = (uint32_t)spawn_ordinal + 1u;
    if (lookup_key_changed) {
        ++tracker->entries_generation;
        if (tracker->entries_generation == 0u)
            tracker->entries_generation = 1u;
    }
    return true;
}

BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_resolve(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint64_t signature_id,
    uint32_t guest_actor, uint16_t spawn_ordinal, bool authoritative,
    uint64_t* actor_id_out) {
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    if (tracker == NULL || signature_id == 0u || guest_actor == 0u)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        BlueWakeCoopRuntimeIdentityEntry* entry = &tracker->entries[i];
        if (entry->guest_actor == guest_actor) {
            if (entry->signature_id != signature_id ||
                (entry->authoritative &&
                 entry->spawn_ordinal != spawn_ordinal))
                return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
            if (!entry->authoritative && authoritative) {
                for (uint16_t j = 0u; j < tracker->count; ++j)
                    if (j != i &&
                        tracker->entries[j].signature_id == signature_id &&
                        tracker->entries[j].spawn_ordinal == spawn_ordinal)
                        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
                BlueWakeCoopRuntimeSignatureSequence* sequence =
                    runtime_signature_sequence(tracker, signature_id, true);
                if (sequence == NULL)
                    return BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY_REACHED;
                entry->spawn_ordinal = spawn_ordinal;
                entry->actor_id = bluewake_coop_runtime_actor_instance_id(
                    signature_id, spawn_ordinal);
                entry->authoritative = true;
                ++tracker->entries_generation;
                if (tracker->entries_generation == 0u)
                    tracker->entries_generation = 1u;
                if (sequence->next_ordinal <= spawn_ordinal)
                    sequence->next_ordinal = (uint32_t)spawn_ordinal + 1u;
            }
            if (actor_id_out != NULL)
                *actor_id_out = entry->actor_id;
            return BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE;
        }
    }
    if (authoritative)
        return bluewake_coop_runtime_identity_bind(
            tracker, signature_id, guest_actor, spawn_ordinal, actor_id_out);
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
}

bool bluewake_coop_actor_cached_child_deletion_identity(
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t spawn_room, int8_t room, uint16_t profile_name,
    uint32_t parameters, const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint8_t runtime_created,
    uint64_t required_actor_id, uint64_t* actor_id_out,
    uint64_t* parent_actor_id_out, uint16_t* spawn_ordinal_out) {
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    if (parent_actor_id_out != NULL)
        *parent_actor_id_out = 0u;
    if (spawn_ordinal_out != NULL)
        *spawn_ordinal_out = 0u;
    if (snapshots == NULL || stage_name == NULL ||
        spawn_position_bits == NULL ||
        runtime_created > 1u ||
        (runtime_created == 0u && required_actor_id == 0u) ||
        (required_actor_id == 0u && current_position_bits == NULL))
        return false;

    // A placed child has an exact stable ID supplied by its retail set ID.
    // Recover its cached parent relationship from that ID and the full spawn
    // signature; its current transform is irrelevant and may already be
    // cleared by the delete callback. Runtime children still need the
    // position-based ordinal disambiguation below.
    if (runtime_created == 0u && required_actor_id != 0u) {
        const BlueWakeCoopActorSnapshot* exact = NULL;
        for (uint16_t i = 0u; i < snapshot_count; ++i) {
            const BlueWakeCoopActorSnapshot* candidate = &snapshots[i];
            if (candidate->active != 1u ||
                candidate->actor_id != required_actor_id ||
                candidate->parent_is_root != 0u ||
                candidate->parent_actor_id == 0u ||
                candidate->runtime_created != 0u ||
                candidate->profile_name != profile_name ||
                candidate->parameters != parameters ||
                candidate->spawn_room != spawn_room ||
                candidate->room != room ||
                memcmp(candidate->stage_name, stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
                memcmp(candidate->spawn_position_bits, spawn_position_bits,
                       sizeof(candidate->spawn_position_bits)) != 0)
                continue;
            if (exact != NULL)
                return false;
            exact = candidate;
        }
        if (exact == NULL)
            return false;
        if (actor_id_out != NULL)
            *actor_id_out = exact->actor_id;
        if (parent_actor_id_out != NULL)
            *parent_actor_id_out = exact->parent_actor_id;
        if (spawn_ordinal_out != NULL)
            *spawn_ordinal_out = exact->runtime_spawn_ordinal;
        return true;
    }

    float current_position[3];
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        if ((current_position_bits[axis] & 0x7F800000u) == 0x7F800000u)
            return false;
        memcpy(&current_position[axis], &current_position_bits[axis],
               sizeof(current_position[axis]));
    }

    const BlueWakeCoopActorSnapshot* best = NULL;
    double best_distance_squared = INFINITY;
    bool nearest_is_ambiguous = false;
    for (uint16_t i = 0u; i < snapshot_count; ++i) {
        const BlueWakeCoopActorSnapshot* candidate = &snapshots[i];
        if (candidate->active != 1u || candidate->actor_id == 0u ||
            candidate->parent_is_root != 0u ||
            candidate->parent_actor_id == 0u ||
            candidate->runtime_created != runtime_created ||
            (required_actor_id != 0u &&
             candidate->actor_id != required_actor_id) ||
            candidate->profile_name != profile_name ||
            candidate->parameters != parameters ||
            candidate->spawn_room != spawn_room || candidate->room != room ||
            memcmp(candidate->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            memcmp(candidate->spawn_position_bits, spawn_position_bits,
                   sizeof(candidate->spawn_position_bits)) != 0)
            continue;
        if (runtime_created != 0u) {
            const uint64_t signature =
                bluewake_coop_runtime_child_signature_id(
                    candidate->parent_actor_id, stage_name, spawn_room,
                    profile_name, parameters, spawn_position_bits);
            if (signature == 0u || candidate->actor_id !=
                    bluewake_coop_runtime_actor_instance_id(
                        signature, candidate->runtime_spawn_ordinal))
                continue;
        }

        double distance_squared = 0.0;
        bool finite_position = true;
        for (unsigned axis = 0u; axis < 3u; ++axis) {
            const uint32_t bits = candidate->position_bits[axis];
            if ((bits & 0x7F800000u) == 0x7F800000u) {
                finite_position = false;
                break;
            }
            float position;
            memcpy(&position, &bits, sizeof(position));
            const double delta = (double)current_position[axis] - position;
            distance_squared += delta * delta;
        }
        if (!finite_position)
            continue;
        if (distance_squared < best_distance_squared) {
            best = candidate;
            best_distance_squared = distance_squared;
            nearest_is_ambiguous = false;
        } else if (distance_squared == best_distance_squared) {
            nearest_is_ambiguous = true;
        }
    }
    const double max_distance =
        (double)BLUEWAKE_COOP_RUNTIME_MATCH_MAX_DISTANCE;
    if (best == NULL || nearest_is_ambiguous ||
        best_distance_squared > max_distance * max_distance)
        return false;
    if (actor_id_out != NULL)
        *actor_id_out = best->actor_id;
    if (parent_actor_id_out != NULL)
        *parent_actor_id_out = best->parent_actor_id;
    if (spawn_ordinal_out != NULL)
        *spawn_ordinal_out = best->runtime_spawn_ordinal;
    return true;
}

static BlueWakeCoopRuntimeIdentityResult runtime_identity_match_scoped(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    uint64_t parent_actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t spawn_room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint32_t guest_actor,
    bool include_inactive, uint64_t* actor_id_out,
    uint16_t* spawn_ordinal_out) {
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    if (spawn_ordinal_out != NULL)
        *spawn_ordinal_out = 0u;
    if (tracker == NULL || snapshots == NULL || stage_name == NULL ||
        spawn_position_bits == NULL || current_position_bits == NULL ||
        guest_actor == 0u)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;

    const uint64_t signature_id = parent_actor_id == 0u
        ? bluewake_coop_runtime_actor_id(stage_name, spawn_room,
              profile_name, parameters, spawn_position_bits)
        : bluewake_coop_runtime_child_signature_id(parent_actor_id,
              stage_name, spawn_room, profile_name, parameters,
              spawn_position_bits);
    if (signature_id == 0u)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;

    // Once this local process has an authoritative identity, a nearer stale
    // tombstone for another instance with the same creation signature must
    // not shadow the snapshot for the instance already bound to this pointer.
    const BlueWakeCoopRuntimeIdentityEntry* existing_entry = NULL;
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        if (tracker->entries[i].guest_actor == guest_actor) {
            existing_entry = &tracker->entries[i];
            break;
        }
    }
    if (existing_entry != NULL &&
        existing_entry->signature_id != signature_id)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;

    float current_position[3];
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        if (((current_position_bits[axis] >> 23) & 0xFFu) == 0xFFu)
            return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
        memcpy(&current_position[axis], &current_position_bits[axis],
               sizeof(current_position[axis]));
    }

    const BlueWakeCoopActorSnapshot* best_snapshot = NULL;
    float best_distance_squared = INFINITY;
    bool nearest_is_ambiguous = false;
    for (uint16_t i = 0u; i < snapshot_count; ++i) {
        const BlueWakeCoopActorSnapshot* snapshot = &snapshots[i];
        // A retained inactive snapshot with a nonzero ID is an explicit
        // authoritative tombstone. It still carries the creation signature,
        // ordinal, and final position needed to identify a local actor that
        // had not matched before deletion. A zero-ID inactive record is only
        // a simulator scene-reset marker and must never bind to an actor.
        if (snapshot->active > 1u ||
            (!include_inactive && snapshot->active == 0u) ||
            snapshot->actor_id == 0u ||
            !snapshot->runtime_created ||
            snapshot->parent_is_root !=
                (snapshot->parent_actor_id == 0u) ||
            (existing_entry != NULL && existing_entry->authoritative &&
             snapshot->runtime_spawn_ordinal !=
                 existing_entry->spawn_ordinal) ||
            snapshot->parent_actor_id != parent_actor_id ||
            snapshot->profile_name != profile_name ||
            snapshot->parameters != parameters ||
            snapshot->spawn_room != spawn_room ||
            memcmp(snapshot->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            memcmp(snapshot->spawn_position_bits, spawn_position_bits,
                   sizeof(snapshot->spawn_position_bits)) != 0)
            continue;

        const uint64_t signature_id = parent_actor_id == 0u
            ? bluewake_coop_runtime_actor_id(stage_name, spawn_room,
                  profile_name, parameters, spawn_position_bits)
            : bluewake_coop_runtime_child_signature_id(parent_actor_id,
                  stage_name, spawn_room, profile_name, parameters,
                  spawn_position_bits);
        const uint64_t expected_id = bluewake_coop_runtime_actor_instance_id(
            signature_id, snapshot->runtime_spawn_ordinal);
        // Reject malformed or mismatched candidates before mutating the local
        // tracker; a later snapshot may be the correct ordinal for this actor.
        if (signature_id == 0u || expected_id != snapshot->actor_id)
            continue;

        bool owned_by_another_actor = false;
        for (uint16_t j = 0u; j < tracker->count; ++j) {
            const BlueWakeCoopRuntimeIdentityEntry* entry =
                &tracker->entries[j];
            if (entry->signature_id == signature_id &&
                entry->spawn_ordinal == snapshot->runtime_spawn_ordinal &&
                entry->guest_actor != guest_actor) {
                owned_by_another_actor = true;
                break;
            }
        }
        if (owned_by_another_actor)
            continue;

        float distance_squared = 0.0f;
        bool finite_position = true;
        for (unsigned axis = 0u; axis < 3u; ++axis) {
            const uint32_t position_bits = snapshot->position_bits[axis];
            if (((position_bits >> 23) & 0xFFu) == 0xFFu) {
                finite_position = false;
                break;
            }
            float position;
            memcpy(&position, &position_bits, sizeof(position));
            const float delta = current_position[axis] - position;
            distance_squared += delta * delta;
        }
        if (!finite_position || !isfinite(distance_squared))
            continue;

        // Several live actors can share identical creation fields. Match a
        // local instance to the closest authoritative position rather than
        // assuming all game processes observed their creation in the same
        // order. A near-tie stays unresolved instead of applying one actor's
        // state to another.
        const float tie_epsilon = 0.01f;
        if (best_snapshot == NULL ||
            distance_squared < best_distance_squared - tie_epsilon) {
            best_snapshot = snapshot;
            best_distance_squared = distance_squared;
            nearest_is_ambiguous = false;
        } else if (fabsf(distance_squared - best_distance_squared) <=
                   tie_epsilon) {
            nearest_is_ambiguous = true;
        }
    }

    const float max_distance =
        (float)BLUEWAKE_COOP_RUNTIME_MATCH_MAX_DISTANCE;
    if (nearest_is_ambiguous)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_AMBIGUOUS;
    if (best_snapshot == NULL ||
        best_distance_squared > max_distance * max_distance)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;

    uint64_t resolved_id = 0u;
    const BlueWakeCoopRuntimeIdentityResult result =
        bluewake_coop_runtime_identity_resolve(
            tracker, signature_id, guest_actor,
            best_snapshot->runtime_spawn_ordinal, true, &resolved_id);
    if (result != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        resolved_id != best_snapshot->actor_id)
        return result;

    if (actor_id_out != NULL)
        *actor_id_out = resolved_id;
    if (spawn_ordinal_out != NULL)
        *spawn_ordinal_out = best_snapshot->runtime_spawn_ordinal;
    return BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE;
}

BlueWakeCoopRuntimeIdentityResult
bluewake_coop_runtime_identity_reconcile_provisional(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    uint64_t signature_id, const uint32_t current_position_bits[3],
    uint32_t guest_actor, uint64_t* actor_id_out,
    uint16_t* spawn_ordinal_out) {
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    if (spawn_ordinal_out != NULL)
        *spawn_ordinal_out = 0u;
    if (tracker == NULL || snapshots == NULL || signature_id == 0u ||
        current_position_bits == NULL || guest_actor == 0u)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;

    const BlueWakeCoopRuntimeIdentityEntry* entry = NULL;
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        if (tracker->entries[i].guest_actor == guest_actor) {
            entry = &tracker->entries[i];
            break;
        }
    }
    if (entry == NULL || entry->authoritative ||
        entry->server_rejected_birth || entry->signature_id != signature_id)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;

    const BlueWakeCoopActorSnapshot* signature_sample = NULL;
    for (uint16_t i = 0u; i < snapshot_count; ++i) {
        const BlueWakeCoopActorSnapshot* candidate = &snapshots[i];
        if (candidate->active != 1u || candidate->actor_id == 0u ||
            candidate->runtime_created != 1u ||
            candidate->parent_is_root > 1u ||
            candidate->parent_is_root !=
                (candidate->parent_actor_id == 0u))
            continue;
        const uint64_t candidate_signature =
            candidate->parent_is_root != 0u
                ? bluewake_coop_runtime_actor_id(
                      candidate->stage_name, candidate->spawn_room,
                      candidate->profile_name, candidate->parameters,
                      candidate->spawn_position_bits)
                : bluewake_coop_runtime_child_signature_id(
                      candidate->parent_actor_id, candidate->stage_name,
                      candidate->spawn_room, candidate->profile_name,
                      candidate->parameters,
                      candidate->spawn_position_bits);
        if (candidate_signature == signature_id) {
            signature_sample = candidate;
            break;
        }
    }
    if (signature_sample == NULL)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;

    return runtime_identity_match_scoped(
        tracker, snapshots, snapshot_count,
        signature_sample->parent_actor_id, signature_sample->stage_name,
        signature_sample->spawn_room, signature_sample->profile_name,
        signature_sample->parameters, signature_sample->spawn_position_bits,
        current_position_bits, guest_actor, false, actor_id_out,
        spawn_ordinal_out);
}

BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_match_actor(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t spawn_room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint32_t guest_actor,
    uint64_t* actor_id_out, uint16_t* spawn_ordinal_out) {
    return runtime_identity_match_scoped(tracker, snapshots, snapshot_count,
        0u, stage_name, spawn_room, profile_name, parameters,
        spawn_position_bits, current_position_bits, guest_actor, true,
        actor_id_out, spawn_ordinal_out);
}

BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_match_child(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    uint64_t parent_actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t spawn_room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint32_t guest_actor,
    uint64_t* actor_id_out, uint16_t* spawn_ordinal_out) {
    if (parent_actor_id == 0u) {
        if (actor_id_out != NULL)
            *actor_id_out = 0u;
        if (spawn_ordinal_out != NULL)
            *spawn_ordinal_out = 0u;
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
    }
    return runtime_identity_match_scoped(tracker, snapshots, snapshot_count,
        parent_actor_id, stage_name, spawn_room, profile_name, parameters,
        spawn_position_bits, current_position_bits, guest_actor, true,
        actor_id_out, spawn_ordinal_out);
}

BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_match_live_actor(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t spawn_room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint32_t guest_actor,
    uint64_t* actor_id_out, uint16_t* spawn_ordinal_out) {
    return runtime_identity_match_scoped(tracker, snapshots, snapshot_count,
        0u, stage_name, spawn_room, profile_name, parameters,
        spawn_position_bits, current_position_bits, guest_actor, false,
        actor_id_out, spawn_ordinal_out);
}

BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_match_live_child(
    BlueWakeCoopRuntimeIdentityTracker* tracker,
    const BlueWakeCoopActorSnapshot* snapshots, uint16_t snapshot_count,
    uint64_t parent_actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t spawn_room,
    uint16_t profile_name, uint32_t parameters,
    const uint32_t spawn_position_bits[3],
    const uint32_t current_position_bits[3], uint32_t guest_actor,
    uint64_t* actor_id_out, uint16_t* spawn_ordinal_out) {
    if (parent_actor_id == 0u) {
        if (actor_id_out != NULL)
            *actor_id_out = 0u;
        if (spawn_ordinal_out != NULL)
            *spawn_ordinal_out = 0u;
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
    }
    return runtime_identity_match_scoped(tracker, snapshots, snapshot_count,
        parent_actor_id, stage_name, spawn_room, profile_name, parameters,
        spawn_position_bits, current_position_bits, guest_actor, false,
        actor_id_out, spawn_ordinal_out);
}

BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_assign(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint64_t signature_id,
    uint32_t guest_actor, uint64_t* actor_id_out,
    uint16_t* spawn_ordinal_out) {
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    if (spawn_ordinal_out != NULL)
        *spawn_ordinal_out = 0u;
    if (tracker == NULL || signature_id == 0u || guest_actor == 0u)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        BlueWakeCoopRuntimeIdentityEntry* entry =
            &tracker->entries[i];
        if (entry->guest_actor != guest_actor)
            continue;
        if (entry->signature_id != signature_id)
            return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
        if (entry->server_rejected_birth) {
            if (actor_id_out != NULL)
                *actor_id_out = 0u;
            if (spawn_ordinal_out != NULL)
                *spawn_ordinal_out = 0u;
            return BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
        }
        if (actor_id_out != NULL)
            *actor_id_out = entry->actor_id;
        if (spawn_ordinal_out != NULL)
            *spawn_ordinal_out = entry->spawn_ordinal;
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE;
    }
    if (tracker->count >= BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY_REACHED;
    BlueWakeCoopRuntimeSignatureSequence* sequence =
        runtime_signature_sequence(tracker, signature_id, true);
    if (sequence == NULL)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY_REACHED;
    if (sequence->next_ordinal > UINT16_MAX)
        return BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY_REACHED;
    const uint16_t ordinal = (uint16_t)sequence->next_ordinal++;
    uint64_t actor_id = 0u;
    const BlueWakeCoopRuntimeIdentityResult result =
        bluewake_coop_runtime_identity_bind(
            tracker, signature_id, guest_actor, ordinal, &actor_id);
    if (result != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE)
        return result;
    // A locally allocated identity is only a provisional correlation until a
    // server snapshot or birth grant confirms its ordinal. In particular,
    // clients must not use their own assignment as proof of pickup authority.
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        BlueWakeCoopRuntimeIdentityEntry* entry = &tracker->entries[i];
        if (entry->guest_actor == guest_actor) {
            entry->authoritative = false;
            break;
        }
    }
    if (actor_id_out != NULL)
        *actor_id_out = actor_id;
    if (spawn_ordinal_out != NULL)
        *spawn_ordinal_out = ordinal;
    return BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE;
}

BlueWakeCoopRuntimeIdentityResult bluewake_coop_runtime_identity_observe(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint64_t signature_id,
    uint32_t guest_actor) {
    return bluewake_coop_runtime_identity_assign(
        tracker, signature_id, guest_actor, NULL, NULL);
}

bool bluewake_coop_runtime_identity_forget(
    BlueWakeCoopRuntimeIdentityTracker* tracker, uint32_t guest_actor,
    uint16_t* removed_index_out) {
    if (tracker == NULL || guest_actor == 0u)
        return false;
    uint16_t index = 0u;
    while (index < tracker->count &&
           tracker->entries[index].guest_actor != guest_actor)
        ++index;
    if (index == tracker->count)
        return false;

    --tracker->count;
    if (index < tracker->count)
        memmove(&tracker->entries[index], &tracker->entries[index + 1u],
                (size_t)(tracker->count - index) * sizeof(tracker->entries[0]));
    memset(&tracker->entries[tracker->count], 0,
           sizeof(tracker->entries[tracker->count]));
    ++tracker->entries_generation;

    if (removed_index_out != NULL)
        *removed_index_out = index;
    return true;
}

void bluewake_coop_runtime_identity_reset(
    BlueWakeCoopRuntimeIdentityTracker* tracker) {
    if (tracker != NULL) {
        const uint32_t next_generation = tracker->entries_generation + 1u;
        memset(tracker, 0, sizeof(*tracker));
        tracker->entries_generation = next_generation;
    }
}

static uint32_t actor_revision_hash(uint64_t actor_id) {
    // MurmurHash3's 64-bit finalizer gives stable buckets for actor IDs whose
    // low bits may share structure, while keeping this lookup allocation-free.
    actor_id ^= actor_id >> 33u;
    actor_id *= UINT64_C(0xFF51AFD7ED558CCD);
    actor_id ^= actor_id >> 33u;
    actor_id *= UINT64_C(0xC4CEB9FE1A85EC53);
    actor_id ^= actor_id >> 33u;
    return (uint32_t)actor_id &
        (BLUEWAKE_COOP_ACTOR_REVISION_INDEX_CAPACITY - 1u);
}

static BlueWakeCoopActorRevisionEntry* actor_revision_find(
    BlueWakeCoopActorRevisionTracker* tracker, uint64_t actor_id,
    uint16_t* empty_bucket_out) {
    if (empty_bucket_out != NULL)
        *empty_bucket_out = UINT16_MAX;
    uint32_t bucket = actor_revision_hash(actor_id);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_ACTOR_REVISION_INDEX_CAPACITY; ++probe) {
        const uint16_t encoded_index = tracker->index[bucket];
        if (encoded_index == 0u) {
            if (empty_bucket_out != NULL)
                *empty_bucket_out = (uint16_t)bucket;
            return NULL;
        }
        const uint16_t entry_index = (uint16_t)(encoded_index - 1u);
        if (entry_index >= tracker->count)
            return NULL;
        BlueWakeCoopActorRevisionEntry* entry =
            &tracker->entries[entry_index];
        if (entry->actor_id == actor_id)
            return entry;
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_ACTOR_REVISION_INDEX_CAPACITY - 1u);
    }
    return NULL;
}

void bluewake_coop_runtime_identity_scene_reset(
    BlueWakeCoopRuntimeIdentityTracker* tracker) {
    if (tracker == NULL)
        return;
    // Guest actor addresses and their bindings are scene/process-local, but
    // signature sequences are session-lifetime state. Preserve the latter so
    // returning to a stage cannot issue a previously used runtime entity ID.
    memset(tracker->entries, 0, sizeof(tracker->entries));
    tracker->count = 0u;
    ++tracker->entries_generation;
}

bool bluewake_coop_actor_revision_update(
    BlueWakeCoopActorRevisionTracker* tracker, uint64_t actor_id,
    uint32_t guest_actor, uint32_t ownership_epoch, uint32_t revision,
    uint8_t active) {
    if (tracker == NULL || actor_id == 0u || guest_actor == 0u ||
        revision == 0u || active > 1u)
        return false;

    uint16_t empty_bucket = UINT16_MAX;
    BlueWakeCoopActorRevisionEntry* entry =
        actor_revision_find(tracker, actor_id, &empty_bucket);
    if (entry == NULL) {
        if (tracker->count >= BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY ||
            empty_bucket == UINT16_MAX)
            return false;
        const uint16_t entry_index = tracker->count;
        entry = &tracker->entries[entry_index];
        memset(entry, 0, sizeof(*entry));
        entry->actor_id = actor_id;
        tracker->index[empty_bucket] = (uint16_t)(entry_index + 1u);
        ++tracker->count;
    } else if (entry->initialized &&
               ownership_epoch != entry->ownership_epoch) {
        // Ownership epochs are monotonic serials. A new owner can restart its
        // local revision counter; accept its snapshot as the new baseline,
        // while refusing delayed snapshots from prior owners. Half-range is
        // ambiguous and therefore fails closed.
        const uint32_t epoch_delta = ownership_epoch - entry->ownership_epoch;
        if (epoch_delta >= UINT32_C(0x80000000))
            return false;
        entry->guest_actor = guest_actor;
        entry->ownership_epoch = ownership_epoch;
        entry->revision = revision;
        entry->active = active;
        entry->initialized = true;
        return true;
    } else if (entry->initialized) {
        if (revision == entry->revision) {
            if (active == entry->active)
                return true;
            // A death observed after the frame snapshot is stamped with the
            // next retrace's revision. If the actor respawns on that retrace,
            // its live snapshot can therefore have the same revision as the
            // tombstone. A different guest address is the local evidence that
            // this is a newly created incarnation, not a delayed snapshot for
            // the actor that was just deleted.
            if (entry->active == 0u && active == 1u &&
                guest_actor != entry->guest_actor)
                goto accept_revision;
            return false;
        }
        // RFC-1982-style serial comparison permits normal uint32 wrap while
        // rejecting a delayed older revision. Exactly half a range is
        // ambiguous, so fail closed.
        const uint32_t delta = revision - entry->revision;
        if (delta >= UINT32_C(0x80000000))
            return false;
    }

accept_revision:
    entry->guest_actor = guest_actor;
    entry->ownership_epoch = ownership_epoch;
    entry->revision = revision;
    entry->active = active;
    entry->initialized = true;
    return true;
}

void bluewake_coop_actor_revision_reset(
    BlueWakeCoopActorRevisionTracker* tracker) {
    if (tracker != NULL)
        memset(tracker, 0, sizeof(*tracker));
}

uint32_t bluewake_coop_actor_next_revision(uint32_t previous_revision) {
    const uint32_t next = previous_revision + 1u;
    return next == 0u ? 1u : next;
}

bool bluewake_coop_actor_tombstone_was_sent(
    uint64_t actor_id, const uint64_t* sent_tombstone_ids,
    uint16_t sent_tombstone_count) {
    if (actor_id == 0u || sent_tombstone_ids == NULL)
        return false;
    for (uint16_t i = 0u; i < sent_tombstone_count; ++i)
        if (sent_tombstone_ids[i] == actor_id)
            return true;
    return false;
}

uint8_t bluewake_coop_actor_target_slot(
    const BlueWakeCoopFrame* frame, const uint8_t stage_name[8],
    int8_t room, const uint32_t actor_position_bits[3]) {
    if (frame == NULL || stage_name == NULL || actor_position_bits == NULL ||
        !target_stage_valid(stage_name))
        return COOP_NO_SPAWN_SLOT;
    const float actor_x = target_position(actor_position_bits[0]);
    const float actor_y = target_position(actor_position_bits[1]);
    const float actor_z = target_position(actor_position_bits[2]);
    if (!(actor_x == actor_x) || !(actor_y == actor_y) || !(actor_z == actor_z))
        return COOP_NO_SPAWN_SLOT;

    uint8_t selected = COOP_NO_SPAWN_SLOT;
    double best_distance = 0.0;
    for (uint8_t slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        const BlueWakeCoopTransform* transform = &frame->transforms[slot];
        if (transform->active == 0u || transform->room != room ||
            memcmp(transform->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        const double dx = (double)target_position(transform->position_bits[0]) - actor_x;
        const double dy = (double)target_position(transform->position_bits[1]) - actor_y;
        const double dz = (double)target_position(transform->position_bits[2]) - actor_z;
        const double distance = dx * dx + dy * dy + dz * dz;
        if (!(distance >= 0.0) || distance > 1.0e18)
            continue;
        if (selected == COOP_NO_SPAWN_SLOT || distance < best_distance) {
            selected = slot;
            best_distance = distance;
        }
    }
    return selected;
}

uint8_t bluewake_coop_ship_nearest_owner_player(
    const BlueWakeCoopFrame* frame,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    const uint32_t ship_position_bits[3]) {
    const uint8_t owner_slot = bluewake_coop_actor_target_slot(
        frame, stage_name, room, ship_position_bits);
    return owner_slot < BLUEWAKE_COOP_PLAYERS
        ? (uint8_t)(owner_slot + 1u) : 0u;
}

uint64_t bluewake_coop_ship_owner_actor_id(uint64_t actor_id,
                                           uint8_t owner_player) {
    if (actor_id == 0u || owner_player == 0u ||
        owner_player > BLUEWAKE_COOP_PLAYERS)
        return 0u;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned shift = 0u; shift < 64u; shift += 8u)
        hash = actor_id_byte(hash, (uint8_t)(actor_id >> shift));
    hash = actor_id_byte(hash, owner_player);
    hash = actor_id_byte(hash, 0x53u);
    return hash == 0u ? UINT64_C(1) : hash;
}

bool bluewake_coop_ship_owned_by_slot(
    const BlueWakeCoopActorSnapshot* actor, uint8_t local_slot) {
    return actor != NULL && local_slot < BLUEWAKE_COOP_PLAYERS &&
           actor->active != 0u &&
           actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
           actor->owner_player == (uint8_t)(local_slot + 1u);
}

bool bluewake_coop_ship_owner_connected(uint8_t connected_player_mask,
                                        uint8_t owner_player) {
    return owner_player >= 1u && owner_player <= BLUEWAKE_COOP_PLAYERS &&
           (connected_player_mask & (uint8_t)(1u << (owner_player - 1u))) != 0u;
}

bool bluewake_coop_runtime_actor_matches_scene_room(
    const BlueWakeCoopActorSnapshot* actor, int8_t scene_room) {
    if (actor == NULL)
        return false;
    // Open-sea Kamome are part of one continuous sea play space. Replicate
    // them across sea room boundaries; the caller separately enforces an
    // exact stage match before queuing the guest actor creation. A Red Lions
    // with global spawn room -1 may likewise be replicated into any loaded
    // room of the gameplay sea only. Other actors remain constrained to their native
    // room or to an exact room-local spawn.
    static const uint8_t sea_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', 0u};
    if (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        memcmp(actor->stage_name, sea_stage, sizeof(sea_stage)) == 0)
        return true;
    if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE) {
        if (actor->spawn_room != -1 ||
            memcmp(actor->stage_name, sea_stage, sizeof(sea_stage)) != 0)
            return false;
        return true;
    }
    // Retail Bomb actors can retain room 0 in fopAc even after a Bomb Bag
    // throw inside another loaded room. The publisher normalizes `room` to
    // its active Link room; `spawn_room` remains part of the immutable birth
    // identity and must not be used to reject this visual replica.
    if (actor->profile_name == BLUEWAKE_COOP_BOMB_PROFILE)
        return actor->room == scene_room;
    // A held prop is routed using its carrier's live room while its original
    // spawn_room remains immutable for identity and respawn. Keep that prop
    // visible in the carrier's room after crossing a room boundary.
    if (actor->carrier_player >= 1u &&
        actor->carrier_player <= BLUEWAKE_COOP_PLAYERS)
        return actor->room == scene_room;
    return actor->room == scene_room && actor->room == actor->spawn_room;
}

bool bluewake_coop_runtime_actor_matches_scene(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* scene) {
    if (actor == NULL || scene == NULL || scene->active == 0u ||
        memcmp(actor->stage_name, scene->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return false;

    if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
        !bluewake_coop_transform_is_at_sea(scene))
        return false;
    return bluewake_coop_runtime_actor_matches_scene_room(actor,
                                                           scene->room);
}

bool bluewake_coop_kamome_process_room_for_viewer(
    const BlueWakeCoopActorSnapshot* actor,
    const uint8_t local_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t local_room, uint8_t local_slot, bool simulator_mode,
    int8_t* process_room_out) {
    static const uint8_t sea_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', 0u};
    if (actor == NULL || local_stage == NULL || process_room_out == NULL ||
        simulator_mode || local_room < 0 ||
        local_slot >= BLUEWAKE_COOP_PLAYERS || actor->active == 0u ||
        actor->runtime_created == 0u ||
        actor->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
        actor->parent_actor_id != 0u || actor->parent_is_root == 0u ||
        actor->owner_slot == local_slot ||
        actor->owner_slot == BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED ||
        memcmp(actor->stage_name, sea_stage, sizeof(sea_stage)) != 0 ||
        memcmp(local_stage, sea_stage, sizeof(sea_stage)) != 0 ||
        memcmp(actor->stage_name, local_stage,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return false;
    *process_room_out = local_room;
    return true;
}

bool bluewake_coop_frame_players_share_room(const BlueWakeCoopFrame* frame) {
    if (frame == NULL)
        return false;
    const BlueWakeCoopTransform* reference = NULL;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        const BlueWakeCoopTransform* transform = &frame->transforms[slot];
        if (transform->active == 0u)
            continue;
        if (reference == NULL) {
            reference = transform;
            continue;
        }
        if (transform->active == 0u || transform->room != reference->room ||
            memcmp(transform->stage_name, reference->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            !target_stage_valid(transform->stage_name))
            return false;
    }
    return reference != NULL;
}

bool bluewake_coop_frame_slot_shares_scene(
    const BlueWakeCoopFrame* frame, uint8_t slot,
    const BlueWakeCoopTransform* scene_transform) {
    if (frame == NULL || slot >= BLUEWAKE_COOP_PLAYERS ||
        scene_transform == NULL || scene_transform->active == 0u ||
        !target_stage_valid(scene_transform->stage_name))
        return false;
    const BlueWakeCoopTransform* player = &frame->transforms[slot];
    return player->active != 0u && target_stage_valid(player->stage_name) &&
        player->room == scene_transform->room &&
        memcmp(player->stage_name, scene_transform->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
}

uint8_t bluewake_coop_simulator_follow_slot(
    const BlueWakeCoopFrame* frame, uint8_t preferred_slot,
    uint8_t current_slot) {
    if (frame == NULL)
        return BLUEWAKE_COOP_SIMULATOR_SLOT;
    // Simulator shards are assigned to a player slot, not whichever player
    // happens to be connected this frame. Preserve ownership during scene
    // loading or reconnects so two shards do not simulate the same player.
    if (preferred_slot < BLUEWAKE_COOP_PLAYERS)
        return preferred_slot;
    if (current_slot < BLUEWAKE_COOP_PLAYERS &&
        (frame->connected_player_mask & (uint8_t)(1u << current_slot)) != 0u) {
        const BlueWakeCoopTransform* current =
            &frame->transforms[current_slot];
        if (current->active != 0u && current->room >= 0 &&
            target_stage_valid(current->stage_name) &&
            memcmp(current->stage_name, "Name", 4u) != 0)
            return current_slot;
    }
    uint8_t first_connected = BLUEWAKE_COOP_SIMULATOR_SLOT;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        if ((frame->connected_player_mask & (uint8_t)(1u << slot)) == 0u)
            continue;
        if (first_connected == BLUEWAKE_COOP_SIMULATOR_SLOT)
            first_connected = slot;
        const BlueWakeCoopTransform* player = &frame->transforms[slot];
        if (player->active != 0u && player->room >= 0 &&
            target_stage_valid(player->stage_name) &&
            memcmp(player->stage_name, "Name", 4u) != 0)
            return slot;
    }
    // A newly connected player may still be at the title screen or loading.
    // Follow the first connection until a gameplay scene is available.
    return first_connected;
}

bool bluewake_coop_actor_angles_enter(BlueWakeCoopActorAngles* state,
    uint16_t shared_angles[2], const uint16_t actor_angles[2],
    uint16_t previous_angles[2]) {
    if (state == 0 || shared_angles == 0 || actor_angles == 0 ||
        previous_angles == 0)
        return false;
    previous_angles[0] = shared_angles[0];
    previous_angles[1] = shared_angles[1];
    if (!state->initialized) {
        state->current_yaw = actor_angles[0];
        state->shape_yaw = actor_angles[1];
        state->initialized = true;
    }
    shared_angles[0] = state->current_yaw;
    shared_angles[1] = state->shape_yaw;
    return true;
}

uint16_t bluewake_coop_prune_stale_actor_stages(
    BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    const BlueWakeCoopFrame* frame) {
    if (actors == NULL || frame == NULL ||
        actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
        return actor_count;

    const uint8_t* shared_stage = NULL;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        const BlueWakeCoopTransform* player = &frame->transforms[slot];
        if (player->active == 0u)
            continue;
        if (!target_stage_valid(player->stage_name))
            return actor_count;
        if (shared_stage == NULL)
            shared_stage = player->stage_name;
        else if (memcmp(shared_stage, player->stage_name,
                        BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            return actor_count;
    }
    if (shared_stage == NULL)
        return actor_count;

    for (uint16_t read_index = 0u; read_index < actor_count; ++read_index) {
        BlueWakeCoopActorSnapshot* actor = &actors[read_index];
        // The simulator is authoritative for only one loaded stage. Actors
        // in other stages are unavailable, not deleted from the game world.
        if (actor->active != 0u &&
            memcmp(actor->stage_name, shared_stage,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0) {
            actor->active = 0u;
            actor->actor_id = 0u;
        }
    }
    return actor_count;
}

uint16_t bluewake_coop_prune_stale_actor_scene(
    BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    const BlueWakeCoopTransform* simulator_scene) {
    if (actors == NULL || simulator_scene == NULL ||
        actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
        simulator_scene->active == 0u ||
        !target_stage_valid(simulator_scene->stage_name))
        return actor_count;
    for (uint16_t i = 0u; i < actor_count; ++i) {
        BlueWakeCoopActorSnapshot* actor = &actors[i];
        if (actor->active != 0u &&
            (actor->room != simulator_scene->room ||
             memcmp(actor->stage_name, simulator_scene->stage_name,
                    BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)) {
            // A scene simulator sees only the room it has loaded. Actors
            // elsewhere in the world are unavailable, not deleted; dropping
            // them from this shard's retained cache is a temporary authority
            // handoff, never a gameplay despawn tombstone.
            actor->active = 0u;
            actor->actor_id = 0u;
        }
    }
    return actor_count;
}

uint16_t bluewake_coop_frame_filter_actor_stage(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* local_transform) {
    if (frame == NULL || local_transform == NULL ||
        frame->actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
        return frame != NULL ? frame->actor_count : 0u;

    const bool have_scene = local_transform->active != 0u &&
        target_stage_valid(local_transform->stage_name);
    uint16_t write_index = 0u;
    for (uint16_t read_index = 0u; read_index < frame->actor_count;
         ++read_index) {
        const BlueWakeCoopActorSnapshot* actor = &frame->actors[read_index];
        if (!have_scene || actor->room != local_transform->room ||
            memcmp(actor->stage_name, local_transform->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        if (write_index != read_index)
            frame->actors[write_index] = *actor;
        ++write_index;
    }
    if (write_index < frame->actor_count)
        memset(&frame->actors[write_index], 0,
               (size_t)(frame->actor_count - write_index) *
                   sizeof(frame->actors[0]));
    frame->actor_count = write_index;
    return write_index;
}

bool bluewake_coop_actor_angles_leave(BlueWakeCoopActorAngles* state,
    uint16_t shared_angles[2], const uint16_t previous_angles[2]) {
    if (state == 0 || shared_angles == 0 || previous_angles == 0)
        return false;
    // A gameplay scene transition can reset per-actor caches while a Link
    // execute callback is still on the stack. Preserve the just-executed
    // actor's angles in that case, then restore the caller's shared cache.
    if (!state->initialized)
        state->initialized = true;
    state->current_yaw = shared_angles[0];
    state->shape_yaw = shared_angles[1];
    shared_angles[0] = previous_angles[0];
    shared_angles[1] = previous_angles[1];
    return true;
}

void bluewake_coop_actor_angles_sync(BlueWakeCoopActorAngles* state,
    uint16_t current_yaw, uint16_t shape_yaw) {
    if (state == 0 || !state->initialized)
        return;
    state->current_yaw = current_yaw;
    state->shape_yaw = shape_yaw;
}

bool bluewake_coop_actor_phase2_begin(BlueWakeCoopActorPhase2* scope,
    uint32_t actor, uint32_t thread, uint8_t actor_slot, uint8_t local_slot) {
    if (scope == 0 || actor == 0u || thread == 0u ||
        actor_slot >= COOP_PLAYER_COUNT || local_slot >= COOP_PLAYER_COUNT ||
        actor_slot == local_slot)
        return false;
    if (scope->actor != 0u &&
        (scope->actor != actor || scope->thread != thread))
        return false;
    scope->actor = actor;
    scope->thread = thread;
    return true;
}

bool bluewake_coop_actor_phase2_on_thread(
    const BlueWakeCoopActorPhase2* scope, uint32_t thread) {
    return scope != 0 && scope->actor != 0u && thread != 0u &&
           scope->thread == thread;
}

void bluewake_coop_actor_phase2_end(BlueWakeCoopActorPhase2* scope,
    uint32_t actor, uint32_t thread) {
    if (scope != 0 && scope->actor == actor && scope->thread == thread)
        *scope = (BlueWakeCoopActorPhase2){0};
}

uint32_t bluewake_coop_actor_heap_parent(
    const BlueWakeCoopActorPhase2* scope, uint32_t thread,
    uint32_t requested_parent, uint32_t game_heap, uint32_t system_heap) {
    if (bluewake_coop_actor_phase2_on_thread(scope, thread) &&
        game_heap != 0u && system_heap != 0u && requested_parent == game_heap)
        return system_heap;
    return requested_parent;
}

uint32_t bluewake_coop_actor_heap_size(
    const BlueWakeCoopActorPhase2* scope, uint32_t thread, uint32_t actor,
    uint32_t requested_size, bool expanded) {
    if (expanded && actor != 0u && scope != 0 && scope->actor == actor &&
        bluewake_coop_actor_phase2_on_thread(scope, thread) &&
        requested_size == 0x000B0000u)
        return 0x000C0000u;
    return requested_size;
}

uint32_t bluewake_coop_actor_model_owner(
    uint32_t local_actor, uint32_t remote_actor, uint32_t expected_process_id,
    bool remote_actor_valid, uint32_t observed_process_id) {
    if (remote_actor_valid && remote_actor != 0u &&
        expected_process_id != 0u &&
        observed_process_id == expected_process_id)
        return remote_actor;
    return local_actor;
}

bool bluewake_coop_control_admission_update(
    bool ready, uint64_t retrace, uint64_t* last_retrace,
    uint8_t* ready_retraces) {
    if (last_retrace == 0 || ready_retraces == 0)
        return false;

    if (*last_retrace != retrace) {
        *last_retrace = retrace;
        if (ready) {
            if (*ready_retraces < 8u)
                ++*ready_retraces;
        } else {
            *ready_retraces = 0u;
        }
    }
    return *ready_retraces >= 8u;
}

bool bluewake_coop_control_phase_update(
    bool guest_ready, uint32_t overlap_phase, bool overlap_idle,
    uint64_t retrace,
    uint64_t* last_retrace, uint8_t* phase5_retraces) {
    if (last_retrace == 0 || phase5_retraces == 0)
        return false;

    if (*last_retrace != retrace) {
        *last_retrace = retrace;
        if (guest_ready && overlap_phase == 5u) {
            if (*phase5_retraces < BLUEWAKE_COOP_PHASE5_STABLE_RETRACES)
                ++*phase5_retraces;
        } else {
            *phase5_retraces = 0u;
        }
    }
    return guest_ready &&
        (overlap_phase == 6u ||
         (overlap_phase == 5u &&
          *phase5_retraces >= BLUEWAKE_COOP_PHASE5_STABLE_RETRACES) ||
         (overlap_phase == 0u && overlap_idle) ||
         (overlap_phase == UINT32_MAX && overlap_idle));
}

bool bluewake_coop_spawn_batch_update(bool gate_ready, bool work_remaining,
                                      bool* batch_active) {
    if (batch_active == 0)
        return false;
    if (!work_remaining) {
        *batch_active = false;
        return false;
    }
    if (!*batch_active && gate_ready)
        *batch_active = true;
    return *batch_active;
}

bool bluewake_coop_spawn_enqueue_allowed(bool batch_active, bool work_remaining,
                                        bool event_idle) {
    return batch_active && work_remaining && event_idle;
}

void bluewake_coop_spawn_registration_observe(
    bool registration_pending, bool game_event_active, uint64_t retrace,
    uint64_t* started_retrace) {
    if (registration_pending && game_event_active && started_retrace != 0)
        *started_retrace = retrace;
}

bool bluewake_coop_spawn_registration_expired(
    bool registration_pending, uint64_t retrace,
    uint64_t active_started_retrace, uint64_t requested_retrace) {
    if (!registration_pending || retrace < active_started_retrace ||
        retrace < requested_retrace)
        return false;
    return retrace - active_started_retrace >
               BLUEWAKE_COOP_SPAWN_TIMEOUT_RETRACES ||
           retrace - requested_retrace >
               BLUEWAKE_COOP_SPAWN_MAX_WAIT_RETRACES;
}

bool bluewake_coop_should_skip_unmatched_heap_restore(
    bool remote_phase2_active, uint8_t actor_slot, uint8_t local_slot,
    uint32_t saved_heap) {
    return remote_phase2_active && actor_slot < COOP_PLAYER_COUNT &&
           local_slot < COOP_PLAYER_COUNT && actor_slot != local_slot &&
           saved_heap == 0u;
}

bool bluewake_coop_actor_find_process_slot(
    const uint32_t process_ids[4], uint32_t candidate_process_id,
    uint8_t* slot_out) {
    if (process_ids == 0 || candidate_process_id == 0u || slot_out == 0)
        return false;
    uint8_t matched_slot = COOP_NO_SPAWN_SLOT;
    for (uint8_t slot = 0; slot < COOP_PLAYER_COUNT; ++slot) {
        if (process_ids[slot] == candidate_process_id) {
            // A late callback must not be attributed to whichever slot happens
            // to appear first if stale/reused process IDs make ownership
            // ambiguous. Leave the caller's output untouched on failure.
            if (matched_slot != COOP_NO_SPAWN_SLOT)
                return false;
            matched_slot = slot;
        }
    }
    if (matched_slot == COOP_NO_SPAWN_SLOT)
        return false;
    *slot_out = matched_slot;
    return true;
}

uint8_t bluewake_coop_actor_registration_complete(
    uint8_t failed_spawn_mask, uint8_t registered_slot, uint8_t pending_slot,
    bool* registration_pending) {
    if (registered_slot >= COOP_PLAYER_COUNT)
        return failed_spawn_mask;
    failed_spawn_mask &= (uint8_t)~(1u << registered_slot);
    if (registration_pending != 0 && *registration_pending &&
        pending_slot == registered_slot)
        *registration_pending = false;
    return failed_spawn_mask;
}

uint8_t bluewake_coop_actor_recover_stale(
    uint32_t* process_id, uint32_t* actor_pointer,
    bool* controller_initialized, uint8_t failed_spawn_mask, uint8_t slot,
    uint8_t* last_spawn_slot, bool* spawn_gate_open) {
    if (process_id == 0 || actor_pointer == 0 ||
        controller_initialized == 0 || last_spawn_slot == 0 ||
        spawn_gate_open == 0 || slot >= COOP_PLAYER_COUNT)
        return failed_spawn_mask;

    *process_id = 0;
    *actor_pointer = 0;
    *controller_initialized = false;
    failed_spawn_mask &= (uint8_t)~(1u << slot);
    if (*last_spawn_slot == slot) {
        *last_spawn_slot = COOP_NO_SPAWN_SLOT;
        *spawn_gate_open = true;
    }
    return failed_spawn_mask;
}

uint8_t bluewake_coop_actor_leave_stage(
    uint32_t* process_id, uint32_t* actor_pointer, uint32_t* model_pointer,
    bool* controller_initialized, uint8_t failed_spawn_mask, uint8_t slot,
    uint8_t* last_spawn_slot, bool* spawn_gate_open) {
    if (process_id == 0 || actor_pointer == 0 || model_pointer == 0 ||
        controller_initialized == 0 || last_spawn_slot == 0 ||
        spawn_gate_open == 0 || slot >= COOP_PLAYER_COUNT)
        return failed_spawn_mask;

    *controller_initialized = false;
    failed_spawn_mask &= (uint8_t)~(1u << slot);
    return failed_spawn_mask;
}

bool bluewake_coop_actor_should_run_local_event_logic(
    uint16_t profile_name, uint32_t parameters,
    bool swpush_latch_is_whitelisted) {
    if (bluewake_coop_door_profile_supported(profile_name))
        return true;

    // Only placed Obj_Swpush type 0 instances that pass the generated
    // stage/room/switch whitelist may consume merged save state locally.
    // Type 1 is transient; type 2 has inverse polarity that conflicts with
    // other placements; type 3 is unused in the supplied retail disc.
    if (profile_name == BLUEWAKE_COOP_SWPUSH_PROFILE) {
        const uint32_t type = (parameters >> 24u) & 3u;
        return type == 0u && swpush_latch_is_whitelisted;
    }

    // Obj_Swheavy type 3 is FLAG_OBEY_SAVE | FLAG_STAY_PRESSED |
    // FLAG_REQ_HEAVY. Its mode reads the stage switch when lowering/raising,
    // so each local scene can recompute both model and dBgW matrices from the
    // canonical replicated save bit. Types 0/1/2 do not have that contract.
    return profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE &&
           ((parameters >> 24u) & 3u) == 3u;
}

bool bluewake_coop_kui_latched_update_allowed(
    uint16_t profile_name, uint32_t parameters,
    bool canonical_switch_is_latched) {
    if (profile_name != BLUEWAKE_COOP_KUI_PROFILE ||
        !canonical_switch_is_latched)
        return false;
    const uint32_t type = parameters & 0xFu;
    return type == 2u || type == 4u;
}

bool bluewake_coop_door_refresh_plan(
    const BlueWakeCoopDoorRefreshGuard* guard,
    uint16_t* module_out, uint32_t* text_offset_out) {
    if (guard == NULL || module_out == NULL || text_offset_out == NULL ||
        !guard->client_active || !guard->call_idle || !guard->actor_valid ||
        !guard->keyed_door || !guard->authoritative_actor ||
        !guard->world_object_known ||
        !guard->canonical_switch_unlocked ||
        !guard->local_switch_applied || !guard->refresh_not_seen ||
        !guard->refresh_capacity || !guard->alias_target_mapped ||
        guard->alias_target == 0u || (guard->alias_target & 3u) != 0u)
        return false;

    uint16_t expected_module;
    uint32_t expected_offset;
    if (guard->profile_name == BLUEWAKE_COOP_DOOR10_PROFILE) {
        expected_module = BLUEWAKE_COOP_DOOR10_SET_KEY_MODULE;
        expected_offset = BLUEWAKE_COOP_DOOR10_SET_KEY_TEXT_OFFSET;
    } else if (guard->profile_name == BLUEWAKE_COOP_DOOR12_PROFILE) {
        expected_module = BLUEWAKE_COOP_DOOR12_SET_KEY_MODULE;
        expected_offset = BLUEWAKE_COOP_DOOR12_SET_KEY_TEXT_OFFSET;
    } else if (guard->profile_name == BLUEWAKE_COOP_KDDOOR_PROFILE) {
        expected_module = BLUEWAKE_COOP_KDDOOR_SET_KEY_MODULE;
        expected_offset = BLUEWAKE_COOP_KDDOOR_SET_KEY_TEXT_OFFSET;
    } else {
        return false;
    }
    if (guard->alias_module != expected_module ||
        guard->alias_text_section !=
            BLUEWAKE_COOP_DOOR_SET_KEY_TEXT_SECTION ||
        guard->alias_text_offset != expected_offset)
        return false;

    *module_out = expected_module;
    *text_offset_out = expected_offset;
    return true;
}

bool bluewake_coop_scene_room_matches(
    const uint8_t target_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t target_room,
    const uint8_t loaded_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    int8_t loaded_room) {
    return target_stage != NULL && loaded_stage != NULL &&
        target_room >= 0 && target_room < 64 &&
        loaded_room == target_room &&
        bluewake_coop_stage_name_valid(target_stage) &&
        bluewake_coop_stage_name_valid(loaded_stage) &&
        memcmp(target_stage, loaded_stage,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
}

bool bluewake_coop_door_actor_unlock_override_allowed(
    const BlueWakeCoopDoorActorUnlockGuard* guard) {
    if (guard == NULL || !guard->client_active || !guard->actor_valid ||
        !guard->authoritative_actor || !guard->world_object_known ||
        guard->actor_id == 0u || guard->actor_id != guard->object_id ||
        guard->object_revision == 0u ||
        guard->actor_room != guard->object_room ||
        memcmp(guard->actor_stage, guard->object_stage,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
        !BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID_VALUE(
            guard->object_source_parameters) ||
        guard->object_source_parameters !=
            BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(
                guard->switch_id, guard->switch_room) ||
        guard->switch_id != (uint8_t)guard->parameters)
        return false;

    // Only regular small-key doors use the shared small-key transaction.
    // Door10 types 4/5, Door12 type 3 and Kddoor type 2 are small-key locks.
    // Type 1 for Door10/Door12 is boss-key gated.
    const uint32_t type = (guard->parameters >> 8u) & 0x0Fu;
    return (guard->profile_name == BLUEWAKE_COOP_DOOR10_PROFILE &&
            (type == 4u || type == 5u)) ||
            (guard->profile_name == BLUEWAKE_COOP_DOOR12_PROFILE &&
             type == 3u) ||
            (guard->profile_name == BLUEWAKE_COOP_KDDOOR_PROFILE &&
             type == 2u);
}

bool bluewake_coop_actor_delete_already_handled(uint8_t spawn_status) {
    return spawn_status == 4u || spawn_status == 5u || spawn_status == 6u;
}

bool bluewake_coop_actor_should_skip_local_player_execute(
    bool authoritative_remote_player_snapshot_available,
    bool actor_is_remote_player) {
    return authoritative_remote_player_snapshot_available &&
           actor_is_remote_player;
}
