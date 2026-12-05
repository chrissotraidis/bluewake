// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_ship_binding.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static void test_nested_begin_end_restores_exact_saved_pointers(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    uint32_t restored = UINT32_MAX;
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 1u, 0x803FF000u, 0x81000000u,
        0x81002000u, 1u));
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81003000u, 2u, 0x803FE000u, 0x81002000u,
        0x81004000u, 1u));
    assert(tracker.count == 2u);
    assert(!bluewake_coop_ship_binding_end(
        &tracker, 0x81001000u, 0x803FF000u, &restored));
    assert(tracker.count == 2u && restored == UINT32_MAX);
    assert(bluewake_coop_ship_binding_end(
        &tracker, 0x81003000u, 0x803FE000u, &restored));
    assert(restored == 0x81002000u && tracker.count == 1u);
    assert(bluewake_coop_ship_binding_end(
        &tracker, 0x81001000u, 0x803FF000u, &restored));
    assert(restored == 0x81000000u && tracker.count == 0u);
}

static void test_null_singleton_restored_after_success_and_error_unwind(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    uint32_t restored = UINT32_MAX;
    const uint32_t link = 0x81001000u;
    const uint32_t frame = 0x803FF000u;
    const uint32_t remote_ship = 0x82002000u;

    // A Link/boat scope can begin before the local Red Lions initializes.
    // Success and exceptional cleanup must both restore the prior null value.
    assert(bluewake_coop_ship_binding_begin(
        &tracker, link, 1u, frame, 0u, remote_ship, 2u));
    assert(bluewake_coop_ship_binding_end(
        &tracker, link, frame, &restored));
    assert(restored == 0u && tracker.count == 0u);

    assert(bluewake_coop_ship_binding_begin(
        &tracker, link, 1u, frame, 0u, remote_ship, 2u));
    assert(bluewake_coop_ship_binding_force_unwind(
        &tracker, link, frame, &restored));
    assert(restored == 0u && tracker.count == 0u);
}

static void test_duplicate_link_frame_cannot_capture_rebound_singleton(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    uint32_t restored = UINT32_MAX;
    const uint32_t link = 0x81001000u;
    const uint32_t frame = 0x803FF000u;
    assert(bluewake_coop_ship_binding_begin(
        &tracker, link, 1u, frame, 0x81000000u, 0x81002000u, 1u));

    // The same call frame must not save its already rebound pointer as a
    // second scope. Otherwise one return leaves a stale frame entry that can
    // later restore a boat selected by an unrelated execution.
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, link, 1u, frame, 0x81002000u, 0x81003000u, 2u));
    assert(tracker.count == 1u);
    assert(tracker.scopes[0].saved_singleton_pointer == 0x81000000u);
    assert(tracker.scopes[0].bound_ship_pointer == 0x81002000u);
    assert(bluewake_coop_ship_binding_end(
        &tracker, link, frame, &restored));
    assert(restored == 0x81000000u && tracker.count == 0u);
}

static void test_same_live_ship_pointer_cannot_change_authoritative_owner(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    uint32_t restored = UINT32_MAX;
    const uint32_t ship = 0x81002000u;
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 1u, 0x803FF000u, 0x81000000u,
        ship, 1u));

    // A second Link may ride this same server-owned boat, but a colliding
    // local pointer cannot claim that it belongs to a different owner.
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81003000u, 2u, 0x803FE000u, ship,
        ship, 1u));
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, 0x81004000u, 3u, 0x803FD000u, ship,
        ship, 2u));
    assert(tracker.count == 2u);
    assert(tracker.scopes[0].owner == 1u &&
           tracker.scopes[1].owner == 1u);

    assert(bluewake_coop_ship_binding_end(
        &tracker, 0x81003000u, 0x803FE000u, &restored));
    assert(restored == ship);
    assert(bluewake_coop_ship_binding_end(
        &tracker, 0x81001000u, 0x803FF000u, &restored));
    assert(restored == 0x81000000u);
}

static void test_force_unwind_discards_only_matching_and_nested_scopes(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    uint32_t restored = UINT32_MAX;
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 1u, 0x803FF000u, 0x81000000u,
        0x81002000u, 1u));
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81003000u, 2u, 0x803FE000u, 0x81002000u,
        0x81004000u, 1u));
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81005000u, 3u, 0x803FD000u, 0x81004000u,
        0x81006000u, 3u));
    assert(bluewake_coop_ship_binding_force_unwind(
        &tracker, 0x81003000u, 0x803FE000u, &restored));
    assert(restored == 0x81002000u && tracker.count == 1u);
    assert(tracker.scopes[0].link_actor == 0x81001000u);
    assert(tracker.scopes[1].link_actor == 0u &&
           tracker.scopes[2].link_actor == 0u);
    assert(!bluewake_coop_ship_binding_force_unwind(
        &tracker, 0x81003000u, 0x803FE000u, &restored));
    assert(restored == 0x81002000u && tracker.count == 1u);
    assert(bluewake_coop_ship_binding_force_unwind(
        &tracker, 0x81001000u, 0x803FF000u, &restored));
    assert(restored == 0x81000000u && tracker.count == 0u);
}

static void test_force_unwind_matching_top_preserves_outer_scope(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    uint32_t restored = 0u;
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 1u, 0x803FF000u, 0x81000000u,
        0x81002000u, 1u));
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81003000u, 2u, 0x803FE000u, 0x81002000u,
        0x81004000u, 1u));
    assert(bluewake_coop_ship_binding_force_unwind(
        &tracker, 0x81003000u, 0x803FE000u, &restored));
    assert(restored == 0x81002000u && tracker.count == 1u);
}

static void test_return_abi_adjustment_unwinds_nested_same_link_scopes(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    uint32_t restored = UINT32_MAX;
    const uint32_t link = 0x81001000u;
    const uint32_t execute_entry_sp = 0x803FF000u;
    const uint32_t nested_board_sp = 0x803FEE00u;
    const uint32_t execute_return_sp = execute_entry_sp - 16u;
    const uint32_t matched_entry_sp = execute_return_sp + 16u;

    assert(bluewake_coop_ship_binding_begin(
        &tracker, link, 1u, execute_entry_sp, 0x81000000u,
        0x81002000u, 1u));
    assert(bluewake_coop_ship_binding_begin(
        &tracker, link, 1u, nested_board_sp, 0x81002000u,
        0x81003000u, 2u));

    // A normal pop cannot remove the execute scope while a nested boarding
    // candidate is still open, so the fallback must unwind via the matched
    // ABI-adjusted entry SP and restore the singleton from before Link ran.
    assert(!bluewake_coop_ship_binding_end(
        &tracker, link, matched_entry_sp, &restored));
    assert(bluewake_coop_ship_binding_force_unwind(
        &tracker, link, matched_entry_sp, &restored));
    assert(restored == 0x81000000u);
    assert(tracker.count == 0u);
}

static void test_successful_nested_boarding_promotes_target_to_link_scope(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 2u, 0x803FF000u, 0x81000000u,
        0x81002000u, 2u));
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 2u, 0x803FE000u, 0x81002000u,
        0x81004000u, 1u));
    assert(bluewake_coop_ship_binding_promote_to_parent(
        &tracker, 0x81001000u, 0x803FE000u, 0x81004000u, 1u));
    assert(tracker.count == 1u);
    assert(tracker.scopes[0].guest_stack_pointer == 0x803FF000u);
    assert(tracker.scopes[0].saved_singleton_pointer == 0x81000000u);
    assert(tracker.scopes[0].bound_ship_pointer == 0x81004000u);
    assert(tracker.scopes[0].owner == 1u);
}

static void test_promotion_fails_without_exact_nested_scope_and_parent(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 2u, 0x803FF000u, 0x81000000u,
        0x81002000u, 2u));
    assert(!bluewake_coop_ship_binding_promote_to_parent(
        &tracker, 0x81001000u, 0x803FF000u, 0x81004000u, 1u));
    assert(tracker.count == 1u);
    assert(tracker.scopes[0].bound_ship_pointer == 0x81002000u);
}

static void test_promotion_rejects_mismatched_boat_or_owner(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 2u, 0x803FF000u, 0x81000000u,
        0x81002000u, 2u));
    assert(bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 2u, 0x803FE000u, 0x81002000u,
        0x81004000u, 1u));

    // A boarding callback must not replace Link's persistent binding with a
    // boat or owner different from the candidate recorded for this scope.
    assert(!bluewake_coop_ship_binding_promote_to_parent(
        &tracker, 0x81001000u, 0x803FE000u, 0x81005000u, 1u));
    assert(!bluewake_coop_ship_binding_promote_to_parent(
        &tracker, 0x81001000u, 0x803FE000u, 0x81004000u, 2u));
    assert(tracker.count == 2u);
    assert(tracker.scopes[0].bound_ship_pointer == 0x81002000u);
    assert(tracker.scopes[0].owner == 2u);
    assert(tracker.scopes[1].bound_ship_pointer == 0x81004000u);
    assert(tracker.scopes[1].owner == 1u);

    assert(bluewake_coop_ship_binding_promote_to_parent(
        &tracker, 0x81001000u, 0x803FE000u, 0x81004000u, 1u));
    assert(tracker.count == 1u);
    assert(tracker.scopes[0].bound_ship_pointer == 0x81004000u);
    assert(tracker.scopes[0].owner == 1u);
}

static void test_validation_and_overflow_fail_closed(void) {
    BlueWakeCoopShipBindingTracker tracker = {0};
    uint32_t restored = 0xA5A5A5A5u;
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, 0u, 1u, 1u, 1u, 1u, 1u));
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, 1u, 0u, 1u, 1u, 1u, 1u));
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, 1u, 5u, 1u, 1u, 1u, 1u));
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, 1u, 1u, 0u, 1u, 1u, 1u));
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, 1u, 1u, 1u, 1u, 0u, 1u));
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, 1u, 1u, 1u, 1u, 1u, 0u));
    assert(tracker.count == 0u);
    assert(!bluewake_coop_ship_binding_end(
        &tracker, 1u, 1u, &restored));
    assert(!bluewake_coop_ship_binding_force_unwind(
        &tracker, 1u, 1u, &restored));

    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY; ++i) {
        assert(bluewake_coop_ship_binding_begin(
            &tracker, (uint32_t)i + 1u, 1u, (uint32_t)i + 1u,
            0u, 0x81002000u, 1u));
    }
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, 0x81001000u, 1u, 0x803FF000u, 0u,
        0x81002000u, 1u));
    assert(tracker.count == BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY);
    assert(!bluewake_coop_ship_binding_end(
        &tracker, 0x81001000u, 0x803FF000u, NULL));
    assert(!bluewake_coop_ship_binding_end(
        &tracker, 0x81001000u, 0x803FF000u, &restored));
    assert(restored == 0xA5A5A5A5u);
    tracker.count = BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY + 1u;
    assert(!bluewake_coop_ship_binding_begin(
        &tracker, 1u, 1u, 1u, 0u, 1u, 1u));
    assert(!bluewake_coop_ship_binding_end(
        &tracker, 1u, 1u, &restored));
    assert(!bluewake_coop_ship_binding_force_unwind(
        &tracker, 1u, 1u, &restored));
}

static void test_four_players_drive_distinct_boats_in_rotating_mapping(void) {
    // Each entry identifies the boat owner assigned to that player. This
    // rotation gives every connected player a different boat to drive.
    const uint8_t player_boat_owner[BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT] = {
        2u, 3u, 4u, 1u,
    };
    uint8_t assigned_driver_mask = 0u;

    for (uint8_t boat_owner = 1u;
         boat_owner <= BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT;
         ++boat_owner) {
        const uint8_t assigned_driver =
            boat_owner == 1u
                ? BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT
                : (uint8_t)(boat_owner - 1u);
        const uint8_t driver_slot = bluewake_coop_ship_driver_slot(
            player_boat_owner, 0x0Fu, 0x0Fu, boat_owner, assigned_driver);

        assert(driver_slot < BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT);
        assert(player_boat_owner[driver_slot] == boat_owner);
        assert((assigned_driver_mask & (uint8_t)(1u << driver_slot)) == 0u);
        assigned_driver_mask |= (uint8_t)(1u << driver_slot);
    }

    assert(assigned_driver_mask == 0x0Fu);
}

static void test_nonsea_always_releases_stale_boat_claim(void) {
    // Land and island/dungeon transforms must release co-op boat ownership
    // even if retail ride bits, a local boarding override, or an older
    // authoritative owner have not caught up with the scene transition.
    for (uint8_t riding_or_boarding = 0u;
         riding_or_boarding <= 1u; ++riding_or_boarding) {
        for (uint8_t dismount_confirmed = 0u;
             dismount_confirmed <= 1u; ++dismount_confirmed) {
            for (uint8_t local_override = 0u;
                 local_override <= BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT;
                 ++local_override) {
                for (uint8_t authoritative_owner = 0u;
                     authoritative_owner <=
                         BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT;
                     ++authoritative_owner) {
                    assert(bluewake_coop_ship_owner_report(
                        false, riding_or_boarding != 0u,
                        dismount_confirmed != 0u, local_override,
                        authoritative_owner) == 0u);
                }
            }
        }
    }

    // In open sea the previous assignment stays sticky through transient
    // retail-state gaps, but an explicit dismount still releases it.
    assert(bluewake_coop_ship_owner_report(true, false, false, 0u, 2u) == 2u);
    assert(bluewake_coop_ship_owner_report(true, false, true, 0u, 2u) == 0u);
}

int main(void) {
    assert(bluewake_coop_ship_claim_in_scope(true, true));
    assert(!bluewake_coop_ship_claim_in_scope(false, true));
    assert(!bluewake_coop_ship_claim_in_scope(true, false));
    assert(!bluewake_coop_ship_claim_in_scope(false, false));
    assert(bluewake_coop_ship_draw_binding_riding(true, false, false));
    assert(bluewake_coop_ship_draw_binding_riding(false, true, false));
    assert(!bluewake_coop_ship_draw_binding_riding(false, false, false));
    // Confirmed GET_OFF must override either stale riding signal.
    assert(!bluewake_coop_ship_draw_binding_riding(true, false, true));
    assert(!bluewake_coop_ship_draw_binding_riding(false, true, true));
    assert(!bluewake_coop_ship_draw_binding_riding(true, true, true));
    assert(bluewake_coop_ship_owner_report(
        true, true, false, 0u, 2u) == 2u);
    assert(bluewake_coop_ship_owner_report(
        true, true, false, 0u, 0u) == 0xFFu);
    assert(bluewake_coop_ship_owner_report(
        true, false, false, 0u, 0u) == 0xFFu);
    assert(bluewake_coop_ship_owner_report(
        true, true, false, 1u, 2u) == 1u);
    assert(bluewake_coop_ship_owner_report(
        true, false, false, 0u, 2u) == 2u);
    assert(bluewake_coop_ship_owner_report(
        true, true, true, 1u, 2u) == 0u);
    assert(bluewake_coop_ship_owner_report(
        false, true, false, 1u, 2u) == 0u);
    assert(bluewake_coop_ship_owner_report(
        true, true, false, 5u, 0u) == 0xFFu);
    uint8_t dynamic_assignment[BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT] = {
        0u, 0u, 0u, 0u,
    };
    assert(bluewake_coop_ship_driver_slot(
        dynamic_assignment, 0x0Fu, 0x0Fu, 1u, 0u) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);
    assert(bluewake_coop_ship_control_slot(
        dynamic_assignment, 0x0Fu, 0x0Fu, 1u, 0u, false) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);
    assert(bluewake_coop_ship_control_slot(
        dynamic_assignment, 0x0Fu, 0x0Fu, 1u, 0u, true) == 0u);
    dynamic_assignment[1] = 1u;
    assert(bluewake_coop_ship_driver_slot(
        dynamic_assignment, 0x0Fu, 0x0Fu, 1u, 2u) == 1u);
    assert(bluewake_coop_ship_control_slot(
        dynamic_assignment, 0x0Fu, 0x0Fu, 1u, 2u, true) == 1u);
    dynamic_assignment[1] = 0u;
    assert(bluewake_coop_ship_driver_slot(
        dynamic_assignment, 0x0Fu, 0x0Fu, 1u, 2u) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);
    assert(bluewake_coop_ship_control_slot(
        dynamic_assignment, 0x0Fu, 0x0Fu, 1u, 2u, true) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);
    assert(bluewake_coop_ship_control_slot(
        dynamic_assignment, 0x02u, 0x02u, 1u, 0u, true) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);

    const uint8_t boat_assignments[BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT] = {
        0u, 1u, 0u, 0u,
    };
    const uint8_t remote_rider_on_owner_two[
        BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT] = {2u, 0u, 0u, 0u};
    assert(bluewake_coop_ship_driver_slot(
        boat_assignments, 0x0Fu, 0x0Fu, 1u, 2u) == 1u);
    assert(bluewake_coop_ship_driver_slot(
        boat_assignments, 0x0Fu, 0x0Fu, 1u, 1u) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);
    const uint8_t player_four_assignment[
        BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT] = {0u, 0u, 0u, 1u};
    assert(bluewake_coop_ship_driver_slot(
        player_four_assignment, 0x08u, 0x08u, 1u, 4u) == 3u);
    assert(bluewake_coop_ship_driver_slot(
        boat_assignments, 0x0Fu, 0x0Fu, 2u, 1u) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);
    const uint8_t conflicting_boat_assignments[
        BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT] = {1u, 1u, 0u, 0u};
    assert(bluewake_coop_ship_driver_slot(
        conflicting_boat_assignments, 0x03u, 0x03u, 1u, 1u) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);
    assert(bluewake_coop_ship_driver_slot(
        conflicting_boat_assignments, 0x03u, 0x03u, 1u, 2u) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);
    // Once the displaced rider acknowledges leaving, the remaining active
    // assignment is unambiguous and the new rider regains exclusive control.
    assert(bluewake_coop_ship_driver_slot(
        conflicting_boat_assignments, 0x02u, 0x02u, 1u, 2u) == 1u);
    // Player 1 can drive Player 2's boat while Player 2's own Link is
    // inactive on this simulator shard.
    assert(bluewake_coop_ship_control_slot(
        remote_rider_on_owner_two, 0x03u, 0x01u, 2u, 1u, false) == 0u);
    assert(bluewake_coop_ship_scope_actor(
        true, 0x81001000u, true, 0x81002000u, true) == 0x81001000u);
    assert(bluewake_coop_ship_scope_actor(
        true, 0u, false, 0x81002000u, true) == 0x81002000u);
    assert(bluewake_coop_ship_scope_actor(
        true, 0x81001000u, false, 0u, false) == 0u);
    assert(bluewake_coop_ship_scope_actor(
        false, 0x81001000u, true, 0x81002000u, true) == 0u);
    assert(bluewake_coop_ship_driver_slot(
        boat_assignments, 0x0Fu, 0x0Fu, 1u, 5u) ==
        BLUEWAKE_COOP_SHIP_NO_DRIVER);
    assert(bluewake_coop_ship_driver_slot(
        NULL, 0x0Fu, 0x0Fu, 1u, 1u) == BLUEWAKE_COOP_SHIP_NO_DRIVER);

    test_nested_begin_end_restores_exact_saved_pointers();
    test_null_singleton_restored_after_success_and_error_unwind();
    test_duplicate_link_frame_cannot_capture_rebound_singleton();
    test_same_live_ship_pointer_cannot_change_authoritative_owner();
    test_force_unwind_discards_only_matching_and_nested_scopes();
    test_force_unwind_matching_top_preserves_outer_scope();
    test_return_abi_adjustment_unwinds_nested_same_link_scopes();
    test_successful_nested_boarding_promotes_target_to_link_scope();
    test_promotion_fails_without_exact_nested_scope_and_parent();
    test_promotion_rejects_mismatched_boat_or_owner();
    test_validation_and_overflow_fail_closed();
    test_four_players_drive_distinct_boats_in_rotating_mapping();
    test_nonsea_always_releases_stale_boat_claim();
    puts("Co-op ship binding scope tests passed");
    return 0;
}
