// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_input_events.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

enum { BUTTON_A = 0x0100 };

static void test_short_press_release_survives_poll_gap(void) {
    BlueWakeCoopInputEventQueue queue;
    BlueWakeCoopInputEvent event;
    assert(bluewake_coop_input_events_init(&queue, 0, 1));

    // Both transitions occur between hypothetical network polls. Neither may
    // be collapsed into the final neutral state.
    assert(bluewake_coop_input_events_sample(&queue, BUTTON_A) ==
           BLUEWAKE_COOP_INPUT_EVENT_QUEUED);
    assert(bluewake_coop_input_events_sample(&queue, 0) ==
           BLUEWAKE_COOP_INPUT_EVENT_QUEUED);
    assert(bluewake_coop_input_events_count(&queue) == 2);
    assert(bluewake_coop_input_events_get(&queue, 0, &event));
    assert(event.sequence == 1 && event.buttons_pressed == BUTTON_A &&
           event.buttons_released == 0 && event.buttons_held == BUTTON_A);
    assert(bluewake_coop_input_events_get(&queue, 1, &event));
    assert(event.sequence == 2 && event.buttons_pressed == 0 &&
           event.buttons_released == BUTTON_A && event.buttons_held == 0);
}

static void test_duplicate_samples_do_not_duplicate_edges(void) {
    BlueWakeCoopInputEventQueue queue;
    assert(bluewake_coop_input_events_init(&queue, 0, 1));
    assert(bluewake_coop_input_events_sample(&queue, 0) ==
           BLUEWAKE_COOP_INPUT_EVENT_NO_CHANGE);
    assert(bluewake_coop_input_events_sample(&queue, BUTTON_A) ==
           BLUEWAKE_COOP_INPUT_EVENT_QUEUED);
    assert(bluewake_coop_input_events_sample(&queue, BUTTON_A) ==
           BLUEWAKE_COOP_INPUT_EVENT_NO_CHANGE);
    assert(bluewake_coop_input_events_count(&queue) == 1);
}

static void test_acknowledgement_and_replay(void) {
    BlueWakeCoopInputEventQueue queue;
    BlueWakeCoopInputEvent first, replay, second;
    assert(bluewake_coop_input_events_init(&queue, 0, 10));
    assert(bluewake_coop_input_events_sample(&queue, BUTTON_A) ==
           BLUEWAKE_COOP_INPUT_EVENT_QUEUED);
    assert(bluewake_coop_input_events_sample(&queue, 0) ==
           BLUEWAKE_COOP_INPUT_EVENT_QUEUED);
    assert(bluewake_coop_input_events_get(&queue, 0, &first));
    assert(bluewake_coop_input_events_get(&queue, 0, &replay));
    assert(first.sequence == replay.sequence &&
           first.buttons_pressed == replay.buttons_pressed);
    assert(!bluewake_coop_input_events_acknowledge(&queue, 12));
    assert(bluewake_coop_input_events_count(&queue) == 2);
    assert(bluewake_coop_input_events_acknowledge(&queue, 10));
    assert(bluewake_coop_input_events_acknowledge(&queue, 10));
    assert(bluewake_coop_input_events_count(&queue) == 1);
    assert(bluewake_coop_input_events_get(&queue, 0, &second));
    assert(second.sequence == 11 && second.buttons_released == BUTTON_A);
    assert(bluewake_coop_input_events_acknowledge(&queue, 11));
    assert(bluewake_coop_input_events_count(&queue) == 0);
}

static void test_full_queue_never_overwrites_and_retry_works(void) {
    BlueWakeCoopInputEventQueue queue;
    BlueWakeCoopInputEvent first, last;
    assert(bluewake_coop_input_events_init(&queue, 0, 1));
    for (size_t i = 0; i < BLUEWAKE_COOP_INPUT_EVENT_CAPACITY; ++i) {
        const uint16_t buttons = (i & 1u) == 0 ? BUTTON_A : 0;
        assert(bluewake_coop_input_events_sample(&queue, buttons) ==
               BLUEWAKE_COOP_INPUT_EVENT_QUEUED);
    }
    assert(bluewake_coop_input_events_count(&queue) ==
           BLUEWAKE_COOP_INPUT_EVENT_CAPACITY);
    assert(bluewake_coop_input_events_get(&queue, 0, &first));
    assert(bluewake_coop_input_events_get(
        &queue, BLUEWAKE_COOP_INPUT_EVENT_CAPACITY - 1, &last));
    assert(first.sequence == 1 && last.sequence ==
           BLUEWAKE_COOP_INPUT_EVENT_CAPACITY);

    assert(bluewake_coop_input_events_sample(&queue, BUTTON_A) ==
           BLUEWAKE_COOP_INPUT_EVENT_FULL);
    assert(bluewake_coop_input_events_count(&queue) ==
           BLUEWAKE_COOP_INPUT_EVENT_CAPACITY);
    assert(bluewake_coop_input_events_get(&queue, 0, &first));
    assert(first.sequence == 1); // oldest event was not overwritten

    assert(bluewake_coop_input_events_acknowledge(&queue, 1));
    assert(bluewake_coop_input_events_sample(&queue, BUTTON_A) ==
           BLUEWAKE_COOP_INPUT_EVENT_QUEUED); // retry same sample
    assert(bluewake_coop_input_events_get(
        &queue, BLUEWAKE_COOP_INPUT_EVENT_CAPACITY - 1, &last));
    assert(last.sequence == BLUEWAKE_COOP_INPUT_EVENT_CAPACITY + 1 &&
           last.buttons_pressed == BUTTON_A);
}

static void test_sequence_exhaustion_is_refused_without_wrap(void) {
    BlueWakeCoopInputEventQueue queue;
    BlueWakeCoopInputEvent event;
    assert(bluewake_coop_input_events_init(&queue, 0, UINT64_MAX));
    assert(bluewake_coop_input_events_sample(&queue, BUTTON_A) ==
           BLUEWAKE_COOP_INPUT_EVENT_QUEUED);
    assert(bluewake_coop_input_events_get(&queue, 0, &event));
    assert(event.sequence == UINT64_MAX);
    assert(bluewake_coop_input_events_sample(&queue, 0) ==
           BLUEWAKE_COOP_INPUT_EVENT_SEQUENCE_EXHAUSTED);
    assert(bluewake_coop_input_events_get(&queue, 0, &event));
    assert(event.sequence == UINT64_MAX && event.buttons_released == 0);
    assert(!bluewake_coop_input_events_init(&queue, 0, 0));
}

int main(void) {
    test_short_press_release_survives_poll_gap();
    test_duplicate_samples_do_not_duplicate_edges();
    test_acknowledgement_and_replay();
    test_full_queue_never_overwrites_and_retry_works();
    test_sequence_exhaustion_is_refused_without_wrap();
    puts("coop input event queue tests passed");
    return 0;
}
