// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_SHIP_BINDING_H
#define BLUEWAKE_COOP_SHIP_BINDING_H

#include <stdbool.h>
#include <stdint.h>

#define BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY 16u
#define BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT 4u
#define BLUEWAKE_COOP_SHIP_NO_DRIVER UINT8_MAX

/* Boat rider claims are valid only while the followed Link is both in open
 * sea and in a confirmed retail ship-riding state. */
bool bluewake_coop_ship_claim_in_scope(bool player_at_sea,
                                       bool player_riding);

/* Decide whether Link's render callback should bind to the assigned boat.
 * A confirmed GET_OFF procedure wins over stale ride status during dismount. */
bool bluewake_coop_ship_draw_binding_riding(
    bool procedure_riding, bool ride_status, bool dismount_confirmed);

/* Choose a client's boat-owner report. 0 means confirmed dismount/out of
 * scope; 0xFF means no new claim information (for example during handoff). */
uint8_t bluewake_coop_ship_owner_report(
    bool player_at_sea, bool riding_or_boarding, bool dismount_confirmed,
    uint8_t local_override, uint8_t authoritative_owner);

typedef struct BlueWakeCoopShipBindingScope {
    uint32_t link_actor;
    uint8_t player_slot; /* Player number, 1 through 4. */
    uint32_t guest_stack_pointer;
    uint32_t saved_singleton_pointer;
    uint32_t bound_ship_pointer;
    uint8_t owner; /* Boat owner player number, 1 through 4. */
} BlueWakeCoopShipBindingScope;

typedef struct BlueWakeCoopShipBindingTracker {
    BlueWakeCoopShipBindingScope scopes[
        BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY];
    uint16_t count;
} BlueWakeCoopShipBindingTracker;

/* Validate the server-assigned, zero-based driver for a boat. A zero rider
 * number means the boat is unassigned; invalid/stale assignments fail closed. */
uint8_t bluewake_coop_ship_driver_slot(
    const uint8_t player_boat_owner[BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT],
    uint8_t connected_player_mask, uint8_t active_player_mask,
    uint8_t boat_owner_player, uint8_t assigned_driver_player);

/* Resolve the input source for a boat. A server-confirmed driver wins; the
 * boat owner's input is used provisionally only when that owner is locally
 * confirmed aboard and the server has not yet published any driver. */
uint8_t bluewake_coop_ship_control_slot(
    const uint8_t player_boat_owner[BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT],
    uint8_t connected_player_mask, uint8_t active_player_mask,
    uint8_t boat_owner_player, uint8_t assigned_driver_player,
    bool owner_provisional_rider);

/* Select the Link pointer used only while a simulator executes an owned
 * boat. Prefer the driver's local replica; when it is absent, the valid
 * boat-owner Link may stand in for the scoped retail ride check. */
uint32_t bluewake_coop_ship_scope_actor(
    bool assigned_driver, uint32_t driver_actor, bool driver_actor_valid,
    uint32_t owner_actor, bool owner_actor_valid);

/* Push a Link execution's temporary ship-pointer binding. A zero saved
 * singleton is allowed so callers can restore the exact prior game state.
 * The same Link/guest-stack frame cannot be pushed twice; nested native hooks
 * must use their own frame pointer so each return restores the right value. */
bool bluewake_coop_ship_binding_begin(
    BlueWakeCoopShipBindingTracker* tracker, uint32_t link_actor,
    uint8_t player_slot, uint32_t guest_stack_pointer,
    uint32_t saved_singleton_pointer, uint32_t bound_ship_pointer,
    uint8_t owner);

/* Pop only the current top scope when both Link and guest stack match. */
bool bluewake_coop_ship_binding_end(
    BlueWakeCoopShipBindingTracker* tracker, uint32_t link_actor,
    uint32_t guest_stack_pointer, uint32_t* saved_pointer_out);

/* Find an exact actor/stack frame, discard it and all nested scopes, and
 * return that frame's saved pointer (the state preceding its binding). */
bool bluewake_coop_ship_binding_force_unwind(
    BlueWakeCoopShipBindingTracker* tracker, uint32_t link_actor,
    uint32_t guest_stack_pointer, uint32_t* saved_pointer_out);

/* Promote a successful nested boarding attempt into its enclosing Link
 * execution scope. The collision scope is popped; the outer scope's bound
 * ship and owner are replaced so later retail procedures use the new boat.
 * Promotion is accepted only when the target and owner match the nested
 * scope's recorded binding. */
bool bluewake_coop_ship_binding_promote_to_parent(
    BlueWakeCoopShipBindingTracker* tracker, uint32_t link_actor,
    uint32_t nested_stack_pointer, uint32_t target_ship_pointer,
    uint8_t owner);

#endif
