// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "coop_replay_capacity.h"

int main(void) {
    const unsigned maximum_beedle_replay =
        2u * BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY;
    const unsigned maximum_reward_replay =
        BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY;
    const unsigned maximum_replay =
        maximum_beedle_replay + maximum_reward_replay;

    assert(maximum_replay == BLUEWAKE_COOP_CLIENT_REPLAY_EVENT_CAPACITY);
    assert(maximum_replay > 64u);
    assert(maximum_replay <= UINT8_MAX);

    puts("Maximum durable Beedle and reward replay fits client mailbox: PASS");
    return 0;
}
