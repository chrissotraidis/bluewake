// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_REPLAY_CAPACITY_H
#define BLUEWAKE_COOP_REPLAY_CAPACITY_H

#include "coop_beedle_outbox.h"
#include "coop_tbox_outbox.h"

// A Beedle trade that was durably marked for completion replays as a reserve
// and a finish event. Point awards and unfinished trades need only one event,
// so two per operation is the maximum legal replay expansion.
#define BLUEWAKE_COOP_CLIENT_REPLAY_EVENT_CAPACITY \
    (BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY + \
     2u * BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY)

#endif
