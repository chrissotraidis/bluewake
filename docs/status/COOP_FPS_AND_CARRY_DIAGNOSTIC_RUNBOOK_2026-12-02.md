# Co-op FPS and carry-rock diagnostic runbook — 2026-12-02

A single page the next two-PC gameplay session follows to produce the
evidence the current open bugs need. Written after the tick-perf and
carry-rock end-to-end work landed in the same working tree.

## Before you start

- Confirm this working tree's tests pass on the build host:
  `py -3 -m unittest discover -s tests -p "coop_*.py"` must report
  `OK (skipped=22)` across 404 tests. Zero failures.
- Rebuild the Windows targets. New sources since the shipped 11-28
  package: `runtime/host/src/coop_tick_perf.{h,c}`, plus one include
  and one `COOP_TICK_PERF_SCOPE();` line in `main.c`. CMake is updated.
- Repackage with the usual flow and copy the resulting folder to both
  player PCs.

## FPS session — localises the two-client slowdown

1. On the server PC, run `START_SERVER.bat`. Keep the window open.
2. On each player PC, launch the game with every profiler on. If you
   use the drop-in `scripts/windows/coop/PLAYER_PROFILE_ALL.bat` copied
   into the BlueWake folder:

   ```
   PLAYER_PROFILE_ALL.bat 1
   ```

   Otherwise, set the three env vars yourself before invoking
   `PLAYER1.bat`:

   ```
   set BLUEWAKE_COOP_PROFILE_TICK=1
   set BLUEWAKE_COOP_PROFILE_EXCHANGE=1
   set BLUEWAKE_COOP_PROFILE_ACTOR_INDEX=1
   PLAYER1.bat
   ```

3. Play together on the sea for at least 60 seconds in the same scene.
   The stall is reported at ~7 FPS over the sampled sea interval; stay
   in the problematic scene long enough for a few `[coop-tick-perf]`
   lines to print.
4. After the session, run `COLLECT_COOP_LOGS.bat` on each PC.
5. From each client's log pick the per-second summary triplet:

   ```
   [coop-tick-perf] slot=N calls=C total_avg_us=... total_max_us=...
   [coop-exchange-perf] slot=N calls=C ... frame_copy_avg_us=... cache_copy_avg_us=... ...
   [coop-actor-index-perf] calls=C actors_avg=... avg_wall_us=... ...
   ```

6. Compute:

   ```
   frame_apply_avg_us = total_avg_us
                       − (frame_copy_avg_us + cache_copy_avg_us + lock_avg_us)
                       − actor_index_avg_wall_us
   ```

   All three profiles report per-call microseconds. The tick and
   exchange profiles roll over a 1-second window; actor-index rolls
   over 5 seconds. Different window sizes do not change the arithmetic
   — the reported `avg_*_us` numbers are already normalised per call.

   Because the three profiles may print at slightly different retraces
   (their windows roll independently), pick the three lines that are
   closest together in the log — within ~150 ms of each other — to
   keep the three per-call averages comparable. The runbook's decision
   below is robust against a one-window offset as long as the scene
   stays similar.

Decision tree from the number you get:

- **`frame_apply_avg_us` dominates** (say > 60% of `total_avg_us`): the
  coop_actor_* modules and the inline main.c trace blocks are the
  cost. Next iteration: bracket the individual
  `coop_actor_animation` / `coop_actor_lifecycle` /
  `coop_actor_transform` entry points with the same scope-guard
  pattern coop_tick_perf.h uses, or audit the ~1,474 `fprintf(stderr,
  "[coop-…")` sites in main.c for hot-path sites that run every
  retrace regardless of their `_trace_enabled` env gate.
- **Exchange copies dominate**: next iteration proposes a sparse /
  delta encoding for `BlueWakeCoopFrame` or a swap-pointer shared
  mailbox so the 660 KB per-retrace memcpy can become a pointer swap.
- **Actor-index dominates** (unlikely given current numbers): revisit
  `bluewake_coop_actor_index_build`.
- **Nothing dominates and `total_avg_us` is small**: the cost is
  outside the host coop tick. Look at GX drain waits
  (`aurora_graphics.cpp`) and the 33 ms worker-pacing sleep described
  in `COOP_CODE_ONLY_FIXES_2026-11-28.md`.

## Carry-rock session — localises the invisible-stone / camera-jump

1. Same server setup. On each player PC use the trace-carry launcher
   the package already ships:

   ```
   PLAYER1_TRACE_CARRY.bat
   ```

   On the other PC run `PLAYER2_TRACE_CARRY.bat`.

   If your package does not have those two files (older build), you
   can enable the same trace by hand before invoking the regular
   per-slot launcher:

   ```
   set BLUEWAKE_COOP_TRACE_CARRY=1
   PLAYER1.bat
   ```

   The env var name matches a `getenv` site in main.c; the launchers
   above do the same thing plus a stderr redirect to a dated log file.
2. Have P1 pick up a DRC stone, run around visibly, throw it. P2
   watches without picking up anything. Keep it to one grab/throw
   cycle to keep the trace short and readable.
3. Collect both logs with `COLLECT_COOP_LOGS.bat`.
4. In P1's log you should see, in order:
   - `[coop-carry-trace] authority-frame local-player=1 …` (grab)
   - `[coop-carry-trace] player=1 released held-process=…` (release)
   - `[coop-carry-trace] owner-post-release process=… pos=(…) speed=(…) speedF=… status=…` (several lines over ~1 s)
5. In P2's log you should see:
   - `[coop-carry-draw] carryable-J3DModel-entry actorId=…`
   - `[coop-carry-draw] DRCSTONE-dispatch actorId=… carrier=1 status=…`
   - `[coop-carry-cull] remote-drcstone-draw-state status-before=… draw-status=… cull-before=… event0310=1`

If P2's log is missing the DRCSTONE-dispatch line but P1's
authority-frame fires, carrier identity is lost between publish and
peer draw — suspect lives in the server reconciler (see the server-
persistence integration tests in `tests/coop_server_*`).

If both logs look correct but the model is still invisible on P2, the
suspect is the matrix path
(`host_coop_remote_carryable_visual_refresh_begin`); the next
iteration adds a probe around the matrix write and compares against
the retail `daThrowstone_c::_draw` offsets.

The camera jump is almost always the owner-post-release `speed_f_bits`
staying at 0 for one retrace; the trace above will show that directly.

## What to send back for the next iteration

Either paste back here or attach the session log excerpt starting from
the `[coop-*-perf]` triplet (FPS run) or the full `[coop-carry-*]`
sequence (carry run). A full 30-second window of each is enough; do
not paste entire session logs, they contain local paths.

Anything mentioned in this doc is already wired in the working tree
and passing source tests. Nothing here needs new code before the
gameplay session.
