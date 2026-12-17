# Progress — Less input delay

## Contents

- [Log](#log)

## Log

- 2026-12-01: the owner asked for less input delay. Input path read on `main` at 0.13.0 (`32e01570c`) and
  RecompCore at its pin (`d733290f`): the game's pad is latched at each retrace after the pacing sleep, but SDL's
  controller state is refreshed only at presents (once per game frame), plus at each retrace on Vulkan before the
  sleep. Smooth Motion and FIFO present add their own delay. Plan written (measure, refresh the controller right
  before the latch, then settings if the numbers support it), cross-referenced to
  [#493](https://github.com/chrissotraidis/bluewake/issues/493). Nothing built or measured yet. The owner
  approved the measurement and the fix in one draft PR, and the desktop build for it.
- 2026-12-01: steps 1 and 2 written: `input_latency.h` (the bookkeeping) with `tests/input_latency_test.c`
  (passes under the sanitizers; added to the audit workflow), the `BLUEWAKE_INPUT_LATENCY` log and the
  `SDL_UpdateGamepads()` refresh before the latch in `main.c` (on by default, `BLUEWAKE_PAD_REFRESH=0` for the
  before runs), and the present hook in `desktop_menu.cpp`. Not built yet.
- 2026-12-01: the owner asked whether non-gamepad inputs are covered. Mapped each input's path (step 2b in the
  technical plan): gamepads by step 2, mouse camera motion already fresh, keyboard, mouse buttons, gyro and touch
  not. The owner kept the order: measure step 2 first, then step 2b in this PR.
- 2026-12-01: built (`354f2e9fb450`, a full build; no warnings from the new code). First measurement on the owner's
  Steam Deck in Game Mode (Vulkan, docked: DP-1 connected), `render_bench` paced, four states from
  `2026-11-24-twelve` (Outset, a play state, rainy Windfall, Dragon Roost Cavern's ash), 1800 retraces each, two
  runs each of refresh off (A, `BLUEWAKE_PAD_REFRESH=0`) and on (B), interleaved A/B/B/A. The bench turns Smooth
  Motion off for its runs and nobody pressed anything, so only the state's age at the latch was measured:

  | Scene | Age, refresh off: median / p95 / max (ms) | Age, refresh on: median / p95 / max (ms) |
  | --- | --- | --- |
  | Outset | 0.11 / 3.45 / 7.38 | 0.02 / 0.03 / 0.10 |
  | Play state | 0.11 / 7.58 / 12.26 | 0.02 / 0.03 / 0.07 |
  | Rainy Windfall | 2.81 / 8.46 / 10.73 | 0.02 / 0.03 / 0.08 |
  | DRC ash | 3.73 / 8.58 / 11.13 | 0.02 / 0.03 / 0.06 |

  (Median and p95: the middle 10-second window's; max: the largest in any window.) Speed unchanged: 29.95 to 29.96
  game frames a second in every run, busy and GPU time within run-to-run noise. The pad is latched about 120 times
  a second, twice a retrace (the retrace's latch after the pacing sleep and a second one not yet traced; the
  SI poll register write is the likely one), and about half the "off" latches come right after a pump: the median understates what the game's read sees; the
  p95 and max are the pacing sleep. On the Deck (Vulkan) the gain is therefore up to about 12 ms at a press, a few
  ms typical. Not yet measured: presses (latch to present), Smooth Motion on, Direct3D 12 or Metal (the larger
  case). Results in `results/2026-12-01-input-latency-deck` (local).
- 2026-12-01: the owner asked for Windows test instructions with results posted to the PR: the description now
  has a "Testing on Windows" section (check out the PR, build with one's own disc, two 2-minute runs with a
  controller, fix off then on, `BLUEWAKE_INPUT_LATENCY=1`, a PowerShell line that prints the log lines) and a
  Windows results table filled from testers' comments. The owner will run it; work goes on meanwhile.
- 2026-12-01: the owner chose to do step 2b up front, behind one switch that lets testers compare before and
  after, as an **opt-in in the menu** (Config, "Read input just before the game does", `BLUEWAKE_INPUT_REFRESH=1`,
  off by default; it replaces `BLUEWAKE_PAD_REFRESH`, which was on by default). Keyboard: pumping at the latch
  (held keys) rather than feeding Aurora's key latch (which would double a press). Mouse buttons, the wheel and
  gyro: peeked and applied at the latch, skipped at the present (`early_events.h`, `early_events_peek.h`).
  Writing the queue test found a flaw in the first version of the skipping (two events with one timestamp: the
  second would have been lost); fixed by counting the events at the last timestamp. Tests: `early_events_test`
  and `early_events_peek_test` (pass locally, the second against the build's SDL 3 under sanitizers), the
  existing `mouse_motion_test` and `settings_table_test` (with the new row) pass. `main.c` and `mouse_camera.c`
  compile cleanly with the build's flags. Not built or measured yet.
- 2026-12-01: built `9d0d5d5f5` (host only, over the first build). Measured the switch off (A) and on (B) on the
  Steam Deck (Game Mode, docked) and the Linux desktop (X11, on screen), same states and runs as before. Age of
  SDL's state at the latch, median / p95 / max in ms:

  | Scene | Deck off | Deck on | Desktop off | Desktop on |
  | --- | --- | --- | --- | --- |
  | Outset | 0.11 / 3.60 / 7.91 | 0.02 / 0.03 / 0.15 | 8.27 / 11.26 / 12.71 | 0.00 / 0.00 / 0.01 |
  | Play state | 0.10 / 7.88 / 12.13 | 0.02 / 0.03 / 0.08 | 9.60 / 12.63 / 15.31 | 0.00 / 0.00 / 0.01 |
  | Rainy Windfall | 3.37 / 8.52 / 9.71 | 0.02 / 0.03 / 0.06 | 9.84 / 12.34 / 12.75 | 0.00 / 0.00 / 0.02 |
  | DRC ash | 3.83 / 8.27 / 11.44 | 0.02 / 0.03 / 0.09 | 11.52 / 13.28 / 15.03 | 0.00 / 0.00 / 0.02 |

  29.88 to 29.97 game frames a second everywhere; busy and GPU time unchanged. Nobody pressed anything, so the
  per-press lines and the mouse and gyro paths stayed idle (no events applied early); Smooth Motion was off.
  The PR description now carries these and waits for a Windows tester. Results in
  `results/2026-12-01-input-refresh-deck` and `-desktop` (local).
- 2026-12-01: the test build on the owner's Deck as the launcher (log on, switch in the menu). The owner played
  five short sessions, Smooth Motion on: off 3 (26 presses), on 2 (36 presses). Age at the latch: off median 0.80
  ms, p95 6.02, largest 36.1 (a window after a save state loaded; 23.0 just after boot); on 0.02 / 0.03 / 0.09.
  Latch to the 1st / 2nd / 3rd present after a press (median): off 4.9 / 41.6 / 75.3 ms, on 3.1 / 37.0 / 72.1
  (unchanged by design: the switch acts before the latch). Logs in `results/2026-12-01-input-refresh-deck-play`
  (local).
- 2026-12-01: the owner on the switch: "very subtle on the Deck; sometimes I feel the difference, sometimes
  not; more demanding scenes make the difference more noticeable." A likely reason, not yet measured: the pump at
  each retrace on Vulkan is throttled to once every 8 ms, and in demanding scenes retraces come in bursts as the
  game catches up, so latches in a burst read older state (the largest ages were after boot and a state load).
  Worth a heavy-scene run with the per-window ages beside `[perf]` rates. The test build stays on the Deck.
- 2026-12-11: the first Windows result, posted on the PR by pdale-boop: RTX 5070 Ti, Direct3D 12, Windows 11
  (build 26300), a 200 Hz display, windowed, FIFO, Smooth Motion on, an Xbox controller, this PR's head merged
  onto `main` of December 1; one run of 1.5 to 2 minutes with the switch off, then one with it on. Age at the
  latch, median / p95 / max: off 17.18 / 33.46 / 57.32 ms, on 0.01 / 0.01 / 0.19 ms. The "off" maximum leaves
  out the first window after boot (1.0 s) and one where the game stood still for about 40 seconds while another
  window had the focus. Latch to the 1st / 2nd / 3rd present after a press (median): off 16.76 / 50.16 / 83.65
  ms, on 16.68 / 50.14 / 83.31 ms (unchanged, as on the Deck). 600 retraces every 10 seconds in both runs. The
  tester: "It felt a little snappier." This is what the plan predicted for Direct3D 12: the state waits up to a
  game frame (33 ms) for the next present, and the switch removes that wait.
- 2026-12-11: the maintainer asked for a rebase onto `main` so the PR can go into 0.14.0. Rebased onto
  `d9dd82208`. Three files conflicted: the Windows host workflow's test list, the settings table and its test.
  `main` had put the art fixes' switch, under a "Fixes" heading, right after "Faster effects mask", where this
  PR's switch sat, and its test pins that place. The owner chose to put "Read input just before the game does"
  after the art fixes under a heading of its own, "Input"; `main`'s asserts are untouched and this PR's own
  assert for the switch follows it there. `settings_table_test`, `settings_file_test`, `input_latency_test` and
  `early_events_test` pass locally under the sanitizers.
