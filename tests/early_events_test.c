// SPDX-License-Identifier: GPL-3.0-or-later
// Input events applied at the pad latch (runtime/host/src/early_events.h).
#include "early_events.h"

#include <stdio.h>

static int failures;

static void expect(int ok, const char* what) {
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        failures++;
    }
}

int main(void) {
    BwEarlyClass mouse = {0}, gyro = {0};

    // Nothing applied early: the present applies everything.
    expect(!bw_early_seen(&mouse, 100u), "nothing early: the present applies it");

    // A press and its release applied at the latch, in order.
    bw_early_begin(&mouse);
    expect(bw_early_apply(&mouse, 200u), "press applied at the latch");
    expect(bw_early_apply(&mouse, 260u), "release applied at the latch");
    expect(mouse.applied == 2u, "two applied");

    // The same two at the next latch (still on the queue) are not applied again.
    bw_early_begin(&mouse);
    expect(!bw_early_apply(&mouse, 200u) && !bw_early_apply(&mouse, 260u), "peeked again: not applied twice");

    // At the present both are skipped; a later event is applied there as usual.
    expect(bw_early_seen(&mouse, 200u) && bw_early_seen(&mouse, 260u), "present: both skipped");
    expect(!bw_early_seen(&mouse, 300u), "present: a newer event applied");
    expect(mouse.skipped == 2u, "two skipped");

    // An event older than the mark was applied before it (the latch takes a class in order).
    expect(bw_early_seen(&mouse, 150u), "older than the mark: treated as applied");

    // Classes are separate: gyro reports do not move the mouse's mark.
    bw_early_begin(&gyro);
    expect(bw_early_apply(&gyro, 1000u), "gyro applied");
    expect(!bw_early_seen(&mouse, 900u) && mouse.until_ns == 260u, "gyro leaves the mouse alone");

    // A class not applied at a latch keeps its mark: the present applies its events.
    BwEarlyClass idle = {0};
    expect(!bw_early_seen(&idle, 500u) && idle.skipped == 0u, "class not applied early: the present applies");

    // Events without a timestamp are never treated as early.
    expect(!bw_early_apply(&gyro, 0u) && !bw_early_seen(&gyro, 0u), "no timestamp: left to the present");

    // Two events with one timestamp (a press and its release from one report): both applied once, both skipped
    // at the present, never one lost.
    BwEarlyClass same = {0};
    bw_early_begin(&same);
    expect(bw_early_apply(&same, 500u) && bw_early_apply(&same, 500u), "same timestamp: both applied");
    bw_early_begin(&same);
    expect(!bw_early_apply(&same, 500u) && !bw_early_apply(&same, 500u), "same timestamp, next latch: neither again");
    expect(bw_early_seen(&same, 500u) && bw_early_seen(&same, 500u), "same timestamp: both skipped at the present");
    expect(same.applied == 2u && same.skipped == 2u, "same timestamp: two applied, two skipped");

    // A third event with that timestamp queued after the latch: the latch applies it next time; and one that
    // reaches the present first is applied there.
    BwEarlyClass late = {0};
    bw_early_begin(&late);
    expect(bw_early_apply(&late, 700u), "first at 700 applied");
    bw_early_begin(&late);
    expect(!bw_early_apply(&late, 700u) && bw_early_apply(&late, 700u), "next latch: the first skipped, the new one applied");
    BwEarlyClass late2 = {0};
    bw_early_begin(&late2);
    expect(bw_early_apply(&late2, 800u), "one at 800 applied");
    expect(bw_early_seen(&late2, 800u) && !bw_early_seen(&late2, 800u),
           "present: the applied one skipped, a second at 800 that the latch never saw applied");

    // A newer event after events at the mark resets the counts.
    BwEarlyClass move = {0};
    bw_early_begin(&move);
    expect(bw_early_apply(&move, 900u) && bw_early_apply(&move, 900u) && bw_early_apply(&move, 950u),
           "two at 900, one at 950");
    expect(move.until_ns == 950u && move.at_until == 1u, "the mark moved to 950");
    expect(bw_early_seen(&move, 900u) && bw_early_seen(&move, 900u) && bw_early_seen(&move, 950u),
           "present: all three skipped");

    if (failures == 0)
        puts("early_events_test: all passed");
    return failures != 0;
}
