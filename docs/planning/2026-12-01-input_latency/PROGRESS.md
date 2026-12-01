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
