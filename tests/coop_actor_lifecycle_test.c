// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_lifecycle.h"
#include "coop_protocol.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static bool test_actor_revision_update(
    BlueWakeCoopActorRevisionTracker* tracker, uint64_t actor_id,
    uint32_t guest_actor, uint32_t revision, uint8_t active) {
    return bluewake_coop_actor_revision_update(
        tracker, actor_id, guest_actor, 1u, revision, active);
}

static uint32_t test_float_bits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static bool test_remote_carried_actor_cull_is_draw_scoped_and_nested(void) {
    BlueWakeCoopRemoteCarryCullState state = {0};
    uint32_t status = 0u;
    const uint32_t original = BLUEWAKE_COOP_ACTOR_STATUS_CULL |
        BLUEWAKE_COOP_ACTOR_STATUS_CARRY | 0x00400400u;
    if (!bluewake_coop_remote_carry_cull_scope_begin(
            &state, 0x80AAE304u, 0x203u, original, true, &status) ||
        status != (original & ~BLUEWAKE_COOP_ACTOR_STATUS_CULL) ||
        state.depth != 1u)
        return false;

    // A nested unrelated draw adds a no-op marker, so its return cannot
    // restore the outer carried actor prematurely.
    uint32_t nested_status = 0u;
    if (!bluewake_coop_remote_carry_cull_scope_begin(
            &state, 0x80AABBCCu, 0x207u,
            BLUEWAKE_COOP_ACTOR_STATUS_CULL | 0x20u,
            false, &nested_status) ||
        nested_status != (BLUEWAKE_COOP_ACTOR_STATUS_CULL | 0x20u))
        return false;

    uint32_t actor = 0u, process = 0u, restored = 0u;
    bool should_restore = true;
    if (!bluewake_coop_remote_carry_cull_scope_end(
            &state, &actor, &process, &restored, &should_restore) ||
        actor != 0x80AABBCCu || process != 0x207u || should_restore ||
        state.depth != 1u)
        return false;
    if (!bluewake_coop_remote_carry_cull_scope_end(
            &state, &actor, &process, &restored, &should_restore) ||
        actor != 0x80AAE304u || process != 0x203u || !should_restore ||
        restored != original || state.depth != 0u)
        return false;

    // Non-cullable actors and locally carried stones do not change status,
    // yet their markers still balance the matching fopAc_Draw return hook.
    if (!bluewake_coop_remote_carry_cull_scope_begin(
            &state, 0x80AAE304u, 0x203u, 0x40400u, true, &status) ||
        status != 0x40400u ||
        !bluewake_coop_remote_carry_cull_scope_end(
            &state, &actor, &process, &restored, &should_restore) ||
        should_restore)
        return false;
    if (!bluewake_coop_remote_carry_cull_scope_begin(
            &state, 0x80AAE304u, 0x203u, original, false, &status) ||
        status != original ||
        !bluewake_coop_remote_carry_cull_scope_end(
            &state, &actor, &process, &restored, &should_restore) ||
        should_restore || state.depth != 0u)
        return false;
    return true;
}

static bool test_remote_carried_actor_cull_scope_overflow_keeps_pairing(void) {
    BlueWakeCoopRemoteCarryCullState state = {0};
    uint32_t status = 0u;
    for (unsigned i = 0u;
         i < BLUEWAKE_COOP_REMOTE_CARRY_CULL_SCOPE_CAPACITY; ++i) {
        if (!bluewake_coop_remote_carry_cull_scope_begin(
                &state, 0x80000000u + i * 4u, i + 1u,
                BLUEWAKE_COOP_ACTOR_STATUS_CULL, false, &status))
            return false;
    }
    if (bluewake_coop_remote_carry_cull_scope_begin(
            &state, 0x90000000u, 0x999u,
            BLUEWAKE_COOP_ACTOR_STATUS_CULL, false, &status) ||
        state.depth != BLUEWAKE_COOP_REMOTE_CARRY_CULL_SCOPE_CAPACITY ||
        state.overflow_depth != 1u ||
        !bluewake_coop_remote_carry_cull_scope_overflow_end(&state) ||
        state.depth != BLUEWAKE_COOP_REMOTE_CARRY_CULL_SCOPE_CAPACITY)
        return false;
    uint32_t actor = 0u, process = 0u, original = 0u;
    bool restore = false;
    while (state.depth != 0u) {
        if (!bluewake_coop_remote_carry_cull_scope_end(
                &state, &actor, &process, &original, &restore))
            return false;
    }
    return !bluewake_coop_remote_carry_cull_scope_end(
        &state, &actor, &process, &original, &restore);
}

static bool test_runtime_actor_render_interest_radius(void) {
    BlueWakeCoopActorSnapshot actor = {0};
    BlueWakeCoopTransform player = {0};
    actor.active = 1u;
    player.active = 1u;
    actor.position_bits[0] = test_float_bits(3.0f);
    actor.position_bits[2] = test_float_bits(4.0f);
    player.position_bits[0] = test_float_bits(0.0f);
    player.position_bits[2] = test_float_bits(0.0f);
    if (!bluewake_coop_actor_snapshot_within_horizontal_radius(
            &actor, &player, 5.0f) ||
        bluewake_coop_actor_snapshot_within_horizontal_radius(
            &actor, &player, 4.9f) ||
        bluewake_coop_actor_snapshot_within_horizontal_radius(
            &actor, &player, 0.0f))
        return false;
    actor.position_bits[0] = test_float_bits(-3.0f);
    actor.position_bits[2] = test_float_bits(-4.0f);
    if (!bluewake_coop_actor_snapshot_within_horizontal_radius(
            &actor, &player, 5.0f))
        return false;
    actor.position_bits[0] = UINT32_C(0x7FC00000);
    if (bluewake_coop_actor_snapshot_within_horizontal_radius(
            &actor, &player, 5.0f))
        return false;
    actor.position_bits[0] = test_float_bits(0.0f);
    player.active = 0u;
    if (bluewake_coop_actor_snapshot_within_horizontal_radius(
            &actor, &player, 5.0f))
        return false;

    player.active = 1u;
    actor.runtime_created = 1u;
    actor.profile_name = 0x1234u;
    actor.position_bits[0] = test_float_bits(100.0f);
    if (bluewake_coop_actor_snapshot_in_render_interest(
            &actor, &player, 5.0f, true))
        return false;
    // With no simulator, the rendered client must retain the full actor set
    // because it can become the only source of runtime actor authority.
    if (!bluewake_coop_actor_snapshot_in_render_interest(
            &actor, &player, 5.0f, false))
        return false;
    // A carried ITEM follows its remote Link even if its last world
    // position is stale and outside the receiver's local radius.
    actor.profile_name = BLUEWAKE_COOP_ITEM_PROFILE;
    actor.carrier_player = 2u;
    if (!bluewake_coop_actor_snapshot_in_render_interest(
            &actor, &player, 5.0f, true))
        return false;
    actor.carrier_player = 0u;
    // Loose drops remain available when the headless simulator follows
    // another player elsewhere; receivers apply local visibility/physics.
    if (!bluewake_coop_actor_snapshot_in_render_interest(
            &actor, &player, 5.0f, true))
        return false;
    actor.profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    if (!bluewake_coop_actor_snapshot_in_render_interest(
            &actor, &player, 5.0f, true))
        return false;
    // Placed actors are not runtime-created and remain eligible for the
    // scene/room checks in the caller.
    actor.profile_name = BLUEWAKE_COOP_KAMOME_PROFILE;
    actor.runtime_created = 0u;
    return bluewake_coop_actor_snapshot_in_render_interest(
        &actor, &player, 5.0f, true);
}

static bool test_network_runtime_replica_cleanup_is_not_world_deletion(void) {
    BlueWakeCoopActorSnapshot tombstone = {0};
    tombstone.actor_id = UINT64_C(0x123456789ABCDEF0);
    tombstone.active = 0u;
    tombstone.runtime_created = 1u;
    if (!bluewake_coop_runtime_replica_deletion_is_cleanup(
            &tombstone, true))
        return false;
    if (bluewake_coop_runtime_replica_deletion_is_cleanup(
            &tombstone, false))
        return false;
    tombstone.runtime_created = 0u;
    if (bluewake_coop_runtime_replica_deletion_is_cleanup(
            &tombstone, true))
        return false;
    tombstone.runtime_created = 1u;
    tombstone.active = 1u;
    if (bluewake_coop_runtime_replica_deletion_is_cleanup(
            &tombstone, true))
        return false;
    tombstone.active = 0u;
    tombstone.actor_id = 0u;
    return !bluewake_coop_runtime_replica_deletion_is_cleanup(
        &tombstone, true);
}

static bool test_non_owner_runtime_replica_cleanup_is_not_world_deletion(void) {
    BlueWakeCoopActorSnapshot actor = {0};
    actor.actor_id = UINT64_C(0x123456789ABCDEF0);
    actor.runtime_created = 1u;
    actor.owner_slot = 2u;
    if (!bluewake_coop_runtime_actor_deletion_is_non_authoritative_replica(
            &actor, 0u))
        return false;
    if (bluewake_coop_runtime_actor_deletion_is_non_authoritative_replica(
            &actor, 2u))
        return false;
    actor.runtime_created = 0u;
    if (bluewake_coop_runtime_actor_deletion_is_non_authoritative_replica(
            &actor, 0u))
        return false;
    actor.runtime_created = 1u;
    actor.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR;
    if (bluewake_coop_runtime_actor_deletion_is_non_authoritative_replica(
            &actor, 0u))
        return false;
    actor.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    return !bluewake_coop_runtime_actor_deletion_is_non_authoritative_replica(
        &actor, 0u);
}

static bool test_remote_item_replica_applies_released_drop_visibility(void) {
    // Retail draw bit 0 is authoritative for ordinary released ITEM actors;
    // unrelated draw flags on the receiving actor must survive both edges.
    if (bluewake_coop_item_replica_draw_flags(0xA4u, true, false) != 0xA5u)
        return false;
    if (bluewake_coop_item_replica_draw_flags(0xA5u, false, false) != 0xA4u)
        return false;
    // A peer holding the prop still needs an ITEM model even when the owner
    // hides its own ITEM actor to draw it in Link's hand.
    return bluewake_coop_item_replica_draw_flags(0xA4u, false, true) == 0xA5u;
}

static bool test_runtime_render_only_profile_policy(void) {
    BlueWakeCoopActorSnapshot pickup = {0};
    pickup.active = 1u;
    pickup.profile_name = BLUEWAKE_COOP_ITEM_PROFILE;
    // Generic ITEM drops (including rupees) are renderable runtime replicas
    // even when a dedicated simulator is absent.
    assert(bluewake_coop_runtime_render_only_profile_allowed(
        pickup.profile_name, BLUEWAKE_COOP_BOMB_PROFILE));
    assert(bluewake_coop_item_snapshot_is_rewardable(&pickup));
    pickup.runtime_created = 1u;
    assert(!bluewake_coop_item_snapshot_is_rewardable(&pickup));
    pickup.parameters = 0x2Au;
    assert(bluewake_coop_item_snapshot_is_shareable_reward(
        &pickup, 0x2Au, true));
    assert(!bluewake_coop_item_snapshot_is_shareable_reward(
        &pickup, 0x2Au, false));
    assert(!bluewake_coop_item_snapshot_is_shareable_reward(
        &pickup, 0x2Bu, true));
    pickup.runtime_created = 0u;
    pickup.carrier_player = 1u;
    assert(!bluewake_coop_item_snapshot_is_rewardable(&pickup));
    assert(!bluewake_coop_item_snapshot_is_shareable_reward(
        &pickup, 0x2Au, true));
    pickup.carrier_player = 0u;
    pickup.carry_prop = 1u;
    assert(!bluewake_coop_item_snapshot_is_rewardable(&pickup));
    pickup.runtime_created = 1u;
    assert(!bluewake_coop_item_snapshot_is_shareable_reward(
        &pickup, 0x2Au, true));
    pickup.runtime_created = 0u;
    pickup.carry_prop = 0u;
    pickup.active = 0u;
    assert(!bluewake_coop_item_snapshot_is_rewardable(&pickup));
    pickup.active = 1u;
    pickup.profile_name = BLUEWAKE_COOP_PLAYER_PROFILE;
    assert(!bluewake_coop_item_snapshot_is_rewardable(&pickup));

    assert(!bluewake_coop_actor_profile_can_be_carried(
        BLUEWAKE_COOP_PLAYER_PROFILE));
    assert(bluewake_coop_actor_profile_can_be_carried(
        BLUEWAKE_COOP_ITEM_PROFILE));
    assert(bluewake_coop_actor_profile_can_be_carried(
        BLUEWAKE_COOP_DRC_STONE_PROFILE));
    assert(bluewake_coop_actor_profile_can_be_carried(
        BLUEWAKE_COOP_STONE2_PROFILE));
    assert(bluewake_coop_actor_profile_can_be_carried(
        BLUEWAKE_COOP_BOMB_PROFILE));
    assert(bluewake_coop_runtime_pickup_parameters_may_change(
        BLUEWAKE_COOP_ITEM_PROFILE));
    assert(bluewake_coop_runtime_pickup_parameters_may_change(
        BLUEWAKE_COOP_DRC_STONE_PROFILE));
    assert(bluewake_coop_runtime_pickup_parameters_may_change(
        BLUEWAKE_COOP_STONE2_PROFILE));
    assert(!bluewake_coop_runtime_pickup_parameters_may_change(
        BLUEWAKE_COOP_BOMB_PROFILE));
    assert(!bluewake_coop_runtime_pickup_parameters_may_change(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE));
    assert(bluewake_coop_runtime_actor_parameters_match(
        BLUEWAKE_COOP_STONE2_PROFILE, 0x12345678u, 0x87654321u,
        1u, 1u, true, false, UINT64_C(0x1122334455667788),
        UINT64_C(0x1122334455667788)));
    assert(bluewake_coop_runtime_actor_parameters_match(
        BLUEWAKE_COOP_STONE2_PROFILE, 0x12345678u, 0x12345678u,
        0u, 0u, false, false, 0u, 0u));
    assert(!bluewake_coop_runtime_actor_parameters_match(
        BLUEWAKE_COOP_STONE2_PROFILE, 0x12345678u, 0x87654321u,
        1u, 1u, false, false, UINT64_C(0x1122334455667788),
        UINT64_C(0x1122334455667788)));
    assert(!bluewake_coop_runtime_actor_parameters_match(
        BLUEWAKE_COOP_STONE2_PROFILE, 0x12345678u, 0x87654321u,
        1u, 1u, true, true, UINT64_C(0x1122334455667788),
        UINT64_C(0x1122334455667788)));
    assert(!bluewake_coop_runtime_actor_parameters_match(
        BLUEWAKE_COOP_STONE2_PROFILE, 0x12345678u, 0x87654321u,
        1u, 1u, true, false, UINT64_C(0x1122334455667788),
        UINT64_C(0x8877665544332211)));
    assert(!bluewake_coop_runtime_actor_parameters_match(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0x12345678u, 0x87654321u,
        1u, 1u, true, false, UINT64_C(0x1122334455667788),
        UINT64_C(0x1122334455667788)));
    assert(!bluewake_coop_actor_profile_can_be_carried(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE));
    assert(!bluewake_coop_actor_profile_can_be_carried(
        BLUEWAKE_COOP_TBOX_PROFILE));
    assert(!bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_PLAYER_PROFILE, BLUEWAKE_COOP_ACTOR_STATUS_CARRY));
    assert(!bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_ITEM_PROFILE, 0u));
    assert(bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_ITEM_PROFILE, BLUEWAKE_COOP_ACTOR_STATUS_CARRY));
    assert(bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_ITEM_PROFILE, BLUEWAKE_COOP_ACTOR_FLAG_HOOK_CARRY));
    assert(bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_ITEM_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATUS_CARRY |
            BLUEWAKE_COOP_ACTOR_FLAG_HOOK_CARRY));
    assert(bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_DRC_STONE_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATUS_CARRY));
    assert(bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_STONE2_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATUS_CARRY));
    assert(bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_BOMB_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATUS_CARRY));
    assert(!bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATUS_CARRY));
    assert(!bluewake_coop_actor_is_carry_target(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_FLAG_HOOK_CARRY));
    assert(bluewake_coop_runtime_render_only_profile_allowed(
        BLUEWAKE_COOP_ITEM_PROFILE, 0x0128u));
    assert(bluewake_coop_runtime_render_only_profile_allowed(
        BLUEWAKE_COOP_DRC_STONE_PROFILE, 0x0128u));
    assert(!bluewake_coop_item_status_is_collecting(4u));
    assert(bluewake_coop_item_status_is_collecting(5u));
    assert(bluewake_coop_item_status_is_collecting(7u));
    assert(bluewake_coop_item_status_is_collecting(9u));
    assert(!bluewake_coop_item_status_is_collecting(10u));
    assert(bluewake_coop_runtime_render_only_profile_allowed(
        0x0128u, 0x0128u));
    assert(bluewake_coop_runtime_render_only_profile_allowed(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0x0128u));
    assert(bluewake_coop_runtime_render_only_profile_allowed(
        BLUEWAKE_COOP_BOKO_BABA_PROFILE, 0x0128u));
    assert(bluewake_coop_runtime_render_only_profile_allowed(
        BLUEWAKE_COOP_DARKNUT_PROFILE, 0x0128u));
    assert(!bluewake_coop_runtime_render_only_profile_allowed(
        0x0123u, 0x0128u));
    assert(!bluewake_coop_runtime_render_only_profile_allowed(
        BLUEWAKE_COOP_TBOX_PROFILE, 0x0128u));
    return true;
}

static bool test_remote_carry_status_tracks_carrier_and_release(void) {
    const uint32_t carry = BLUEWAKE_COOP_ACTOR_STATUS_CARRY;
    const uint32_t hook_carry = BLUEWAKE_COOP_ACTOR_FLAG_HOOK_CARRY;
    const uint32_t other_flags = 0xA5000041u;
    // A remote carrier is represented by its replicated attachment pose;
    // setting the retail carry bit on this peer can make the replica take
    // local carry/draw paths even though this Link does not hold it.
    if (bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags, 2u, 1u, false) != other_flags ||
        bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags | carry, 2u, 1u, false) != other_flags ||
        bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags | hook_carry, 2u, 1u, false) != other_flags ||
        bluewake_coop_actor_is_carry_target(
            BLUEWAKE_COOP_DRC_STONE_PROFILE,
            bluewake_coop_actor_reconcile_remote_carry_status(
                hook_carry, 2u, 1u, false)) ||
        bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags | carry | hook_carry, 2u, 1u, false) != other_flags)
        return false;
    if (bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags | carry, 0u, 1u, false) != other_flags)
        return false;
    // The local retail game remains responsible for its own Link's carry bit.
    if (bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags, 1u, 1u, false) != other_flags ||
        bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags | carry, 1u, 1u, false) != (other_flags | carry) ||
        bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags | hook_carry, 1u, 1u, false) !=
            (other_flags | hook_carry))
        return false;
    // A not-yet-replicated local pickup must not be cleared by a stale release.
    if (bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags | carry, 0u, 1u, true) != (other_flags | carry) ||
        bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags | hook_carry, 0u, 1u, true) !=
            (other_flags | hook_carry))
        return false;
    if (bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags, 5u, 1u, false) != other_flags ||
        bluewake_coop_actor_reconcile_remote_carry_status(
            other_flags, 2u, 0u, false) != other_flags)
        return false;
    const uint32_t carry_attention =
        BLUEWAKE_COOP_ACTOR_ATTENTION_ACTION_CARRY;
    if (bluewake_coop_actor_reconcile_remote_carry_attention(
            other_flags | carry_attention, 2u, 1u, true) != other_flags ||
        bluewake_coop_actor_reconcile_remote_carry_attention(
            other_flags, 0u, 1u, true) != (other_flags | carry_attention))
        return false;
    // Keep a local Link's own carry target state untouched, and do not invent
    // carry attention for an actor that was never marked as a physical prop.
    if (bluewake_coop_actor_reconcile_remote_carry_attention(
            other_flags, 1u, 1u, true) != other_flags ||
        bluewake_coop_actor_reconcile_remote_carry_attention(
            other_flags, 0u, 1u, false) != other_flags ||
        bluewake_coop_actor_reconcile_remote_carry_attention(
            other_flags, 5u, 1u, true) != other_flags)
        return false;

    if (!bluewake_coop_item_is_physical_carry_prop(
            BLUEWAKE_COOP_ITEM_PROFILE, 0u, 0u, false, true) ||
        !bluewake_coop_item_is_physical_carry_prop(
            BLUEWAKE_COOP_ITEM_PROFILE, carry, 0u, false, false) ||
        !bluewake_coop_item_is_physical_carry_prop(
            BLUEWAKE_COOP_ITEM_PROFILE, 0u, 2u, false, false) ||
        !bluewake_coop_item_is_physical_carry_prop(
            BLUEWAKE_COOP_ITEM_PROFILE, 0u, 0u, true, false) ||
        bluewake_coop_item_is_physical_carry_prop(
            BLUEWAKE_COOP_ITEM_PROFILE, 0u, 0u, false, false) ||
        bluewake_coop_item_is_physical_carry_prop(
            BLUEWAKE_COOP_TBOX_PROFILE, carry, 1u, true, true))
        return false;

    BlueWakeCoopActorSnapshot carried_item = {0};
    carried_item.active = 1u;
    carried_item.profile_name = BLUEWAKE_COOP_ITEM_PROFILE;
    carried_item.carry_prop = 1u;
    carried_item.carrier_player = 2u;
    // The owner draw bit can be off while its Link-hand path shows the prop;
    // the remote replica must still draw its separate ITEM model.
    if (!bluewake_coop_item_remote_carrier_requires_draw(
            &carried_item, 1u) ||
        bluewake_coop_item_remote_carrier_requires_draw(
            &carried_item, 2u))
        return false;
    carried_item.carrier_player = 0u;
    if (bluewake_coop_item_remote_carrier_requires_draw(
            &carried_item, 1u))
        return false;
    // Placed pickups and unread runtime-drop visibility must not inherit the
    // owner's local draw bit. Only an observed runtime/carry prop is valid.
    if (bluewake_coop_item_replica_visibility_is_authoritative(
            &carried_item, false))
        return false;
    carried_item.runtime_created = 1u;
    if (bluewake_coop_item_replica_visibility_is_authoritative(
            &carried_item, false))
        return false;
    carried_item.carry_draw_visible_valid = 1u;
    carried_item.carry_draw_visible = 1u;
    if (!bluewake_coop_item_replica_visibility_is_authoritative(
            &carried_item, false))
        return false;
    carried_item.carry_draw_visible_valid = 0u;
    carried_item.runtime_created = 0u;
    carried_item.carry_draw_visible_valid = 1u;
    carried_item.carry_prop = 0u;
    carried_item.carry_draw_visible = 0u;
    if (bluewake_coop_item_replica_visibility_is_authoritative(
            &carried_item, false))
        return false;
    // A visible source enables the peer model, while a hidden source bit does
    // not erase a valid local replica; only a shared tombstone removes it.
    carried_item.carry_draw_visible = 1u;
    if (!bluewake_coop_item_replica_visibility_is_authoritative(
            &carried_item, false) ||
        bluewake_coop_item_replica_draw_flags(0x06u,
            carried_item.carry_draw_visible != 0u, false) != 0x07u)
        return false;
    carried_item.carry_prop = 0u;
    carried_item.carry_draw_visible_valid = 0u;
    carried_item.carrier_player = 2u;
    if (!bluewake_coop_item_replica_visibility_is_authoritative(
            &carried_item, true))
        return false;
    // Carrier identity can be published before the auxiliary carry_prop bit.
    // It must still force a remote draw during that snapshot race.
    carried_item.carry_prop = 0u;
    carried_item.carrier_player = 2u;
    if (!bluewake_coop_item_remote_carrier_requires_draw(
            &carried_item, 1u) ||
        bluewake_coop_item_remote_carrier_requires_draw(
            &carried_item, 2u))
        return false;
    carried_item.carrier_player = 0u;
    if (bluewake_coop_item_remote_carrier_requires_draw(
            &carried_item, 1u))
        return false;
    return true;
}

static bool test_player_actor_publisher_respects_scene_owner(void) {
    BlueWakeCoopActorSnapshot actor = {0};
    actor.owner_slot = 1u;
    if (bluewake_coop_actor_publisher_may_publish(&actor, 0u, false) ||
        !bluewake_coop_actor_publisher_may_publish(&actor, 1u, false))
        return false;
    if (!bluewake_coop_actor_publisher_may_publish(&actor, 0u, true))
        return false;
    actor.carrier_player = 1u;
    if (!bluewake_coop_actor_publisher_may_publish(&actor, 0u, false))
        return false;
    actor.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    if (!bluewake_coop_actor_publisher_may_publish(&actor, 3u, false))
        return false;
    return !bluewake_coop_actor_publisher_may_publish(&actor, 4u, true);
}

static void test_runtime_birth_snapshot(
    BlueWakeCoopActorSnapshot* snapshot, const uint8_t stage[8],
    uint16_t profile, uint32_t parameters, int8_t spawn_room,
    const uint32_t position[3]) {
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->profile_name = profile;
    snapshot->parameters = parameters;
    memcpy(snapshot->stage_name, stage, BLUEWAKE_COOP_STAGE_NAME_SIZE);
    snapshot->room = spawn_room;
    snapshot->active = 1u;
    memcpy(snapshot->position_bits, position,
           sizeof(snapshot->position_bits));
    memcpy(snapshot->spawn_position_bits, position,
           sizeof(snapshot->spawn_position_bits));
    snapshot->spawn_room = spawn_room;
    snapshot->runtime_created = 1u;
    snapshot->parent_is_root = 1u;
    const uint64_t signature = bluewake_coop_runtime_actor_id(
        stage, spawn_room, profile, parameters, position);
    snapshot->runtime_spawn_ordinal = 0u;
    snapshot->actor_id = bluewake_coop_runtime_actor_instance_id(
        signature, snapshot->runtime_spawn_ordinal);
}

static bool test_runtime_birth_ordinal_survives_stage_tracker_reset(void) {
    BlueWakeCoopRuntimeIdentityTracker tracker = {0};
    const uint8_t stage[8] = {'M','_','N','e','w','D','2',' '};
    const uint32_t home[3] = {
        test_float_bits(128.0f), test_float_bits(0.0f),
        test_float_bits(256.0f)};
    const uint64_t signature = bluewake_coop_runtime_actor_id(
        stage, 3, 0x00BEu, 0x12345678u, home);
    uint64_t first_id = 0u;
    uint64_t after_stage_reset_id = 0u;
    uint16_t first_ordinal = UINT16_MAX;
    uint16_t after_stage_reset_ordinal = UINT16_MAX;
    if (bluewake_coop_runtime_identity_assign(
            &tracker, signature, 0x80301000u, &first_id,
            &first_ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        first_ordinal != 0u)
        return false;

    // A stage transition invalidates guest pointers but must preserve the
    // simulator-lifetime sequence for signatures seen in earlier stages.
    bluewake_coop_runtime_identity_scene_reset(&tracker);
    return bluewake_coop_runtime_identity_assign(
               &tracker, signature, 0x80302000u,
               &after_stage_reset_id, &after_stage_reset_ordinal) ==
               BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE &&
        after_stage_reset_ordinal == 1u && first_id != after_stage_reset_id;
}

static bool test_runtime_birth_survivor_reconnect_uses_cached_identity(void) {
    const uint8_t stage[8] = {'M','_','N','e','w','D','2',' '};
    const uint32_t position[3] = {
        test_float_bits(128.0f), test_float_bits(0.0f),
        test_float_bits(256.0f)};
    BlueWakeCoopActorSnapshot old_snapshot;
    test_runtime_birth_snapshot(&old_snapshot, stage, 0x00BEu,
                                0x12345678u, 3, position);
    BlueWakeCoopRuntimeIdentityTracker reconnected_tracker = {0};
    uint64_t resolved_id = 0u;
    uint16_t resolved_ordinal = UINT16_MAX;

    // A new simulator process has no local actor map. If its still-live drop
    // is uniquely matched against the server's cached snapshot, it can reuse
    // the cached identity. This only works when the match is unambiguous.
    return bluewake_coop_runtime_identity_seed_from_snapshots(
               &reconnected_tracker, &old_snapshot, 1u) &&
        bluewake_coop_runtime_identity_match_live_actor(
               &reconnected_tracker, &old_snapshot, 1u, stage, 3,
               old_snapshot.profile_name, old_snapshot.parameters, position,
               position, 0x80303000u, &resolved_id,
               &resolved_ordinal) == BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE &&
        resolved_id == old_snapshot.actor_id && resolved_ordinal == 0u;
}

static bool test_tombstone_ack_requires_actor_in_sent_snapshot(void) {
    const uint64_t sent_ids[] = {
        UINT64_C(0xABCD000000000001), UINT64_C(0xABCD000000000003),
    };
    return bluewake_coop_actor_tombstone_was_sent(
               sent_ids[0], sent_ids, 2u) &&
        bluewake_coop_actor_tombstone_was_sent(
               sent_ids[1], sent_ids, 2u) &&
        !bluewake_coop_actor_tombstone_was_sent(
               UINT64_C(0xABCD000000000002), sent_ids, 2u) &&
        !bluewake_coop_actor_tombstone_was_sent(0u, sent_ids, 2u) &&
        !bluewake_coop_actor_tombstone_was_sent(
               sent_ids[0], NULL, 2u) &&
        !bluewake_coop_actor_tombstone_was_sent(
               sent_ids[0], sent_ids, 0u);
}

static bool test_runtime_birth_new_drop_after_reconnect_uses_fresh_identity(void) {
    const uint8_t stage[8] = {'M','_','N','e','w','D','2',' '};
    const uint32_t position[3] = {
        test_float_bits(128.0f), test_float_bits(0.0f),
        test_float_bits(256.0f)};
    BlueWakeCoopActorSnapshot old_snapshot;
    test_runtime_birth_snapshot(&old_snapshot, stage, 0x00BEu,
                                0x12345678u, 3, position);
    old_snapshot.active = 0u;
    BlueWakeCoopRuntimeIdentityTracker reconnected_tracker = {0};
    uint64_t resolved_id = 0u;
    uint16_t resolved_ordinal = UINT16_MAX;
    if (!bluewake_coop_runtime_identity_seed_from_snapshots(
            &reconnected_tracker, &old_snapshot, 1u) ||
        bluewake_coop_runtime_identity_match_live_actor(
            &reconnected_tracker, &old_snapshot, 1u, stage, 3,
            old_snapshot.profile_name, old_snapshot.parameters, position,
            position, 0x80304000u, &resolved_id,
            &resolved_ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID ||
        resolved_id != 0u)
        return false;

    // A new drop at the same location as an old pickup tombstone must receive
    // a fresh ordinal; the tombstone remains available to non-simulator
    // clients that need to suppress their stale local copy.
    return bluewake_coop_runtime_identity_assign(
               &reconnected_tracker,
               bluewake_coop_runtime_actor_id(
                   stage, 3, old_snapshot.profile_name,
                   old_snapshot.parameters, position),
               0x80304000u, &resolved_id, &resolved_ordinal) ==
               BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE &&
        resolved_ordinal == 1u && resolved_id != old_snapshot.actor_id;
}

static bool test_door_profiles_keep_local_switch_reaction_logic(void) {
    return bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_DOOR10_PROFILE, 0u, false) &&
           bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_DOOR12_PROFILE, 0u, false) &&
           bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_KDDOOR_PROFILE, 0u, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_TBOX_PROFILE, 0u, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_DISAPPEAR_PROFILE, 0u, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0u, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_MOBLIN_PROFILE, 0u, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_DARKNUT_PROFILE, 0u, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_KAMOME_PROFILE, 0u, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(0x0016u, 0u, false);
}

static bool test_swheavy_only_persistent_variant_runs_local_update(void) {
    const uint32_t type3_parameters = 3u << 24u;
    const uint32_t type2_parameters = 2u << 24u;
    const uint32_t type3_with_adjacent_flag = (3u << 24u) | (1u << 26u);
    return bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_SWHEAVY_PROFILE, type3_parameters, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_SWHEAVY_PROFILE, type2_parameters, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_SWHEAVY_PROFILE, 0u, false) &&
           bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_SWHEAVY_PROFILE,
               type3_with_adjacent_flag, false);
}

static bool test_swpush_save_backed_variants_run_local_update(void) {
    return bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_SWPUSH_PROFILE, 0u, true) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_SWPUSH_PROFILE, 0u, false) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_SWPUSH_PROFILE, 1u << 24u, true) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_SWPUSH_PROFILE, 2u << 24u, true) &&
           !bluewake_coop_actor_should_run_local_event_logic(
               BLUEWAKE_COOP_SWPUSH_PROFILE, 3u << 24u, true);
}

static bool test_kui_latched_types_only_refresh_from_canonical_switch(void) {
    return bluewake_coop_kui_latched_update_allowed(
               BLUEWAKE_COOP_KUI_PROFILE, 2u, true) &&
           bluewake_coop_kui_latched_update_allowed(
               BLUEWAKE_COOP_KUI_PROFILE, 4u, true) &&
           !bluewake_coop_kui_latched_update_allowed(
               BLUEWAKE_COOP_KUI_PROFILE, 2u, false) &&
           !bluewake_coop_kui_latched_update_allowed(
               BLUEWAKE_COOP_KUI_PROFILE, 4u, false) &&
           !bluewake_coop_kui_latched_update_allowed(
               BLUEWAKE_COOP_KUI_PROFILE, 3u, true) &&
           !bluewake_coop_kui_latched_update_allowed(
               BLUEWAKE_COOP_BOKOBLIN_PROFILE, 2u, true);
}

static BlueWakeCoopDoorRefreshGuard test_valid_door_refresh_guard(
    uint16_t profile) {
    BlueWakeCoopDoorRefreshGuard guard = {0};
    guard.profile_name = profile;
    guard.alias_module = profile == BLUEWAKE_COOP_DOOR10_PROFILE
        ? BLUEWAKE_COOP_DOOR10_SET_KEY_MODULE
        : profile == BLUEWAKE_COOP_DOOR12_PROFILE
            ? BLUEWAKE_COOP_DOOR12_SET_KEY_MODULE
            : BLUEWAKE_COOP_KDDOOR_SET_KEY_MODULE;
    guard.alias_text_section = BLUEWAKE_COOP_DOOR_SET_KEY_TEXT_SECTION;
    guard.alias_text_offset = profile == BLUEWAKE_COOP_DOOR10_PROFILE
        ? BLUEWAKE_COOP_DOOR10_SET_KEY_TEXT_OFFSET
        : profile == BLUEWAKE_COOP_DOOR12_PROFILE
            ? BLUEWAKE_COOP_DOOR12_SET_KEY_TEXT_OFFSET
            : BLUEWAKE_COOP_KDDOOR_SET_KEY_TEXT_OFFSET;
    guard.alias_target = 0x80301234u;
    guard.client_active = true;
    guard.call_idle = true;
    guard.actor_valid = true;
    guard.keyed_door = true;
    guard.authoritative_actor = true;
    guard.world_object_known = true;
    guard.canonical_switch_unlocked = true;
    guard.local_switch_applied = true;
    guard.refresh_not_seen = true;
    guard.refresh_capacity = true;
    guard.alias_target_mapped = true;
    return guard;
}

static bool test_shared_door_refresh_only_plans_guarded_retail_set_key(void) {
    const uint16_t profiles[] = {
        BLUEWAKE_COOP_DOOR10_PROFILE, BLUEWAKE_COOP_DOOR12_PROFILE,
        BLUEWAKE_COOP_KDDOOR_PROFILE};
    for (size_t i = 0u; i < sizeof(profiles) / sizeof(profiles[0]); ++i) {
        BlueWakeCoopDoorRefreshGuard guard =
            test_valid_door_refresh_guard(profiles[i]);
        uint16_t module = 0u;
        uint32_t offset = 0u;
        const uint16_t expected_module = profiles[i] ==
                BLUEWAKE_COOP_DOOR10_PROFILE
            ? BLUEWAKE_COOP_DOOR10_SET_KEY_MODULE
            : profiles[i] == BLUEWAKE_COOP_DOOR12_PROFILE
                ? BLUEWAKE_COOP_DOOR12_SET_KEY_MODULE
                : BLUEWAKE_COOP_KDDOOR_SET_KEY_MODULE;
        const uint32_t expected_offset = profiles[i] ==
                BLUEWAKE_COOP_DOOR10_PROFILE
            ? BLUEWAKE_COOP_DOOR10_SET_KEY_TEXT_OFFSET
            : profiles[i] == BLUEWAKE_COOP_DOOR12_PROFILE
                ? BLUEWAKE_COOP_DOOR12_SET_KEY_TEXT_OFFSET
                : BLUEWAKE_COOP_KDDOOR_SET_KEY_TEXT_OFFSET;
        if (!bluewake_coop_door_refresh_plan(
                &guard, &module, &offset) || module != expected_module ||
            offset != expected_offset)
            return false;

        // A successful plan exposes only the profile's retail setKey target;
        // it has no actor-memory/open-state/collision write outputs.
    }

    BlueWakeCoopDoorRefreshGuard guard =
        test_valid_door_refresh_guard(BLUEWAKE_COOP_DOOR10_PROFILE);
    uint16_t module = 0xBEEFu;
    uint32_t offset = 0xDEADBEEFu;
#define REJECT_DOOR_GUARD(field, value) do { \
        guard = test_valid_door_refresh_guard( \
            BLUEWAKE_COOP_DOOR10_PROFILE); \
        guard.field = (value); \
        module = 0xBEEFu; \
        offset = 0xDEADBEEFu; \
        if (bluewake_coop_door_refresh_plan(&guard, &module, &offset) || \
            module != 0xBEEFu || offset != 0xDEADBEEFu) \
            return false; \
    } while (0)
    REJECT_DOOR_GUARD(client_active, false);
    REJECT_DOOR_GUARD(call_idle, false);
    REJECT_DOOR_GUARD(actor_valid, false);
    REJECT_DOOR_GUARD(keyed_door, false);
    REJECT_DOOR_GUARD(authoritative_actor, false);
    REJECT_DOOR_GUARD(world_object_known, false);
    REJECT_DOOR_GUARD(canonical_switch_unlocked, false);
    REJECT_DOOR_GUARD(local_switch_applied, false);
    REJECT_DOOR_GUARD(refresh_not_seen, false);
    REJECT_DOOR_GUARD(refresh_capacity, false);
    REJECT_DOOR_GUARD(alias_target_mapped, false);
    REJECT_DOOR_GUARD(alias_target, 0u);
    REJECT_DOOR_GUARD(alias_target, 0x80301232u);
    REJECT_DOOR_GUARD(profile_name, 0x0016u);
    REJECT_DOOR_GUARD(alias_module, 13u);
    REJECT_DOOR_GUARD(alias_text_section, 2u);
    REJECT_DOOR_GUARD(alias_text_offset,
                      BLUEWAKE_COOP_DOOR10_SET_KEY_TEXT_OFFSET + 4u);
#undef REJECT_DOOR_GUARD
    return bluewake_coop_door_refresh_plan(NULL, &module, &offset) == false &&
        bluewake_coop_door_refresh_plan(&guard, NULL, &offset) == false &&
        bluewake_coop_door_refresh_plan(&guard, &module, NULL) == false;
}

static bool test_door_refresh_waits_for_loaded_destination_room(void) {
    static const uint8_t cave02[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'C', 'a', 'v', 'e', '0', '2', 0u, 0u};
    static const uint8_t other[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'C', 'a', 'v', 'e', '0', '3', 0u, 0u};
    return bluewake_coop_scene_room_matches(cave02, 2, cave02, 2) &&
        !bluewake_coop_scene_room_matches(cave02, 2, cave02, 1) &&
        !bluewake_coop_scene_room_matches(cave02, 2, other, 2) &&
        !bluewake_coop_scene_room_matches(cave02, -1, cave02, -1) &&
        !bluewake_coop_scene_room_matches(cave02, 64, cave02, 64) &&
        !bluewake_coop_scene_room_matches(NULL, 2, cave02, 2) &&
        !bluewake_coop_scene_room_matches(cave02, 2, NULL, 2);
}

static BlueWakeCoopDoorActorUnlockGuard test_valid_actor_unlock_guard(
    uint16_t profile, uint32_t parameters) {
    BlueWakeCoopDoorActorUnlockGuard guard = {0};
    guard.profile_name = profile;
    guard.parameters = parameters;
    guard.actor_id = UINT64_C(0xD00A123456789ABC);
    guard.object_id = guard.actor_id;
    memcpy(guard.actor_stage, "Cave02", sizeof("Cave02"));
    memcpy(guard.object_stage, "Cave02", sizeof("Cave02"));
    guard.actor_room = 2;
    guard.object_room = 2;
    guard.switch_id = (uint8_t)parameters;
    guard.switch_room = 5u;
    guard.object_source_parameters = BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(
        guard.switch_id, guard.switch_room);
    guard.object_revision = 1u;
    guard.client_active = true;
    guard.actor_valid = true;
    guard.authoritative_actor = true;
    guard.world_object_known = true;
    return guard;
}

static bool test_committed_door_override_is_actor_scoped(void) {
    BlueWakeCoopDoorActorUnlockGuard guard =
        test_valid_actor_unlock_guard(
            BLUEWAKE_COOP_DOOR10_PROFILE, (4u << 8u) | 0x3Cu);
    if (!bluewake_coop_door_actor_unlock_override_allowed(&guard))
        return false;

    guard = test_valid_actor_unlock_guard(
        BLUEWAKE_COOP_DOOR10_PROFILE, (5u << 8u) | 0x41u);
    if (!bluewake_coop_door_actor_unlock_override_allowed(&guard))
        return false;
    guard = test_valid_actor_unlock_guard(
        BLUEWAKE_COOP_DOOR12_PROFILE, (3u << 8u) | 0x2Au);
    uint8_t spend_count = UINT8_MAX;
    if (!bluewake_coop_door_type_is_keyed(
            BLUEWAKE_COOP_DOOR12_PROFILE, guard.parameters) ||
        !bluewake_coop_door_key_spend_count(
            BLUEWAKE_COOP_DOOR12_PROFILE, guard.parameters, &spend_count) ||
        spend_count != 1u ||
        !bluewake_coop_door_actor_unlock_override_allowed(&guard))
        return false;
    guard = test_valid_actor_unlock_guard(
        BLUEWAKE_COOP_KDDOOR_PROFILE, (2u << 8u) | 0x3Du);
    if (!bluewake_coop_door_type_is_keyed(
            BLUEWAKE_COOP_KDDOOR_PROFILE, guard.parameters) ||
        !bluewake_coop_door_key_spend_count(
            BLUEWAKE_COOP_KDDOOR_PROFILE, guard.parameters, &spend_count) ||
        spend_count != 1u ||
        !bluewake_coop_door_actor_unlock_override_allowed(&guard))
        return false;

#define REJECT_ACTOR_UNLOCK(field, value) do { \
        guard = test_valid_actor_unlock_guard( \
            BLUEWAKE_COOP_DOOR10_PROFILE, (4u << 8u) | 0x3Cu); \
        guard.field = (value); \
        if (bluewake_coop_door_actor_unlock_override_allowed(&guard)) \
            return false; \
    } while (0)
    REJECT_ACTOR_UNLOCK(client_active, false);
    REJECT_ACTOR_UNLOCK(actor_valid, false);
    REJECT_ACTOR_UNLOCK(authoritative_actor, false);
    REJECT_ACTOR_UNLOCK(world_object_known, false);
    REJECT_ACTOR_UNLOCK(object_revision, 0u);
    REJECT_ACTOR_UNLOCK(object_id, UINT64_C(0x1234));
    REJECT_ACTOR_UNLOCK(object_room, 3);
    REJECT_ACTOR_UNLOCK(switch_id, 0x3Du);
    REJECT_ACTOR_UNLOCK(object_source_parameters, 0u);
    REJECT_ACTOR_UNLOCK(profile_name, BLUEWAKE_COOP_DOOR12_PROFILE);
    REJECT_ACTOR_UNLOCK(parameters, (1u << 8u) | 0x3Cu); // Door10 boss key
    guard = test_valid_actor_unlock_guard(
        BLUEWAKE_COOP_DOOR12_PROFILE, (1u << 8u) | 0x3Cu);
    if (bluewake_coop_door_actor_unlock_override_allowed(&guard))
        return false; // Door12 boss key
    guard = test_valid_actor_unlock_guard(
        BLUEWAKE_COOP_KDDOOR_PROFILE, (1u << 8u) | 0x3Cu);
    if (bluewake_coop_door_actor_unlock_override_allowed(&guard))
        return false; // Kddoor type 1 is not a small-key lock.
    return true;
#undef REJECT_ACTOR_UNLOCK
}

static bool test_shared_collected_item_duplicate_filter(void) {
    const uint16_t profile = BLUEWAKE_COOP_ITEM_PROFILE;
    const uint16_t placed_id = 7u;
    const uint32_t params = (5u << 8) | 0x12u;
    const uint32_t collected = UINT32_C(1) << 5;
    if (!bluewake_coop_item_should_remove_duplicate(
            profile, placed_id, params, 5u, 0x12u,
            BLUEWAKE_COOP_ITEM_STATUS_IDLE, 0u, 0u, collected))
        return false;
    if (bluewake_coop_item_should_remove_duplicate(
            profile, placed_id, params, 5u, 0x12u,
            BLUEWAKE_COOP_ITEM_STATUS_IDLE, 0u, 0u, 0u))
        return false;
    return !bluewake_coop_item_should_remove_duplicate(
               0x0016u, placed_id, params, 5u, 0x12u, 0u, 0u, 0u,
               collected) &&
           !bluewake_coop_item_should_remove_duplicate(
               profile, UINT16_MAX, params, 5u, 0x12u, 0u, 0u, 0u,
               collected) &&
           !bluewake_coop_item_should_remove_duplicate(
               profile, placed_id, params, 32u, 0x12u, 0u, 0u, 0u,
               UINT32_MAX) &&
           !bluewake_coop_item_should_remove_duplicate(
               profile, placed_id, params, 6u, 0x12u, 0u, 0u, 0u,
               collected) &&
           !bluewake_coop_item_should_remove_duplicate(
               profile, placed_id, params, 5u,
               BLUEWAKE_COOP_ITEM_BLUE_CHU_JELLY, 0u, 0u, 0u,
               collected) &&
           !bluewake_coop_item_should_remove_duplicate(
               profile, placed_id, params, 5u, 0x12u, 5u, 0u, 0u,
               collected) &&
           !bluewake_coop_item_should_remove_duplicate(
               profile, placed_id, params, 5u, 0x12u, 0u,
               BLUEWAKE_COOP_ITEM_FLAG_BOOMERANG, 0u, collected) &&
           !bluewake_coop_item_should_remove_duplicate(
               profile, placed_id, params, 5u, 0x12u, 0u, 0u,
               BLUEWAKE_COOP_ACTOR_FLAG_HOOK_CARRY, collected) &&
           !bluewake_coop_item_should_remove_duplicate(
               profile, placed_id, params, 5u, 0x12u, 0u, 0u,
               BLUEWAKE_COOP_ACTOR_STATUS_CARRY, collected);
}

static bool test_tbox_open_bit_uses_correct_stage_record(void) {
    bool is_open = false;
    const uint32_t active_bits = UINT32_C(1) << 5;
    const uint32_t sea2_bits = UINT32_C(1) << 31;
    const uint32_t ordinary_chest_params = (5u << 7) | 0u;
    const uint32_t switch_visible_chest_params = (5u << 7) | 3u;
    const uint32_t extra_save_chest_params = (31u << 7) | 7u;
    const uint32_t extra_spawn_chest_params = (31u << 7) | 8u;

    if (!bluewake_coop_tbox_is_open(
            BLUEWAKE_COOP_TBOX_PROFILE, ordinary_chest_params,
            active_bits, 0u, &is_open) || !is_open)
        return false;
    if (!bluewake_coop_tbox_is_open(
            BLUEWAKE_COOP_TBOX_PROFILE, switch_visible_chest_params,
            active_bits, 0u, &is_open) || !is_open)
        return false;
    if (!bluewake_coop_tbox_is_open(
            BLUEWAKE_COOP_TBOX_PROFILE, extra_save_chest_params,
            0u, sea2_bits, &is_open) || !is_open)
        return false;
    if (!bluewake_coop_tbox_is_open(
            BLUEWAKE_COOP_TBOX_PROFILE, extra_spawn_chest_params,
            0u, sea2_bits, &is_open) || !is_open)
        return false;
    if (!bluewake_coop_tbox_is_open(
            BLUEWAKE_COOP_TBOX_PROFILE, ordinary_chest_params,
            0u, sea2_bits, &is_open) || is_open ||
        bluewake_coop_tbox_is_open(
            0x0016u, ordinary_chest_params, active_bits, sea2_bits,
            &is_open) ||
        bluewake_coop_tbox_is_open(
            BLUEWAKE_COOP_TBOX_PROFILE, ordinary_chest_params,
            active_bits, sea2_bits, NULL))
        return false;
    return true;
}

static bool test_tbox_world_identity_is_stable_and_distinct(void) {
    const uint8_t cave10[BLUEWAKE_COOP_STAGE_NAME_SIZE] =
        {'C', 'a', 'v', 'e', '1', '0', 0, 0};
    const uint8_t cave11[BLUEWAKE_COOP_STAGE_NAME_SIZE] =
        {'C', 'a', 'v', 'e', '1', '1', 0, 0};
    const uint32_t chest12 = (12u << 7) | 6u;
    const uint64_t id = bluewake_coop_tbox_world_entity_id(
        cave10, 20, chest12);
    return id != 0u && id == bluewake_coop_tbox_world_entity_id(
               cave10, 20, chest12) &&
           id != bluewake_coop_tbox_world_entity_id(cave10, 21, chest12) &&
           id != bluewake_coop_tbox_world_entity_id(cave10, 20,
                                                     chest12 + (1u << 7)) &&
           id != bluewake_coop_tbox_world_entity_id(cave11, 20, chest12) &&
           bluewake_coop_tbox_world_entity_id(NULL, 20, chest12) == 0u;
}

static bool test_authoritative_delete_status_is_not_requeued(void) {
    return !bluewake_coop_actor_delete_already_handled(0u) &&
           !bluewake_coop_actor_delete_already_handled(1u) &&
           !bluewake_coop_actor_delete_already_handled(2u) &&
           !bluewake_coop_actor_delete_already_handled(3u) &&
           bluewake_coop_actor_delete_already_handled(4u) &&
           bluewake_coop_actor_delete_already_handled(5u) &&
           bluewake_coop_actor_delete_already_handled(6u) &&
           !bluewake_coop_actor_delete_already_handled(7u);
}

static bool test_authoritative_snapshots_skip_only_remote_player_execute(void) {
    // Without an authoritative snapshot, keep the local execute callback for
    // both local and remote actors. With one, only remote Link skips; local
    // Link always executes to preserve responsive local control.
    return !bluewake_coop_actor_should_skip_local_player_execute(false, false) &&
           !bluewake_coop_actor_should_skip_local_player_execute(false, true) &&
           !bluewake_coop_actor_should_skip_local_player_execute(true, false) &&
           bluewake_coop_actor_should_skip_local_player_execute(true, true);
}

static bool test_remote_actor_yaw_caches_are_isolated(void) {
    BlueWakeCoopActorAngles player2 = {0}, player3 = {0};
    uint16_t shared[2] = {0x1234u, 0x2345u};
    uint16_t previous[2];
    const uint16_t actor2[2] = {0x3456u, 0x4567u};
    const uint16_t actor3[2] = {0x5678u, 0x6789u};

    if (!bluewake_coop_actor_angles_enter(&player2, shared, actor2, previous) ||
        shared[0] != actor2[0] || shared[1] != actor2[1] ||
        previous[0] != 0x1234u || previous[1] != 0x2345u)
        return false;
    shared[0] = 0x789Au;
    shared[1] = 0x09ABu;
    if (!bluewake_coop_actor_angles_leave(&player2, shared, previous) ||
        shared[0] != 0x1234u || shared[1] != 0x2345u ||
        player2.current_yaw != 0x789Au || player2.shape_yaw != 0x09ABu)
        return false;

    if (!bluewake_coop_actor_angles_enter(&player3, shared, actor3, previous) ||
        shared[0] != actor3[0] || shared[1] != actor3[1])
        return false;
    shared[0] = 0x1357u;
    shared[1] = 0x2468u;
    if (!bluewake_coop_actor_angles_leave(&player3, shared, previous) ||
        shared[0] != 0x1234u || shared[1] != 0x2345u ||
        player3.current_yaw != 0x1357u || player3.shape_yaw != 0x2468u)
        return false;

    // Incoming network angles replace the retained cache before the next
    // remote execute, while an uninitialized actor remains lazily seeded.
    BlueWakeCoopActorAngles uninitialized = {0};
    bluewake_coop_actor_angles_sync(&uninitialized, 0xAAAAu, 0xBBBBu);
    if (uninitialized.initialized ||
        uninitialized.current_yaw != 0u || uninitialized.shape_yaw != 0u)
        return false;
    bluewake_coop_actor_angles_sync(&player2, 0x3579u, 0x468Au);

    // A later pass restores player 2's newly synchronized values, not its old
    // cache or player 3's pair.
    return bluewake_coop_actor_angles_enter(&player2, shared, actor2, previous) &&
           shared[0] == 0x3579u && shared[1] == 0x468Au &&
           bluewake_coop_actor_angles_leave(&player2, shared, previous) &&
           shared[0] == 0x1234u && shared[1] == 0x2345u;
}

static bool test_remote_actor_yaw_cache_recovers_during_scene_reset(void) {
    BlueWakeCoopActorAngles player2 = {0};
    uint16_t shared[2] = {0x1111u, 0x2222u};
    uint16_t previous[2];
    const uint16_t actor[2] = {0x3333u, 0x4444u};
    if (!bluewake_coop_actor_angles_enter(&player2, shared, actor, previous))
        return false;

    // A scene update can invalidate the actor cache before execute returns.
    player2 = (BlueWakeCoopActorAngles){0};
    shared[0] = 0x5555u;
    shared[1] = 0x6666u;
    if (!bluewake_coop_actor_angles_leave(&player2, shared, previous) ||
        !player2.initialized || player2.current_yaw != 0x5555u ||
        player2.shape_yaw != 0x6666u || shared[0] != 0x1111u ||
        shared[1] != 0x2222u)
        return false;

    return bluewake_coop_actor_angles_enter(&player2, shared, actor, previous) &&
           shared[0] == 0x5555u && shared[1] == 0x6666u &&
           bluewake_coop_actor_angles_leave(&player2, shared, previous) &&
           shared[0] == 0x1111u && shared[1] == 0x2222u;
}

static bool test_phase2_scope_tracks_only_registered_remote_on_own_thread(void) {
    for (uint8_t local = 0; local < 4u; ++local) {
        for (uint8_t remote = 0; remote < 4u; ++remote) {
            BlueWakeCoopActorPhase2 scope = {0};
            if (bluewake_coop_actor_phase2_begin(
                    &scope, 0x80400000u, 0x803A2960u, remote, local) !=
                (remote != local))
                return false;
            if (bluewake_coop_actor_phase2_on_thread(&scope, 0x803A2960u) !=
                    (remote != local) ||
                bluewake_coop_actor_phase2_on_thread(&scope, 0x803F09E8u))
                return false;
        }
    }
    return true;
}

static bool test_phase2_scope_survives_unrelated_callbacks_until_matching_return(void) {
    BlueWakeCoopActorPhase2 scope = {0};
    if (!bluewake_coop_actor_phase2_begin(
            &scope, 0x80400000u, 0x803A2960u, 1u, 0u))
        return false;
    // Another actor/thread must neither overwrite nor end the active scope.
    if (bluewake_coop_actor_phase2_begin(
            &scope, 0x80401000u, 0x803A2960u, 2u, 0u))
        return false;
    bluewake_coop_actor_phase2_end(&scope, 0x80401000u, 0x803A2960u);
    bluewake_coop_actor_phase2_end(&scope, 0x80400000u, 0x803F09E8u);
    if (!bluewake_coop_actor_phase2_on_thread(&scope, 0x803A2960u))
        return false;
    bluewake_coop_actor_phase2_end(&scope, 0x80400000u, 0x803A2960u);
    return !bluewake_coop_actor_phase2_on_thread(&scope, 0x803A2960u) &&
           scope.actor == 0u && scope.thread == 0u &&
           bluewake_coop_actor_phase2_begin(
               &scope, 0x80401000u, 0x803A2960u, 2u, 0u);
}

static bool test_control_admission_requires_eight_stable_retraces(void) {
    uint64_t last_retrace = UINT64_MAX;
    uint8_t ready_retraces = 0u;

    for (uint64_t retrace = 100u; retrace < 107u; ++retrace) {
        if (bluewake_coop_control_admission_update(
                true, retrace, &last_retrace, &ready_retraces))
            return false;
        // Multiple actor callbacks in one retrace count only once.
        if (bluewake_coop_control_admission_update(
                true, retrace, &last_retrace, &ready_retraces))
            return false;
    }
    return bluewake_coop_control_admission_update(
               true, 107u, &last_retrace, &ready_retraces) &&
           ready_retraces == 8u;
}

static bool test_remote_heap_parent_is_scoped_to_its_actor_thread(void) {
    const uint32_t game = 0x81530450u, system = 0x804D3B30u;
    const uint32_t other = 0x80500000u, thread = 0x803A2960u;
    BlueWakeCoopActorPhase2 scope = {0};
    if (bluewake_coop_actor_heap_parent(&scope, thread, game, game, system) != game ||
        bluewake_coop_actor_phase2_begin(&scope, 1u, thread, 0u, 0u) ||
        bluewake_coop_actor_phase2_begin(&scope, 0u, thread, 1u, 0u) ||
        bluewake_coop_actor_phase2_begin(&scope, 1u, 0u, 1u, 0u) ||
        bluewake_coop_actor_phase2_begin(&scope, 1u, thread, 4u, 0u) ||
        !bluewake_coop_actor_phase2_begin(&scope, 1u, thread, 1u, 0u))
        return false;
    if (bluewake_coop_actor_heap_parent(&scope, thread, game, game, system) != system ||
        bluewake_coop_actor_heap_parent(&scope, thread + 4u, game, game, system) != game ||
        bluewake_coop_actor_heap_parent(&scope, thread, other, game, system) != other ||
        bluewake_coop_actor_heap_parent(&scope, thread, 0u, game, system) != 0u ||
        bluewake_coop_actor_heap_parent(&scope, thread, game, game, 0u) != game)
        return false;
    bluewake_coop_actor_phase2_end(&scope, 1u, thread);
    return bluewake_coop_actor_heap_parent(&scope, thread, game, game, system) == game;
}

static bool test_expanded_heap_changes_only_the_scoped_remote_link_request(void) {
    const BlueWakeCoopActorPhase2 scope = {0x80401000u, 0x803A1000u};
    return bluewake_coop_actor_heap_size(&scope, 0x803A1000u, 0x80401000u,
                   0x000B0000u, true) == 0x000C0000u &&
           bluewake_coop_actor_heap_size(&scope, 0x803A1001u, 0x80401000u,
                   0x000B0000u, true) == 0x000B0000u &&
           bluewake_coop_actor_heap_size(&scope, 0x803A1000u, 0x80402000u,
                   0x000B0000u, true) == 0x000B0000u &&
           bluewake_coop_actor_heap_size(&scope, 0x803A1000u, 0x80401000u,
                   0x000B0000u, false) == 0x000B0000u &&
           bluewake_coop_actor_heap_size(&scope, 0x803A1000u, 0x80401000u,
                   0x00010000u, true) == 0x00010000u;
}

static bool test_pose_clone_uses_only_a_valid_matching_remote_owner(void) {
    const uint32_t local_actor = 0x80401000u;
    const uint32_t remote_actor = 0x80402000u;
    const uint32_t process_id = 0x12345678u;
    return bluewake_coop_actor_model_owner(
               local_actor, remote_actor, process_id, true, process_id) ==
               remote_actor &&
           bluewake_coop_actor_model_owner(
               local_actor, remote_actor, process_id, false, process_id) ==
               local_actor &&
           bluewake_coop_actor_model_owner(
               local_actor, remote_actor, process_id, true, process_id + 1u) ==
               local_actor &&
           bluewake_coop_actor_model_owner(
               local_actor, remote_actor, 0u, true, 0u) == local_actor &&
           bluewake_coop_actor_model_owner(
               local_actor, 0u, process_id, true, process_id) == local_actor &&
           bluewake_coop_actor_model_owner(
               0u, 0u, 0u, false, 0u) == 0u;
}

static bool test_control_admission_resets_on_unready_retrace(void) {
    uint64_t last_retrace = UINT64_MAX;
    uint8_t ready_retraces = 0u;
    for (uint64_t retrace = 200u; retrace < 207u; ++retrace)
        (void)bluewake_coop_control_admission_update(
            true, retrace, &last_retrace, &ready_retraces);
    (void)bluewake_coop_control_admission_update(
        false, 207u, &last_retrace, &ready_retraces);
    return ready_retraces == 0u &&
           !bluewake_coop_control_admission_update(
               true, 208u, &last_retrace, &ready_retraces);
}

static bool test_phase5_requires_stable_guest_control(void) {
    uint64_t last_retrace = UINT64_MAX;
    uint8_t phase5_retraces = 0u;
    for (uint64_t retrace = 0u;
         retrace + 1u < BLUEWAKE_COOP_PHASE5_STABLE_RETRACES;
         ++retrace) {
        if (bluewake_coop_control_phase_update(
                true, 5u, false, retrace, &last_retrace,
                &phase5_retraces))
            return false;
    }
    if (phase5_retraces != BLUEWAKE_COOP_PHASE5_STABLE_RETRACES - 1u ||
        bluewake_coop_control_phase_update(
            false, 5u, false, 119u, &last_retrace, &phase5_retraces) ||
        phase5_retraces != 0u)
        return false;
    for (uint64_t retrace = 120u;
         retrace + 1u < 120u + BLUEWAKE_COOP_PHASE5_STABLE_RETRACES;
         ++retrace) {
        if (bluewake_coop_control_phase_update(
                true, 5u, false, retrace, &last_retrace,
                &phase5_retraces))
            return false;
    }
    return phase5_retraces == BLUEWAKE_COOP_PHASE5_STABLE_RETRACES - 1u &&
           bluewake_coop_control_phase_update(
               true, 5u, false,
               120u + BLUEWAKE_COOP_PHASE5_STABLE_RETRACES - 1u,
               &last_retrace, &phase5_retraces) &&
           phase5_retraces == BLUEWAKE_COOP_PHASE5_STABLE_RETRACES;
}

static bool test_phase6_admits_and_other_phases_do_not(void) {
    uint64_t last_retrace = UINT64_MAX;
    uint8_t phase5_retraces = 0u;
    return !bluewake_coop_control_phase_update(
               true, 4u, false, 1u, &last_retrace, &phase5_retraces) &&
           bluewake_coop_control_phase_update(
               true, 6u, false, 2u, &last_retrace, &phase5_retraces) &&
           phase5_retraces == 0u;
}

static bool test_unobserved_transition_requires_idle_overlap(void) {
    uint64_t last_retrace = UINT64_MAX;
    uint8_t phase5_retraces = 0u;
    return !bluewake_coop_control_phase_update(
               true, UINT32_MAX, false, 1u, &last_retrace,
               &phase5_retraces) &&
           bluewake_coop_control_phase_update(
               true, UINT32_MAX, true, 2u, &last_retrace,
               &phase5_retraces);
}

static bool test_no_overlap_phase_zero_admits_stable_control(void) {
    uint64_t last_retrace = UINT64_MAX;
    uint8_t phase5_retraces = 0u;
    return bluewake_coop_control_phase_update(
               true, 0u, true, 1u, &last_retrace, &phase5_retraces) &&
           !bluewake_coop_control_phase_update(
               true, 0u, false, 2u, &last_retrace, &phase5_retraces) &&
           !bluewake_coop_control_phase_update(
               false, 0u, true, 3u, &last_retrace, &phase5_retraces);
}

static bool test_spawn_batch_survives_transient_unready_state(void) {
    bool batch_active = false;
    if (bluewake_coop_spawn_batch_update(false, true, &batch_active) ||
        batch_active)
        return false;
    if (!bluewake_coop_spawn_batch_update(true, true, &batch_active) ||
        !batch_active)
        return false;
    if (!bluewake_coop_spawn_batch_update(false, true, &batch_active) ||
        !batch_active)
        return false;
    return !bluewake_coop_spawn_batch_update(false, false, &batch_active) &&
           !batch_active &&
           !bluewake_coop_spawn_batch_update(false, true, &batch_active);
}

static bool test_spawn_enqueue_waits_for_idle_event_without_cancelling_batch(void) {
    const bool batch_active = true;
    return !bluewake_coop_spawn_enqueue_allowed(batch_active, true, false) &&
           bluewake_coop_spawn_enqueue_allowed(batch_active, true, true) &&
           !bluewake_coop_spawn_enqueue_allowed(batch_active, false, true) &&
           !bluewake_coop_spawn_enqueue_allowed(false, true, true);
}

static bool test_spawn_registration_timeout_pauses_during_game_event(void) {
    uint64_t started_retrace = 100u;
    const uint64_t requested_retrace = started_retrace;
    bluewake_coop_spawn_registration_observe(true, true, 300u,
                                               &started_retrace);
    if (started_retrace != 300u)
        return false;
    bluewake_coop_spawn_registration_observe(true, false, 800u,
                                               &started_retrace);
    if (started_retrace != 300u ||
        bluewake_coop_spawn_registration_expired(
            true, 800u, started_retrace, requested_retrace))
        return false;
    if (!bluewake_coop_spawn_registration_expired(
            true, 901u, started_retrace, requested_retrace) ||
        bluewake_coop_spawn_registration_expired(
            false, 5000u, started_retrace, requested_retrace))
        return false;

    // Repeated event frames pause the short timer, but cannot hold the spawn
    // queue forever if an event never returns control.
    uint64_t event_wait_started = 2000u;
    for (uint64_t retrace = 2001u; retrace <= 2900u; ++retrace)
        bluewake_coop_spawn_registration_observe(
            true, true, retrace, &event_wait_started);
    return !bluewake_coop_spawn_registration_expired(
               true, 2900u, event_wait_started, 2000u) &&
           bluewake_coop_spawn_registration_expired(
               true, 2901u, event_wait_started, 2000u);
}

static bool test_failed_runtime_actor_create_retries_with_a_cap(void) {
    uint8_t status = 0u;
    uint8_t attempts = 0u;
    uint64_t failure_retrace = 0u;

    // First failed attempt becomes retryable, but not until its cooldown ends.
    ++attempts;
    status = bluewake_coop_runtime_spawn_failure_status(attempts);
    failure_retrace = 100u;
    if (status != BLUEWAKE_COOP_RUNTIME_SPAWN_STATUS_RETRY_WAIT ||
        bluewake_coop_runtime_spawn_retry_due(status, attempts, 129u,
                                               failure_retrace) ||
        !bluewake_coop_runtime_spawn_retry_due(status, attempts, 130u,
                                                failure_retrace))
        return false;

    // Requeue once, then a second failed create gets its own cooldown.
    status = 0u;
    ++attempts;
    status = bluewake_coop_runtime_spawn_failure_status(attempts);
    failure_retrace = 200u;
    if (status != BLUEWAKE_COOP_RUNTIME_SPAWN_STATUS_RETRY_WAIT ||
        !bluewake_coop_runtime_spawn_retry_due(status, attempts, 230u,
                                                failure_retrace))
        return false;

    // A successful retry enters the normal queued/registered states and can
    // never be mistaken for another failed-create retry.
    status = 1u;
    if (bluewake_coop_runtime_spawn_retry_due(status, attempts, 1000u,
                                               failure_retrace))
        return false;
    status = 2u;
    if (bluewake_coop_runtime_spawn_retry_due(status, attempts, 1000u,
                                               failure_retrace))
        return false;

    // If every allowed create attempt fails, stop retrying permanently.
    ++attempts;
    status = bluewake_coop_runtime_spawn_failure_status(attempts);
    failure_retrace = 300u;
    return attempts == BLUEWAKE_COOP_RUNTIME_SPAWN_MAX_ATTEMPTS &&
           status == BLUEWAKE_COOP_RUNTIME_SPAWN_STATUS_FAILED &&
           !bluewake_coop_runtime_spawn_retry_due(status, attempts, 10000u,
                                                   failure_retrace);
}

static bool test_only_remote_actor_without_saved_heap_skips_restore(void) {
    return bluewake_coop_should_skip_unmatched_heap_restore(
               true, 1u, 0u, 0u) &&
           !bluewake_coop_should_skip_unmatched_heap_restore(
               true, 1u, 0u, 0x80400000u) &&
           !bluewake_coop_should_skip_unmatched_heap_restore(
               true, 0u, 0u, 0u) &&
           !bluewake_coop_should_skip_unmatched_heap_restore(
               false, 1u, 0u, 0u) &&
           !bluewake_coop_should_skip_unmatched_heap_restore(
               true, 4u, 0u, 0u);
}

static bool test_late_actor_registration_uses_its_process_id(void) {
    const uint32_t process_ids[4] = {0u, 0xC8u, 0xC9u, 0xCAu};
    uint8_t slot = 0xFFu;
    if (!bluewake_coop_actor_find_process_slot(process_ids, 0xC8u, &slot) ||
        slot != 1u ||
        !bluewake_coop_actor_find_process_slot(process_ids, 0xCAu, &slot) ||
        slot != 3u ||
        bluewake_coop_actor_find_process_slot(process_ids, 0u, &slot) ||
        bluewake_coop_actor_find_process_slot(process_ids, 0xCBu, &slot) ||
        bluewake_coop_actor_find_process_slot(process_ids, 0xC8u, NULL))
        return false;

    // A stale/reused process ID cannot safely identify which player's late
    // registration callback is being completed. Fail closed, without
    // overwriting the caller's slot output with the first array match.
    const uint32_t ambiguous_process_ids[4] = {
        0xC8u, 0xC8u, 0u, 0u};
    slot = 0xA5u;
    return !bluewake_coop_actor_find_process_slot(
               ambiguous_process_ids, 0xC8u, &slot) &&
           slot == 0xA5u;
}

static bool test_late_registration_clears_only_its_failure_state(void) {
    uint8_t failed_mask = 0x0Eu;
    bool registration_pending = true;
    failed_mask = bluewake_coop_actor_registration_complete(
        failed_mask, 1u, 2u, &registration_pending);
    if (failed_mask != 0x0Cu || !registration_pending)
        return false;
    failed_mask = bluewake_coop_actor_registration_complete(
        failed_mask, 2u, 2u, &registration_pending);
    return failed_mask == 0x08u && !registration_pending &&
           bluewake_coop_actor_registration_complete(
               failed_mask, 4u, 2u, &registration_pending) == failed_mask;
}

static bool test_recovers_stale_actor_and_opens_its_gate(void) {
    uint32_t process_id = 0x1234u;
    uint32_t actor_pointer = 0x80400000u;
    bool controller_initialized = true;
    uint8_t failed_mask = 0x0Au;
    uint8_t last_spawn_slot = 1u;
    bool gate_open = false;

    failed_mask = bluewake_coop_actor_recover_stale(
        &process_id, &actor_pointer, &controller_initialized, failed_mask,
        1u, &last_spawn_slot, &gate_open);

    return process_id == 0u && actor_pointer == 0u &&
           !controller_initialized && failed_mask == 0x08u &&
           last_spawn_slot == 0xFFu && gate_open;
}

static bool test_preserves_other_players_and_unrelated_gate(void) {
    uint32_t process_id = 0x2345u;
    uint32_t actor_pointer = 0x80401000u;
    bool controller_initialized = true;
    uint8_t failed_mask = 0x0Fu;
    uint8_t last_spawn_slot = 3u;
    bool gate_open = false;

    failed_mask = bluewake_coop_actor_recover_stale(
        &process_id, &actor_pointer, &controller_initialized, failed_mask,
        1u, &last_spawn_slot, &gate_open);

    return failed_mask == 0x0Du && last_spawn_slot == 3u && !gate_open;
}

static bool test_leaving_stage_retains_owned_actor_and_model(void) {
    uint32_t process_id = 0x3456u;
    uint32_t actor_pointer = 0x80402000u;
    uint32_t model_pointer = 0x80403000u;
    bool controller_initialized = true;
    uint8_t failed_mask = 0x0Fu;
    uint8_t last_spawn_slot = 2u;
    bool gate_open = false;

    failed_mask = bluewake_coop_actor_leave_stage(
        &process_id, &actor_pointer, &model_pointer, &controller_initialized,
        failed_mask, 2u, &last_spawn_slot, &gate_open);

    return process_id == 0x3456u && actor_pointer == 0x80402000u &&
           model_pointer == 0x80403000u &&
           !controller_initialized && failed_mask == 0x0Bu &&
           last_spawn_slot == 2u && !gate_open;
}

static bool test_leaving_stage_preserves_another_players_gate(void) {
    uint32_t process_id = 0x4567u;
    uint32_t actor_pointer = 0x80404000u;
    uint32_t model_pointer = 0x80405000u;
    bool controller_initialized = true;
    uint8_t failed_mask = 0x0Fu;
    uint8_t last_spawn_slot = 1u;
    bool gate_open = false;

    failed_mask = bluewake_coop_actor_leave_stage(
        &process_id, &actor_pointer, &model_pointer, &controller_initialized,
        failed_mask, 2u, &last_spawn_slot, &gate_open);

    return process_id == 0x4567u && actor_pointer == 0x80404000u &&
           model_pointer == 0x80405000u &&
           !controller_initialized && failed_mask == 0x0Bu &&
           last_spawn_slot == 1u && !gate_open;
}

static bool test_leaving_stage_keeps_pending_registration_then_recovers_destroyed_actor(void) {
    uint32_t process_id = 0x5678u, actor_pointer = 0u, model_pointer = 0u;
    bool controller_initialized = false, gate_open = false;
    uint8_t last_spawn_slot = 2u;
    uint8_t failed_mask = bluewake_coop_actor_leave_stage(
        &process_id, &actor_pointer, &model_pointer, &controller_initialized,
        0x0Fu, 2u, &last_spawn_slot, &gate_open);
    uint8_t found_slot = 0xFFu;
    const uint32_t pending_ids[4] = {0u, 0u, process_id, 0u};
    if (!bluewake_coop_actor_find_process_slot(pending_ids, 0x5678u, &found_slot) ||
        found_slot != 2u || actor_pointer != 0u || gate_open ||
        last_spawn_slot != 2u || failed_mask != 0x0Bu)
        return false;
    actor_pointer = 0x80406000u;
    failed_mask = bluewake_coop_actor_recover_stale(
        &process_id, &actor_pointer, &controller_initialized, failed_mask,
        2u, &last_spawn_slot, &gate_open);
    return process_id == 0u && actor_pointer == 0u &&
           last_spawn_slot == 0xFFu && gate_open && failed_mask == 0x0Bu;
}

static bool test_world_actor_targets_nearest_same_room_link(void) {
    BlueWakeCoopFrame frame = {0};
    for (unsigned slot = 0; slot < 3; ++slot) {
        memcpy(frame.transforms[slot].stage_name, "sea", 3u);
        frame.transforms[slot].active = 1u;
    }
    frame.transforms[0].room = 2;
    frame.transforms[0].position_bits[0] = test_float_bits(100.0f);
    frame.transforms[1].room = 2;
    frame.transforms[1].position_bits[0] = test_float_bits(10.0f);
    frame.transforms[2].room = 3;
    frame.transforms[2].position_bits[0] = test_float_bits(0.0f);
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    uint32_t actor_position[3] = {test_float_bits(12.0f), 0u, 0u};
    if (bluewake_coop_actor_target_slot(&frame, sea, 2, actor_position) != 1u)
        return false;
    if (bluewake_coop_ship_nearest_owner_player(
            &frame, sea, 2, actor_position) != 2u)
        return false;
    actor_position[0] = test_float_bits(55.0f);
    if (bluewake_coop_actor_target_slot(&frame, sea, 2, actor_position) != 0u)
        return false;
    if (bluewake_coop_ship_nearest_owner_player(
            &frame, sea, 2, actor_position) != 1u)
        return false;
    if (bluewake_coop_ship_nearest_owner_player(
            &frame, sea, 4, actor_position) != 0u)
        return false;
    return bluewake_coop_actor_target_slot(&frame, sea, 4,
                                            actor_position) == 0xFFu;
}

static bool test_ship_ownership_is_scoped_to_active_local_slot(void) {
    BlueWakeCoopActorSnapshot ship = {0};
    ship.active = 1u;
    ship.profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    ship.owner_player = 2u;
    if (bluewake_coop_ship_owned_by_slot(&ship, 0u) ||
        !bluewake_coop_ship_owned_by_slot(&ship, 1u) ||
        bluewake_coop_ship_owned_by_slot(&ship, BLUEWAKE_COOP_PLAYERS))
        return false;
    ship.owner_player = 0u;
    if (bluewake_coop_ship_owned_by_slot(&ship, 1u))
        return false;
    ship.owner_player = 2u;
    ship.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    if (bluewake_coop_ship_owned_by_slot(&ship, 1u))
        return false;
    ship.profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    ship.active = 0u;
    return !bluewake_coop_ship_owned_by_slot(&ship, 1u) &&
           !bluewake_coop_ship_owned_by_slot(NULL, 1u);
}

static bool test_ship_fanout_requires_connected_owner(void) {
    const uint8_t connected = 0x05u; // Players 1 and 3 remain connected.
    return bluewake_coop_ship_owner_connected(connected, 1u) &&
           !bluewake_coop_ship_owner_connected(connected, 2u) &&
           bluewake_coop_ship_owner_connected(connected, 3u) &&
           !bluewake_coop_ship_owner_connected(connected, 4u) &&
           !bluewake_coop_ship_owner_connected(connected, 0u) &&
           !bluewake_coop_ship_owner_connected(connected,
               (uint8_t)(BLUEWAKE_COOP_PLAYERS + 1u));
}

static bool test_ship_actor_ids_are_scoped_to_owner(void) {
    const uint64_t base_id = UINT64_C(0x123456789ABCDEF0);
    const uint64_t player1 = bluewake_coop_ship_owner_actor_id(base_id, 1u);
    const uint64_t player2 = bluewake_coop_ship_owner_actor_id(base_id, 2u);
    return player1 != 0u && player2 != 0u && player1 != base_id &&
           player2 != base_id && player1 != player2 &&
           bluewake_coop_ship_owner_actor_id(0u, 1u) == 0u &&
           bluewake_coop_ship_owner_actor_id(base_id, 0u) == 0u &&
           bluewake_coop_ship_owner_actor_id(
               base_id, (uint8_t)(BLUEWAKE_COOP_PLAYERS + 1u)) == 0u;
}

static bool test_global_red_lions_matches_loaded_scene_room(void) {
    BlueWakeCoopActorSnapshot ship = {0};
    ship.profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    ship.room = 26;
    ship.spawn_room = -1;
    memcpy(ship.stage_name, "sea", 3u);
    if (!bluewake_coop_runtime_actor_matches_scene_room(&ship, 13u) ||
        !bluewake_coop_runtime_actor_matches_scene_room(&ship, 26u))
        return false;
    // The global room marker must never allow a ship snapshot to leak into
    // title, island, dungeon, or malformed stage names.
    memcpy(ship.stage_name, "sea_T", 5u);
    if (bluewake_coop_runtime_actor_matches_scene_room(&ship, 13u))
        return false;
    memset(ship.stage_name, 0, sizeof(ship.stage_name));
    memcpy(ship.stage_name, "M_NewD2", 7u);
    if (bluewake_coop_runtime_actor_matches_scene_room(&ship, 13u))
        return false;
    memset(ship.stage_name, 0, sizeof(ship.stage_name));
    memcpy(ship.stage_name, "sea", 3u);
    ship.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    if (bluewake_coop_runtime_actor_matches_scene_room(&ship, 13u) ||
        bluewake_coop_runtime_actor_matches_scene_room(&ship, 26u))
        return false;
    ship.spawn_room = ship.room;
    return bluewake_coop_runtime_actor_matches_scene_room(&ship, 26u) &&
           !bluewake_coop_runtime_actor_matches_scene_room(&ship, 13u) &&
           !bluewake_coop_runtime_actor_matches_scene_room(NULL, 13u);
}

static bool test_red_lions_only_matches_open_sea_scene(void) {
    BlueWakeCoopActorSnapshot ship = {0};
    BlueWakeCoopTransform scene = {0};
    ship.profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    ship.spawn_room = -1;
    ship.room = 7;
    memcpy(ship.stage_name, "sea", sizeof("sea"));
    scene.active = 1u;
    scene.room = 12;
    scene.sea_floor_group = 1u;
    memcpy(scene.stage_name, "sea", sizeof("sea"));
    if (!bluewake_coop_runtime_actor_matches_scene(&ship, &scene))
        return false;

    scene.room = 7;
    scene.sea_floor_group = 0u;
    if (bluewake_coop_runtime_actor_matches_scene(&ship, &scene))
        return false;
    scene.room = 12;
    scene.sea_floor_group = 1u;

    scene.room = 44;
    scene.sea_floor_group = 0u;
    if (bluewake_coop_runtime_actor_matches_scene(&ship, &scene))
        return false;
    scene.sea_floor_group = 1u;
    if (!bluewake_coop_runtime_actor_matches_scene(&ship, &scene))
        return false;

    scene.room = 0;
    scene.sea_floor_group = 0u;
    if (bluewake_coop_runtime_actor_matches_scene(&ship, &scene))
        return false;
    scene.sea_floor_group = 1u;
    if (!bluewake_coop_runtime_actor_matches_scene(&ship, &scene))
        return false;
    memcpy(scene.stage_name, "sea_T", sizeof("sea_T"));
    if (bluewake_coop_runtime_actor_matches_scene(&ship, &scene))
        return false;
    memset(scene.stage_name, 0, sizeof(scene.stage_name));
    memcpy(scene.stage_name, "M_NewD2", sizeof("M_NewD2") - 1u);
    if (bluewake_coop_runtime_actor_matches_scene(&ship, &scene))
        return false;

    memcpy(scene.stage_name, "sea", sizeof("sea"));
    scene.active = 0u;
    return !bluewake_coop_runtime_actor_matches_scene(&ship, &scene);
}

static bool test_runtime_bomb_routes_by_live_room_not_spawn_room(void) {
    BlueWakeCoopActorSnapshot bomb = {0};
    bomb.profile_name = BLUEWAKE_COOP_BOMB_PROFILE;
    bomb.room = 1;
    bomb.spawn_room = 0;
    return bluewake_coop_runtime_actor_matches_scene_room(&bomb, 1) &&
           !bluewake_coop_runtime_actor_matches_scene_room(&bomb, 0);
}

static bool test_held_actor_routes_by_live_room_not_spawn_room(void) {
    BlueWakeCoopActorSnapshot rock = {0};
    // Retail held/thrown rocks are d_a_item actors; exercising MOVEBOX here
    // would miss the actual carrier branch used by pickup replication.
    rock.profile_name = BLUEWAKE_COOP_ITEM_PROFILE;
    rock.room = 1;
    rock.spawn_room = 0;
    rock.carrier_player = 2u;
    return bluewake_coop_runtime_actor_matches_scene_room(&rock, 1) &&
           !bluewake_coop_runtime_actor_matches_scene_room(&rock, 0);
}

static bool test_open_sea_kamome_matches_any_sea_room(void) {
    BlueWakeCoopActorSnapshot bird = {0};
    bird.profile_name = BLUEWAKE_COOP_KAMOME_PROFILE;
    memcpy(bird.stage_name, "sea", 3u);
    bird.room = 44;
    bird.spawn_room = 44;
    if (!bluewake_coop_runtime_actor_matches_scene_room(&bird, 45u) ||
        !bluewake_coop_runtime_actor_matches_scene_room(&bird, 44u))
        return false;

    // The same actor profile in another stage remains room-local.
    memset(bird.stage_name, 0, sizeof(bird.stage_name));
    memcpy(bird.stage_name, "sea_T", 5u);
    return !bluewake_coop_runtime_actor_matches_scene_room(&bird, 45u) &&
           bluewake_coop_runtime_actor_matches_scene_room(&bird, 44u);
}

static bool test_remote_sea_kamome_uses_viewer_process_room(void) {
    BlueWakeCoopActorSnapshot bird = {0};
    uint8_t local_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
    int8_t process_room = -1;
    bird.profile_name = BLUEWAKE_COOP_KAMOME_PROFILE;
    bird.active = 1u;
    bird.runtime_created = 1u;
    bird.parent_is_root = 1u;
    bird.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR;
    memcpy(bird.stage_name, "sea", 3u);
    memcpy(local_stage, "sea", 3u);
    bird.room = 44;
    bird.spawn_room = 44;
    if (!bluewake_coop_kamome_process_room_for_viewer(
            &bird, local_stage, 45, 1u, false, &process_room) ||
        process_room != 45)
        return false;

    // Only a remote runtime bird in the open-sea scene is rebound.
    bird.owner_slot = 1u;
    if (bluewake_coop_kamome_process_room_for_viewer(
            &bird, local_stage, 45, 1u, false, &process_room))
        return false;
    bird.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    if (bluewake_coop_kamome_process_room_for_viewer(
            &bird, local_stage, 45, 1u, false, &process_room))
        return false;
    bird.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR;
    bird.runtime_created = 0u;
    if (bluewake_coop_kamome_process_room_for_viewer(
            &bird, local_stage, 45, 1u, false, &process_room))
        return false;
    bird.runtime_created = 1u;
    bird.parent_is_root = 0u;
    if (bluewake_coop_kamome_process_room_for_viewer(
            &bird, local_stage, 45, 1u, false, &process_room))
        return false;
    bird.parent_is_root = 1u;
    if (bluewake_coop_kamome_process_room_for_viewer(
            &bird, local_stage, 45, 1u, true, &process_room))
        return false;
    memcpy(local_stage, "sea_T", 5u);
    return !bluewake_coop_kamome_process_room_for_viewer(
        &bird, local_stage, 45, 1u, false, &process_room);
}

static bool test_headless_simulator_room_admission(void) {
    BlueWakeCoopFrame frame = {0};
    if (bluewake_coop_frame_players_share_room(&frame))
        return false;
    for (unsigned slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        BlueWakeCoopTransform* transform = &frame.transforms[slot];
        memcpy(transform->stage_name, "sea", 3u);
        transform->room = 44;
        transform->active = 1u;
    }
    if (!bluewake_coop_frame_players_share_room(&frame))
        return false;
    frame.transforms[3].active = 0u;
    frame.transforms[3].room = 7;
    if (!bluewake_coop_frame_players_share_room(&frame))
        return false;
    frame.transforms[2].room = 45;
    if (bluewake_coop_frame_players_share_room(&frame))
        return false;
    frame.transforms[2].room = 44;
    memcpy(frame.transforms[1].stage_name, "Cave02", 6u);
    return !bluewake_coop_frame_players_share_room(&frame);
}

static bool test_simulator_routes_only_its_loaded_scene(void) {
    BlueWakeCoopFrame frame = {0};
    BlueWakeCoopTransform scene = {0};
    memcpy(scene.stage_name, "sea", 3u);
    scene.room = 44;
    scene.active = 1u;
    for (unsigned slot = 0u; slot < 3u; ++slot) {
        frame.transforms[slot].active = 1u;
        memcpy(frame.transforms[slot].stage_name, "sea", 3u);
    }
    frame.transforms[0].room = 44;
    frame.transforms[1].room = 45;
    frame.transforms[2].room = 44;
    memcpy(frame.transforms[3].stage_name, "Cave02", 6u);
    frame.transforms[3].room = 2;
    frame.transforms[3].active = 1u;
    if (bluewake_coop_frame_slot_shares_scene(&frame, 0u, &scene) != true ||
        bluewake_coop_frame_slot_shares_scene(&frame, 1u, &scene) != false ||
        bluewake_coop_frame_slot_shares_scene(&frame, 2u, &scene) != true ||
        bluewake_coop_frame_slot_shares_scene(&frame, 3u, &scene) != false)
        return false;
    scene.room = 45;
    if (!bluewake_coop_frame_slot_shares_scene(&frame, 1u, &scene))
        return false;
    scene.active = 0u;
    return !bluewake_coop_frame_slot_shares_scene(&frame, 1u, &scene);
}

static bool test_simulator_keeps_its_assigned_player_slot(void) {
    BlueWakeCoopFrame frame = {0};
    if (bluewake_coop_simulator_follow_slot(&frame, 0u,
        BLUEWAKE_COOP_SIMULATOR_SLOT) !=
        0u)
        return false;
    frame.transforms[0].active = 1u;
    frame.transforms[0].room = 44;
    memcpy(frame.transforms[0].stage_name, "sea", 3u);
    frame.transforms[1].active = 1u;
    frame.transforms[1].room = 20;
    memcpy(frame.transforms[1].stage_name, "Cave10", 6u);
    frame.connected_player_mask = 0x01u;
    if (bluewake_coop_simulator_follow_slot(&frame, 0u,
        BLUEWAKE_COOP_SIMULATOR_SLOT) != 0u)
        return false;
    // A player's transform may be temporarily invalid during a scene load;
    // the shard must still keep its configured slot.
    frame.transforms[0].active = 0u;
    if (bluewake_coop_simulator_follow_slot(&frame, 0u,
        BLUEWAKE_COOP_SIMULATOR_SLOT) != 0u)
        return false;
    frame.connected_player_mask = 0x0Au;
    if (bluewake_coop_simulator_follow_slot(&frame, 0u,
            BLUEWAKE_COOP_SIMULATOR_SLOT) != 0u ||
        bluewake_coop_simulator_follow_slot(&frame, 3u,
            BLUEWAKE_COOP_SIMULATOR_SLOT) != 3u)
        return false;
    frame.connected_player_mask = 0u;
    return bluewake_coop_simulator_follow_slot(&frame, 0u,
        BLUEWAKE_COOP_SIMULATOR_SLOT) == 0u;
}

static bool test_simulator_auto_follows_connected_player(void) {
    BlueWakeCoopFrame frame = {0};
    const uint8_t automatic = BLUEWAKE_COOP_SIMULATOR_SLOT;
    if (bluewake_coop_simulator_follow_slot(&frame, automatic,
            BLUEWAKE_COOP_SIMULATOR_SLOT) != automatic)
        return false;
    frame.connected_player_mask = 0x01u;
    if (bluewake_coop_simulator_follow_slot(&frame, automatic,
            BLUEWAKE_COOP_SIMULATOR_SLOT) != 0u)
        return false;
    frame.connected_player_mask = 0x03u;
    frame.transforms[1].active = 1u;
    frame.transforms[1].room = 20;
    memcpy(frame.transforms[1].stage_name, "Cave10", 6u);
    if (bluewake_coop_simulator_follow_slot(&frame, automatic,
            BLUEWAKE_COOP_SIMULATOR_SLOT) != 1u)
        return false;
    frame.transforms[0].active = 1u;
    frame.transforms[0].room = 44;
    memcpy(frame.transforms[0].stage_name, "sea", 3u);
    if (bluewake_coop_simulator_follow_slot(&frame, automatic, 1u) != 1u)
        return false;
    frame.transforms[1].active = 0u;
    if (bluewake_coop_simulator_follow_slot(&frame, automatic, 1u) != 0u)
        return false;
    frame.transforms[0].active = 0u;
    frame.connected_player_mask = 0x08u;
    if (bluewake_coop_simulator_follow_slot(&frame, automatic, 0u) != 3u)
        return false;
    frame.connected_player_mask = 0u;
    return bluewake_coop_simulator_follow_slot(&frame, automatic, 3u) ==
        automatic;
}

static bool test_stale_stage_actor_snapshot_pruning(void) {
    BlueWakeCoopFrame frame = {0};
    BlueWakeCoopActorSnapshot actors[4] = {0};
    frame.transforms[0].active = 1u;
    memcpy(frame.transforms[0].stage_name, "sea", 3u);
    frame.transforms[0].room = 44;
    actors[0].active = 1u;
    memcpy(actors[0].stage_name, "sea_T", 5u);
    actors[0].actor_id = 1u;
    actors[1].active = 1u;
    memcpy(actors[1].stage_name, "sea", 3u);
    actors[1].room = 3;
    actors[1].actor_id = 2u;
    actors[2].active = 0u;
    memcpy(actors[2].stage_name, "sea_T", 5u);
    actors[2].actor_id = 3u;
    actors[3].active = 1u;
    memcpy(actors[3].stage_name, "sea_T", 5u);
    actors[3].actor_id = 4u;

    uint16_t count = bluewake_coop_prune_stale_actor_stages(
        actors, 4u, &frame);
    if (count != 4u || actors[0].actor_id != 0u ||
        actors[0].active != 0u || actors[1].actor_id != 2u ||
        actors[1].active != 1u || actors[2].actor_id != 3u ||
        actors[2].active != 0u || actors[3].actor_id != 0u ||
        actors[3].active != 0u)
        return false;

    // A split-stage frame cannot safely define which scene owns snapshots.
    memcpy(frame.transforms[1].stage_name, "sea_T", 5u);
    frame.transforms[1].active = 1u;
    actors[2].active = 1u;
    memcpy(actors[2].stage_name, "sea_T", 5u);
    actors[2].actor_id = 5u;
    count = bluewake_coop_prune_stale_actor_stages(actors, 3u, &frame);
    if (count != 3u || actors[2].actor_id != 5u)
        return false;

    // With no active player, retain the cache for a later join.
    frame.transforms[0].active = 0u;
    frame.transforms[1].active = 0u;
    count = bluewake_coop_prune_stale_actor_stages(actors, 3u, &frame);
    return count == 3u;
}

static bool test_simulator_scene_transition_retires_old_room_authority(void) {
    BlueWakeCoopActorSnapshot actors[4] = {0};
    memcpy(actors[0].stage_name, "sea", 3u);
    actors[0].room = 44;
    actors[0].actor_id = 1u;
    actors[0].active = 1u;
    memcpy(actors[1].stage_name, "sea", 3u);
    actors[1].room = 3;
    actors[1].actor_id = 2u;
    actors[1].active = 1u;
    memcpy(actors[2].stage_name, "Cave02", 6u);
    actors[2].room = 44;
    actors[2].actor_id = 3u;
    actors[2].active = 1u;
    memcpy(actors[3].stage_name, "sea_T", 5u);
    actors[3].room = 0;
    actors[3].actor_id = 4u;
    actors[3].active = 0u;

    BlueWakeCoopTransform scene = {0};
    memcpy(scene.stage_name, "sea", 3u);
    scene.room = 44;
    scene.active = 1u;
    if (bluewake_coop_prune_stale_actor_scene(actors, 4u, &scene) != 4u ||
        actors[0].active != 1u || actors[1].active != 0u ||
        actors[1].actor_id != 0u || actors[2].active != 0u ||
        actors[2].actor_id != 0u || actors[3].active != 0u ||
        actors[3].actor_id != 4u)
        return false;

    // While the simulator is loading or outside gameplay, do not infer a
    // scene transition from an invalid transform and erase cached actors.
    scene.active = 0u;
    actors[1].active = 1u;
    actors[1].actor_id = 2u;
    return bluewake_coop_prune_stale_actor_scene(actors, 4u, &scene) == 4u &&
           actors[1].active == 1u && actors[1].actor_id == 2u;
}

static bool test_frame_actor_filter_keeps_local_stage_and_tombstones(void) {
    BlueWakeCoopFrame frame = {0};
    BlueWakeCoopActorSnapshot* actors = frame.actors;
    frame.actor_count = 4u;
    memcpy(actors[0].stage_name, "sea", 3u);
    actors[0].active = 1u;
    actors[0].actor_id = 1u;
    memcpy(actors[1].stage_name, "sea", 3u);
    actors[1].room = 3;
    actors[1].active = 1u;
    actors[1].actor_id = 2u;
    memcpy(actors[2].stage_name, "sea", 3u);
    actors[2].room = 3;
    actors[2].active = 0u;
    actors[2].actor_id = 3u;
    memcpy(actors[3].stage_name, "sea", 3u);
    actors[3].active = 1u;
    actors[3].actor_id = 4u;

    BlueWakeCoopTransform local = {0};
    memcpy(local.stage_name, "sea", 3u);
    local.active = 1u;
    if (bluewake_coop_frame_filter_actor_stage(&frame, &local) != 2u ||
        frame.actor_count != 2u || frame.actors[0].actor_id != 1u ||
        frame.actors[1].actor_id != 4u)
        return false;

    // Same-stage tombstones in another room are irrelevant to this player.
    frame.actor_count = 3u;
    frame.actors[2] = actors[2];
    return bluewake_coop_frame_filter_actor_stage(&frame, &local) == 2u &&
           frame.actor_count == 2u;
}

static bool test_dynamic_actor_identity_is_stable_and_scoped(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint8_t cave[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'C','a','v','e','0','2'};
    const uint32_t home[3] = {
        test_float_bits(123.5f), test_float_bits(-20.0f),
        test_float_bits(900.25f),
    };
    const uint64_t id = bluewake_coop_actor_stable_id(
        sea, 3, 0x1234u, 0xAABBCCDDu, home, 0x10203040u);
    if (id == 0u || id != bluewake_coop_actor_stable_id(
            sea, 3, 0x1234u, 0xAABBCCDDu, home, 0x10203040u))
        return false;
    const uint64_t different_ids[] = {
        bluewake_coop_actor_stable_id(cave, 3, 0x1234u, 0xAABBCCDDu,
                                      home, 0x10203040u),
        bluewake_coop_actor_stable_id(sea, 4, 0x1234u, 0xAABBCCDDu,
                                      home, 0x10203040u),
        bluewake_coop_actor_stable_id(sea, 3, 0x1235u, 0xAABBCCDDu,
                                      home, 0x10203040u),
        bluewake_coop_actor_stable_id(sea, 3, 0x1234u, 0xAABBCCDEu,
                                      home, 0x10203040u),
        bluewake_coop_actor_stable_id(sea, 3, 0x1234u, 0xAABBCCDDu,
                                      home, 0x10203041u),
    };
    for (unsigned i = 0u; i < sizeof(different_ids) / sizeof(different_ids[0]); ++i)
        if (different_ids[i] == 0u || different_ids[i] == id)
            return false;
    // A placed KAMOME is identified by its complete ACTR placement tuple.
    // setID is the discriminator, so two authored birds at the same home
    // transform remain distinct and a receiver can bind the exact placement.
    const uint64_t placed_kamome_id = bluewake_coop_actor_stable_id(
        sea, 3, 0x00C3u, 0x00123456u, home, 0x0042u);
    const uint64_t other_set_id = bluewake_coop_actor_stable_id(
        sea, 3, 0x00C3u, 0x00123456u, home, 0x0043u);
    if (placed_kamome_id == 0u || other_set_id == 0u ||
        placed_kamome_id == other_set_id ||
        placed_kamome_id != bluewake_coop_actor_stable_id(
            sea, 3, 0x00C3u, 0x00123456u, home, 0x0042u))
        return false;
    const uint8_t empty_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
    const uint32_t non_finite_home[3] = {0u, 0x7F800000u, 0u};
    return bluewake_coop_actor_stable_id(empty_stage, 0, 1u, 0u, home, 0u) == 0u &&
           bluewake_coop_actor_stable_id(sea, 0, UINT16_MAX, 0u, home, 0u) == 0u &&
           bluewake_coop_actor_stable_id(sea, 0, 1u, 0u, NULL, 0u) == 0u &&
           bluewake_coop_actor_stable_id(sea, 0, 1u, 0u,
                                         non_finite_home, 0u) == 0u;
}

static bool test_runtime_child_identity_is_parent_scoped(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(4.0f), 0u,
                              test_float_bits(-8.0f)};
    const uint64_t parent_a = UINT64_C(0x1020304050607080);
    const uint64_t parent_b = UINT64_C(0x1020304050607081);
    const uint64_t first = bluewake_coop_runtime_child_signature_id(
        parent_a, sea, 2, 0x1234u, 0xAABBCCDDu, home);
    const uint64_t repeat = bluewake_coop_runtime_child_signature_id(
        parent_a, sea, 2, 0x1234u, 0xAABBCCDDu, home);
    const uint64_t other_parent = bluewake_coop_runtime_child_signature_id(
        parent_b, sea, 2, 0x1234u, 0xAABBCCDDu, home);
    const uint64_t root_signature = bluewake_coop_runtime_actor_id(
        sea, 2, 0x1234u, 0xAABBCCDDu, home);
    return first != 0u && first == repeat && first != other_parent &&
           first != root_signature &&
           bluewake_coop_runtime_child_signature_id(
               0u, sea, 2, 0x1234u, 0xAABBCCDDu, home) == 0u;
}

static bool test_runtime_bomb_identity_ignores_mutable_state_byte(void) {
    const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'M','_','N','e','w','D','2'};
    const uint32_t home[3] = {test_float_bits(321.0f),
                              test_float_bits(64.0f),
                              test_float_bits(-120.0f)};
    const uint64_t state_one = bluewake_coop_runtime_actor_id(
        stage, -1, BLUEWAKE_COOP_BOMB_PROFILE, UINT32_C(0x80000001), home);
    const uint64_t state_two = bluewake_coop_runtime_actor_id(
        stage, -1, BLUEWAKE_COOP_BOMB_PROFILE, UINT32_C(0x80000002), home);
    const uint64_t other_flags = bluewake_coop_runtime_actor_id(
        stage, -1, BLUEWAKE_COOP_BOMB_PROFILE, UINT32_C(0x80000102), home);
    const uint64_t other_actor = bluewake_coop_runtime_actor_id(
        stage, -1, BLUEWAKE_COOP_BOMB_PROFILE + 1u,
        UINT32_C(0x80000002), home);
    return state_one != 0u && state_one == state_two &&
        state_one != other_flags && state_one != other_actor;
}

static bool test_runtime_ship_identity_ignores_mutable_home_position(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home_a[3] = {test_float_bits(4.0f), 0u,
                                test_float_bits(-8.0f)};
    const uint32_t home_b[3] = {test_float_bits(900.0f),
                                test_float_bits(12.0f),
                                test_float_bits(-1400.0f)};
    const uint64_t first = bluewake_coop_runtime_actor_id(
        sea, -1, BLUEWAKE_COOP_SHIP_PROFILE, 0x10203040u, home_a);
    const uint64_t moved = bluewake_coop_runtime_actor_id(
        sea, -1, BLUEWAKE_COOP_SHIP_PROFILE, 0x10203040u, home_b);
    const uint64_t other_params = bluewake_coop_runtime_actor_id(
        sea, -1, BLUEWAKE_COOP_SHIP_PROFILE, 0x10203041u, home_b);
    const uint64_t other_stage = bluewake_coop_runtime_actor_id(
        (const uint8_t[BLUEWAKE_COOP_STAGE_NAME_SIZE]){'o','u','t'}, -1,
        BLUEWAKE_COOP_SHIP_PROFILE, 0x10203040u, home_b);
    const uint64_t owner_one =
        bluewake_coop_runtime_actor_instance_id(first, 0u);
    const uint64_t owner_two =
        bluewake_coop_runtime_actor_instance_id(first, 1u);
    return first != 0u && first == moved && first != other_params &&
        first != other_stage && owner_one != 0u && owner_two != 0u &&
        owner_one != owner_two;
}

static bool test_runtime_actor_identity_assigns_stable_ordinals(void) {
#define IDENTITY_TEST_FAIL() do { \
        fprintf(stderr, "actor identity check failed at line %d\n", __LINE__); \
        return false; \
    } while (0)
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(4.0f), 0u,
                              test_float_bits(-8.0f)};
    const uint64_t signature_id = bluewake_coop_runtime_actor_id(
        sea, 2, 0x1234u, 0xAABBCCDDu, home);
    BlueWakeCoopRuntimeIdentityTracker tracker = {0};
    uint64_t first_id = 0u, repeated_id = 0u, second_id = 0u;
    uint16_t first_ordinal = UINT16_MAX, second_ordinal = UINT16_MAX;
    if (signature_id == 0u ||
        bluewake_coop_runtime_identity_assign(
            &tracker, signature_id, 0x1000u, &first_id,
            &first_ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        first_ordinal != 0u ||
        bluewake_coop_runtime_identity_assign(
            &tracker, signature_id, 0x1000u, &repeated_id,
            NULL) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        repeated_id != first_id ||
        bluewake_coop_runtime_identity_assign(
            &tracker, signature_id, 0x2000u, &second_id,
            &second_ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        second_ordinal != 1u || second_id == first_id ||
        second_id != bluewake_coop_runtime_actor_instance_id(
                         signature_id, second_ordinal) ||
        tracker.count != 2u || tracker.entries_generation != 2u)
        IDENTITY_TEST_FAIL();
    uint16_t removed_index = UINT16_MAX;
    if (!bluewake_coop_runtime_identity_forget(
            &tracker, 0x2000u, &removed_index) || removed_index != 1u ||
        tracker.count != 1u ||
        tracker.entries_generation != 3u ||
        bluewake_coop_runtime_identity_forget(
            &tracker, 0xDEADu, NULL))
        IDENTITY_TEST_FAIL();
    uint64_t respawn_id = 0u;
    uint16_t respawn_ordinal = 0u;
    if (bluewake_coop_runtime_identity_assign(
            &tracker, signature_id, 0x3000u, &respawn_id,
            &respawn_ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        respawn_ordinal != 2u || respawn_id == first_id ||
        respawn_id == second_id)
        IDENTITY_TEST_FAIL();
    uint64_t bound_id = 0u;
    if (bluewake_coop_runtime_identity_bind(
            &tracker, signature_id, 0x4000u, 7u, &bound_id) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        bound_id != bluewake_coop_runtime_actor_instance_id(signature_id, 7u) ||
        bluewake_coop_runtime_identity_bind(
            &tracker, signature_id, 0x5000u, 7u, NULL) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID)
        IDENTITY_TEST_FAIL();
    BlueWakeCoopRuntimeIdentityTracker client_tracker = {0};
    uint64_t unresolved_id = 123u, resolved_id = 0u;
    if (bluewake_coop_runtime_identity_resolve(
            &client_tracker, signature_id, 0x6000u, 1u, false,
            &unresolved_id) != BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID ||
        unresolved_id != 0u || client_tracker.count != 0u)
        IDENTITY_TEST_FAIL();
    if (bluewake_coop_runtime_identity_resolve(
            &client_tracker, signature_id, 0x6000u, 9u, true,
            &resolved_id) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE)
        IDENTITY_TEST_FAIL();
    if (resolved_id != bluewake_coop_runtime_actor_instance_id(
                           signature_id, 9u) ||
        !client_tracker.entries[0].authoritative ||
        client_tracker.entries_generation != 1u)
        IDENTITY_TEST_FAIL();
    uint64_t authenticated_actor_id = 0u;
    uint64_t provisional_actor_id = 0u;
    if (!bluewake_coop_runtime_identity_authoritative_actor_id(
            &client_tracker, 0x6000u, &authenticated_actor_id) ||
        authenticated_actor_id != resolved_id ||
        bluewake_coop_runtime_identity_authoritative_actor_id(
            &tracker, 0x1000u, &provisional_actor_id) ||
        provisional_actor_id != 0u)
        IDENTITY_TEST_FAIL();
    BlueWakeCoopRuntimeIdentityTracker rejected_tracker = {0};
    uint64_t rejected_local_id = 0u;
    if (bluewake_coop_runtime_identity_bind(
            &rejected_tracker, signature_id, 0x6800u, 2u,
            &rejected_local_id) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        !bluewake_coop_runtime_identity_set_birth_token(
            &rejected_tracker, 0x6800u, 0xA61u) ||
        bluewake_coop_runtime_identity_reject_birth(
            &rejected_tracker, 0xA61u, signature_id + 1u) ||
        !bluewake_coop_runtime_identity_reject_birth(
            &rejected_tracker, 0xA61u, signature_id) ||
        rejected_tracker.entries[0].birth_token != 0u ||
        !rejected_tracker.entries[0].server_rejected_birth ||
        bluewake_coop_runtime_identity_assign(
            &rejected_tracker, signature_id, 0x6800u, NULL, NULL) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID ||
        bluewake_coop_runtime_identity_set_birth_token(
            &rejected_tracker, 0x6800u, 0xA61u) ||
        bluewake_coop_runtime_identity_apply_birth_grant(
            &rejected_tracker, 0xA61u, rejected_local_id, 2u))
        IDENTITY_TEST_FAIL();
    uint64_t missing_id = 123u;
    if (bluewake_coop_runtime_identity_resolve(
            &client_tracker, signature_id, 0x6002u, 1u, false,
            &missing_id) != BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID ||
        missing_id != 0u)
        IDENTITY_TEST_FAIL();
    if (bluewake_coop_runtime_identity_resolve(
            &client_tracker, signature_id, 0x6001u, 9u, true,
            NULL) != BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID)
        IDENTITY_TEST_FAIL();
    BlueWakeCoopRuntimeIdentityTracker granted_tracker = {0};
    uint64_t provisional_id = 0u;
    const uint64_t server_id = bluewake_coop_runtime_actor_instance_id(
        signature_id, 23u);
    if (bluewake_coop_runtime_identity_bind(
            &granted_tracker, signature_id, 0x7000u, 2u,
            &provisional_id) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        !bluewake_coop_runtime_identity_set_birth_token(
            &granted_tracker, 0x7000u, 0xA51u) ||
        !bluewake_coop_runtime_identity_apply_birth_grant(
            &granted_tracker, 0xA51u, server_id, 23u) ||
        granted_tracker.entries[0].actor_id != server_id ||
        granted_tracker.entries[0].spawn_ordinal != 23u ||
        granted_tracker.entries[0].birth_token != 0u ||
        granted_tracker.entries[0].applied_birth_token != 0xA51u ||
        granted_tracker.entries_generation != 2u ||
        !bluewake_coop_runtime_identity_apply_birth_grant(
            &granted_tracker, 0xA51u, server_id, 23u) ||
        !bluewake_coop_runtime_identity_forget(
            &granted_tracker, 0x7000u, NULL) ||
        !bluewake_coop_runtime_identity_apply_birth_grant(
            &granted_tracker, 0xA51u, server_id, 23u) ||
        bluewake_coop_runtime_identity_apply_birth_grant(
            &granted_tracker, 0xA52u, server_id, 23u) ||
        bluewake_coop_runtime_identity_apply_birth_grant(
            &granted_tracker, 0xA51u, provisional_id, 2u))
        return false;
    bluewake_coop_runtime_identity_scene_reset(&granted_tracker);
    if (!bluewake_coop_runtime_identity_apply_birth_grant(
            &granted_tracker, 0xA51u, server_id, 23u) ||
        bluewake_coop_runtime_identity_apply_birth_grant(
            &granted_tracker, 0xA52u, server_id, 23u))
        return false;
    bluewake_coop_runtime_identity_reset(&tracker);
    if (tracker.count != 0u || tracker.signature_count != 0u ||
        bluewake_coop_runtime_identity_observe(
            &tracker, signature_id, 0x3000u) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE)
        return false;
    if (bluewake_coop_runtime_identity_observe(
            NULL, signature_id, 0x1000u) != BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID ||
        bluewake_coop_runtime_identity_observe(
            &tracker, 0u, 0x1000u) !=
                BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID)
        return false;
    bluewake_coop_runtime_identity_reset(&tracker);
    const uint64_t crowded_signature = UINT64_C(0xFFFFFFFF);
    if (bluewake_coop_runtime_identity_observe(
            &tracker, crowded_signature, 0x4000u) !=
        BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE)
        return false;
    for (uint16_t i = 1u;
         i < BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY; ++i) {
        if (bluewake_coop_runtime_identity_observe(
                &tracker, crowded_signature,
                (uint32_t)i + 0x4000u) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE)
            return false;
    }
    if (bluewake_coop_runtime_identity_observe(
            &tracker, crowded_signature, 0x9000u) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY_REACHED ||
        !bluewake_coop_runtime_identity_forget(&tracker, 0x4001u, NULL))
        return false;
    const bool final_observe = bluewake_coop_runtime_identity_observe(
        &tracker, crowded_signature, 0x9000u) ==
        BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE;
#undef IDENTITY_TEST_FAIL
    return final_observe;
}

static bool test_runtime_signature_history_outlives_many_actor_deletions(void) {
    // Signature history is intentionally retained after a runtime actor dies
    // and across stage changes. Exercise more distinct births than the old
    // 512-entry lifetime limit while keeping only one actor binding live.
    static BlueWakeCoopRuntimeIdentityTracker tracker;
    memset(&tracker, 0, sizeof(tracker));
    const uint32_t signature_count =
        BLUEWAKE_COOP_RUNTIME_SIGNATURE_CAPACITY;
    for (uint32_t i = 0u; i < signature_count; ++i) {
        const uint64_t signature_id = (uint64_t)i + 1u;
        const uint32_t guest_actor = i + 1u;
        uint64_t actor_id = 0u;
        uint16_t ordinal = UINT16_MAX;
        if (bluewake_coop_runtime_identity_assign(
                &tracker, signature_id, guest_actor, &actor_id,
                &ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
            actor_id != bluewake_coop_runtime_actor_instance_id(
                            signature_id, 0u) || ordinal != 0u ||
            !bluewake_coop_runtime_identity_forget(
                &tracker, guest_actor, NULL))
            return false;
    }
    if (tracker.count != 0u || tracker.signature_count != signature_count)
        return false;

    // The original signature must retain its sequence so its ID is not
    // recycled after the actor's tombstone may still be in flight, including
    // across a stage reset that clears live pointers but retains history.
    bluewake_coop_runtime_identity_scene_reset(&tracker);
    uint64_t respawn_id = 0u;
    uint16_t respawn_ordinal = UINT16_MAX;
    return bluewake_coop_runtime_identity_assign(
               &tracker, 1u, 0x10001u, &respawn_id, &respawn_ordinal) ==
               BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE &&
        respawn_ordinal == 1u &&
        respawn_id == bluewake_coop_runtime_actor_instance_id(1u, 1u);
}

static bool test_duplicate_runtime_snapshots_bind_distinct_local_actors(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(4.0f), 0u,
                              test_float_bits(-8.0f)};
    const uint32_t current_position[3] = {0u, 0u, 0u};
    const uint64_t signature_id = bluewake_coop_runtime_actor_id(
        sea, 2, 0x1234u, 0xAABBCCDDu, home);
    BlueWakeCoopActorSnapshot snapshots[2] = {{0}};
    for (uint16_t ordinal = 0u; ordinal < 2u; ++ordinal) {
        BlueWakeCoopActorSnapshot* snapshot = &snapshots[ordinal];
        memcpy(snapshot->stage_name, sea, sizeof(sea));
        snapshot->profile_name = 0x1234u;
        snapshot->parameters = 0xAABBCCDDu;
        memcpy(snapshot->spawn_position_bits, home, sizeof(home));
        snapshot->spawn_room = 2;
        snapshot->room = 2;
        snapshot->active = 1u;
        snapshot->runtime_created = 1u;
        snapshot->parent_is_root = 1u;
        snapshot->runtime_spawn_ordinal = ordinal;
        snapshot->actor_id = bluewake_coop_runtime_actor_instance_id(
            signature_id, ordinal);
    }

    BlueWakeCoopRuntimeIdentityTracker tracker = {0};
    uint64_t actor_id = 0u;
    uint16_t ordinal = UINT16_MAX;
    if (bluewake_coop_runtime_identity_bind(
            &tracker, signature_id, 0x7000u, 0u, &actor_id) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        actor_id != snapshots[0].actor_id)
        return false;

    // The first matching server snapshot is already owned by another local
    // pointer. Matching must continue to ordinal 1 instead of omitting this
    // second same-signature actor.
    if (bluewake_coop_runtime_identity_match_actor(
            &tracker, snapshots, 2u, sea, 2, 0x1234u, 0xAABBCCDDu,
            home, current_position, 0x7001u, &actor_id, &ordinal) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        ordinal != 1u || actor_id != snapshots[1].actor_id)
        return false;

    return bluewake_coop_runtime_identity_match_actor(
               &tracker, snapshots, 2u, sea, 2, 0x1234u, 0xAABBCCDDu,
               home, current_position, 0x7000u, &actor_id, &ordinal) ==
               BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE &&
           ordinal == 0u && actor_id == snapshots[0].actor_id &&
           tracker.count == 2u;
}

static bool test_ten_identical_ks_births_keep_distinct_authoritative_ordinals(void) {
    const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'P','i','g','F','e','e','d'};
    const uint32_t home[3] = {test_float_bits(12.0f),
                              test_float_bits(8.0f),
                              test_float_bits(-4.0f)};
    const uint32_t current[3] = {test_float_bits(12.0f),
                                 test_float_bits(8.0f),
                                 test_float_bits(-4.0f)};
    const uint64_t signature = bluewake_coop_runtime_actor_id(
        stage, 6, BLUEWAKE_COOP_MORTH_PROFILE, 7u, home);
    BlueWakeCoopActorSnapshot snapshots[10] = {{0}};
    BlueWakeCoopRuntimeIdentityTracker tracker = {0};
    if (signature == 0u)
        return false;

    for (uint16_t expected = 0u; expected < 10u; ++expected) {
        BlueWakeCoopActorSnapshot* snapshot = &snapshots[expected];
        memcpy(snapshot->stage_name, stage, sizeof(stage));
        snapshot->profile_name = BLUEWAKE_COOP_MORTH_PROFILE;
        snapshot->parameters = 7u;
        snapshot->spawn_room = 6;
        snapshot->room = 6;
        memcpy(snapshot->spawn_position_bits, home, sizeof(home));
        memcpy(snapshot->position_bits, current, sizeof(current));
        snapshot->active = 1u;
        snapshot->runtime_created = 1u;
        snapshot->parent_is_root = 1u;
        snapshot->runtime_spawn_ordinal = expected;
        snapshot->actor_id = bluewake_coop_runtime_actor_instance_id(
            signature, expected);

        uint64_t assigned_id = 0u;
        uint16_t assigned_ordinal = UINT16_MAX;
        const uint32_t guest_actor = 0x7100u + expected;
        if (bluewake_coop_runtime_identity_assign(
                &tracker, signature, guest_actor, &assigned_id,
                &assigned_ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
            assigned_ordinal != expected || assigned_id != snapshot->actor_id)
            return false;
    }

    // Birth tickets assign ordinals on registration. Once bound, each local
    // pointer must resolve its exact record despite all ten actors sharing an
    // identical spawn and current position.
    for (uint16_t expected = 0u; expected < 10u; ++expected) {
        uint64_t matched_id = 0u;
        uint16_t matched_ordinal = UINT16_MAX;
        if (bluewake_coop_runtime_identity_match_actor(
                &tracker, snapshots, 10u, stage, 6,
                BLUEWAKE_COOP_MORTH_PROFILE, 7u, home, current,
                0x7100u + expected, &matched_id, &matched_ordinal) !=
                BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
            matched_ordinal != expected ||
            matched_id != snapshots[expected].actor_id)
            return false;
    }
    return tracker.count == 10u;
}

static bool test_bound_runtime_actor_ignores_nearer_stale_tombstone(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(4.0f), 0u,
                              test_float_bits(-8.0f)};
    const uint32_t current_position[3] = {0u, 0u, 0u};
    const uint64_t signature_id = bluewake_coop_runtime_actor_id(
        sea, 2, 0x1234u, 0xAABBCCDDu, home);
    BlueWakeCoopActorSnapshot snapshots[2] = {{0}};
    for (uint16_t ordinal = 0u; ordinal < 2u; ++ordinal) {
        BlueWakeCoopActorSnapshot* snapshot = &snapshots[ordinal];
        memcpy(snapshot->stage_name, sea, sizeof(sea));
        snapshot->profile_name = 0x1234u;
        snapshot->parameters = 0xAABBCCDDu;
        memcpy(snapshot->spawn_position_bits, home, sizeof(home));
        snapshot->spawn_room = 2;
        snapshot->room = 2;
        snapshot->active = ordinal == 0u ? 0u : 1u;
        snapshot->runtime_created = 1u;
        snapshot->parent_is_root = 1u;
        snapshot->runtime_spawn_ordinal = ordinal;
        snapshot->actor_id = bluewake_coop_runtime_actor_instance_id(
            signature_id, ordinal);
        snapshot->position_bits[0] = test_float_bits(
            ordinal == 0u ? 0.0f : 100.0f);
    }

    BlueWakeCoopRuntimeIdentityTracker tracker = {0};
    uint64_t actor_id = 0u;
    uint16_t ordinal = UINT16_MAX;
    if (bluewake_coop_runtime_identity_bind(
            &tracker, signature_id, 0x7000u, 1u, &actor_id) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        actor_id != snapshots[1].actor_id)
        return false;

    return bluewake_coop_runtime_identity_match_actor(
               &tracker, snapshots, 2u, sea, 2, 0x1234u, 0xAABBCCDDu,
               home, current_position, 0x7000u, &actor_id, &ordinal) ==
               BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE &&
           ordinal == 1u && actor_id == snapshots[1].actor_id;
}

static bool test_runtime_child_matching_is_scoped_to_parent(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(4.0f), 0u,
                              test_float_bits(-8.0f)};
    const uint32_t current[3] = {test_float_bits(9.0f), 0u, 0u};
    const uint64_t parent_a = UINT64_C(0x1111222233334444);
    const uint64_t parent_b = UINT64_C(0x5555666677778888);
    BlueWakeCoopActorSnapshot snapshots[2] = {{0}};
    for (unsigned i = 0u; i < 2u; ++i) {
        BlueWakeCoopActorSnapshot* snapshot = &snapshots[i];
        const uint64_t parent = i == 0u ? parent_a : parent_b;
        const uint64_t signature = bluewake_coop_runtime_child_signature_id(
            parent, sea, 2, 0x1234u, 0xAABBCCDDu, home);
        memcpy(snapshot->stage_name, sea, sizeof(sea));
        snapshot->profile_name = 0x1234u;
        snapshot->parameters = 0xAABBCCDDu;
        memcpy(snapshot->spawn_position_bits, home, sizeof(home));
        snapshot->spawn_room = 2;
        snapshot->room = 2;
        snapshot->active = 1u;
        snapshot->runtime_created = 1u;
        snapshot->parent_is_root = 0u;
        snapshot->parent_actor_id = parent;
        snapshot->runtime_spawn_ordinal = 0u;
        snapshot->actor_id = bluewake_coop_runtime_actor_instance_id(
            signature, 0u);
    }
    BlueWakeCoopRuntimeIdentityTracker tracker = {0};
    uint64_t actor_id = 0u;
    uint16_t ordinal = UINT16_MAX;
    return bluewake_coop_runtime_identity_match_child(
               &tracker, snapshots, 2u, parent_a, sea, 2, 0x1234u,
               0xAABBCCDDu, home, current, 0x7200u, &actor_id,
               &ordinal) == BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE &&
           ordinal == 0u && actor_id == snapshots[0].actor_id &&
           bluewake_coop_runtime_identity_match_child(
               &tracker, snapshots, 2u, 0u, sea, 2, 0x1234u,
               0xAABBCCDDu, home, current, 0x7201u, &actor_id,
               &ordinal) == BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID;
}

static bool test_reconnected_child_ignores_tombstone_and_other_parent(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(4.0f), 0u,
                              test_float_bits(-8.0f)};
    const uint32_t current[3] = {test_float_bits(9.0f), 0u, 0u};
    const uint64_t parent_a = UINT64_C(0x1111222233334444);
    const uint64_t parent_b = UINT64_C(0x5555666677778888);
    BlueWakeCoopActorSnapshot snapshots[3] = {{0}};
    for (unsigned i = 0u; i < 3u; ++i) {
        BlueWakeCoopActorSnapshot* snapshot = &snapshots[i];
        const uint64_t parent = i == 2u ? parent_b : parent_a;
        const uint64_t signature = bluewake_coop_runtime_child_signature_id(
            parent, sea, 2, 0x1234u, 0xAABBCCDDu, home);
        memcpy(snapshot->stage_name, sea, sizeof(sea));
        snapshot->profile_name = 0x1234u;
        snapshot->parameters = 0xAABBCCDDu;
        memcpy(snapshot->spawn_position_bits, home, sizeof(home));
        memcpy(snapshot->position_bits, current, sizeof(current));
        snapshot->spawn_room = 2;
        snapshot->room = 2;
        snapshot->active = i == 0u ? 0u : 1u;
        snapshot->runtime_created = 1u;
        snapshot->parent_actor_id = parent;
        snapshot->parent_is_root = 0u;
        snapshot->runtime_spawn_ordinal = 0u;
        snapshot->actor_id = bluewake_coop_runtime_actor_instance_id(
            signature, 0u);
    }

    BlueWakeCoopRuntimeIdentityTracker tracker = {0};
    uint64_t actor_id = 0u;
    uint16_t ordinal = UINT16_MAX;
    if (bluewake_coop_runtime_identity_match_live_child(
            &tracker, snapshots, 3u, parent_a, sea, 2, 0x1234u,
            0xAABBCCDDu, home, current, 0x7202u, &actor_id,
            &ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        actor_id != snapshots[1].actor_id || ordinal != 0u ||
        tracker.count != 1u)
        return false;

    // A parent-unmapped child must not be mistaken for a root actor during
    // reconnect reconciliation, and malformed parent metadata must not seed
    // an ordinal in the root namespace.
    snapshots[1].parent_actor_id = 0u;
    snapshots[1].parent_is_root = 0u;
    BlueWakeCoopRuntimeIdentityTracker root_tracker = {0};
    if (bluewake_coop_runtime_identity_match_live_actor(
            &root_tracker, &snapshots[1], 1u, sea, 2, 0x1234u,
            0xAABBCCDDu, home, current, 0x7203u, &actor_id,
            &ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID ||
        root_tracker.count != 0u ||
        !bluewake_coop_runtime_identity_seed_from_snapshots(
            &root_tracker, &snapshots[1], 1u))
        return false;
    return root_tracker.signature_count == 0u;
}

static bool test_provisional_stone_identity_reconciles_to_simulator_ordinal(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {
        test_float_bits(100.0f), test_float_bits(20.0f),
        test_float_bits(-40.0f)};
    const uint32_t live_position[3] = {
        test_float_bits(102.0f), test_float_bits(21.0f),
        test_float_bits(-41.0f)};
    const uint64_t signature = bluewake_coop_runtime_actor_id(
        sea, 13, BLUEWAKE_COOP_DRC_STONE_PROFILE, 0x707FFFC0u, home);
    BlueWakeCoopActorSnapshot canonical = {0};
    canonical.actor_id = bluewake_coop_runtime_actor_instance_id(signature, 1u);
    canonical.profile_name = BLUEWAKE_COOP_DRC_STONE_PROFILE;
    canonical.parameters = 0x707FFFC0u;
    memcpy(canonical.stage_name, sea, sizeof(sea));
    canonical.room = 13;
    canonical.spawn_room = 13;
    canonical.active = 1u;
    canonical.runtime_created = 1u;
    canonical.parent_is_root = 1u;
    canonical.runtime_spawn_ordinal = 1u;
    memcpy(canonical.position_bits, live_position, sizeof(live_position));
    memcpy(canonical.spawn_position_bits, home, sizeof(home));

    BlueWakeCoopRuntimeIdentityTracker tracker = {0};
    uint64_t provisional_id = 0u;
    uint16_t provisional_ordinal = UINT16_MAX;
    if (bluewake_coop_runtime_identity_assign(
            &tracker, signature, 0x7100u, &provisional_id,
            &provisional_ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        provisional_ordinal != 0u || provisional_id == canonical.actor_id ||
        tracker.entries[0].authoritative)
        return false;

    uint64_t resolved_id = 0u;
    uint16_t resolved_ordinal = UINT16_MAX;
    if (bluewake_coop_runtime_identity_reconcile_provisional(
            &tracker, &canonical, 1u, signature, live_position, 0x7100u,
            &resolved_id, &resolved_ordinal) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        resolved_id != canonical.actor_id || resolved_ordinal != 1u ||
        !tracker.entries[0].authoritative)
        return false;
    uint64_t authoritative_id = 0u;
    if (!bluewake_coop_runtime_identity_authoritative_actor_id(
            &tracker, 0x7100u, &authoritative_id) ||
        authoritative_id != canonical.actor_id)
        return false;

    // When two same-signature rocks are equally close, keep the provisional
    // identity untrusted and report unresolved instead of selecting one.
    BlueWakeCoopActorSnapshot ambiguous[2] = {canonical, canonical};
    ambiguous[0].runtime_spawn_ordinal = 0u;
    ambiguous[0].actor_id = bluewake_coop_runtime_actor_instance_id(
        signature, 0u);
    BlueWakeCoopRuntimeIdentityTracker ambiguous_tracker = {0};
    if (bluewake_coop_runtime_identity_assign(
            &ambiguous_tracker, signature, 0x7200u, &provisional_id,
            &provisional_ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE)
        return false;
    return bluewake_coop_runtime_identity_reconcile_provisional(
               &ambiguous_tracker, ambiguous, 2u, signature, live_position,
               0x7200u, &resolved_id, &resolved_ordinal) ==
               BLUEWAKE_COOP_RUNTIME_IDENTITY_AMBIGUOUS &&
        !ambiguous_tracker.entries[0].authoritative &&
        !bluewake_coop_runtime_identity_authoritative_actor_id(
            &ambiguous_tracker, 0x7200u, &authoritative_id);
}

static bool test_duplicate_runtime_actor_matching_uses_nearest_position(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(100.0f), 0u, 0u};
    const uint64_t signature_id = bluewake_coop_runtime_actor_id(
        sea, 2, 0x1234u, 0xAABBCCDDu, home);
    BlueWakeCoopActorSnapshot snapshots[2] = {{0}};

    // Reverse snapshot order relative to ordinal. Pairing should follow live
    // positions rather than assuming each process observed spawns identically.
    for (uint16_t i = 0u; i < 2u; ++i) {
        BlueWakeCoopActorSnapshot* snapshot = &snapshots[i];
        memcpy(snapshot->stage_name, sea, sizeof(sea));
        snapshot->profile_name = 0x1234u;
        snapshot->parameters = 0xAABBCCDDu;
        memcpy(snapshot->spawn_position_bits, home, sizeof(home));
        snapshot->spawn_room = 2;
        snapshot->room = 2;
        snapshot->active = 1u;
        snapshot->runtime_created = 1u;
        snapshot->parent_is_root = 1u;
        snapshot->runtime_spawn_ordinal = (uint16_t)(1u - i);
        snapshot->actor_id = bluewake_coop_runtime_actor_instance_id(
            signature_id, snapshot->runtime_spawn_ordinal);
        snapshot->position_bits[0] =
            test_float_bits(i == 0u ? 500.0f : 20.0f);
    }

    BlueWakeCoopRuntimeIdentityTracker tracker = {0};
    uint64_t actor_id = 0u;
    uint16_t ordinal = UINT16_MAX;
    const uint32_t local_near_zero[3] = {
        test_float_bits(22.0f), 0u, 0u};
    if (bluewake_coop_runtime_identity_match_actor(
            &tracker, snapshots, 2u, sea, 2, 0x1234u, 0xAABBCCDDu,
            home, local_near_zero, 0x7100u, &actor_id, &ordinal) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        ordinal != 0u || actor_id != snapshots[1].actor_id)
        return false;

    const uint32_t local_near_one[3] = {
        test_float_bits(498.0f), 0u, 0u};
    if (bluewake_coop_runtime_identity_match_actor(
            &tracker, snapshots, 2u, sea, 2, 0x1234u, 0xAABBCCDDu,
            home, local_near_one, 0x7101u, &actor_id, &ordinal) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        ordinal != 1u || actor_id != snapshots[0].actor_id)
        return false;

    BlueWakeCoopRuntimeIdentityTracker ambiguous_tracker = {0};
    const uint32_t equidistant[3] = {test_float_bits(260.0f), 0u, 0u};
    if (bluewake_coop_runtime_identity_match_actor(
            &ambiguous_tracker, snapshots, 2u, sea, 2, 0x1234u,
            0xAABBCCDDu, home, equidistant, 0x7102u,
            &actor_id, &ordinal) !=
            BLUEWAKE_COOP_RUNTIME_IDENTITY_AMBIGUOUS ||
        ambiguous_tracker.count != 0u)
        return false;

    BlueWakeCoopRuntimeIdentityTracker distant_tracker = {0};
    const uint32_t distant_position[3] = {
        test_float_bits(5000.0f), 0u, 0u};
    return bluewake_coop_runtime_identity_match_actor(
               &distant_tracker, snapshots, 2u, sea, 2, 0x1234u,
               0xAABBCCDDu, home, distant_position, 0x7103u,
               &actor_id, &ordinal) ==
               BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID &&
           distant_tracker.count == 0u;
}

static bool test_runtime_tombstone_can_bind_unmatched_actor_safely(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(100.0f), 0u, 0u};
    const uint32_t final_position[3] = {test_float_bits(25.0f), 0u, 0u};
    const uint64_t signature = bluewake_coop_runtime_actor_id(
        sea, 2, 0x1234u, 0xAABBCCDDu, home);
    BlueWakeCoopActorSnapshot tombstones[2] = {{0}};
    for (uint16_t ordinal = 0u; ordinal < 2u; ++ordinal) {
        BlueWakeCoopActorSnapshot* tombstone = &tombstones[ordinal];
        memcpy(tombstone->stage_name, sea, sizeof(sea));
        tombstone->profile_name = 0x1234u;
        tombstone->parameters = 0xAABBCCDDu;
        memcpy(tombstone->spawn_position_bits, home, sizeof(home));
        memcpy(tombstone->position_bits, final_position,
               sizeof(final_position));
        tombstone->spawn_room = 2;
        tombstone->room = 2;
        tombstone->active = 0u;
        tombstone->runtime_created = 1u;
        tombstone->parent_is_root = 1u;
        tombstone->runtime_spawn_ordinal = ordinal;
        tombstone->actor_id = bluewake_coop_runtime_actor_instance_id(
            signature, ordinal);
    }

    BlueWakeCoopRuntimeIdentityTracker unique_tracker = {0};
    uint64_t actor_id = 0u;
    uint16_t ordinal = UINT16_MAX;
    if (bluewake_coop_runtime_identity_match_actor(
            &unique_tracker, tombstones, 1u, sea, 2, 0x1234u,
            0xAABBCCDDu, home, final_position, 0x7300u,
            &actor_id, &ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE ||
        ordinal != 0u || actor_id != tombstones[0].actor_id ||
        unique_tracker.count != 1u ||
        !unique_tracker.entries[0].authoritative)
        return false;

    BlueWakeCoopRuntimeIdentityTracker ambiguous_tracker = {0};
    if (bluewake_coop_runtime_identity_match_actor(
            &ambiguous_tracker, tombstones, 2u, sea, 2, 0x1234u,
            0xAABBCCDDu, home, final_position, 0x7301u,
            &actor_id, &ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_AMBIGUOUS ||
        ambiguous_tracker.count != 0u)
        return false;

    BlueWakeCoopRuntimeIdentityTracker distant_tracker = {0};
    const uint32_t distant_position[3] = {
        test_float_bits(5000.0f), 0u, 0u};
    if (bluewake_coop_runtime_identity_match_actor(
            &distant_tracker, tombstones, 1u, sea, 2, 0x1234u,
            0xAABBCCDDu, home, distant_position, 0x7303u,
            &actor_id, &ordinal) != BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID ||
        distant_tracker.count != 0u)
        return false;

    // An inactive zero-ID simulator reset marker is not a deletion identity.
    tombstones[0].actor_id = 0u;
    return bluewake_coop_runtime_identity_match_actor(
               &ambiguous_tracker, tombstones, 1u, sea, 2, 0x1234u,
               0xAABBCCDDu, home, final_position, 0x7302u,
               &actor_id, &ordinal) ==
               BLUEWAKE_COOP_RUNTIME_IDENTITY_INVALID &&
           ambiguous_tracker.count == 0u;
}

static bool test_cached_child_deletion_identity_is_unique_and_safe(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(100.0f), 0u, 0u};
    const uint32_t near_position[3] = {test_float_bits(20.0f), 0u, 0u};
    const uint32_t far_position[3] = {test_float_bits(60.0f), 0u, 0u};
    const uint32_t deleted_position[3] = {test_float_bits(25.0f), 0u, 0u};
    const uint64_t parent_id = UINT64_C(0x12345678);
    const uint64_t signature = bluewake_coop_runtime_child_signature_id(
        parent_id, sea, 2, 0x1234u, 0xAABBCCDDu, home);
    BlueWakeCoopActorSnapshot cached[2] = {{0}};
    for (uint16_t ordinal = 0u; ordinal < 2u; ++ordinal) {
        BlueWakeCoopActorSnapshot* snapshot = &cached[ordinal];
        memcpy(snapshot->stage_name, sea, sizeof(sea));
        snapshot->profile_name = 0x1234u;
        snapshot->parameters = 0xAABBCCDDu;
        memcpy(snapshot->spawn_position_bits, home, sizeof(home));
        memcpy(snapshot->position_bits,
               ordinal == 0u ? near_position : far_position,
               sizeof(snapshot->position_bits));
        snapshot->spawn_room = 2;
        snapshot->room = 2;
        snapshot->active = 1u;
        snapshot->revision = 1u;
        snapshot->runtime_created = 1u;
        snapshot->parent_actor_id = parent_id;
        snapshot->runtime_spawn_ordinal = ordinal;
        snapshot->actor_id = bluewake_coop_runtime_actor_instance_id(
            signature, ordinal);
    }

    uint64_t actor_id = 0u;
    uint64_t resolved_parent_id = 0u;
    uint16_t ordinal = UINT16_MAX;
    if (!bluewake_coop_actor_cached_child_deletion_identity(
            cached, 2u, sea, 2, 2, 0x1234u, 0xAABBCCDDu, home,
            deleted_position, 1u, 0u, &actor_id, &resolved_parent_id,
            &ordinal) ||
        actor_id != cached[0].actor_id || resolved_parent_id != parent_id ||
        ordinal != 0u)
        return false;

    const uint32_t distant_position[3] = {test_float_bits(5000.0f), 0u, 0u};
    if (bluewake_coop_actor_cached_child_deletion_identity(
            cached, 2u, sea, 2, 2, 0x1234u, 0xAABBCCDDu, home,
            distant_position, 1u, 0u, &actor_id, &resolved_parent_id,
            &ordinal) || actor_id != 0u || resolved_parent_id != 0u)
        return false;

    memcpy(cached[1].position_bits, near_position,
           sizeof(cached[1].position_bits));
    return !bluewake_coop_actor_cached_child_deletion_identity(
               cached, 2u, sea, 2, 2, 0x1234u, 0xAABBCCDDu, home,
               deleted_position, 1u, 0u, &actor_id, &resolved_parent_id,
               &ordinal) &&
           actor_id == 0u && resolved_parent_id == 0u && ordinal == 0u;
}

static bool test_placed_child_deletion_identity_ignores_cleared_position(void) {
    const uint8_t sea[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {'s','e','a'};
    const uint32_t home[3] = {test_float_bits(100.0f), 0u, 0u};
    const uint32_t invalid_position[3] = {0x7FC00000u, 0u, 0u};
    const uint64_t parent_id = UINT64_C(0x12345678);
    BlueWakeCoopActorSnapshot cached = {0};
    memcpy(cached.stage_name, sea, sizeof(sea));
    cached.profile_name = 0x1234u;
    cached.parameters = 0xAABBCCDDu;
    memcpy(cached.spawn_position_bits, home, sizeof(home));
    cached.spawn_room = 2;
    cached.room = 2;
    cached.active = 1u;
    cached.revision = 1u;
    cached.runtime_created = 0u;
    cached.parent_actor_id = parent_id;
    cached.actor_id = bluewake_coop_actor_stable_id(
        sea, 2, cached.profile_name, cached.parameters, home, 7u);

    uint64_t actor_id = 0u;
    uint64_t resolved_parent_id = 0u;
    uint16_t ordinal = UINT16_MAX;
    if (!bluewake_coop_actor_cached_child_deletion_identity(
            &cached, 1u, sea, 2, 2, cached.profile_name,
            cached.parameters, home, invalid_position, 0u, cached.actor_id,
            &actor_id, &resolved_parent_id, &ordinal) ||
        actor_id != cached.actor_id || resolved_parent_id != parent_id ||
        ordinal != 0u)
        return false;

    BlueWakeCoopActorSnapshot duplicate = cached;
    const BlueWakeCoopActorSnapshot duplicate_cache[] = {cached, duplicate};
    return !bluewake_coop_actor_cached_child_deletion_identity(
               duplicate_cache, 2u, sea, 2, 2, cached.profile_name,
               cached.parameters, home, invalid_position, 0u,
               cached.actor_id, &actor_id, &resolved_parent_id, &ordinal) &&
           actor_id == 0u && resolved_parent_id == 0u && ordinal == 0u;
}

static bool test_actor_revisions_reject_stale_death_and_allow_respawn(void) {
    BlueWakeCoopActorRevisionTracker tracker = {0};
    const uint64_t enemy_id = UINT64_C(0x123456789ABCDEF0);
    const uint32_t guest_actor = 0x80301000u;
    BlueWakeCoopActorSnapshot snapshot = {0};
    snapshot.actor_id = enemy_id;
    snapshot.max_health = 3;
    snapshot.health = 3;
    snapshot.active = 1u;
    snapshot.revision = 20u;

    // Live enemy with health, followed by its authoritative death tombstone.
    if (!test_actor_revision_update(
            &tracker, snapshot.actor_id, guest_actor, snapshot.revision,
            snapshot.active))
        return false;
    int8_t applied_health = snapshot.health;
    snapshot.revision = 21u;
    snapshot.health = 0;
    snapshot.active = 0u;
    if (!test_actor_revision_update(
            &tracker, snapshot.actor_id, guest_actor, snapshot.revision,
            snapshot.active))
        return false;
    applied_health = snapshot.health;
    // Delayed active/health and even older tombstone snapshots cannot
    // supersede the death. Repeating the same tombstone is harmless.
    if (applied_health != 0 ||
        test_actor_revision_update(
            &tracker, snapshot.actor_id, guest_actor, 20u, 1u) ||
        test_actor_revision_update(
            &tracker, snapshot.actor_id, guest_actor, 19u, 0u) ||
        !test_actor_revision_update(
            &tracker, snapshot.actor_id, guest_actor, 21u, 0u) ||
        test_actor_revision_update(
            &tracker, snapshot.actor_id, guest_actor, 21u, 1u))
        return false;

    // A newer active snapshot is a legitimate respawn, while the prior
    // tombstone remains stale even if delivered after the guest address moves.
    snapshot.revision = 22u;
    snapshot.health = 3;
    snapshot.active = 1u;
    if (!test_actor_revision_update(
            &tracker, snapshot.actor_id, guest_actor + 0x100u,
            snapshot.revision, snapshot.active))
        return false;
    applied_health = snapshot.health;
    if (applied_health != 3 ||
        test_actor_revision_update(
            &tracker, snapshot.actor_id, guest_actor + 0x100u, 21u, 0u) ||
        !test_actor_revision_update(
            &tracker, snapshot.actor_id, guest_actor + 0x100u, 22u, 1u))
        return false;

    // A different network identity may reuse the old guest address without
    // inheriting its revision. The retired identity still rejects old data.
    if (!test_actor_revision_update(
            &tracker, enemy_id + 1u, guest_actor, 1u, 1u) ||
        test_actor_revision_update(
            &tracker, enemy_id, guest_actor, 21u, 0u))
        return false;

    // A new co-op session starts a fresh authoritative revision epoch.
    bluewake_coop_actor_revision_reset(&tracker);
    return tracker.count == 0u &&
        test_actor_revision_update(
            &tracker, enemy_id, guest_actor, 1u, 1u);
}

static bool test_actor_revision_zero_is_reserved(void) {
    BlueWakeCoopActorRevisionTracker tracker = {0};
    const uint64_t actor_id = UINT64_C(0x123456789ABCDEF0);
    const uint32_t guest_actor = 0x80301000u;

    // Revision zero is reserved on the wire. It must not seed an identity,
    // otherwise a default-initialized snapshot can establish lifecycle state.
    if (test_actor_revision_update(
            &tracker, actor_id, guest_actor, 0u, 1u) ||
        tracker.count != 0u)
        return false;

    // The same identity remains admissible with its first valid revision.
    return test_actor_revision_update(
               &tracker, actor_id, guest_actor, 1u, 1u) &&
           tracker.count == 1u && tracker.entries[0].revision == 1u;
}

static bool test_actor_revision_history_survives_many_retired_actors(void) {
    static BlueWakeCoopActorRevisionTracker tracker;
    bluewake_coop_actor_revision_reset(&tracker);
    for (uint32_t i = 0u; i < 1024u; ++i) {
        const uint64_t actor_id = UINT64_C(0xA000000000000000) + i;
        const uint32_t guest_actor = UINT32_C(0x80300000) + i * 0x100u;
        if (!test_actor_revision_update(
                &tracker, actor_id, guest_actor, 1u, 1u) ||
            !test_actor_revision_update(
                &tracker, actor_id, guest_actor, 2u, 0u))
            return false;
    }

    // A delayed pre-death snapshot must still be rejected after the tracker
    // has accumulated more than the old 512-entry lifetime limit.
    return tracker.count == 1024u &&
        !test_actor_revision_update(
            &tracker, UINT64_C(0xA000000000000000),
            UINT32_C(0x80300000), 1u, 1u) &&
        test_actor_revision_update(
            &tracker, UINT64_C(0xA000000000000000) + 1023u,
            UINT32_C(0x80300000) + 1023u * 0x100u, 2u, 0u);
}

static bool test_actor_revision_index_handles_collisions_at_capacity(void) {
    static BlueWakeCoopActorRevisionTracker tracker;
    bluewake_coop_actor_revision_reset(&tracker);
    for (uint32_t i = 0u;
         i < BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY; ++i) {
        const uint64_t actor_id = UINT64_C(0xD000000000000000) + i;
        const uint32_t guest_actor = UINT32_C(0x80300000) + i * 4u;
        if (!test_actor_revision_update(
                &tracker, actor_id, guest_actor, 1u, 1u))
            return false;
    }
    if (tracker.count != BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY)
        return false;

    // At 50% index load, these updates exercise collision chains while the
    // stored entries retain their existing tombstone/revision semantics.
    for (uint32_t i = BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY; i > 0u; --i) {
        const uint32_t index = i - 1u;
        const uint64_t actor_id = UINT64_C(0xD000000000000000) + index;
        const uint32_t guest_actor = UINT32_C(0x80300000) + index * 4u;
        if (!test_actor_revision_update(
                &tracker, actor_id, guest_actor, 2u, 0u))
            return false;
    }
    if (test_actor_revision_update(
            &tracker, UINT64_C(0xE000000000000000),
            UINT32_C(0x80400000), 1u, 1u) ||
        tracker.count != BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY ||
        test_actor_revision_update(
            &tracker, UINT64_C(0xD000000000000000),
            UINT32_C(0x80300000), 1u, 1u) ||
        !test_actor_revision_update(
            &tracker,
            UINT64_C(0xD000000000000000) +
                BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY - 1u,
            UINT32_C(0x80300000) +
                (BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY - 1u) * 4u,
            2u, 0u))
        return false;

    bluewake_coop_actor_revision_reset(&tracker);
    return tracker.count == 0u &&
        test_actor_revision_update(
            &tracker, UINT64_C(0xE000000000000000),
            UINT32_C(0x80400000), 1u, 1u);
}

static bool test_same_tick_enemy_death_uses_newer_tombstone_revision(void) {
    BlueWakeCoopActorRevisionTracker tracker = {0};
    const uint64_t enemy_id = UINT64_C(0xB0B0C0C0D0D0E0E0);
    const uint32_t guest_actor = 0x80302000u;
    const uint32_t active_revision = 77u;
    const uint32_t death_revision =
        bluewake_coop_actor_next_revision(active_revision);

    // The simulator may capture an enemy at zero health, then observe its
    // destructor later in that same retrace. The tombstone must win, while a
    // delayed copy of that active snapshot remains stale afterward.
    if (death_revision == active_revision ||
        !test_actor_revision_update(
            &tracker, enemy_id, guest_actor, active_revision, 1u) ||
        !test_actor_revision_update(
            &tracker, enemy_id, guest_actor, death_revision, 0u) ||
        test_actor_revision_update(
            &tracker, enemy_id, guest_actor, active_revision, 1u))
        return false;

    return bluewake_coop_actor_next_revision(UINT32_MAX) == 1u &&
        bluewake_coop_actor_next_revision(0u) == 1u;
}

static bool test_same_revision_respawn_requires_new_guest_actor(void) {
    BlueWakeCoopActorRevisionTracker tracker = {0};
    const uint64_t enemy_id = UINT64_C(0xB0B0C0C0D0D0E0E1);
    const uint32_t deleted_guest_actor = 0x80302000u;
    const uint32_t respawned_guest_actor = 0x80303000u;
    const uint32_t tombstone_revision = 900u;

    // A tombstone can consume the revision assigned to the following retrace.
    // A newly allocated incarnation at that revision must be admitted, while
    // the deleted local actor and an equal-revision live/dead conflict remain
    // unable to undo whichever state was accepted last.
    if (!test_actor_revision_update(
            &tracker, enemy_id, deleted_guest_actor, tombstone_revision, 0u) ||
        test_actor_revision_update(
            &tracker, enemy_id, deleted_guest_actor, tombstone_revision, 1u) ||
        !test_actor_revision_update(
            &tracker, enemy_id, respawned_guest_actor, tombstone_revision,
            1u) ||
        tracker.entries[0].guest_actor != respawned_guest_actor ||
        tracker.entries[0].active != 1u ||
        test_actor_revision_update(
            &tracker, enemy_id, respawned_guest_actor, tombstone_revision,
            0u))
        return false;

    // The next ordinary revision still advances normally, and delayed
    // pre-respawn state remains stale.
    return test_actor_revision_update(
               &tracker, enemy_id, respawned_guest_actor,
               tombstone_revision + 1u, 1u) &&
        !test_actor_revision_update(
            &tracker, enemy_id, deleted_guest_actor,
            tombstone_revision - 1u, 1u);
}

static bool test_actor_revision_ownership_epoch_supersedes_prior_owner(void) {
    BlueWakeCoopActorRevisionTracker tracker = {0};
    const uint64_t actor_id = UINT64_C(0xC0FFEE1234567890);
    const uint32_t owner_a_guest = 0x80304000u;
    const uint32_t owner_b_guest = 0x80305000u;

    if (!bluewake_coop_actor_revision_update(
            &tracker, actor_id, owner_a_guest, 40u, 900u, 1u) ||
        // A newer owner's low revision establishes a fresh revision baseline.
        !bluewake_coop_actor_revision_update(
            &tracker, actor_id, owner_b_guest, 41u, 1u, 1u) ||
        tracker.entries[0].ownership_epoch != 41u ||
        tracker.entries[0].revision != 1u ||
        tracker.entries[0].guest_actor != owner_b_guest ||
        tracker.entries[0].active != 1u)
        return false;

    // Delayed prior-owner data and half-range-ambiguous epochs are rejected.
    if (bluewake_coop_actor_revision_update(
            &tracker, actor_id, owner_a_guest, 40u, 901u, 0u) ||
        bluewake_coop_actor_revision_update(
            &tracker, actor_id, owner_a_guest, 41u + UINT32_C(0x80000000),
            2u, 0u))
        return false;

    // Equal-revision/tombstone semantics remain enforced inside the new epoch.
    return bluewake_coop_actor_revision_update(
               &tracker, actor_id, owner_b_guest, 41u, 2u, 0u) &&
           !bluewake_coop_actor_revision_update(
               &tracker, actor_id, owner_b_guest, 41u, 2u, 1u) &&
           bluewake_coop_actor_revision_update(
               &tracker, actor_id, owner_b_guest, 41u, 2u, 0u) &&
           !bluewake_coop_actor_revision_update(
               &tracker, actor_id, owner_b_guest, 41u, 1u, 1u);
}

static bool test_inactive_player_scene_clears_stale_pose(void) {
    BlueWakeCoopPose pose = {.joint_count = 1u};
    pose.matrices[0][0] = 0x3F800000u;
    BlueWakeCoopTransform inactive = {.active = 0u};
    bluewake_coop_player_pose_clear_if_inactive(&pose, &inactive);
    if (pose.joint_count != 0u || pose.matrices[0][0] != 0u)
        return false;

    pose.joint_count = 1u;
    pose.matrices[0][0] = 0x3F800000u;
    BlueWakeCoopTransform active = {.active = 1u};
    bluewake_coop_player_pose_clear_if_inactive(&pose, &active);
    if (pose.joint_count != 1u || pose.matrices[0][0] != 0x3F800000u)
        return false;

    bluewake_coop_player_pose_clear_if_inactive(&pose, NULL);
    return pose.joint_count == 0u && pose.matrices[0][0] == 0u;
}

int main(void) {
#define RUN_TEST(test) do { \
        if (!(test())) { \
            fprintf(stderr, "FAILED: %s\n", #test); \
            return 1; \
        } \
    } while (0)
    RUN_TEST(test_network_runtime_replica_cleanup_is_not_world_deletion);
    RUN_TEST(test_non_owner_runtime_replica_cleanup_is_not_world_deletion);
    RUN_TEST(test_remote_item_replica_applies_released_drop_visibility);
    RUN_TEST(test_door_profiles_keep_local_switch_reaction_logic);
    RUN_TEST(test_swheavy_only_persistent_variant_runs_local_update);
    RUN_TEST(test_swpush_save_backed_variants_run_local_update);
    RUN_TEST(test_kui_latched_types_only_refresh_from_canonical_switch);
    RUN_TEST(test_shared_door_refresh_only_plans_guarded_retail_set_key);
    RUN_TEST(test_door_refresh_waits_for_loaded_destination_room);
    RUN_TEST(test_committed_door_override_is_actor_scoped);
    RUN_TEST(test_shared_collected_item_duplicate_filter);
    RUN_TEST(test_runtime_render_only_profile_policy);
    RUN_TEST(test_remote_carry_status_tracks_carrier_and_release);
    RUN_TEST(test_runtime_actor_render_interest_radius);
    RUN_TEST(test_remote_carried_actor_cull_is_draw_scoped_and_nested);
    RUN_TEST(test_remote_carried_actor_cull_scope_overflow_keeps_pairing);
    RUN_TEST(test_player_actor_publisher_respects_scene_owner);
    RUN_TEST(test_tbox_open_bit_uses_correct_stage_record);
    RUN_TEST(test_tbox_world_identity_is_stable_and_distinct);
    RUN_TEST(test_authoritative_delete_status_is_not_requeued);
    RUN_TEST(test_remote_actor_yaw_caches_are_isolated);
    RUN_TEST(test_remote_actor_yaw_cache_recovers_during_scene_reset);
    RUN_TEST(test_dynamic_actor_identity_is_stable_and_scoped);
    RUN_TEST(test_runtime_birth_ordinal_survives_stage_tracker_reset);
    RUN_TEST(test_runtime_birth_survivor_reconnect_uses_cached_identity);
    RUN_TEST(test_tombstone_ack_requires_actor_in_sent_snapshot);
    RUN_TEST(test_runtime_birth_new_drop_after_reconnect_uses_fresh_identity);
    RUN_TEST(test_runtime_child_identity_is_parent_scoped);
    RUN_TEST(test_runtime_bomb_identity_ignores_mutable_state_byte);
    RUN_TEST(test_runtime_ship_identity_ignores_mutable_home_position);
    RUN_TEST(test_runtime_actor_identity_assigns_stable_ordinals);
    RUN_TEST(test_runtime_signature_history_outlives_many_actor_deletions);
    RUN_TEST(test_duplicate_runtime_snapshots_bind_distinct_local_actors);
    RUN_TEST(test_ten_identical_ks_births_keep_distinct_authoritative_ordinals);
    RUN_TEST(test_bound_runtime_actor_ignores_nearer_stale_tombstone);
    RUN_TEST(test_runtime_child_matching_is_scoped_to_parent);
    RUN_TEST(test_reconnected_child_ignores_tombstone_and_other_parent);
    RUN_TEST(test_provisional_stone_identity_reconciles_to_simulator_ordinal);
    RUN_TEST(test_duplicate_runtime_actor_matching_uses_nearest_position);
    RUN_TEST(test_runtime_tombstone_can_bind_unmatched_actor_safely);
    RUN_TEST(test_cached_child_deletion_identity_is_unique_and_safe);
    RUN_TEST(test_placed_child_deletion_identity_ignores_cleared_position);
    RUN_TEST(test_actor_revision_zero_is_reserved);
    RUN_TEST(test_actor_revision_history_survives_many_retired_actors);
    RUN_TEST(test_actor_revision_index_handles_collisions_at_capacity);
    RUN_TEST(test_actor_revisions_reject_stale_death_and_allow_respawn);
    RUN_TEST(test_same_tick_enemy_death_uses_newer_tombstone_revision);
    RUN_TEST(test_same_revision_respawn_requires_new_guest_actor);
    RUN_TEST(test_actor_revision_ownership_epoch_supersedes_prior_owner);
    RUN_TEST(test_world_actor_targets_nearest_same_room_link);
    RUN_TEST(test_authoritative_snapshots_skip_only_remote_player_execute);
    RUN_TEST(test_headless_simulator_room_admission);
    RUN_TEST(test_simulator_routes_only_its_loaded_scene);
    RUN_TEST(test_simulator_keeps_its_assigned_player_slot);
    RUN_TEST(test_simulator_auto_follows_connected_player);
    RUN_TEST(test_stale_stage_actor_snapshot_pruning);
    RUN_TEST(test_simulator_scene_transition_retires_old_room_authority);
    RUN_TEST(test_frame_actor_filter_keeps_local_stage_and_tombstones);
    RUN_TEST(test_phase2_scope_tracks_only_registered_remote_on_own_thread);
    RUN_TEST(test_phase2_scope_survives_unrelated_callbacks_until_matching_return);
    RUN_TEST(test_remote_heap_parent_is_scoped_to_its_actor_thread);
    RUN_TEST(test_expanded_heap_changes_only_the_scoped_remote_link_request);
    RUN_TEST(test_pose_clone_uses_only_a_valid_matching_remote_owner);
    RUN_TEST(test_control_admission_requires_eight_stable_retraces);
    RUN_TEST(test_control_admission_resets_on_unready_retrace);
    RUN_TEST(test_phase5_requires_stable_guest_control);
    RUN_TEST(test_phase6_admits_and_other_phases_do_not);
    RUN_TEST(test_unobserved_transition_requires_idle_overlap);
    RUN_TEST(test_no_overlap_phase_zero_admits_stable_control);
    RUN_TEST(test_spawn_batch_survives_transient_unready_state);
    RUN_TEST(test_spawn_enqueue_waits_for_idle_event_without_cancelling_batch);
    RUN_TEST(test_spawn_registration_timeout_pauses_during_game_event);
    RUN_TEST(test_failed_runtime_actor_create_retries_with_a_cap);
    RUN_TEST(test_only_remote_actor_without_saved_heap_skips_restore);
    RUN_TEST(test_late_actor_registration_uses_its_process_id);
    RUN_TEST(test_late_registration_clears_only_its_failure_state);
    RUN_TEST(test_recovers_stale_actor_and_opens_its_gate);
    RUN_TEST(test_preserves_other_players_and_unrelated_gate);
    RUN_TEST(test_leaving_stage_retains_owned_actor_and_model);
    RUN_TEST(test_leaving_stage_preserves_another_players_gate);
    RUN_TEST(test_leaving_stage_keeps_pending_registration_then_recovers_destroyed_actor);
    RUN_TEST(test_ship_ownership_is_scoped_to_active_local_slot);
    RUN_TEST(test_ship_fanout_requires_connected_owner);
    RUN_TEST(test_ship_actor_ids_are_scoped_to_owner);
    RUN_TEST(test_global_red_lions_matches_loaded_scene_room);
    RUN_TEST(test_red_lions_only_matches_open_sea_scene);
    RUN_TEST(test_runtime_bomb_routes_by_live_room_not_spawn_room);
    RUN_TEST(test_held_actor_routes_by_live_room_not_spawn_room);
    RUN_TEST(test_open_sea_kamome_matches_any_sea_room);
    RUN_TEST(test_remote_sea_kamome_uses_viewer_process_room);
    RUN_TEST(test_inactive_player_scene_clears_stale_pose);
#undef RUN_TEST
    return 0;
}
