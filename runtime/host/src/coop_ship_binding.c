// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_ship_binding.h"

#include <stddef.h>
#include <string.h>

static bool valid_player_number(uint8_t player) {
    return player >= 1u && player <= BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT;
}

bool bluewake_coop_ship_claim_in_scope(bool player_at_sea,
                                       bool player_riding) {
    return player_at_sea && player_riding;
}

bool bluewake_coop_ship_draw_binding_riding(
    bool procedure_riding, bool ride_status, bool dismount_confirmed) {
    return !dismount_confirmed && (procedure_riding || ride_status);
}

uint8_t bluewake_coop_ship_owner_report(
    bool player_at_sea, bool riding_or_boarding, bool dismount_confirmed,
    uint8_t local_override, uint8_t authoritative_owner) {
    if (!player_at_sea || dismount_confirmed)
        return 0u;
    if (valid_player_number(local_override))
        return local_override;
    /* The authoritative assignment is sticky through retail procedure/status
     * gaps after boarding. Only a confirmed GET_OFF or leaving sea releases it. */
    if (valid_player_number(authoritative_owner))
        return authoritative_owner;
    if (riding_or_boarding)
        return 0xFFu;
    /* A transiently missing ride procedure is not a dismount. In sea, only
     * an explicit GET_OFF transition may release an existing assignment. */
    return 0xFFu;
}

uint8_t bluewake_coop_ship_driver_slot(
    const uint8_t player_boat_owner[BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT],
    uint8_t connected_player_mask, uint8_t active_player_mask,
    uint8_t boat_owner_player, uint8_t assigned_driver_player) {
    if (player_boat_owner == NULL || !valid_player_number(boat_owner_player) ||
        !valid_player_number(assigned_driver_player))
        return BLUEWAKE_COOP_SHIP_NO_DRIVER;

    const uint8_t driver_slot = (uint8_t)(assigned_driver_player - 1u);
    const uint8_t eligible_mask = connected_player_mask & active_player_mask;
    if ((eligible_mask & (uint8_t)(1u << driver_slot)) == 0u ||
        player_boat_owner[driver_slot] != boat_owner_player)
        return BLUEWAKE_COOP_SHIP_NO_DRIVER;

    // The relay assigns one exclusive driver per boat. Fail closed if a stale
    // or malformed frame claims the same boat for multiple active players;
    // otherwise each simulator could independently accept a different rider.
    for (uint8_t slot = 0u;
         slot < BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT; ++slot) {
        if (slot != driver_slot &&
            (eligible_mask & (uint8_t)(1u << slot)) != 0u &&
            player_boat_owner[slot] == boat_owner_player)
            return BLUEWAKE_COOP_SHIP_NO_DRIVER;
    }
    return driver_slot;
}

uint8_t bluewake_coop_ship_control_slot(
    const uint8_t player_boat_owner[BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT],
    uint8_t connected_player_mask, uint8_t active_player_mask,
    uint8_t boat_owner_player, uint8_t assigned_driver_player,
    bool owner_provisional_rider) {
    const uint8_t assigned_slot = bluewake_coop_ship_driver_slot(
        player_boat_owner, connected_player_mask, active_player_mask,
        boat_owner_player, assigned_driver_player);
    if (assigned_slot < BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT)
        return assigned_slot;

    // Only an explicit "unassigned" value permits the local owner's
    // just-confirmed boarding to bridge the next server poll. A stale or
    // malformed assignment must fail closed instead of granting owner input.
    if (assigned_driver_player != 0u || !owner_provisional_rider ||
        !valid_player_number(boat_owner_player))
        return BLUEWAKE_COOP_SHIP_NO_DRIVER;

    const uint8_t owner_slot = (uint8_t)(boat_owner_player - 1u);
    const uint8_t eligible_mask = connected_player_mask & active_player_mask;
    return (eligible_mask & (uint8_t)(1u << owner_slot)) != 0u
        ? owner_slot : BLUEWAKE_COOP_SHIP_NO_DRIVER;
}

uint32_t bluewake_coop_ship_scope_actor(
    bool assigned_driver, uint32_t driver_actor, bool driver_actor_valid,
    uint32_t owner_actor, bool owner_actor_valid) {
    if (!assigned_driver)
        return 0u;
    if (driver_actor_valid && driver_actor != 0u)
        return driver_actor;
    if (owner_actor_valid && owner_actor != 0u)
        return owner_actor;
    return 0u;
}

bool bluewake_coop_ship_binding_begin(
    BlueWakeCoopShipBindingTracker* tracker, uint32_t link_actor,
    uint8_t player_slot, uint32_t guest_stack_pointer,
    uint32_t saved_singleton_pointer, uint32_t bound_ship_pointer,
    uint8_t owner) {
    if (tracker == NULL || link_actor == 0u ||
        !valid_player_number(player_slot) || guest_stack_pointer == 0u ||
        bound_ship_pointer == 0u || !valid_player_number(owner) ||
        tracker->count > BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY ||
        tracker->count == BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY)
        return false;

    // A single guest call frame may only own one saved singleton value. The
    // native callers open the Link execute scope at its entry stack pointer
    // and the boarding-collision scope at the nested callback's stack pointer.
    // Re-entering begin for the exact same Link/frame would otherwise stack a
    // second save of the already rebound singleton; a single return could then
    // leave the outer tracker holding a binding whose frame has already ended.
    for (uint16_t i = 0u; i < tracker->count; ++i) {
        const BlueWakeCoopShipBindingScope* scope = &tracker->scopes[i];
        // A guest actor pointer is process-local, but it must still resolve to
        // one server-authoritative boat owner at a time. If a stale or reused
        // pointer is presented for another owner, fail closed instead of
        // temporarily steering/render-binding the wrong Red Lions instance.
        if (scope->bound_ship_pointer == bound_ship_pointer &&
            scope->owner != owner)
            return false;
        if (scope->link_actor == link_actor &&
            scope->guest_stack_pointer == guest_stack_pointer)
            return false;
    }

    tracker->scopes[tracker->count++] = (BlueWakeCoopShipBindingScope){
        .link_actor = link_actor,
        .player_slot = player_slot,
        .guest_stack_pointer = guest_stack_pointer,
        .saved_singleton_pointer = saved_singleton_pointer,
        .bound_ship_pointer = bound_ship_pointer,
        .owner = owner,
    };
    return true;
}

bool bluewake_coop_ship_binding_end(
    BlueWakeCoopShipBindingTracker* tracker, uint32_t link_actor,
    uint32_t guest_stack_pointer, uint32_t* saved_pointer_out) {
    if (tracker == NULL || tracker->count == 0u || link_actor == 0u ||
        guest_stack_pointer == 0u || saved_pointer_out == NULL ||
        tracker->count > BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY)
        return false;

    BlueWakeCoopShipBindingScope* top =
        &tracker->scopes[tracker->count - 1u];
    if (top->link_actor != link_actor ||
        top->guest_stack_pointer != guest_stack_pointer)
        return false;

    const uint32_t saved_pointer = top->saved_singleton_pointer;
    memset(top, 0, sizeof(*top));
    --tracker->count;
    *saved_pointer_out = saved_pointer;
    return true;
}

bool bluewake_coop_ship_binding_force_unwind(
    BlueWakeCoopShipBindingTracker* tracker, uint32_t link_actor,
    uint32_t guest_stack_pointer, uint32_t* saved_pointer_out) {
    if (tracker == NULL || tracker->count == 0u || link_actor == 0u ||
        guest_stack_pointer == 0u || saved_pointer_out == NULL ||
        tracker->count > BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY)
        return false;

    uint16_t match = tracker->count;
    for (uint16_t i = tracker->count; i > 0u; --i) {
        const BlueWakeCoopShipBindingScope* scope = &tracker->scopes[i - 1u];
        if (scope->link_actor == link_actor &&
            scope->guest_stack_pointer == guest_stack_pointer) {
            match = (uint16_t)(i - 1u);
            break;
        }
    }
    if (match == tracker->count)
        return false;

    const uint32_t saved_pointer =
        tracker->scopes[match].saved_singleton_pointer;
    for (uint16_t i = match; i < tracker->count; ++i)
        memset(&tracker->scopes[i], 0, sizeof(tracker->scopes[i]));
    tracker->count = match;
    *saved_pointer_out = saved_pointer;
    return true;
}

bool bluewake_coop_ship_binding_promote_to_parent(
    BlueWakeCoopShipBindingTracker* tracker, uint32_t link_actor,
    uint32_t nested_stack_pointer, uint32_t target_ship_pointer,
    uint8_t owner) {
    if (tracker == NULL || tracker->count < 2u || link_actor == 0u ||
        nested_stack_pointer == 0u || target_ship_pointer == 0u ||
        !valid_player_number(owner) ||
        tracker->count > BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY)
        return false;

    BlueWakeCoopShipBindingScope* nested =
        &tracker->scopes[tracker->count - 1u];
    if (nested->link_actor != link_actor ||
        nested->guest_stack_pointer != nested_stack_pointer ||
        nested->bound_ship_pointer != target_ship_pointer ||
        nested->owner != owner)
        return false;

    BlueWakeCoopShipBindingScope* parent = NULL;
    for (uint16_t i = (uint16_t)(tracker->count - 1u); i > 0u; --i) {
        BlueWakeCoopShipBindingScope* candidate = &tracker->scopes[i - 1u];
        if (candidate->link_actor == link_actor &&
            candidate->player_slot == nested->player_slot) {
            parent = candidate;
            break;
        }
    }
    if (parent == NULL)
        return false;

    parent->bound_ship_pointer = target_ship_pointer;
    parent->owner = owner;
    memset(nested, 0, sizeof(*nested));
    --tracker->count;
    return true;
}
