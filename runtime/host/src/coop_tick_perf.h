// SPDX-License-Identifier: GPL-3.0-or-later
//
// BlueWake coop tick-perf instrumentation (2026-12-02)
//
// Measures the total wall time spent inside the host-side co-op tick
// (host_coop_sample_impl). The existing BLUEWAKE_COOP_PROFILE_EXCHANGE
// profiler reports the network exchange sub-stage; BLUEWAKE_COOP_ACTOR_INDEX
// profiles the actor-index rebuild. Subtracting both from the total that
// this header reports localises where the rest of the tick time goes
// (the "frame apply" path covered by the coop_actor_* modules, the stderr
// trace volume, and the pig / bomb / movebox inline blocks).
//
// Opt-in: set BLUEWAKE_COOP_PROFILE_TICK=1 before launching BlueWake.exe.
// With the variable unset, every function here is a no-op fast path with
// no clock calls and no allocations.
//
// Usage inside the host coop tick, after any early returns that represent
// "no co-op work ran this retrace":
//
//     COOP_TICK_PERF_SCOPE();
//
// That one line declares a cleanup-attributed local; any later return
// path, including deep errors, triggers the scope end. No change to the
// function's return statements is required.
//
// Output: once per second to stderr, format compatible with the sibling
// [coop-exchange-perf] / [coop-actor-index-perf] traces:
//
//     [coop-tick-perf] slot=N calls=C total_avg_us=... total_max_us=...
//         window_wall_ms=... retraces_this_window=C

#ifndef BLUEWAKE_COOP_TICK_PERF_H
#define BLUEWAKE_COOP_TICK_PERF_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <time.h>
#endif

#if defined(__clang__) || defined(__GNUC__)
#  define BW_COOP_TICK_PERF_HAS_CLEANUP 1
#else
#  define BW_COOP_TICK_PERF_HAS_CLEANUP 0
#endif

// The 1-based player slot used in log lines. Co-op slot state lives in
// coop_client.c; declare it here so a translation unit including this
// header does not need to also include coop_client.h. Translation units
// that do not link coop_client (e.g. the dedicated server) must define
// BLUEWAKE_COOP_TICK_PERF_SLOT_FN to a function of the same signature,
// such as a stub returning 0, BEFORE including this header.
#ifndef BLUEWAKE_COOP_TICK_PERF_SLOT_FN
#  define BLUEWAKE_COOP_TICK_PERF_SLOT_FN bluewake_coop_client_slot
uint8_t bluewake_coop_client_slot(void);
#endif

// Optional one-word label the log lines distinguish host from server by.
// Defaults to "slot" for client builds; server TUs override to "shard" or
// another identifier that matches their scope.
#ifndef BLUEWAKE_COOP_TICK_PERF_LABEL
#  define BLUEWAKE_COOP_TICK_PERF_LABEL "slot"
#endif

// Monotonic nanoseconds. Mirrors the pattern in coop_client.c's
// client_now_ns() so timestamps are comparable across the exchange and
// tick profilers.
static inline uint64_t bw_coop_tick_perf_now_ns(void) {
#if defined(_WIN32)
    static LARGE_INTEGER frequency;
    LARGE_INTEGER ticks;
    if (frequency.QuadPart == 0)
        (void)QueryPerformanceFrequency(&frequency);
    if (frequency.QuadPart == 0 || !QueryPerformanceCounter(&ticks))
        return (uint64_t)GetTickCount64() * 1000000u;
    const uint64_t tick_value = (uint64_t)ticks.QuadPart;
    const uint64_t frequency_value = (uint64_t)frequency.QuadPart;
    return (tick_value / frequency_value) * 1000000000ull +
        ((tick_value % frequency_value) * 1000000000ull) / frequency_value;
#else
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0u;
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
#endif
}

// 3-state cache: -1 unqueried, 0 off, 1 on. Matches coop_client.c style.
// Note: static so each translation unit gets its own copy. The host and
// server are different processes with different stderr streams, so there
// is nothing to share.
static int g_bw_coop_tick_perf_enabled = -1;

static inline bool bw_coop_tick_perf_enabled(void) {
    if (g_bw_coop_tick_perf_enabled < 0) {
        const char* setting =
#if defined(_MSC_VER)
            NULL;
        char buffer[8];
        size_t needed = 0u;
        if (getenv_s(&needed, buffer, sizeof(buffer),
                     "BLUEWAKE_COOP_PROFILE_TICK") == 0 && needed != 0u)
            setting = buffer;
#else
            getenv("BLUEWAKE_COOP_PROFILE_TICK");
#endif
        g_bw_coop_tick_perf_enabled =
            (setting != NULL && strcmp(setting, "1") == 0) ? 1 : 0;
        if (g_bw_coop_tick_perf_enabled != 0)
            fprintf(stderr,
                    "[coop-tick-perf] opt-in total-tick timing enabled\n");
    }
    return g_bw_coop_tick_perf_enabled != 0;
}

// Rolling 1-second window state. One per translation unit that calls
// BEGIN/END, kept static-inline so no .c file is needed.
typedef struct BwCoopTickPerfWindow {
    uint64_t window_start_ns;  // 0 when uninitialised
    uint64_t calls;
    uint64_t total_wall_ns;
    uint64_t total_wall_ns_max;
} BwCoopTickPerfWindow;

static BwCoopTickPerfWindow g_bw_coop_tick_perf_window = {0};

static inline uint64_t bw_coop_tick_perf_begin(void) {
    if (!bw_coop_tick_perf_enabled())
        return 0u;
    return bw_coop_tick_perf_now_ns();
}

static inline void bw_coop_tick_perf_end(uint64_t start_ns) {
    if (start_ns == 0u || !bw_coop_tick_perf_enabled())
        return;
    const uint64_t end_ns = bw_coop_tick_perf_now_ns();
    const uint64_t elapsed_ns = end_ns > start_ns ? end_ns - start_ns : 0u;
    BwCoopTickPerfWindow* w = &g_bw_coop_tick_perf_window;
    if (w->window_start_ns == 0u)
        w->window_start_ns = end_ns;
    w->total_wall_ns += elapsed_ns;
    if (elapsed_ns > w->total_wall_ns_max)
        w->total_wall_ns_max = elapsed_ns;
    ++w->calls;
    if (end_ns - w->window_start_ns < 1000000000ull)
        return;
    const double calls_d = w->calls != 0u ? (double)w->calls : 1.0;
    fprintf(stderr,
        "[coop-tick-perf] " BLUEWAKE_COOP_TICK_PERF_LABEL "=%u calls=%llu "
        "total_avg_us=%.2f total_max_us=%.2f "
        "window_wall_ms=%.3f\n",
        (unsigned)BLUEWAKE_COOP_TICK_PERF_SLOT_FN() + 1u,
        (unsigned long long)w->calls,
        (double)w->total_wall_ns / calls_d / 1000.0,
        (double)w->total_wall_ns_max / 1000.0,
        (double)(end_ns - w->window_start_ns) / 1000000.0);
    memset(w, 0, sizeof(*w));
    w->window_start_ns = end_ns;
}

// Cleanup-attribute glue: a local uint64_t at function scope auto-calls
// end on any exit path (return, break out of enclosing scope, exception).
#if BW_COOP_TICK_PERF_HAS_CLEANUP
static inline void bw_coop_tick_perf_cleanup(uint64_t* start_ns) {
    bw_coop_tick_perf_end(*start_ns);
}
#  define COOP_TICK_PERF_SCOPE()                                           \
    uint64_t _bw_coop_tick_start_ns                                        \
        __attribute__((cleanup(bw_coop_tick_perf_cleanup))) =              \
            bw_coop_tick_perf_begin()
#else
// Fallback for a compiler without the cleanup attribute: callers must
// pair begin() with an explicit end() at every return path. The runtime
// still works; it just does not auto-close. clang 22.1.3 and gcc have
// the attribute, so this branch is dead on the supported toolchain.
#  define COOP_TICK_PERF_SCOPE()                                           \
    const uint64_t _bw_coop_tick_start_ns = bw_coop_tick_perf_begin();     \
    (void)_bw_coop_tick_start_ns
#endif

#endif  // BLUEWAKE_COOP_TICK_PERF_H
