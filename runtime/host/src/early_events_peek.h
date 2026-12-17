// SPDX-License-Identifier: GPL-3.0-or-later
// Applying a class of SDL's queued events at the pad latch without taking them off the queue (early_events.h).
// tests/early_events_peek_test.c drives it against SDL's real queue.
#ifndef BLUEWAKE_EARLY_EVENTS_PEEK_H
#define BLUEWAKE_EARLY_EVENTS_PEEK_H

#include "early_events.h"

#include <SDL3/SDL_events.h>
#include <stdbool.h>
#include <stddef.h>

#define BW_EARLY_PEEK 256

typedef bool (*BwEarlyAcceptFn)(const SDL_Event* event);
typedef void (*BwEarlyApplyFn)(const SDL_Event* event, void* user);

// Peeks the queued events of types first..last and applies, in order, each one this class has not applied yet
// (and that accept takes, when given). The events stay queued. When the queue holds BW_EARLY_PEEK or more of
// them, none is applied: the present gets them all, as without this. Returns how many were applied.
static inline int bw_early_peek_apply(BwEarlyClass* c, Uint32 first, Uint32 last, BwEarlyAcceptFn accept,
                                      BwEarlyApplyFn apply, void* user) {
    SDL_Event events[BW_EARLY_PEEK];
    const int n = SDL_PeepEvents(events, BW_EARLY_PEEK, SDL_PEEKEVENT, first, last);
    if (n <= 0 || n >= BW_EARLY_PEEK)
        return 0;
    int applied = 0;
    bw_early_begin(c);
    for (int i = 0; i < n; i++) {
        if (accept != NULL && !accept(&events[i]))
            continue;
        if (!bw_early_apply(c, events[i].common.timestamp))
            continue;
        apply(&events[i], user);
        applied++;
    }
    return applied;
}

#endif
