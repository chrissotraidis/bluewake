// SPDX-License-Identifier: GPL-3.0-or-later
// Input delay bookkeeping for BLUEWAKE_INPUT_LATENCY=1 (docs/planning/2026-12-01-input_latency).
//
// The host latches the game's pad at every retrace (host_si_latch_pad_poll) from SDL's cached controller
// state. That state is refreshed only when SDL's events are pumped: at a present, at each retrace on Vulkan
// (service_present), and, with the fix, right before the latch. This records, in nanoseconds of one
// monotonic clock:
//   - the state's age at each latch: the latch's time minus the last refresh's;
//   - for each new press seen at a latch, the time from that latch to each of the next IL_PRESENTS presents
//     (the game's reaction is drawn in one of them).
// Pure: the caller passes the times and prints; tests/input_latency_test.c drives it.
#ifndef BLUEWAKE_INPUT_LATENCY_H
#define BLUEWAKE_INPUT_LATENCY_H

#include <stdint.h>
#include <string.h>

#define IL_SAMPLES 2048u // ages and press-to-present times kept per summary window
#define IL_PENDING 8u    // presses waiting for their presents
#define IL_PRESENTS 3u   // presents timed after each press

typedef struct {
    uint64_t latch_ns;
    uint16_t buttons;                  // the newly pressed buttons
    uint32_t presents;                 // presents seen so far
    uint32_t to_present_us[IL_PRESENTS];
} IlPress;

typedef struct {
    uint64_t last_refresh_ns;
    uint16_t last_buttons;
    uint32_t ages_us[IL_SAMPLES];
    uint32_t n_ages;
    uint32_t first_us[IL_SAMPLES]; // latch to the first present, per press
    uint32_t n_first;
    IlPress pending[IL_PENDING];
    uint32_t n_pending;
    uint32_t dropped; // presses not timed: more than IL_PENDING waiting
} InputLatency;

static inline uint32_t il_us(uint64_t later_ns, uint64_t earlier_ns) {
    if (later_ns <= earlier_ns)
        return 0u;
    const uint64_t us = (later_ns - earlier_ns) / 1000u;
    return us > UINT32_MAX ? UINT32_MAX : (uint32_t)us;
}

static inline void il_init(InputLatency* il) { memset(il, 0, sizeof *il); }

// SDL's controller state was refreshed at now_ns.
static inline void il_note_refresh(InputLatency* il, uint64_t now_ns) {
    if (now_ns > il->last_refresh_ns)
        il->last_refresh_ns = now_ns;
}

// The pad was latched at now_ns with these buttons. Returns the state's age in microseconds (UINT32_MAX
// before the first refresh, not recorded); a button down now and not at the last latch starts a press.
static inline uint32_t il_note_latch(InputLatency* il, uint64_t now_ns, uint16_t buttons) {
    uint32_t age = UINT32_MAX;
    if (il->last_refresh_ns != 0u) {
        age = il_us(now_ns, il->last_refresh_ns);
        if (il->n_ages < IL_SAMPLES)
            il->ages_us[il->n_ages++] = age;
    }
    const uint16_t pressed = (uint16_t)(buttons & ~il->last_buttons);
    il->last_buttons = buttons;
    if (pressed != 0u) {
        if (il->n_pending < IL_PENDING) {
            IlPress* p = &il->pending[il->n_pending++];
            memset(p, 0, sizeof *p);
            p->latch_ns = now_ns;
            p->buttons = pressed;
        } else {
            il->dropped++;
        }
    }
    return age;
}

// A frame was presented at now_ns. Each waiting press gets this present's time; a press that has seen
// IL_PRESENTS presents is finished and copied to done (up to max_done). Returns how many finished.
static inline uint32_t il_note_present(InputLatency* il, uint64_t now_ns, IlPress* done, uint32_t max_done) {
    uint32_t finished = 0u, kept = 0u;
    for (uint32_t i = 0; i < il->n_pending; ++i) {
        IlPress p = il->pending[i];
        if (p.presents < IL_PRESENTS)
            p.to_present_us[p.presents++] = il_us(now_ns, p.latch_ns);
        if (p.presents == 1u && il->n_first < IL_SAMPLES)
            il->first_us[il->n_first++] = p.to_present_us[0];
        if (p.presents >= IL_PRESENTS) {
            if (finished < max_done)
                done[finished] = p;
            finished++;
        } else {
            il->pending[kept++] = p;
        }
    }
    il->n_pending = kept;
    return finished < max_done ? finished : max_done;
}

// The pct-th percentile (0..100, nearest rank) of n values; sorts v in place. 0 for no values.
static inline uint32_t il_percentile(uint32_t* v, uint32_t n, uint32_t pct) {
    if (n == 0u)
        return 0u;
    for (uint32_t i = 1; i < n; ++i) { // insertion sort: a window holds at most IL_SAMPLES
        const uint32_t x = v[i];
        uint32_t j = i;
        for (; j > 0 && v[j - 1] > x; --j)
            v[j] = v[j - 1];
        v[j] = x;
    }
    if (pct >= 100u)
        return v[n - 1];
    uint32_t rank = (pct * n + 99u) / 100u; // nearest rank, 1-based
    if (rank == 0u)
        rank = 1u;
    return v[rank - 1];
}

// Starts the next summary window (pending presses and the last refresh carry over).
static inline void il_window_reset(InputLatency* il) {
    il->n_ages = 0u;
    il->n_first = 0u;
    il->dropped = 0u;
}

#endif
