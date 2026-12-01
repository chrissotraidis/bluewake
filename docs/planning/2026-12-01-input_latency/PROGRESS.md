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
