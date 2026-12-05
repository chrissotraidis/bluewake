#include "coop_crab_effect.h"

#include <assert.h>

int main(void) {
    assert(bluewake_coop_crab_visual_transition(3u, 5u, 1u, 0u) ==
           BLUEWAKE_COOP_CRAB_VISUAL_SPLASH);
    assert(bluewake_coop_crab_visual_transition(3u, 5u, 0u, 0u) ==
           BLUEWAKE_COOP_CRAB_VISUAL_NONE);
    assert(bluewake_coop_crab_visual_transition(6u, 7u, 0u, 1u) ==
           BLUEWAKE_COOP_CRAB_VISUAL_BURROW);
    assert(bluewake_coop_crab_visual_transition(6u, 7u, 1u, 0u) ==
           BLUEWAKE_COOP_CRAB_VISUAL_SPLASH);
    assert(bluewake_coop_crab_visual_transition(7u, 7u, 1u, 1u) ==
           BLUEWAKE_COOP_CRAB_VISUAL_NONE);
    assert(bluewake_coop_crab_visual_transition(5u, 6u, 1u, 0u) ==
           BLUEWAKE_COOP_CRAB_VISUAL_NONE);

    BlueWakeCoopCrabVisualEventQueue queue = {0};
    BlueWakeCoopCrabVisualEvent kind = BLUEWAKE_COOP_CRAB_VISUAL_NONE;
    assert(bluewake_coop_crab_visual_event_push(
        &queue, 41u, BLUEWAKE_COOP_CRAB_VISUAL_SPLASH, 300u));
    assert(bluewake_coop_crab_visual_event_next(
        &queue, 41u, 10u, &kind));
    assert(kind == BLUEWAKE_COOP_CRAB_VISUAL_SPLASH);
    assert(bluewake_coop_crab_visual_event_begin(
        &queue, 41u, kind));
    assert(!bluewake_coop_crab_visual_event_next(
        &queue, 41u, 11u, &kind));
    bluewake_coop_crab_visual_event_finish(
        &queue, 41u, kind, false, 100u);
    assert(bluewake_coop_crab_visual_event_next(
        &queue, 41u, 50u, &kind));
    assert(bluewake_coop_crab_visual_event_begin(
        &queue, 41u, kind));
    bluewake_coop_crab_visual_event_finish(
        &queue, 41u, kind, false, 200u);
    assert(bluewake_coop_crab_visual_event_next(
        &queue, 41u, 150u, &kind));
    assert(bluewake_coop_crab_visual_event_begin(
        &queue, 41u, kind));
    bluewake_coop_crab_visual_event_finish(
        &queue, 41u, kind, false, 250u);
    assert(!bluewake_coop_crab_visual_event_next(
        &queue, 41u, 220u, &kind));
    assert(!bluewake_coop_crab_visual_event_next(
        &queue, 41u, 301u, &kind));

    assert(bluewake_coop_crab_visual_event_push(
        &queue, 42u, BLUEWAKE_COOP_CRAB_VISUAL_BURROW, 400u));
    assert(bluewake_coop_crab_visual_event_next(
        &queue, 42u, 350u, &kind));
    assert(bluewake_coop_crab_visual_event_begin(
        &queue, 42u, kind));
    bluewake_coop_crab_visual_event_finish(
        &queue, 42u, kind, true, 450u);
    assert(!bluewake_coop_crab_visual_event_next(
        &queue, 42u, 360u, &kind));

    // A full queue may evict the oldest waiting event, but never an event
    // whose local retail callback is currently in flight.
    BlueWakeCoopCrabVisualEventQueue full = {0};
    for (uint64_t i = 1u; i <= BLUEWAKE_COOP_CRAB_VISUAL_EVENT_CAPACITY; ++i)
        assert(bluewake_coop_crab_visual_event_push(
            &full, i, BLUEWAKE_COOP_CRAB_VISUAL_SPLASH, 1000u));
    assert(bluewake_coop_crab_visual_event_begin(
        &full, 1u, BLUEWAKE_COOP_CRAB_VISUAL_SPLASH));
    assert(bluewake_coop_crab_visual_event_push(
        &full, 100u, BLUEWAKE_COOP_CRAB_VISUAL_BURROW, 1000u));
    assert(!bluewake_coop_crab_visual_event_next(
        &full, 1u, 1u, &kind));
    assert(bluewake_coop_crab_visual_event_next(
        &full, 100u, 1u, &kind));
    assert(kind == BLUEWAKE_COOP_CRAB_VISUAL_BURROW);
    return 0;
}
