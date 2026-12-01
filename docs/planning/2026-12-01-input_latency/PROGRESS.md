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
