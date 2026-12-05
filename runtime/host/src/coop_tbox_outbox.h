// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_TBOX_OUTBOX_H
#define BLUEWAKE_COOP_TBOX_OUTBOX_H

#include "coop_protocol.h"

#define BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY 16u

typedef struct BlueWakeCoopTboxOutbox {
    uint8_t campaign_id[16];
    uint8_t count;
    BlueWakeCoopWorldEvent events[BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY];
} BlueWakeCoopTboxOutbox;

void bluewake_coop_tbox_outbox_init(BlueWakeCoopTboxOutbox* outbox,
                                    const uint8_t campaign_id[16]);
bool bluewake_coop_tbox_outbox_validate(
    const BlueWakeCoopTboxOutbox* outbox);
// Idempotently store one completed, claimant-bound reward receipt before it
// is added to the volatile network event queue. This outbox currently holds
// TBOX rewards and placed-pickup awards.
bool bluewake_coop_tbox_outbox_append(
    BlueWakeCoopTboxOutbox* outbox, const BlueWakeCoopWorldEvent* event);
// Remove one receipt after the relay returns a terminal result for it.
bool bluewake_coop_tbox_outbox_acknowledge(
    BlueWakeCoopTboxOutbox* outbox, const BlueWakeCoopWorldEvent* event);
bool bluewake_coop_tbox_outbox_load(
    const char* path, const uint8_t campaign_id[16],
    BlueWakeCoopTboxOutbox* outbox);
bool bluewake_coop_tbox_outbox_save(
    const char* path, const BlueWakeCoopTboxOutbox* outbox);

#endif
