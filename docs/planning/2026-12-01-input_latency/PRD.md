# PRD — Less input delay

## Contents

- [Why](#why)
- [What changes for players](#what-changes-for-players)
- [Not in scope](#not-in-scope)
- [Success](#success)
- [Where it stands (2026-12-01)](#where-it-stands-2026-12-01)

## Why

[#493](https://github.com/chrissotraidis/bluewake/issues/493): a player finds BlueWake's input delay higher than
other GameCube PC ports (Dusklight), with Smooth Motion off as well. BlueWake has no way to measure it, so neither
the player nor a maintainer can say how much delay there is, where it comes from, or whether a change helped.

Reading the input path (the [technical plan](TECH_PLAN.md)) found one likely cause that is a bug, not a
setting: on Direct3D 12 and Metal (Windows, Mac, iPhone, iPad) the controller state the game reads at each
retrace is the state SDL saw at the last present, up to one game frame (33 ms at Wind Waker's 30 FPS) earlier.
On Vulkan (Linux, Steam Deck, Android) it is refreshed at each retrace, but before the pacing sleep, so it can
still be up to a retrace (16.7 ms) old.

## What changes for players

1. **Measured delay.** A log switch that reports, for each button press, how long it took to reach the game and
   how long until the first frame drawn after it was presented, so a player's report carries numbers and each
   setting's cost can be measured.
2. **Fresher input, as an opt-in.** A switch in the menu (Config, "Read input just before the game does", off
   by default) reads the controller, the keyboard, mouse buttons and gyro aim right before the game takes them,
   on every platform. Nothing else about input changes: the same buttons, sticks, bindings, mouse camera and
   touch controls. Touch controls are not covered yet.
3. **Later, if the numbers support it:** a clearer choice in the menu between the smoothest picture and the
   least delay (Smooth Motion and presenting without waiting for the display already exist as separate
   switches).

## Not in scope

- The game's own delay: Wind Waker runs at 30 FPS and takes two to three frames from a press to the screen on a
  GameCube. Run-ahead or other ways under that floor are a separate, much larger project.
- Changing defaults (vsync, Smooth Motion, present mode) without measurements and the maintainer's decision.
- The display's own delay (TV game modes, monitors' processing).

## Success

- The log switch reports the delay per press on Linux and the Steam Deck (and on Windows when a tester runs it).
- With the fix, the controller state's age at the game's read drops on every platform: on Windows to about the
  time it takes to read the pad, from up to a game frame; on the Deck by the pacing sleep. Measured before and
  after on the same build settings.
- A slow-motion video on the Deck (press to Link moving) agrees with the logged numbers within a display frame.
- No change in game speed (retraces a second) or in what the game does with the input.

## Where it stands (2026-12-01)

- The switch and the log are written and tested; the gamepad part was measured on a Steam Deck. See [progress](PROGRESS.md).
