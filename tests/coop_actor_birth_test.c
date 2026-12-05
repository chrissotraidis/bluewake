// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_birth.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static BlueWakeCoopActorBirthTicket make_ticket(
    uint32_t process_id, uint64_t signature_id, uint16_t profile_name,
    uint64_t parent_actor_id) {
    return (BlueWakeCoopActorBirthTicket){
        .process_id = process_id,
        .parent_process_id = UINT32_MAX,
        .created_retrace = 0u,
        .signature_id = signature_id,
        .profile_name = profile_name,
        .parent_actor_id = parent_actor_id,
    };
}

static void test_record_and_consume_once(void) {
    BlueWakeCoopActorBirthTickets tickets = {0};
    const BlueWakeCoopActorBirthTicket expected =
        make_ticket(0x1234u, UINT64_C(0xABCDEF0123456789), 0x00BEu,
                    UINT64_C(0x1122334455667788));
    assert(bluewake_coop_actor_birth_record(&tickets, &expected));
    assert(tickets.count == 1u);

    BlueWakeCoopActorBirthTicket peeked = {0};
    assert(bluewake_coop_actor_birth_peek(
        &tickets, expected.process_id, &peeked));
    assert(peeked.process_id == expected.process_id);
    assert(peeked.signature_id == expected.signature_id);
    assert(tickets.count == 1u);

    BlueWakeCoopActorBirthTicket actual = {0};
    assert(bluewake_coop_actor_birth_consume(
        &tickets, expected.process_id, &actual));
    assert(actual.process_id == expected.process_id);
    assert(actual.parent_process_id == expected.parent_process_id);
    assert(actual.created_retrace == expected.created_retrace);
    assert(actual.signature_id == expected.signature_id);
    assert(actual.profile_name == expected.profile_name);
    assert(actual.parent_actor_id == expected.parent_actor_id);
    assert(actual.owner_player == expected.owner_player);
    assert(tickets.count == 0u);

    // A consumed ticket cannot be consumed a second time; failure leaves the
    // caller's output untouched.
    actual = expected;
    assert(!bluewake_coop_actor_birth_consume(
        &tickets, expected.process_id, &actual));
    assert(actual.process_id == expected.process_id);
    assert(actual.signature_id == expected.signature_id);
}

static void test_root_ticket_and_duplicate_process_rejection(void) {
    BlueWakeCoopActorBirthTickets tickets = {0};
    const BlueWakeCoopActorBirthTicket root =
        make_ticket(7u, UINT64_C(0x101), 0x00BEu, 0u);
    const BlueWakeCoopActorBirthTicket duplicate =
        make_ticket(7u, UINT64_C(0x202), 0x00C3u,
                    UINT64_C(0x303));
    assert(bluewake_coop_actor_birth_record(&tickets, &root));
    assert(!bluewake_coop_actor_birth_record(&tickets, &duplicate));
    assert(tickets.count == 1u);

    BlueWakeCoopActorBirthTicket actual = {0};
    assert(bluewake_coop_actor_birth_consume(&tickets, 7u, &actual));
    assert(actual.signature_id == root.signature_id);
    assert(actual.profile_name == root.profile_name);
    assert(actual.parent_actor_id == 0u);
}

static void test_ship_birth_owner_survives_ticket_lifecycle(void) {
    BlueWakeCoopActorBirthTickets tickets = {0};
    BlueWakeCoopActorBirthTicket local =
        make_ticket(21u, UINT64_C(0xB001), 0x01B5u, 0u);
    BlueWakeCoopActorBirthTicket remote =
        make_ticket(22u, UINT64_C(0xB002), 0x01B5u, 0u);
    local.owner_player = 1u;
    remote.owner_player = 2u;
    assert(bluewake_coop_actor_birth_record(&tickets, &local));
    assert(bluewake_coop_actor_birth_record(&tickets, &remote));

    BlueWakeCoopActorBirthTicket ticket = {0};
    assert(bluewake_coop_actor_birth_peek(&tickets, 21u, &ticket));
    assert(ticket.owner_player == 1u);
    assert(bluewake_coop_actor_birth_consume(&tickets, 22u, &ticket));
    assert(ticket.owner_player == 2u);
    assert(bluewake_coop_actor_birth_consume(&tickets, 21u, &ticket));
    assert(ticket.owner_player == 1u);
}

static void test_invalid_tickets_are_not_recorded(void) {
    BlueWakeCoopActorBirthTickets tickets = {0};
    const BlueWakeCoopActorBirthTicket valid =
        make_ticket(1u, UINT64_C(0x100), 0x00BEu, 0u);
    BlueWakeCoopActorBirthTicket invalid = valid;

    invalid.process_id = 0u;
    assert(!bluewake_coop_actor_birth_record(&tickets, &invalid));
    invalid = valid;
    invalid.process_id = UINT32_MAX;
    assert(!bluewake_coop_actor_birth_record(&tickets, &invalid));
    invalid = valid;
    invalid.signature_id = 0u;
    // Offset-based child creation computes its final home position inside
    // the factory, so exact process ID + profile + parent is still useful
    // when the entry hook cannot safely precompute the signature.
    assert(bluewake_coop_actor_birth_record(&tickets, &invalid));
    BlueWakeCoopActorBirthTicket consumed = {0};
    assert(bluewake_coop_actor_birth_consume(
        &tickets, invalid.process_id, &consumed));
    assert(consumed.signature_id == 0u);
    invalid = valid;
    invalid.profile_name = 0u;
    assert(!bluewake_coop_actor_birth_record(&tickets, &invalid));
    assert(!bluewake_coop_actor_birth_record(&tickets, NULL));
    assert(!bluewake_coop_actor_birth_record(NULL, &valid));
    assert(tickets.count == 0u);

    assert(!bluewake_coop_actor_birth_consume(&tickets, 0u, &invalid));
    assert(!bluewake_coop_actor_birth_consume(
        &tickets, UINT32_MAX, &invalid));
    assert(!bluewake_coop_actor_birth_consume(&tickets, 1u, NULL));
    assert(!bluewake_coop_actor_birth_consume(NULL, 1u, &invalid));
    assert(!bluewake_coop_actor_birth_peek(&tickets, 1u, NULL));
    assert(!bluewake_coop_actor_birth_peek(NULL, 1u, &invalid));
}

static void test_registration_match_and_late_parent_resolution(void) {
    const BlueWakeCoopActorBirthTicket deferred_child = {
        .process_id = 0x200u,
        .parent_process_id = 0x100u,
        .created_retrace = 40u,
        .signature_id = 0u,
        .profile_name = 0x00BEu,
        .parent_actor_id = 0u,
    };
    assert(bluewake_coop_actor_birth_matches(
        &deferred_child, 0x200u, 0x100u, 0x00BEu,
        UINT64_C(0xABC), UINT64_C(0x12345678), 0u));
    assert(!bluewake_coop_actor_birth_matches(
        &deferred_child, 0x201u, 0x100u, 0x00BEu,
        UINT64_C(0xABC), UINT64_C(0x12345678), 0u));
    assert(!bluewake_coop_actor_birth_matches(
        &deferred_child, 0x200u, 0x101u, 0x00BEu,
        UINT64_C(0xABC), UINT64_C(0x12345678), 0u));
    assert(!bluewake_coop_actor_birth_matches(
        &deferred_child, 0x200u, 0x100u, 0x00C3u,
        UINT64_C(0xABC), UINT64_C(0x12345678), 0u));

    const BlueWakeCoopActorBirthTicket known_child = {
        .process_id = 0x202u,
        .parent_process_id = 0x101u,
        .created_retrace = 41u,
        .signature_id = UINT64_C(0x222),
        .profile_name = 0x00BEu,
        .parent_actor_id = UINT64_C(0x333),
    };
    assert(bluewake_coop_actor_birth_matches(
        &known_child, 0x202u, 0x101u, 0x00BEu,
        UINT64_C(0x222), UINT64_C(0x333), 0u));
    assert(!bluewake_coop_actor_birth_matches(
        &known_child, 0x202u, 0x101u, 0x00BEu,
        UINT64_C(0x222), UINT64_C(0x334), 0u));
    assert(!bluewake_coop_actor_birth_matches(
        &known_child, 0x202u, 0x101u, 0x00BEu,
        UINT64_C(0x223), UINT64_C(0x333), 0u));
    assert(!bluewake_coop_actor_birth_matches(
        NULL, 0x202u, 0x101u, 0x00BEu,
        UINT64_C(0x222), UINT64_C(0x333), 0u));
}

static void test_fast_create_ticket_allows_mutable_signature_only_for_same_actor(void) {
    const BlueWakeCoopActorBirthTicket bomb = {
        .process_id = 0x127u,
        .fast_create_actor_pointer = 0x80AA2D7Cu,
        .parent_process_id = UINT32_MAX,
        .signature_id = UINT64_C(0xA2F0411F7374D0A1),
        .profile_name = 0x0128u,
    };
    assert(bluewake_coop_actor_birth_matches(
        &bomb, 0x127u, UINT32_MAX, 0x0128u,
        UINT64_C(0x33DAA8B1ACC9AAE8), 0u, 0x80AA2D7Cu));
    assert(!bluewake_coop_actor_birth_matches(
        &bomb, 0x127u, UINT32_MAX, 0x0128u,
        UINT64_C(0x33DAA8B1ACC9AAE8), 0u, 0x80AA2D80u));
    assert(!bluewake_coop_actor_birth_matches(
        &bomb, 0x128u, UINT32_MAX, 0x0128u,
        UINT64_C(0x33DAA8B1ACC9AAE8), 0u, 0x80AA2D7Cu));
    assert(!bluewake_coop_actor_birth_matches(
        &bomb, 0x127u, UINT32_MAX, 0x0129u,
        UINT64_C(0x33DAA8B1ACC9AAE8), 0u, 0x80AA2D7Cu));
    assert(!bluewake_coop_actor_birth_matches(
        &bomb, 0x127u, 0x100u, 0x0128u,
        UINT64_C(0x33DAA8B1ACC9AAE8), 0u, 0x80AA2D7Cu));
}

static void test_ticket_recovers_parent_after_process_mapping_retires(void) {
    const uint64_t expected_parent = UINT64_C(0xABCDEF0123456789);
    const BlueWakeCoopActorBirthTicket child = {
        .process_id = 0x200u,
        .parent_process_id = 0x100u,
        .created_retrace = 40u,
        // Offset-based child factories can compute the final signature later.
        .signature_id = 0u,
        .profile_name = 0x00BEu,
        .parent_actor_id = expected_parent,
    };
    uint64_t parent_actor_id = UINT64_C(0xDEADBEEF);
    assert(bluewake_coop_actor_birth_resolve_parent(
        &child, 0x200u, 0x100u, 0x00BEu, &parent_actor_id));
    assert(parent_actor_id == expected_parent);

    // A ticket cannot transfer its lineage to another process, parent, or
    // profile. Failed resolution always clears the output value.
    assert(!bluewake_coop_actor_birth_resolve_parent(
        &child, 0x201u, 0x100u, 0x00BEu, &parent_actor_id));
    assert(parent_actor_id == 0u);
    assert(!bluewake_coop_actor_birth_resolve_parent(
        &child, 0x200u, 0x101u, 0x00BEu, &parent_actor_id));
    assert(!bluewake_coop_actor_birth_resolve_parent(
        &child, 0x200u, 0x100u, 0x00C3u, &parent_actor_id));
    assert(!bluewake_coop_actor_birth_resolve_parent(
        &child, 0x200u, UINT32_MAX, 0x00BEu, &parent_actor_id));
    assert(!bluewake_coop_actor_birth_resolve_parent(
        NULL, 0x200u, 0x100u, 0x00BEu, &parent_actor_id));
    assert(!bluewake_coop_actor_birth_resolve_parent(
        &child, 0x200u, 0x100u, 0x00BEu, NULL));

    BlueWakeCoopActorBirthTicket unresolved = child;
    unresolved.parent_actor_id = 0u;
    assert(!bluewake_coop_actor_birth_resolve_parent(
        &unresolved, 0x200u, 0x100u, 0x00BEu, &parent_actor_id));
    const BlueWakeCoopActorBirthTicket root = {
        .process_id = 0x202u,
        .parent_process_id = UINT32_MAX,
        .profile_name = 0x00BEu,
        .parent_actor_id = 0u,
    };
    assert(!bluewake_coop_actor_birth_resolve_parent(
        &root, 0x202u, UINT32_MAX, 0x00BEu, &parent_actor_id));
}

static void test_distinct_processes_and_clear(void) {
    BlueWakeCoopActorBirthTickets tickets = {0};
    const BlueWakeCoopActorBirthTicket first =
        make_ticket(11u, UINT64_C(0xAA), 0x00BEu, 0u);
    const BlueWakeCoopActorBirthTicket second =
        make_ticket(12u, UINT64_C(0xBB), 0x00C3u,
                    UINT64_C(0x987654321));
    BlueWakeCoopActorBirthTicket timed_first = first;
    timed_first.created_retrace = 100u;
    BlueWakeCoopActorBirthTicket timed_second = second;
    timed_second.parent_process_id = 0x5678u;
    timed_second.created_retrace = 110u;
    assert(bluewake_coop_actor_birth_record(&tickets, &timed_first));
    assert(bluewake_coop_actor_birth_record(&tickets, &timed_second));

    bluewake_coop_actor_birth_expire(&tickets, 110u, 10u);
    assert(tickets.count == 2u);
    bluewake_coop_actor_birth_expire(&tickets, 111u, 10u);
    assert(tickets.count == 1u);
    assert(tickets.entries[0].process_id == timed_second.process_id);
    assert(tickets.entries[0].parent_process_id == 0x5678u);

    bluewake_coop_actor_birth_clear(&tickets);
    assert(tickets.count == 0u);
    for (uint16_t i = 0u; i <
         BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY; ++i) {
        assert(tickets.entries[i].process_id == 0u);
        assert(tickets.entries[i].parent_process_id == 0u);
        assert(tickets.entries[i].created_retrace == 0u);
        assert(tickets.entries[i].signature_id == 0u);
        assert(tickets.entries[i].profile_name == 0u);
        assert(tickets.entries[i].parent_actor_id == 0u);
        assert(tickets.entries[i].owner_player == 0u);
    }
    assert(bluewake_coop_actor_birth_record(&tickets, &first));
}

static void test_capacity_is_bounded(void) {
    BlueWakeCoopActorBirthTickets tickets = {0};
    for (uint32_t i = 0u;
         i < BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY; ++i) {
        const BlueWakeCoopActorBirthTicket ticket = make_ticket(
            i + 1u, (uint64_t)i + 1u, (uint16_t)(i + 1u), 0u);
        assert(bluewake_coop_actor_birth_record(&tickets, &ticket));
    }
    assert(tickets.count == BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY);

    const BlueWakeCoopActorBirthTicket overflow = make_ticket(
        (uint32_t)BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY + 1u,
        UINT64_C(0xFFFFFFFF), 0xFFFFu, 0u);
    assert(!bluewake_coop_actor_birth_record(&tickets, &overflow));
    assert(tickets.count == BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY);

    BlueWakeCoopActorBirthTicket consumed = {0};
    assert(bluewake_coop_actor_birth_consume(&tickets, 1u, &consumed));
    assert(consumed.process_id == 1u);
    assert(bluewake_coop_actor_birth_record(&tickets, &overflow));
    assert(tickets.count == BLUEWAKE_COOP_ACTOR_BIRTH_TICKET_CAPACITY);
}

int main(void) {
    test_record_and_consume_once();
    test_root_ticket_and_duplicate_process_rejection();
    test_ship_birth_owner_survives_ticket_lifecycle();
    test_invalid_tickets_are_not_recorded();
    test_registration_match_and_late_parent_resolution();
    test_fast_create_ticket_allows_mutable_signature_only_for_same_actor();
    test_ticket_recovers_parent_after_process_mapping_retires();
    test_distinct_processes_and_clear();
    test_capacity_is_bounded();
    puts("co-op actor birth tickets: PASS");
    return 0;
}
