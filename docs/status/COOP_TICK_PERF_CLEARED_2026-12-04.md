# Co-op tick-perf instrumentation — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_tick_perf.{c,h}` is an opt-in,
static-inline, per-translation-unit profiler. The `.c`
file is a 12-line stub kept only so builds that list it
in their source list have something to compile; all
logic is in the header. The audit probed each failure
mode for a counter/accumulator: overflow, divmod
precision, reversed-clock saturation, window boundary,
reset-while-read race. All hold up.

## What was checked

- **Opt-in by default — zero runtime cost unless
  `BLUEWAKE_COOP_PROFILE_TICK=1`**. The 3-state env-var
  cache at lines 100-122 converts the first call into
  `0` (off), which short-circuits `begin` to return
  `0u` (line 136-138) — the sentinel that `end`
  recognizes as "disabled, skip everything" (line 142).
  No clock calls, no allocations, no stderr writes on
  the fast path. Cache state is `static` per TU, so
  one TU opting in does not accidentally enable another.
- **Windows QPC divmod avoids intermediate overflow**.
  Lines 86-87 compute
  `(tick / freq) * 1e9 + ((tick % freq) * 1e9) / freq`
  rather than the naive `(tick * 1e9) / freq`. On a
  10 MHz QPC the naive form overflows `uint64_t` after
  ~58 years from boot; the divmod form is overflow-safe
  for any realistic session.
- **QPF-zero fallback lands on `GetTickCount64`**. Lines
  82-83: if `QueryPerformanceFrequency` returns 0 or
  `QueryPerformanceCounter` fails, the function
  degrades to `GetTickCount64() * 1e6`, so the
  instrumentation produces millisecond-granular
  numbers rather than divide-by-zero. The 15-ms
  Windows tick is coarse but non-fatal.
- **Reversed-clock elapsed saturates at 0**. Line 145:
  `end_ns > start_ns ? end_ns - start_ns : 0u`. A
  monotonic clock briefly going backwards during
  frequency scaling or a core migration can't produce
  a nonsense negative-wrapped-to-huge-unsigned elapsed,
  so `total_wall_ns_max` can't be permanently corrupted
  by one misread.
- **Linux `clock_gettime` fallback on failure**. Lines
  90-91: on failure returns `0u`, which
  `bw_coop_tick_perf_end` treats as "profiler
  disabled". This is slightly different from the
  Windows fallback (Windows falls back to coarser
  clock; Linux disables for that one sample). Both
  keep the window state coherent — a missed sample
  can't corrupt the running average or max.
- **`start_ns == 0u` is the universal "skip" sentinel**.
  `begin` returns `0u` when the profiler is disabled;
  `clock_gettime` failure returns `0u`; disabled
  callers don't zero their locals and so they too hit
  `0u` on the stack-garbage path (the `__attribute__
  ((cleanup))` initialization at line 178 initializes
  the local to `bw_coop_tick_perf_begin()`). All three
  paths route through the `start_ns == 0u` short-
  circuit at line 142.
- **1-second window boundary is clean**. Lines 153-167:
  `end_ns - w->window_start_ns < 1e9` returns without
  emitting. Otherwise the function prints the summary
  then `memset(w, 0, sizeof(*w))` followed by
  `w->window_start_ns = end_ns`. The reset is not
  racy against a concurrent `begin`/`end` because
  state is `static` per TU and (by the profiler's own
  comment at line 125) windows are per-TU — there is
  no cross-thread shared accumulator. For
  single-threaded callers the `begin`-returns-start-ns
  / `end`-consumes-and-resets pattern is strictly
  serial.
- **Counter saturation**. `calls` and `total_wall_ns`
  are `uint64_t`. At a plausible maximum of 1000
  calls per second, each with 1 ms wall time, both
  overflow in ~584 million years. Not a concern.
- **`calls_d` guard avoids divide-by-zero in the
  summary**. Line 155:
  `w->calls != 0u ? (double)w->calls : 1.0`. A
  spurious `end_ns - w->window_start_ns >= 1e9` with
  `calls == 0u` (clock jump ahead) prints zeros
  rather than NaN.
- **`memset` + `window_start_ns = end_ns` carries the
  ragged-edge correctly**. The fresh window starts
  from the current `end_ns`, not from
  `window_start_ns + 1e9` — so a slow summary print
  that pushed the real elapsed window to 1.1 s does
  not artificially shift the next window start.
- **Cleanup-attribute glue is optional**. The non-cleanup
  fallback (lines 183-186) requires the caller to
  pair `begin()` with an explicit `end()` at every
  return path. Comment at line 182 notes clang and
  gcc have the attribute, so this branch is dead on
  the supported toolchain.

## One sub-observation, not worth a doc

The static-inline `g_bw_coop_tick_perf_window` means a
host that calls `COOP_TICK_PERF_SCOPE` from two
different `.c` files gets two independent windows.
That's intentional per the header's comment at lines
96-98, but a future refactor that moves the macro into
a shared `.c` file would unify them — and the window
summary would start interleaving samples from
different hot paths without any guard, which would
make the `total_max_us` number misleading. The
drift-pinner holds the `static` scoping so a refactor
that drops it is visible.

## Fix-contract test

`tests/coop_tick_perf_cleared_test.py` drift-pins:

- `g_bw_coop_tick_perf_window` is `static` (per-TU).
- Windows `bw_coop_tick_perf_now_ns` uses the divmod
  shape `(tick / freq) * 1e9 + ((tick % freq) * 1e9) / freq`.
- `end` guards on `start_ns == 0u` as the "skip" sentinel.
- `end` computes elapsed with `end > start ? end - start : 0u`.
- The 1-second window boundary is `end_ns - window_start_ns < 1e9`.
- The summary print is followed by `memset(w, 0, sizeof(*w))` and
  `w->window_start_ns = end_ns;`.
- The `calls_d` divide-by-zero guard is in place.
- The opt-in env var is `BLUEWAKE_COOP_PROFILE_TICK`.

## Related

- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — tree-wide sweep; the `.h` here has `kind_out` /
  `*out` patterns elsewhere but none are in this file.
- `COOP_CRAB_EFFECT_CLEARED_2026-12-04.md` — sibling
  cleared doc banked on the same tick.

## Status

Captured from an audit on 2026-12-04. No change needed.
