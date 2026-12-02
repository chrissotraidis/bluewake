// SPDX-License-Identifier: GPL-3.0-or-later
// Input delay bookkeeping (runtime/host/src/input_latency.h).
#include "input_latency.h"

#include <stdio.h>

static int failures;

static void expect(int ok, const char* what) {
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        failures++;
    }
}

#define MS(x) ((uint64_t)(x) * 1000000ull)

int main(void) {
    static InputLatency il;
    il_init(&il);

    // Before any refresh there is no age to record.
    expect(il_note_latch(&il, MS(5), 0u) == UINT32_MAX && il.n_ages == 0u, "no refresh yet: no age");

    // Age is the latch's time minus the last refresh's; an older refresh never moves it back.
    il_note_refresh(&il, MS(10));
    il_note_refresh(&il, MS(8));
    expect(il_note_latch(&il, MS(25), 0u) == 15000u && il.n_ages == 1u, "age 15 ms");
    il_note_refresh(&il, MS(30));
    expect(il_note_latch(&il, MS(30), 0u) == 0u, "refreshed at the latch: age 0");

    // A new button starts a press; holding it does not start another.
    il_note_latch(&il, MS(40), 0x0100u);
    il_note_latch(&il, MS(57), 0x0100u);
    expect(il.n_pending == 1u && il.pending[0].buttons == 0x0100u, "one press for a held button");

    // Another button while the first is held is a press of its own (only the new bit).
    il_note_latch(&il, MS(60), 0x0300u);
    expect(il.n_pending == 2u && il.pending[1].buttons == 0x0200u, "second button: its own press");

    // Presents: each waiting press gets the time from its latch.
    IlPress done[4];
    expect(il_note_present(&il, MS(70), done, 4u) == 0u, "first present: nothing finished");
    expect(il.n_first == 2u && il.first_us[0] == 30000u && il.first_us[1] == 10000u, "latch to first present");
    il_note_present(&il, MS(103), done, 4u);
    const uint32_t n = il_note_present(&il, MS(137), done, 4u);
    expect(n == 2u && il.n_pending == 0u, "both finished after three presents");
    expect(done[0].to_present_us[0] == 30000u && done[0].to_present_us[1] == 63000u &&
               done[0].to_present_us[2] == 97000u,
           "first press: 30, 63, 97 ms");
    expect(done[1].to_present_us[2] == 77000u, "second press: third present at 77 ms");

    // Releasing and pressing again is a new press.
    il_note_latch(&il, MS(150), 0u);
    il_note_latch(&il, MS(167), 0x0100u);
    expect(il.n_pending == 1u, "press again after release");

    // More presses than slots are counted as dropped, not overwritten.
    il_init(&il);
    for (uint32_t i = 0; i < IL_PENDING + 2u; ++i) {
        il_note_latch(&il, MS(i * 2), 0x0001u);
        il_note_latch(&il, MS(i * 2 + 1), 0u);
    }
    expect(il.n_pending == IL_PENDING && il.dropped == 2u, "presses beyond the slots are dropped");

    // A finished press that does not fit in done is still taken off the list.
    expect(il_note_present(&il, MS(100), done, 1u) == 0u, "one present: none finished");
    il_note_present(&il, MS(101), done, 1u);
    expect(il_note_present(&il, MS(102), done, 1u) == 1u && il.n_pending == 0u, "overflowing done: list emptied");

    // Percentiles, nearest rank.
    uint32_t v[] = {9, 1, 5, 3, 7, 2, 8, 4, 6, 10};
    expect(il_percentile(v, 10u, 50u) == 5u, "median of 1..10 (nearest rank) is 5");
    expect(il_percentile(v, 10u, 95u) == 10u, "95th of 1..10 is 10");
    expect(il_percentile(v, 10u, 0u) == 1u, "0th is the smallest");
    expect(il_percentile(v, 0u, 50u) == 0u, "no values: 0");

    // The window resets the samples but keeps the last refresh and waiting presses.
    il_init(&il);
    il_note_refresh(&il, MS(1));
    il_note_latch(&il, MS(2), 0x0001u);
    il_window_reset(&il);
    expect(il.n_ages == 0u && il.last_refresh_ns == MS(1) && il.n_pending == 1u, "window reset keeps state");

    // Times that go backwards read as 0, not a huge number.
    expect(il_us(MS(1), MS(2)) == 0u, "backwards time: 0");

    if (failures == 0)
        puts("input_latency_test: all passed");
    return failures != 0;
}
