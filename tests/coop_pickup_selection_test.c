// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pickup_state.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

int main(void) {
    static const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', '\0'
    };
    BlueWakeCoopPickupTxn transactions[2] = {0};
    for (size_t i = 0u; i < 2u; ++i) {
        transactions[i].entity_id = i == 0u ? 0x101u : 0x202u;
        transactions[i].item_number = 0x09u;
        transactions[i].phase = BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING;
        transactions[i].room = 4;
        transactions[i].valid = true;
        memcpy(transactions[i].stage_name, stage, sizeof(stage));
    }

    // The synchronous completion callback knows the actor identity, so two
    // same-item rewards in one room must still resolve to their own receipts.
    assert(bluewake_coop_pickup_find_finalizing(
               transactions, 2u, 0x202u, stage, 4, 0x09u) ==
           &transactions[1]);
    assert(bluewake_coop_pickup_find_finalizing(
               transactions, 2u, 0x101u, stage, 4, 0x09u) ==
           &transactions[0]);

    // A deferred callback without an actor pointer must remain fail-closed
    // when multiple transactions could match; it must not claim either one.
    assert(bluewake_coop_pickup_find_finalizing(
               transactions, 2u, 0u, stage, 4, 0x09u) == NULL);
    assert(transactions[0].phase ==
               BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING &&
           transactions[1].phase ==
               BLUEWAKE_COOP_PICKUP_PHASE_FINALIZING);
    assert(bluewake_coop_pickup_find_finalizing(
               transactions, 2u, 0x303u, stage, 4, 0x09u) == NULL);
    assert(bluewake_coop_pickup_find_finalizing(
               transactions, 2u, 0x202u, stage, 4, 0x0Au) == NULL);
    return 0;
}
