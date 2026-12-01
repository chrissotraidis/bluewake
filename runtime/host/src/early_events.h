// SPDX-License-Identifier: GPL-3.0-or-later
// Input events applied at the pad latch instead of at the present (docs/planning/2026-12-01-input_latency, step 2b).
//
// Aurora hands SDL's events to the host's observer (mouse_camera.c) only when the game presents a frame, once a
// game frame. With BLUEWAKE_INPUT_REFRESH on, the latch pumps SDL's events and peeks the queue: mouse buttons,
// the wheel and gyro reports are applied there, at once, and left on the queue for everything else (the menus).
// When the observer sees them again at the present it must not apply them twice.
//
// Events of one class come off the queue in order and their timestamps never go back, but two can share one
// (a press and its release from one report). So a class keeps the timestamp of the last event it applied early
// and how many applied events carry it: at a latch, an event before that time, or one of the first that many at
// it, was applied already; at the present, the same events are skipped. A class not applied at a latch (the
// mouse not captured, or more events queued than were peeked) keeps its mark, so the present applies its events.
#ifndef BLUEWAKE_EARLY_EVENTS_H
#define BLUEWAKE_EARLY_EVENTS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t until_ns;      // the last event applied early, by its SDL timestamp
    uint32_t at_until;      // applied events with that timestamp
    uint32_t peek_at_until; // this peek's events with that timestamp so far
    uint32_t seen_at_until; // the present's events with that timestamp so far
    uint32_t applied;       // applied early
    uint32_t skipped;       // seen again at the present and skipped
} BwEarlyClass;

// Before each peek of the queue at a latch.
static inline void bw_early_begin(BwEarlyClass* c) { c->peek_at_until = 0u; }

// At the latch, for each peeked event in queue order: true when it is new and should be applied now (and marks
// it applied).
static inline bool bw_early_apply(BwEarlyClass* c, uint64_t timestamp_ns) {
    if (timestamp_ns == 0u || timestamp_ns < c->until_ns)
        return false;
    if (timestamp_ns == c->until_ns) {
        if (c->peek_at_until++ < c->at_until)
            return false; // applied at an earlier latch
        c->at_until++;
    } else {
        c->until_ns = timestamp_ns;
        c->at_until = 1u;
        c->peek_at_until = 1u;
        c->seen_at_until = 0u;
    }
    c->applied++;
    return true;
}

// At the present, for each event of the class in queue order: true when it was already applied at a latch, so
// the observer skips it.
static inline bool bw_early_seen(BwEarlyClass* c, uint64_t timestamp_ns) {
    if (timestamp_ns == 0u || timestamp_ns > c->until_ns)
        return false;
    if (timestamp_ns == c->until_ns) {
        if (c->seen_at_until >= c->at_until)
            return false; // arrived after the latch with the same timestamp
        c->seen_at_until++;
    }
    c->skipped++;
    return true;
}

#endif
