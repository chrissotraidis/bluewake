// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_input_events.h"

#include <string.h>

bool bluewake_coop_input_events_init(BlueWakeCoopInputEventQueue *queue,
                                     uint16_t initial_buttons,
                                     uint64_t first_sequence) {
    if (queue == NULL || first_sequence == 0) {
        return false;
    }

    memset(queue, 0, sizeof(*queue));
    queue->sampled_buttons = initial_buttons;
    queue->last_sequence = first_sequence - 1;
    queue->acknowledged_sequence = first_sequence - 1;
    return true;
}

BlueWakeCoopInputEventResult bluewake_coop_input_events_sample(
    BlueWakeCoopInputEventQueue *queue, uint16_t buttons) {
    if (queue == NULL) {
        return BLUEWAKE_COOP_INPUT_EVENT_INVALID;
    }
    if (buttons == queue->sampled_buttons) {
        return BLUEWAKE_COOP_INPUT_EVENT_NO_CHANGE;
    }
    if (queue->count == BLUEWAKE_COOP_INPUT_EVENT_CAPACITY) {
        return BLUEWAKE_COOP_INPUT_EVENT_FULL;
    }
    if (queue->sequence_exhausted) {
        return BLUEWAKE_COOP_INPUT_EVENT_SEQUENCE_EXHAUSTED;
    }

    const uint16_t changed = (uint16_t)(queue->sampled_buttons ^ buttons);
    const size_t tail = (queue->head + queue->count) %
                        BLUEWAKE_COOP_INPUT_EVENT_CAPACITY;
    BlueWakeCoopInputEvent *event = &queue->events[tail];
    event->sequence = queue->last_sequence + 1;
    event->buttons_held = buttons;
    event->buttons_pressed = (uint16_t)(changed & buttons);
    event->buttons_released = (uint16_t)(changed & queue->sampled_buttons);

    queue->last_sequence = event->sequence;
    queue->sampled_buttons = buttons;
    ++queue->count;
    if (queue->last_sequence == UINT64_MAX) {
        queue->sequence_exhausted = true;
    }
    return BLUEWAKE_COOP_INPUT_EVENT_QUEUED;
}

bool bluewake_coop_input_events_get(const BlueWakeCoopInputEventQueue *queue,
                                    size_t offset,
                                    BlueWakeCoopInputEvent *event) {
    if (queue == NULL || event == NULL || offset >= queue->count) {
        return false;
    }
    const size_t index = (queue->head + offset) %
                         BLUEWAKE_COOP_INPUT_EVENT_CAPACITY;
    *event = queue->events[index];
    return true;
}

bool bluewake_coop_input_events_acknowledge(
    BlueWakeCoopInputEventQueue *queue, uint64_t sequence) {
    if (queue == NULL || sequence > queue->last_sequence) {
        return false;
    }
    if (sequence <= queue->acknowledged_sequence) {
        return true;
    }

    while (queue->count > 0) {
        const BlueWakeCoopInputEvent *event = &queue->events[queue->head];
        if (event->sequence > sequence) {
            break;
        }
        queue->head = (queue->head + 1) % BLUEWAKE_COOP_INPUT_EVENT_CAPACITY;
        --queue->count;
    }
    queue->acknowledged_sequence = sequence;
    return true;
}

size_t bluewake_coop_input_events_count(
    const BlueWakeCoopInputEventQueue *queue) {
    return queue == NULL ? 0 : queue->count;
}
