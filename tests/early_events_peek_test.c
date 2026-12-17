// SPDX-License-Identifier: GPL-3.0-or-later
// Input events applied at the pad latch, against SDL's real event queue (runtime/host/src/early_events_peek.h).
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <SDL3/SDL.h>
#include <assert.h>
#include "early_events_peek.h"

typedef struct {
    int downs, ups, wheels, gyros;
} Applied;

static void count(const SDL_Event* event, void* user) {
    Applied* a = (Applied*)user;
    switch (event->type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN: a->downs++; break;
    case SDL_EVENT_MOUSE_BUTTON_UP: a->ups++; break;
    case SDL_EVENT_MOUSE_WHEEL: a->wheels++; break;
    case SDL_EVENT_GAMEPAD_SENSOR_UPDATE: a->gyros++; break;
    default: break;
    }
}

static bool gyro_only(const SDL_Event* event) { return event->gsensor.sensor == SDL_SENSOR_GYRO; }

static void push(Uint32 type) {
    SDL_Event event = {0};
    event.type = type;
    if (type == SDL_EVENT_MOUSE_BUTTON_DOWN || type == SDL_EVENT_MOUSE_BUTTON_UP)
        event.button.button = SDL_BUTTON_LEFT;
    assert(SDL_PushEvent(&event)); // SDL stamps the time
}

static void push_sensor(SDL_SensorType sensor) {
    SDL_Event event = {0};
    event.type = SDL_EVENT_GAMEPAD_SENSOR_UPDATE;
    event.gsensor.sensor = sensor;
    assert(SDL_PushEvent(&event));
}

// The present: Aurora drains the queue and the observer skips what the latch applied.
static void present(BwEarlyClass* mouse, BwEarlyClass* gyro, Applied* a) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type >= SDL_EVENT_MOUSE_BUTTON_DOWN && event.type <= SDL_EVENT_MOUSE_WHEEL) {
            if (!bw_early_seen(mouse, event.common.timestamp))
                count(&event, a);
        } else if (event.type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE && event.gsensor.sensor == SDL_SENSOR_GYRO) {
            if (!bw_early_seen(gyro, event.common.timestamp))
                count(&event, a);
        }
    }
}

int main(void) {
    assert(SDL_InitSubSystem(SDL_INIT_EVENTS));
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    BwEarlyClass mouse = {0}, gyro = {0};
    Applied a = {0};

    // A click and a wheel notch, applied at the latch and left on the queue.
    push(SDL_EVENT_MOUSE_BUTTON_DOWN);
    push(SDL_EVENT_MOUSE_BUTTON_UP);
    push(SDL_EVENT_MOUSE_WHEEL);
    push(SDL_EVENT_MOUSE_MOTION); // not in the class: untouched
    assert(bw_early_peek_apply(&mouse, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_WHEEL, NULL, count, &a) == 3);
    assert(a.downs == 1 && a.ups == 1 && a.wheels == 1);
    assert(SDL_HasEvent(SDL_EVENT_MOUSE_BUTTON_DOWN) && SDL_HasEvent(SDL_EVENT_MOUSE_MOTION));

    // The next latch, before a present: nothing applied twice.
    assert(bw_early_peek_apply(&mouse, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_WHEEL, NULL, count, &a) == 0);

    // The present: the three are skipped, so each was applied exactly once; the queue is drained.
    present(&mouse, &gyro, &a);
    assert(a.downs == 1 && a.ups == 1 && a.wheels == 1);
    assert(mouse.skipped == 3u);
    assert(!SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST));

    // A click that arrives after the latch is applied at the present, as before.
    push(SDL_EVENT_MOUSE_BUTTON_DOWN);
    present(&mouse, &gyro, &a);
    assert(a.downs == 2);

    // Gyro reports: only the gyro is applied; an accelerometer report is left to the present (which ignores it).
    push_sensor(SDL_SENSOR_GYRO);
    push_sensor(SDL_SENSOR_ACCEL);
    push_sensor(SDL_SENSOR_GYRO);
    assert(bw_early_peek_apply(&gyro, SDL_EVENT_GAMEPAD_SENSOR_UPDATE, SDL_EVENT_GAMEPAD_SENSOR_UPDATE, gyro_only,
                               count, &a) == 2);
    assert(a.gyros == 2);
    // The mouse class did not move: gyro reports never mark mouse events as applied.
    push(SDL_EVENT_MOUSE_BUTTON_DOWN);
    present(&mouse, &gyro, &a);
    assert(a.gyros == 2 && a.downs == 3 && gyro.skipped == 2u);

    // A queue fuller than the peek: nothing applied early, the present applies every one.
    for (int i = 0; i < BW_EARLY_PEEK + 20; i++)
        push(i % 2 == 0 ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP);
    assert(bw_early_peek_apply(&mouse, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_WHEEL, NULL, count, &a) == 0);
    const int downs = a.downs, ups = a.ups;
    present(&mouse, &gyro, &a);
    assert(a.downs - downs == (BW_EARLY_PEEK + 20) / 2 && a.ups - ups == (BW_EARLY_PEEK + 20) / 2);

    // An empty queue applies nothing.
    assert(bw_early_peek_apply(&mouse, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_WHEEL, NULL, count, &a) == 0);

    SDL_QuitSubSystem(SDL_INIT_EVENTS);
    SDL_Quit();
    return 0;
}
