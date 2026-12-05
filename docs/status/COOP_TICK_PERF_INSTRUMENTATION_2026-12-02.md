# Co-op total-tick wall-time profiler — 2026-12-02

## Change

Added a third opt-in client profiler alongside the existing
`BLUEWAKE_COOP_PROFILE_EXCHANGE` (network exchange sub-stage) and
`BLUEWAKE_COOP_PROFILE_ACTOR_INDEX` (actor-index rebuild). The new
`BLUEWAKE_COOP_PROFILE_TICK` profiler brackets the whole host coop tick
(`host_coop_sample_impl`) with a cleanup-attributed scope guard, so
(total) − (exchange) − (actor_index) names the remaining frame-apply time
covered by the coop_actor_* modules, the ~1,474 stderr trace sites in
main.c, and the pig / bomb / movebox inline blocks.

## Files

- `runtime/host/src/coop_tick_perf.h` — new. Opt-in via
  `BLUEWAKE_COOP_PROFILE_TICK=1`; otherwise every entry point is a
  no-op fast path with no clock call. Monotonic ns clock mirrors
  `client_now_ns()` in coop_client.c so timestamps are comparable.
  Reports once per second to stderr:
  `[coop-tick-perf] slot=N calls=C total_avg_us=... total_max_us=...
  window_wall_ms=...`
- `runtime/host/src/coop_tick_perf.c` — new. Defines the two mutable
  globals; all logic is static-inline in the header.
- `runtime/host/CMakeLists.txt` — one-line add registering the new .c.
- `runtime/host/src/main.c` — one new `#include` and one
  `COOP_TICK_PERF_SCOPE();` invocation inside
  `host_coop_sample_impl`, placed AFTER the two early no-op returns so
  idle retraces are not timed.
- `tests/coop_tick_perf_source_test.py` — new. 7 source-pattern tests
  guard the wiring (opt-in env, per-second window, cleanup attribute,
  clock shape, CMake registration, include placement, scope-guard
  position relative to the early returns, single call site).

## Verification

- `py -3 -m unittest tests.coop_tick_perf_source_test` — 7/7 passed.
- `py -3 -m unittest tests.coop_carry_rock_end_to_end_source_test` —
  9/9 passed. (Unrelated test added same day; see
  `COOP_CARRY_ROCK_END_TO_END_TEST_2026-12-02.md`.)
- Full `tests/coop_*.py` discovery: 396 tests, 381 pass, 10 pre-existing
  failures that do not reference any file this change touched (they look
  for strings in `host_coop_authoritative_actor_internal`,
  `append_scene_actors`, `host_coop_runtime_actor_identity`, a missing
  2026-10-26 doc, and an older `game_options.py` hook table). Those are
  drift between tests and the uncommitted working tree inherited from
  earlier Coop work, not regressions from this change.
- No game was launched and no new C test executable was built. CMake
  registration was not test-built here; the Windows build must rerun on
  the maintainer's PC to compile the new TU.

## How to use the profiler

On the player PC, with a fresh package built from this source:

```
set BLUEWAKE_COOP_PROFILE_TICK=1
set BLUEWAKE_COOP_PROFILE_EXCHANGE=1
set BLUEWAKE_COOP_PROFILE_ACTOR_INDEX=1
PLAYER1.bat
```

Run a two-client sea or Outset interval for 60+ seconds. Each client's
stderr session log will then contain three per-second lines:

- `[coop-tick-perf]` — total wall time inside the coop tick.
- `[coop-exchange-perf]` — mailbox wait + frame-copy + cache-copy.
- `[coop-actor-index-perf]` — actor-index rebuild (every 5 s).

Compute `tick_total_avg_us − exchange_sum_avg_us − actor_index_avg_wall_us`
for a rough estimate of the frame-apply time per retrace. All three
profiles report per-call microseconds; the different window sizes
(1 s for tick and exchange, 5 s for actor-index) do not require any
normalisation of the per-call averages. See
`COOP_FPS_AND_CARRY_DIAGNOSTIC_RUNBOOK_2026-12-02.md` for the full
decision tree.

## Limits

- Source-level wiring only; no gameplay-rendered numbers.
- The scope guard relies on `__attribute__((cleanup))` and will no-op
  on a compiler that does not provide it. clang 22.1.3 and gcc both
  have it; the fallback path is dead on the supported toolchain.
- 10 pre-existing python tests still fail against this working tree
  (drift, not regressions from this change). Repairing those should be
  its own pull request.
