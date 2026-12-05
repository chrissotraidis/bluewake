#include "coop_door_spends.h"

#include <assert.h>
#include <stdio.h>

static const uint8_t stage_a[BLUEWAKE_COOP_STAGE_NAME_SIZE] = "M_NewD2";
static const uint8_t stage_b[BLUEWAKE_COOP_STAGE_NAME_SIZE] = "M_Dai";

static void test_two_spends_map_to_two_doors_and_submit_once_each(void) {
    BlueWakeCoopDoorSpends queue;
    bluewake_coop_door_spends_reset(&queue);
    assert(bluewake_coop_door_spends_note(
        &queue, 0x101u, stage_a, 0, 3u, 100u));
    assert(bluewake_coop_door_spends_note(
        &queue, 0x202u, stage_a, 1, 3u, 110u));
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 3u, 2u, 120u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_CONFIRMED);

    // A failed transport enqueue leaves both confirmed doors available for
    // the next retry pass.
    unsigned failed_attempts = 0u;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i) {
        const BlueWakeCoopDoorSpendCandidate* candidate =
            bluewake_coop_door_spends_get(&queue, i, 121u);
        if (candidate != NULL && candidate->confirmed != 0u)
            ++failed_attempts;
    }
    assert(failed_attempts == 2u);

    unsigned event_count = 0u;
    uint64_t event_ids[2] = {0u, 0u};
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i) {
        const BlueWakeCoopDoorSpendCandidate* candidate =
            bluewake_coop_door_spends_get(&queue, i, 10000u);
        if (candidate == NULL || candidate->confirmed == 0u)
            continue;
        event_ids[event_count++] = candidate->actor_id;
        bluewake_coop_door_spends_submitted(
            &queue, i, candidate->actor_id);
    }
    assert(event_count == 2u);
    assert((event_ids[0] == 0x101u && event_ids[1] == 0x202u) ||
           (event_ids[0] == 0x202u && event_ids[1] == 0x101u));
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i)
        assert(bluewake_coop_door_spends_get(&queue, i, 10001u) == NULL);
}

static void test_mismatched_candidate_counts_fail_closed(void) {
    BlueWakeCoopDoorSpends queue;
    bluewake_coop_door_spends_reset(&queue);
    assert(bluewake_coop_door_spends_note(
        &queue, 1u, stage_a, 0, 2u, 10u));
    assert(bluewake_coop_door_spends_note(
        &queue, 2u, stage_a, 0, 2u, 11u));
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 2u, 1u, 12u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_AMBIGUOUS);
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 2u, 3u, 12u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_AMBIGUOUS);
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 2u, 2u, 12u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_CONFIRMED);
}

static void test_stale_and_duplicate_candidates(void) {
    BlueWakeCoopDoorSpends queue;
    bluewake_coop_door_spends_reset(&queue);
    assert(bluewake_coop_door_spends_note(
        &queue, 10u, stage_a, 0, 1u, 100u));
    assert(bluewake_coop_door_spends_note(
        &queue, 10u, stage_a, 0, 1u, 200u));
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 1u, 2u, 201u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_AMBIGUOUS);
    assert(bluewake_coop_door_spends_note(
        &queue, 11u, stage_a, 0, 1u, 202u));
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 1u, 2u, 203u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_CONFIRMED);

    bluewake_coop_door_spends_reset(&queue);
    assert(bluewake_coop_door_spends_note(
        &queue, 20u, stage_a, 0, 1u, 100u));
    assert(bluewake_coop_door_spends_note(
        &queue, 21u, stage_a, 0, 1u, 701u));
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 1u, 1u, 701u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_CONFIRMED);
    const BlueWakeCoopDoorSpendCandidate* candidate = NULL;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i) {
        candidate = bluewake_coop_door_spends_get(&queue, i, 701u);
        if (candidate != NULL)
            break;
    }
    assert(candidate != NULL && candidate->actor_id == 21u);
}

static void test_switch_identity_survives_until_spend_commit(void) {
    BlueWakeCoopDoorSpends queue;
    bluewake_coop_door_spends_reset(&queue);
    const uint16_t metadata = (uint16_t)
        BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(0x3Cu, 7u);
    assert(bluewake_coop_door_spends_note_with_switch(
        &queue, 0xD00Du, stage_a, 3, 2u, metadata, 10u));
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 2u, 1u, 11u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_CONFIRMED);
    const BlueWakeCoopDoorSpendCandidate* found = NULL;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i) {
        const BlueWakeCoopDoorSpendCandidate* candidate =
            bluewake_coop_door_spends_get(&queue, i, 12u);
        if (candidate != NULL)
            found = candidate;
    }
    assert(found != NULL && found->actor_id == 0xD00Du &&
           found->switch_metadata == metadata &&
           BLUEWAKE_COOP_DOOR_SWITCH_ID(found->switch_metadata) == 0x3Cu &&
           BLUEWAKE_COOP_DOOR_SWITCH_ROOM(found->switch_metadata) == 7u);
}

static void test_stage_and_key_stage_are_part_of_evidence(void) {
    BlueWakeCoopDoorSpends queue;
    bluewake_coop_door_spends_reset(&queue);
    assert(bluewake_coop_door_spends_note(
        &queue, 30u, stage_a, 0, 1u, 1u));
    assert(bluewake_coop_door_spends_note(
        &queue, 31u, stage_b, 0, 2u, 1u));
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 2u, 1u, 2u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_NONE);
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 1u, 1u, 2u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_CONFIRMED);
}

static void test_one_stable_door_cannot_be_queued_with_conflicting_metadata(void) {
    BlueWakeCoopDoorSpends queue;
    bluewake_coop_door_spends_reset(&queue);
    assert(bluewake_coop_door_spends_note(
        &queue, 40u, stage_a, 0, 1u, 100u));

    // A stale or inconsistent observation of the same stable door must not
    // become a second candidate that can explain a two-key local decrease.
    assert(!bluewake_coop_door_spends_note(
        &queue, 40u, stage_a, 1, 1u, 101u));
    assert(!bluewake_coop_door_spends_note(
        &queue, 40u, stage_a, 0, 2u, 102u));
    assert(bluewake_coop_door_spends_confirm(
        &queue, stage_a, 1u, 2u, 103u) ==
        BLUEWAKE_COOP_DOOR_SPEND_MATCH_AMBIGUOUS);

    unsigned candidates = 0u;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i) {
        const BlueWakeCoopDoorSpendCandidate* candidate =
            bluewake_coop_door_spends_get(&queue, i, 103u);
        if (candidate != NULL) {
            ++candidates;
            assert(candidate->actor_id == 40u);
            assert(candidate->room == 0);
            assert(candidate->key_stage == 1u);
        }
    }
    assert(candidates == 1u);
}

int main(void) {
    test_two_spends_map_to_two_doors_and_submit_once_each();
    test_mismatched_candidate_counts_fail_closed();
    test_stale_and_duplicate_candidates();
    test_switch_identity_survives_until_spend_commit();
    test_stage_and_key_stage_are_part_of_evidence();
    test_one_stable_door_cannot_be_queued_with_conflicting_metadata();
    puts("Co-op bounded keyed-door spend tracking: PASS");
    return 0;
}
