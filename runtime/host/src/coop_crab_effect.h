#ifndef BLUEWAKE_COOP_CRAB_EFFECT_H
#define BLUEWAKE_COOP_CRAB_EFFECT_H

#include <stdint.h>
#include <stdbool.h>

enum {
    BLUEWAKE_COOP_CRAB_VISUAL_EVENT_CAPACITY = 64,
    BLUEWAKE_COOP_CRAB_VISUAL_EVENT_MAX_ATTEMPTS = 3,
};

typedef enum BlueWakeCoopCrabVisualEvent {
    BLUEWAKE_COOP_CRAB_VISUAL_NONE = 0,
    BLUEWAKE_COOP_CRAB_VISUAL_SPLASH = 1,
    BLUEWAKE_COOP_CRAB_VISUAL_BURROW = 2,
} BlueWakeCoopCrabVisualEvent;

// Movement modes use the wire representation (retail Mode_N minus 10).
// The two transitions below are the retail call sites for shibuki_set and
// smoke_set. Other state changes have no one-shot crab visual to replay.
BlueWakeCoopCrabVisualEvent bluewake_coop_crab_visual_transition(
    uint8_t previous_mode, uint8_t current_mode, uint8_t water_state,
    uint8_t burrow_state);

typedef struct BlueWakeCoopCrabVisualEventEntry {
    uint64_t actor_id;
    uint64_t expires_retrace;
    uint32_t order;
    uint8_t kind;
    uint8_t attempts;
    bool in_flight;
} BlueWakeCoopCrabVisualEventEntry;

typedef struct BlueWakeCoopCrabVisualEventQueue {
    BlueWakeCoopCrabVisualEventEntry
        entries[BLUEWAKE_COOP_CRAB_VISUAL_EVENT_CAPACITY];
    uint32_t next_order;
} BlueWakeCoopCrabVisualEventQueue;

bool bluewake_coop_crab_visual_event_push(
    BlueWakeCoopCrabVisualEventQueue* queue, uint64_t actor_id,
    BlueWakeCoopCrabVisualEvent kind, uint64_t expires_retrace);
bool bluewake_coop_crab_visual_event_next(
    BlueWakeCoopCrabVisualEventQueue* queue, uint64_t actor_id,
    uint64_t retrace, BlueWakeCoopCrabVisualEvent* kind_out);
bool bluewake_coop_crab_visual_event_begin(
    BlueWakeCoopCrabVisualEventQueue* queue, uint64_t actor_id,
    BlueWakeCoopCrabVisualEvent kind);
void bluewake_coop_crab_visual_event_finish(
    BlueWakeCoopCrabVisualEventQueue* queue, uint64_t actor_id,
    BlueWakeCoopCrabVisualEvent kind, bool succeeded,
    uint64_t retry_expires_retrace);

#endif
