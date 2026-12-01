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

In `host_si_latch_pad_poll()`, before `dol_platform_pad_read()`, call `SDL_UpdateGamepads()`: it updates SDL's
gamepad state from the devices without taking events off the queue, so Aurora's `poll_events` still handles
every event (window, keyboard, menus) at the present as it does now. The guest thread is the thread that pumps
SDL's events, so this is the thread SDL expects. BlueWake's host only: no RecompCore change.
It is on by default; `BLUEWAKE_PAD_REFRESH=0` turns it off, for the before-and-after runs on one build.

What it doesn't cover: keyboard input reaches Aurora's `PADRead` through key events (`PADLatchKeyEvent` in
`process_event`), so a keyboard player's presses still wait for a pump that dispatches events. Whether to also
dispatch events at the latch (`poll_events` at each retrace, with its window and menu handling) is a separate
decision, after step 1's numbers for the keyboard.

## Step 2b: the inputs that arrive as events

After step 2 is measured (the owner's order, 2026-12-01). Step 2 covers gamepads only; the rest reaches the game
through SDL's events, which Aurora handles at the present:

| Input | Path | Fresh at the latch |
| --- | --- | --- |
| Gamepad buttons, sticks, triggers | SDL's cached gamepad state | Step 2 |
| Mouse camera motion | `take_fresh_motion` (`mouse_camera.c`) pumps and takes the motion off the queue | Already |
| Keyboard keys mapped to the pad | key events → Aurora's `PADLatchKeyEvent` in `process_event` | No |
| Mouse buttons, wheel | events → the host's event observer | No |
| Gyro aim | gamepad sensor events → the host's event observer | No |
| Touch controls (iPhone, iPad, Android) | touch events and the overlay | No |

The mouse camera's fix is the pattern: at the latch, pump, and apply the input events early. Keyboard: peek the
key events (left on the queue, so the menus still get them at the present) and call `PADLatchKeyEvent`, after
checking that latching a key twice is harmless. Gyro and mouse buttons: run the host's observers on those events
at the latch. Touch: its own path, last. Measured with the same log, and kept apart from step 2 if it causes
trouble (event order, the menus, an event seen twice).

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
- Windows (Direct3D 12), where the largest gain is expected: by a tester with the log switch.

## Risks and open questions

- `SDL_UpdateGamepads()` per retrace costs a device read 60 times a second; expected to be small, to be checked
  in the guest thread's busy time.
- Gamepads on some platforms (iOS's GameController, Android) may update on their own threads; the age there may
  already be lower than the table says. The log will show it.
- Keyboard input (above).
- The pacing sleep: reading the pad after it is already the freshest point; a later read would mean reading
  after the game has started its frame.
