// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_INPUT_EVENTS_H
#define BLUEWAKE_COOP_INPUT_EVENTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BLUEWAKE_COOP_INPUT_EVENT_CAPACITY 64u

typedef struct BlueWakeCoopInputEvent {
    uint64_t sequence;
    uint16_t buttons_held;
    uint16_t buttons_pressed;
    uint16_t buttons_released;
} BlueWakeCoopInputEvent;

typedef struct BlueWakeCoopInputEventQueue {
    BlueWakeCoopInputEvent events[BLUEWAKE_COOP_INPUT_EVENT_CAPACITY];
    size_t head;
    size_t count;
    uint64_t acknowledged_sequence;
    uint64_t last_sequence;
    uint16_t sampled_buttons;
    bool sequence_exhausted;
} BlueWakeCoopInputEventQueue;

typedef enum BlueWakeCoopInputEventResult {
    BLUEWAKE_COOP_INPUT_EVENT_QUEUED = 0,
    BLUEWAKE_COOP_INPUT_EVENT_NO_CHANGE,
    BLUEWAKE_COOP_INPUT_EVENT_FULL,
    BLUEWAKE_COOP_INPUT_EVENT_SEQUENCE_EXHAUSTED,
    BLUEWAKE_COOP_INPUT_EVENT_INVALID
} BlueWakeCoopInputEventResult;

// Initializes one player's queue. first_sequence must be nonzero. The
// initial button state is a baseline and does not itself generate an event.
bool bluewake_coop_input_events_init(BlueWakeCoopInputEventQueue *queue,
                                     uint16_t initial_buttons,
                                     uint64_t first_sequence);

// Samples the player's button mask. A transition is committed only if its
// event is queued; FULL therefore leaves sampled_buttons unchanged so the
// caller can retry the same sample after acknowledgement frees space.
BlueWakeCoopInputEventResult bluewake_coop_input_events_sample(
    BlueWakeCoopInputEventQueue *queue, uint16_t buttons);

// Returns the oldest unacknowledged event at offset from the queue head.
// Repeated reads are intentional: retransmit until cumulative acknowledgement.
bool bluewake_coop_input_events_get(const BlueWakeCoopInputEventQueue *queue,
                                    size_t offset,
                                    BlueWakeCoopInputEvent *event);

// Acknowledges every event through sequence. Repeated/older acknowledgements
// are harmless; an acknowledgement beyond last_sequence is rejected.
bool bluewake_coop_input_events_acknowledge(
    BlueWakeCoopInputEventQueue *queue, uint64_t sequence);

size_t bluewake_coop_input_events_count(
    const BlueWakeCoopInputEventQueue *queue);

#endif
