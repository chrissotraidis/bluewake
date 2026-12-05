// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pickup_state.h"
#include "coop_actor_lifecycle.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

int main(void) {
    static const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'M', '_', 'N', 'e', 'w', 'D', '2', '\0'
    };
    BlueWakeCoopPickupTxn txn = {0};
    const uint32_t home[3] = {0x43000000u, 0u, 0x43800000u};
    const uint64_t signature = bluewake_coop_runtime_actor_id(
        stage, 0, 0x0101u, 0x35u, home);
    const uint64_t entity_id = bluewake_coop_runtime_actor_instance_id(
        signature, 0u);
    assert(entity_id != 0u);

    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u, 0u, 0u, 0u, 10u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION);
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u, 0u, 0u, 0u, 20u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);

    const uint32_t local_reservation =
        0x35u | BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(0u);
    // A reservation reply can be observed alongside a reordered callback
    // carrying another item number. It must not grant that unreserved item.
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x36u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 29u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(txn.phase == BLUEWAKE_COOP_PICKUP_PHASE_WAITING);
    assert(txn.reward_depth == 0u);
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 30u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_GRANT_REWARD);
    // A repeated collision pass with the same reservation must not be
    // mistaken for the nested paired-item reward and grant a duplicate.
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 30u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(txn.reward_depth == 1u);
    BlueWakeCoopPickupTxn cancelled = {0};
    assert(bluewake_coop_pickup_begin(
        &cancelled, entity_id + 1u, stage, 0, 0x35u, 0u, 0u, 0u, 30u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION);
    const uint32_t cancelled_reservation =
        0x35u | BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(0u);
    assert(bluewake_coop_pickup_begin(
        &cancelled, entity_id + 1u, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, cancelled_reservation, 0u, 31u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_GRANT_REWARD);
    assert(bluewake_coop_pickup_cancel_before_reward(
        &cancelled, entity_id + 1u));
    assert(cancelled.phase == BLUEWAKE_COOP_PICKUP_PHASE_CANCELLED &&
           cancelled.reward_depth == 0u && !cancelled.reservation_requested);
    assert(!bluewake_coop_pickup_cancel_before_reward(
        &cancelled, entity_id + 1u));
    // A reservation response can arrive after actor evidence canceled this
    // transaction. It must remain inert instead of reviving retail reward
    // execution for a physical prop.
    assert(bluewake_coop_pickup_begin(
        &cancelled, entity_id + 1u, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, cancelled_reservation, 0u, 32u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(cancelled.phase == BLUEWAKE_COOP_PICKUP_PHASE_CANCELLED &&
           cancelled.reward_depth == 0u);
    // A canceled identity can still release its storage slot for another
    // actor; the terminal latch is scoped to the original pickup identity.
    assert(bluewake_coop_pickup_begin(
        &cancelled, entity_id + 2u, stage, 0, 0x35u, 0u, 0u, 0u, 33u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION);
    // The paired Sword/Shield path calls itemGetExecute on a second ITEM
    // actor. A different item number under this actor's identity is not a
    // paired reward and must not bypass its reservation.
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x36u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 31u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x36u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 31u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x37u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 31u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x36u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 31u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(txn.reward_depth == 1u);
    assert(bluewake_coop_pickup_complete(&txn, entity_id, stage, 0));
    assert(bluewake_coop_pickup_finalization_due(&txn, 32u));
    bluewake_coop_pickup_note_finalization(&txn, 32u);
    assert(!bluewake_coop_pickup_finalization_due(&txn, 91u));
    assert(bluewake_coop_pickup_finalization_due(&txn, 92u));
    // A repeated collision after the outer reward returns must not grant a
    // second copy while the claim update is still in flight.
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 32u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_FINALIZE_CLAIM);
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u, 0u, 0u, 0u, 33u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION);
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u, 0u, 0u, 0u, 34u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);

    // A delayed claim receipt for another item on this actor must not commit
    // the pending transaction or prevent its matching reservation from grant.
    BlueWakeCoopPickupTxn stale_claim = {0};
    assert(bluewake_coop_pickup_begin(
        &stale_claim, entity_id, stage, 0, 0x35u, 0u, 0u, 0u, 40u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION);
    const uint32_t mismatched_claim = 0x36u |
        BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(1u);
    assert(bluewake_coop_pickup_begin(
        &stale_claim, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_CLAIM, mismatched_claim, 0u, 41u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(stale_claim.phase == BLUEWAKE_COOP_PICKUP_PHASE_WAITING);
    assert(bluewake_coop_pickup_begin(
        &stale_claim, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 42u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_GRANT_REWARD);

    // A valid claim by another player for the same item still commits this
    // local transaction, since the shared pickup has been consumed globally.
    BlueWakeCoopPickupTxn remote_claim = {0};
    assert(bluewake_coop_pickup_begin(
        &remote_claim, entity_id, stage, 0, 0x35u, 0u, 0u, 0u, 50u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION);
    const uint32_t matching_remote_claim = 0x35u |
        BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(1u);
    assert(bluewake_coop_pickup_begin(
        &remote_claim, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_CLAIM, matching_remote_claim, 0u, 51u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(remote_claim.phase == BLUEWAKE_COOP_PICKUP_PHASE_COMMITTED);

    // If the reservation expired/disconnected after the reward, reacquire it
    // without re-entering the game's reward path, then finalize the claim.
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u, 0u, 0u, 0u, 94u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION);
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, local_reservation, 0u, 95u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_FINALIZE_CLAIM);

    bluewake_coop_pickup_mark_committed(&txn);
    assert(bluewake_coop_pickup_begin(
        &txn, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_CLAIM, local_reservation, 0u, 92u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(txn.phase == BLUEWAKE_COOP_PICKUP_PHASE_COMMITTED);

    // A new pickup identity can reuse a committed transaction slot, as for
    // a distinct respawn/drop actor, without inheriting the old item history.
    const uint64_t respawn_entity_id =
        bluewake_coop_runtime_actor_instance_id(signature, 1u);
    assert(respawn_entity_id != 0u && respawn_entity_id != entity_id);
    assert(bluewake_coop_pickup_begin(
        &txn, respawn_entity_id, stage, 0, 0x35u, 0u, 0u, 0u, 100u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_REQUEST_RESERVATION);
    const uint32_t respawn_reservation =
        0x35u | BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(0u);
    assert(bluewake_coop_pickup_begin(
        &txn, respawn_entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, respawn_reservation, 0u, 101u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_GRANT_REWARD);
    assert(txn.reward_depth == 1u);

    BlueWakeCoopPickupTxn other = {0};
    const uint32_t remote_reservation =
        0x35u | BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(1u);
    assert(bluewake_coop_pickup_begin(
        &other, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, remote_reservation, 0u, 1u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(bluewake_coop_pickup_begin(
        &other, entity_id, stage, 0, 0x35u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, remote_reservation, 1u, 2u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_GRANT_REWARD);

    // Small Key itemGetExecute returns after starting the delayed get-demo;
    // it must not finalize until exact post-award evidence is attached to the
    // same pickup identity, stage, room, and item number.
    BlueWakeCoopPickupTxn small_key = {0};
    const uint32_t key_reservation =
        0x15u | BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(0u);
    assert(bluewake_coop_pickup_begin(
        &small_key, entity_id, stage, 0, 0x15u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, key_reservation, 0u, 200u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_GRANT_REWARD);
    small_key.reward_before_sequence = 11u;
    small_key.reward_before_stage_slot = 4u;
    small_key.reward_before_stage_keys = 2u;
    small_key.reward_before_stage_key_valid = true;
    assert(bluewake_coop_pickup_complete(
        &small_key, entity_id, stage, 0));
    assert(!bluewake_coop_pickup_finalization_due(&small_key, 201u));
    assert(!bluewake_coop_pickup_note_award_evidence(
        &small_key, entity_id, stage, 0, 0x16u, 4u, 11u, 12u, 2u, 3u));
    static const uint8_t other_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'M', '_', 'N', 'e', 'w', 'D', '3', '\0'
    };
    assert(!bluewake_coop_pickup_note_award_evidence(
        &small_key, entity_id, other_stage, 0, 0x15u, 4u, 11u, 12u, 2u, 3u));
    assert(!bluewake_coop_pickup_note_award_evidence(
        &small_key, entity_id, stage, 0, 0x15u, 4u, 12u, 12u, 2u, 3u));
    assert(!bluewake_coop_pickup_note_award_evidence(
        &small_key, entity_id, stage, 0, 0x15u, 4u, 11u, 12u, 2u, 4u));
    assert(!bluewake_coop_pickup_note_award_evidence(
        &small_key, entity_id, stage, 0, 0x15u, 3u, 11u, 12u, 2u, 3u));
    assert(!bluewake_coop_pickup_note_award_evidence(
        &small_key, entity_id, stage, 0, 0x15u, 4u, 10u, 12u, 2u, 3u));
    assert(bluewake_coop_pickup_begin(
        &small_key, entity_id, stage, 0, 0x15u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, key_reservation, 0u, 201u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_BLOCK);
    assert(bluewake_coop_pickup_note_award_evidence(
        &small_key, entity_id, stage, 0, 0x15u, 4u, 11u, 12u, 2u, 3u));
    assert(bluewake_coop_pickup_finalization_due(&small_key, 201u));
    assert(bluewake_coop_pickup_begin(
        &small_key, entity_id, stage, 0, 0x15u,
        BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, key_reservation, 0u, 201u) ==
        BLUEWAKE_COOP_PICKUP_ACTION_FINALIZE_CLAIM);
    return 0;
}
