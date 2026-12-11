# Technical plan — Less input delay

## Contents

- [The path from a press to the screen](#the-path-from-a-press-to-the-screen)
  - [Where the game reads the controller](#where-the-game-reads-the-controller)
  - [When SDL's controller state is refreshed](#when-sdls-controller-state-is-refreshed)
  - [After the read](#after-the-read)
- [Where the delay comes from](#where-the-delay-comes-from)
- [Step 1: measure](#step-1-measure)
- [Step 2: refresh the controller before the read](#step-2-refresh-the-controller-before-the-read)
- [Step 2b: the inputs that arrive as events](#step-2b-the-inputs-that-arrive-as-events)
- [Step 3: settings, if the numbers support it](#step-3-settings-if-the-numbers-support-it)
- [Verification](#verification)
- [Risks and open questions](#risks-and-open-questions)

Code references are BlueWake `main` at `32e01570c` (0.13.0) and RecompCore at its pin,
[`d733290f`](https://github.com/chrissotraidis/RecompCore/tree/d733290f1d47acc12a464c77de5e50099b680890).

## The path from a press to the screen

### Where the game reads the controller

The guest runs on the host's main thread (the thread SDL's events belong to). At every emulated retrace (60 a
second) the host, in this order ([`main.c`](../../../runtime/host/src/main.c)):

1. calls `aurora_backend_service_present()` (line 5781), which takes a present the render worker asked for and,
   on Vulkan, pumps SDL's events (below);
2. sleeps in `host_wall_pace()` (line 5799) until the retrace is due in real time (1001/60000 s each);
3. latches the pad in `host_si_latch_pad_poll()` (line 5810): `dol_platform_pad_read()` →
   `aurora_backend_pad_read()` ([`aurora_input.cpp:52`](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/backends/aurora/aurora_input.cpp#L52))
   → Aurora's `PADRead`, which reads SDL's gamepad and keyboard state; the result goes to the SI registers the
   game's `PADRead` takes it from.

### When SDL's controller state is refreshed

`SDL_GetGamepadButton` and `SDL_GetGamepadAxis` return SDL's cached state. SDL updates it only when events are
pumped (`SDL_PumpEvents`, `SDL_PollEvent`, or `SDL_UpdateGamepads`). Aurora pumps:

- at every **present**, once per game frame (30 a second in Wind Waker): `gx_aurora::poll_events()`
  ([`aurora_graphics.cpp:1690`](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/backends/aurora/aurora_graphics.cpp#L1690));
- at every **retrace on Vulkan only**, at most every 8 ms: `service_present` → `aurora_follow_window_size()`
  ([`aurora_graphics.cpp:1428`](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/backends/aurora/aurora_graphics.cpp#L1428))
  → `SDL_PumpEvents()` ([`window.cpp:528`](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/graphics/aurora/lib/window.cpp#L528)),
  which returns early on any other backend (it exists for Vulkan's resize, #325).

```mermaid
sequenceDiagram
    participant P as Player
    participant S as SDL state
    participant H as Host (guest thread)
    participant G as Game
    Note over H: present (game frame N) → poll_events: S refreshed
    P->>S: press (not seen yet)
    Note over H: retrace: service_present (Vulkan: pump → S refreshed)
    Note over H: host_wall_pace sleeps
    H->>S: latch: PADRead reads S
    S-->>G: Direct3D 12 / Metal: state from the last present
    Note over G: game frame N+1 reads the pad, simulates, draws
    Note over H: present (N+1): the first frame that can show it
```

So the state the game gets is:

| Backend (platforms) | Last refresh before the latch | Age of the state at the latch |
| --- | --- | --- |
| Direct3D 12, Metal (Windows, Mac, iPhone, iPad) | the last present | up to a game frame (33 ms), plus the pacing sleep |
| Vulkan (Linux, Steam Deck, Android) | this retrace's `service_present` | the pacing sleep, up to a retrace (16.7 ms) |

### After the read

The game reads the latched pad at the start of its frame, simulates and draws; the display copy asks for a
present. With **Smooth Motion** an in-between picture is presented before each real one (`frame_interp`), so
the real frame reaches the screen at least one display refresh later. With **FIFO** present (vsync, the default
outside Wayland) the swapchain can hold queued frames that each wait for a vblank; Mailbox ("Present without
waiting for the display", `BLUEWAKE_PRESENT_MAILBOX`, or `BLUEWAKE_VSYNC=0`) does not queue. Wind Waker itself
adds two to three frames on a GameCube.

## Where the delay comes from

| Source | Estimated cost | Kind | This plan |
| --- | --- | --- | --- |
| Stale controller state at the latch | Direct3D 12/Metal 0–33 ms (+ sleep); Vulkan 0–16.7 ms | Bug | Step 2 |
| Smooth Motion's in-between frame | ≥ 1 display refresh (16.7 ms at 60 Hz) | Setting | Measure; step 3 |
| FIFO queue | 0 to 2 refreshes | Setting | Measure; step 3 |
| The game's own frames | 2–3 game frames | The game | Out of scope |

None of the estimates is measured yet.

## Step 1: measure

A log switch, `BLUEWAKE_INPUT_LATENCY=1` (off by default; one `[input-latency]` line per press and a summary
every 10 s), in the host:

- **State age at the latch:** at each latch, the time since the last refresh of SDL's state the host can see:
  `service_present` on Vulkan (it pumps), otherwise the last present (`g_present_count` moving). The summary
  gives the median and the 95th percentile.
- **Latch to present:** when a button first shows up at the latch, the time from that latch to each of the next
  three presents (the game's reaction is in one of them; which one depends on the game's frame phase).
- **Settings in the header line:** backend, present mode, Smooth Motion and its rate, the display's refresh.

As written (`runtime/host/src/input_latency.h`, pure and tested by `tests/input_latency_test.c`; wired in
`main.c`): the refreshes it sees are the gamepad refresh before the latch (step 2), `service_present` on Vulkan,
and each game-frame present, timed from the host overlay callback (`desktop_menu.cpp`'s `draw`, inside the frame
just before it is submitted; Aurora pumps right after the submit, so an age measured from a present is overstated
by the submit's time). That callback is the desktop menu's, so presents are timed on Windows, Linux and the Mac,
not on iPhone, iPad or Android; Smooth Motion's in-between frames are drawn by the render worker and are not
counted. Lines: `[input-latency] on: …` once, `[input-latency] press buttons=… latch_to_present_us=a,b,c` per
press (channel 0, the buttons the game gets), and `[input-latency] summary …` every 10 s (latches, age median,
95th percentile and maximum, presses, latch to first present median and 95th percentile).

A scripted press through the virtual pad (no SDL involved) gives the latch-to-present part alone, repeatably.
The end-to-end check is a slow-motion video (thumb and screen in view) on the Steam Deck in Game Mode, as Chris
suggested in #493.

## Step 2: refresh the controller before the read

First version (`354f2e9fb`, measured on the Deck): in `host_si_latch_pad_poll()`, before `dol_platform_pad_read()`,
`SDL_UpdateGamepads()`, on by default with `BLUEWAKE_PAD_REFRESH=0` to turn it off. Replaced by step 2b's pump
under one opt-in switch (below): the pump refreshes the gamepads too (SDL's joystick auto-update is left at its
default), so step 2's numbers carry over.

## Step 2b: the inputs that arrive as events

Before 2b, only gamepads were fresh; the rest reaches the game through SDL's events, which Aurora handles at the
present:

| Input | Path | Fresh at the latch |
| --- | --- | --- |
| Gamepad buttons, sticks, triggers | SDL's cached gamepad state | With the switch |
| Mouse camera motion | `take_fresh_motion` (`mouse_camera.c`) pumps and takes the motion off the queue | Already |
| Keyboard keys mapped to the pad | SDL's live keyboard state, plus Aurora's latch of key events (`PADLatchKeyEvent`) | With the switch (held keys) |
| Mouse buttons, wheel | events → the host's event observer | With the switch |
| Gyro aim | gamepad sensor events → the host's event observer | With the switch |
| Touch controls (iPhone, iPad, Android) | touch events and the overlay | No (its own path, later) |

As written, under one switch, **`BLUEWAKE_INPUT_REFRESH=1`**: Config, "Read input just before the game does",
**off by default** (the owner's choice: an opt-in in the menu), read when BlueWake starts. At the latch:

1. `SDL_PumpEvents()`: SDL's gamepad and keyboard state become current, and new events join the queue.
2. `bluewake_mouse_camera_take_early_events()`: mouse buttons and the wheel (while the camera has the mouse) and
   gyro reports are **peeked**, not taken, and applied through the same code the observer uses
   (`apply_mouse_event`, `gyro_report`). They stay queued for Aurora and the menus.
3. At the present, `observe()` checks each event of those classes once, first thing, and skips the ones already
   applied.

**Keyboard taps.** The plan was to feed key events to Aurora's latch at the pad latch. It would double them:
Aurora feeds the same event to `PADLatchKeyEvent` again at the present, which re-arms the latch after the game saw
the press, a phantom second press. Pumping makes SDL's live keyboard state (`SDL_GetKeyboardState`, which
`PADRead` reads beside the latch) current at the latch, which covers every key held longer than about a retrace
(16.7 ms); a shorter tap still arrives through Aurora's latch at the present, as before. Covering those too would
need Aurora to skip events the host applied (a RecompCore change), not planned unless the numbers show taps late.

**Applying an event once** (`early_events.h`). Events of one class come off the queue in order with timestamps
that never go back, but two can share one (a press and its release from one report). Each class keeps the
timestamp of the last event applied early and how many applied events carry it; at a later latch and at the
present, an event before it, or one of the first that many at it, was already applied. A class not applied at a
latch (the mouse not captured, the menu blocking, or a queue of 256 or more of its events) keeps its mark, so
the present applies those events as before. While a menu is open the guest is held at the present, so no latch
runs.

**Tests.** `tests/early_events_test.c` (the marks, shared timestamps, classes kept apart; the audit workflow,
under sanitizers); `tests/early_events_peek_test.c` against SDL's real queue (applied once at the latch, left
queued, skipped at the present, gyro filtered from other sensors, a full queue left to the present; the Windows
host workflow, and the host CMake beside `mouse_motion_test`); `tests/settings_table_test.cpp` gains the new
switch (under its own "Input" heading after the art fixes, off by default, read at start).

## Step 3: settings, if the numbers support it

If step 1 shows Smooth Motion and FIFO cost what is estimated, propose a single "Least input delay" choice
(Mailbox, Smooth Motion off) in the menu, with its measured cost in its note. Defaults stay as they are unless
the maintainer decides otherwise.

## Verification

- A unit test for the latency log's bookkeeping (age, presses, the summary's percentiles), added to the existing
  host tests.
- Before and after step 2 on the same build settings, on a Linux desktop and the Steam Deck (Game Mode, the
  owner's play settings): state age at the latch and latch to present, with Smooth Motion on and off, FIFO and
  Mailbox.
- Game speed unchanged (retraces a second), and the same pad bytes reach the game in a scripted route.
- A slow-motion video on the Deck before and after.
- Windows (Direct3D 12), where the largest gain is expected: by a tester with the log switch. Done on
  2026-12-11 (one tester, in [Progress](PROGRESS.md#log)): the age at the latch fell from a median of 17.18 ms
  (p95 33.46) to 0.01 ms.

## Risks and open questions

- `SDL_UpdateGamepads()` per retrace costs a device read 60 times a second; expected to be small, to be checked
  in the guest thread's busy time.
- Gamepads on some platforms (iOS's GameController, Android) may update on their own threads; the age there may
  already be lower than the table says. The log will show it.
- Keyboard input (above).
- The pacing sleep: reading the pad after it is already the freshest point; a later read would mean reading
  after the game has started its frame.
