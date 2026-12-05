#include "coop_crab_effect.h"

BlueWakeCoopCrabVisualEvent bluewake_coop_crab_visual_transition(
    uint8_t previous_mode, uint8_t current_mode, uint8_t water_state,
    uint8_t burrow_state) {
    // Mode_13 -> Mode_15 splashes only after the authoritative crab leaves
    // water (d_a_kn.cpp, kn_move).
    if (previous_mode == 3u && current_mode == 5u && water_state != 0u)
        return BLUEWAKE_COOP_CRAB_VISUAL_SPLASH;

    // Mode_16 -> Mode_17 emits smoke for a burrowing crab, otherwise a
    // surface splash. This is one transition, so repeated snapshots do not
    // replay it once the client has applied current_mode.
    if (previous_mode == 6u && current_mode == 7u)
        return burrow_state != 0u ? BLUEWAKE_COOP_CRAB_VISUAL_BURROW
                                  : BLUEWAKE_COOP_CRAB_VISUAL_SPLASH;
    return BLUEWAKE_COOP_CRAB_VISUAL_NONE;
}

static bool crab_visual_kind_valid(BlueWakeCoopCrabVisualEvent kind) {
    return kind == BLUEWAKE_COOP_CRAB_VISUAL_SPLASH ||
           kind == BLUEWAKE_COOP_CRAB_VISUAL_BURROW;
}

bool bluewake_coop_crab_visual_event_push(
    BlueWakeCoopCrabVisualEventQueue* queue, uint64_t actor_id,
    BlueWakeCoopCrabVisualEvent kind, uint64_t expires_retrace) {
    if (queue == NULL || actor_id == 0u || !crab_visual_kind_valid(kind))
        return false;
    BlueWakeCoopCrabVisualEventEntry* available = NULL;
    BlueWakeCoopCrabVisualEventEntry* oldest = NULL;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_CRAB_VISUAL_EVENT_CAPACITY; ++i) {
        BlueWakeCoopCrabVisualEventEntry* entry = &queue->entries[i];
        if (entry->actor_id == actor_id && entry->kind == (uint8_t)kind) {
            if (!entry->in_flight && entry->attempts == 0u)
                entry->expires_retrace = expires_retrace;
            return true;
        }
        if (entry->actor_id == 0u && available == NULL)
            available = entry;
        if (entry->actor_id != 0u && !entry->in_flight &&
            (oldest == NULL || entry->order < oldest->order))
            oldest = entry;
    }
    BlueWakeCoopCrabVisualEventEntry* entry = available != NULL
        ? available : oldest;
    if (entry == NULL)
        return false;
    *entry = (BlueWakeCoopCrabVisualEventEntry){
        .actor_id = actor_id,
        .expires_retrace = expires_retrace,
        .order = ++queue->next_order,
        .kind = (uint8_t)kind,
    };
    return true;
}

bool bluewake_coop_crab_visual_event_next(
    BlueWakeCoopCrabVisualEventQueue* queue, uint64_t actor_id,
    uint64_t retrace, BlueWakeCoopCrabVisualEvent* kind_out) {
    if (queue == NULL || actor_id == 0u || kind_out == NULL)
        return false;
    BlueWakeCoopCrabVisualEventEntry* next = NULL;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_CRAB_VISUAL_EVENT_CAPACITY; ++i) {
        BlueWakeCoopCrabVisualEventEntry* entry = &queue->entries[i];
        if (entry->actor_id != 0u && retrace > entry->expires_retrace)
            *entry = (BlueWakeCoopCrabVisualEventEntry){0};
        if (entry->actor_id != actor_id || entry->in_flight ||
            entry->attempts >= BLUEWAKE_COOP_CRAB_VISUAL_EVENT_MAX_ATTEMPTS)
            continue;
        if (next == NULL || entry->order < next->order)
            next = entry;
    }
    if (next == NULL)
        return false;
    *kind_out = (BlueWakeCoopCrabVisualEvent)next->kind;
    return true;
}

bool bluewake_coop_crab_visual_event_begin(
    BlueWakeCoopCrabVisualEventQueue* queue, uint64_t actor_id,
    BlueWakeCoopCrabVisualEvent kind) {
    if (queue == NULL || actor_id == 0u || !crab_visual_kind_valid(kind))
        return false;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_CRAB_VISUAL_EVENT_CAPACITY; ++i) {
        BlueWakeCoopCrabVisualEventEntry* entry = &queue->entries[i];
        if (entry->actor_id != actor_id || entry->kind != (uint8_t)kind ||
            entry->in_flight ||
            entry->attempts >= BLUEWAKE_COOP_CRAB_VISUAL_EVENT_MAX_ATTEMPTS)
            continue;
        entry->in_flight = true;
        ++entry->attempts;
        return true;
    }
    return false;
}

void bluewake_coop_crab_visual_event_finish(
    BlueWakeCoopCrabVisualEventQueue* queue, uint64_t actor_id,
    BlueWakeCoopCrabVisualEvent kind, bool succeeded,
    uint64_t retry_expires_retrace) {
    if (queue == NULL || actor_id == 0u || !crab_visual_kind_valid(kind))
        return;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_CRAB_VISUAL_EVENT_CAPACITY; ++i) {
        BlueWakeCoopCrabVisualEventEntry* entry = &queue->entries[i];
        if (entry->actor_id != actor_id || entry->kind != (uint8_t)kind ||
            !entry->in_flight)
            continue;
        if (succeeded ||
            entry->attempts >= BLUEWAKE_COOP_CRAB_VISUAL_EVENT_MAX_ATTEMPTS) {
            *entry = (BlueWakeCoopCrabVisualEventEntry){0};
        } else {
            entry->in_flight = false;
            entry->expires_retrace = retry_expires_retrace;
        }
        return;
    }
}
