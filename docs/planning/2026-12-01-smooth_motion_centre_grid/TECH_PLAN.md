# Technical plan — Smooth Motion's cost in busy scenes

## Contents

- [What was measured first](#what-was-measured-first)
- [The loop](#the-loop)
- [The grid](#the-grid)
  - [Why it picks the same copy](#why-it-picks-the-same-copy)
  - [When the old loop is kept](#when-the-old-loop-is-kept)
- [Switches](#switches)
- [Tests](#tests)
- [Results](#results)
  - [The same picks](#the-same-picks)
  - [The same pictures](#the-same-pictures)
  - [Speed, CPU and GPU](#speed-cpu-and-gpu)
  - [Why the game gains so little](#why-the-game-gains-so-little)
- [Step 2: in-between frames take the real frame's sun shadow map](#step-2-in-between-frames-take-the-real-frames-sun-shadow-map)
  - [What a frame does now](#what-a-frame-does-now)
  - [The reuse](#the-reuse)
  - [What can differ in the picture](#what-can-differ-in-the-picture)
  - [The switch and its test](#the-switch-and-its-test)
  - [Step 2's results](#step-2s-results)
- [Both steps against the original](#both-steps-against-the-original)
- [What would help more](#what-would-help-more)

Code references are RecompCore at BlueWake's pin before this change,
[`d733290f`](https://github.com/chrissotraidis/RecompCore/tree/d733290f1d47acc12a464c77de5e50099b680890). The
change is [RecompCore#72](https://github.com/chrissotraidis/RecompCore/pull/72).

## What was measured first

The owner's five save slots, each run 40 s in Game Mode on the Deck with the owner's build and settings (2×,
Smooth Motion on, docked at 1080p), then again with one setting changed. Retraces a second, median (60 is full
speed):

| State | Play | 1× | Sun shadows off | Smooth Motion off |
| --- | --- | --- | --- | --- |
| Slot 1, sea by the Fortress | 48.7 | 53.9 | 52.0 | 59.0 |
| Slot 2, Hyrule | 46.2 | 59.9 | 59.9 | 59.9 |
| Slot 3, sea by the Fortress | 48.5 | | | |
| Slot 4, Dragon Roost Cavern | 52.6 | 59.9 | 59.7 | 59.9 |
| Slot 5, Tower of the Gods | 59.9 | | | |

Slot 1 under `perf` (20 s, user space, share of one core): game thread 98 %, GX worker 76 %, Smooth Motion's
helper 40 %, render worker 38 %. Of the helper's samples 87 % fall in `frame_interp::blend_draw`, and nearly all of
those in one loop inlined into it (below).

## The loop

`match_draw()` ([frame_interp.cpp:1945–1985](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/graphics/aurora/lib/gfx/frame_interp.cpp#L1945-L1985)) pairs a draw with its copy in the frame before.
Copies that share one block (the sky's clouds, the wave crests at sea) and copies whose vertices are blended one by
one (a ripple's rings) are paired by their vertices' centre: for each copy of the key in the frame before that has a
centre and was not taken yet, it scores

    d = |centre - their centre| + |radius - their radius|

skips it when `d > min(1000, 25 + 0.5 · min(radius, their radius))`, adds the colour difference when both have
pixel constants, and keeps the lowest score (the first, on a tie). Every copy of the key is scanned for every draw
of it. In the owner's sea states one key has about 2,000 copies, two thirds of the frame's draws: 2,000 scores
for each of them, every frame.

## The grid

The first time a key is paired by centre in a frame, its copies in the frame before that have a centre go into a
hash grid of cubes (the structure `grid_copies()`/`find_carried()` use for the camera's path,
[frame_interp.cpp:531–577](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/graphics/aurora/lib/gfx/frame_interp.cpp#L531-L577)). The cube's side is the median, over the key's copies, of how far a copy
can be paired: `min(1000, 25 + 0.5 · radius)`.

A draw can be paired no farther than `min(1000, 25 + 0.5 · its radius)`: every copy's bound is at most that.
With a margin for rounding (0.1 % and one unit) that is the draw's reach. The draw looks at the copies in the
cubes within reach of its own, drops those whose squared distance is beyond the reach, and scores the rest with an
always-inlined copy of the loop's score. The grid is cleared with the others at the end of each game frame.

### Why it picks the same copy

- A copy is accepted only if `d` is within its bound; `d` is at least the centres' distance and the bound at most
  the draw's reach. So an accepted copy is within reach on every axis, which puts its cube among those looked at,
  and it passes the squared-distance check.
- Each copy that passes gets the score the loop gives it, by the same arithmetic.
- The grid visits them in another order, so a tie goes to the lowest index explicitly (score, then index): the
  copy the loop keeps.
- Taken copies stay in the grid and are skipped as in the loop. Two cubes whose hashes collide share a list; a
  copy of another key met that way is skipped, one of the same key is only scored once more.

### When the old loop is kept

The loop runs as before, line for line, for a key with fewer than 16 copies, for a draw whose reach takes more
cubes than a quarter of its key's copies, and for centres too far out for a cube index (beyond 10¹² units, or a
copy of no finite size).

## Switches

`DOL_AURORA_FRAME_INTERP_CENTRE_GRID`: unset or `1` the grid; `0` the old loop; `verify` both, the loop's pick
used, and every 600 frames a line
`[frame-interp] centre grid verify: checks=… mismatches=… scanned=… visited=… near=…` (draws both paired, draws
the grid paired otherwise, copies the loop scored, copies the grid looked at, and those within reach).

## Tests

Added to `tests/frame_interp_test.cpp` (existing checks unchanged; run by the Linux and Windows host jobs):
- Twelve random scenes, 600 to 1,700 rings of one shape, sparse and crowded, with ties, rings gone and new, in
  another order: no differences in verify mode, the grid used in each, and identical in-between positions with the
  grid on and off.
- The cubes' edges: a pair just inside the pairing distance across a cube boundary is paired, one just outside is
  not, both through the grid.

## Results

On the owner's Steam Deck in Game Mode with the owner's settings (2×, Smooth Motion on, docked), build
`b44177f6de33` (a reuse of one trained profile), the original loop and the grid from the same AppImage through the
switch. A run loads the state and plays 2,400 retraces.

### The same picks

Verify mode, one run a state:

| State | Draws paired by both | Different picks | Copies scored a draw: loop | Grid looks at | Grid scores |
| --- | --- | --- | --- | --- | --- |
| Slot 1, sea | 1,178,576 | 0 | 1,997 | 158 | 17 |
| Slot 3, sea | 1,177,734 | 0 | 1,998 | 158 | 17 |
| Slots 2, 4 and 5 | 0 | 0 | | | |

In slots 2, 4 and 5 no key has enough copies for the grid, so the loop runs there as before.

### The same pictures

Game frames 600 to 605 dumped with `DOL_AURORA_FRAME_INTERP_DUMP` in slots 1 and 3, with the grid and with the
loop: all 24 pictures (six real frames and six in-between frames a state) are byte for byte the same. The
in-between frames differ from the real frames either side of them (4 to 7 % of their pixels), so Smooth Motion was
drawing them.

![Sea by the Fortress, slot 1, in-between frame 601: original loop, grid, difference ×16](images/sea-slot-1-between.jpg)

![Sea by the Fortress, slot 3, in-between frame 601: original loop, grid, difference ×16](images/sea-slot-3-between.jpg)

### Speed, CPU and GPU

Interleaved launches (six rounds in slot 1, three in slot 3, one in the others), medians:

| | Slot 1: original | Slot 1: grid | Slot 3: original | Slot 3: grid |
| --- | --- | --- | --- | --- |
| Retraces a second (60 full speed) | 48.35 | 48.85 | 48.7 | 49.7 |
| Game frames a second | 24.2 | 24.4 | 24.35 | 24.85 |
| Draws a frame | 2,998 | 2,993 | 2,972 | 2,977 |
| Game thread busy | 97 % | 98 % | 98 % | 98 % |
| GX worker, share of a core | 79 % | 72 % | 78 % | 70 % |
| Smooth Motion's helper, share of a core | 40 % | 25 % | 41 % | 26 % |
| Render worker, share of a core | 40 % | 41 % | 40 % | 40 % |
| GPU time a frame | 16.7 ms | 16.9 ms | 16.6 ms | 17.7 ms |

The grid was ahead in all six rounds in slot 1 (48.7 to 49.1 against 47.8 to 48.6) and in two of three in slot 3
(49.7, 49.7, 48.9 against 48.7, 48.6, 48.9). The input-delay build (the original loop, an earlier build of the
same profile) ran before and after slot 1's rounds as a drift control: 48.6 and 48.8.

The whole machine, slot 1, two more runs of each sampled once a second:

| | Original | Grid |
| --- | --- | --- |
| CPU use, all cores | 40 % | 36 % |
| Power drawn | 15.3 W | 14.8 W |
| GPU busy | 95 % | 94 % |
| GPU clock | 1,074 MHz | 1,172 MHz |

The other states, one run each (the grid is not used there):

| State | Original | Grid | GPU time a frame: original, grid |
| --- | --- | --- | --- |
| Slot 2, Hyrule | 45.5 | 45.6 | 21.1 ms, 21.0 ms |
| Slot 4, Dragon Roost Cavern | 52.8 | 52.7 | 19.9 ms, 20.0 ms |
| Slot 5, Tower of the Gods | 59.9 | 59.9 | 18.1 ms, 18.8 ms |

### Why the game gains so little

The game thread under `perf stat` in slot 1, 15 s each:

| | Smooth Motion off | On, original loop | On, grid |
| --- | --- | --- | --- |
| Retraces a second | 59.0 | 48.8 | 49.2 |
| Instructions a retrace | 104 M | 104 M | 106 M |
| Effective clock | 3.45 GHz | 3.07 GHz | 3.12 GHz |
| Instructions a cycle | 1.79 | 1.68 | 1.69 |

The game thread is busy throughout and does the same work a retrace, so its speed is its clock times its
instructions a cycle. Smooth Motion takes 11 % of its clock (the Deck is at its 15 W limit) and 6 % of its
instructions a cycle (cores and caches shared with the extra threads): together the 17 % from 59.0 to 48.8. The
grid takes 4 points off the machine's CPU use, and the Deck gives most of that power to the GPU's clock; the game
thread's clock rises from 3.07 to 3.12 GHz.

## Step 2: in-between frames take the real frame's sun shadow map

Opt-in, the owner's choice on 2026-12-01. Same RecompCore PR (#72), one more commit.

### What a frame does now

For each frame it encodes, real or in-between, `render()` fits the sun shadow map to that frame's camera
(`post_fx::sun_map()`) and, before each pass of the EFB, draws the pass's casters into every cascade
([common.cpp:2872–2887](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/graphics/aurora/lib/gfx/common.cpp#L2872-L2887), `encode_sun_map()` at
[2131](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/graphics/aurora/lib/gfx/common.cpp#L2131)). An in-between frame does it with its blended constants and its own camera. In
the GPU profile of the owner's Hyrule state the in-between frame's map passes are about 3 ms of the 21.5 ms a
frame (cascades 1, 2 and 4 listed: 0.9, 0.2 and 2.0 ms); at sea about 0.8 ms of 16.8, in Dragon Roost Cavern
0.5 ms of 20.4, in the Tower of the Gods about 1 ms of 17.9.

### The reuse

The map lies in the world: each cascade's matrix takes a place in the world to the map, and its centre moves by
whole texels. The real frame is encoded first, then its in-between frames, so when an in-between frame is encoded
the map holds the real frame's casters, all of its passes'. With the switch on, an in-between frame keeps the real
frame's `SunMap` (its world matrices, light and fade) and draws no casters. Its lookups go from each pixel's place
in the world, found with the in-between frame's own camera, through the real frame's matrices to the real frame's
map. Everything after the map (the shadows' pass over the screen, the characters' shadow pre-pass, the lit draws)
runs as before with the map and matrices it is handed.

`frame_interp::RealFrameShare` decides, at a frame's first pass, whether it takes the real frame's: only an
in-between frame, only with the switch, only when the real frame of its own game frame was the last to draw the
map and that map is valid. An in-between frame that draws its own (no valid map from its real frame) replaces what
is held, so a later step doesn't take that for the real frame's.

### What can differ in the picture

- Scenery that stands still: nothing. The same texels of the same map, looked up from the same places.
- What moved between the two frames (characters, enemies, the boat, swaying trees, anything skinned): its shadow is
  cast from where the real frame has it, while the in-between frame draws it halfway back to the frame before. On
  the ground that is a shadow leading its caster by half a game frame's motion; on the caster itself, its own
  shadow is looked up half a frame's motion away from where it was drawn into the map.
- The map's edges: the cascades are centred on the real frame's camera, half a frame's camera motion from the
  in-between frame's.
- An in-between frame's first EFB pass sees the casters of all the real frame's passes; drawing its own, it saw
  only its first pass's until the later ones were drawn.
- With `g_follow` cascades (Wind Waker HD's prepass), the cascades' follow state is advanced once a game frame
  instead of once a frame.

With the switch off, `RealFrameShare` never lets a frame take another's, and the path is the one before.

### The switch and its test

- RecompCore: `DOL_AURORA_FRAME_INTERP_SUN_MAP_REUSE=1` (`post_fx::sun_map_reuse()`), read once.
- BlueWake: Config › **Smooth Motion reuses the sun shadow map** (`settings_table.h`, after "Faster effects
  mask"), off by default, taken at the next start; `tests/settings_table_test.cpp` gains its place and defaults.
- `frame_interp_test.cpp` gains `RealFrameShare`'s cases: the switch off, a real frame and its in-between frames
  at every pass and step, the next game frame, a real frame without a usable map, another game frame's map held.

### Step 2's results

On the Deck in Game Mode with the owner's settings, build `1757738ff629`, the switch off against on from the same
AppImage (the grid on in both). Interleaved launches, medians; retraces a second:

| State | Rounds | Off | On | On ahead in | In-between frame's map passes, off |
| --- | --- | --- | --- | --- | --- |
| Slot 2, Hyrule | 6 | 45.4 | 46.6 | 6 of 6 | 3.1 ms |
| Slot 1, sea | 3 | 49.1 | 49.8 | 3 of 3 | 0.7 ms |
| Slot 3, sea | 3 | 49.4 | 50.0 | 3 of 3 | 0.7 ms |
| Slot 4, Dragon Roost Cavern | 3 | 53.3 | 54.5 | 3 of 3 | 0.6 ms |
| Slot 5, Tower of the Gods | 3 | 59.9 | 59.9 | (full speed) | 1.2 ms |

With the switch on the in-between frame's map passes are gone from the GPU profile in every state. The render
worker's share of a core drops 2 to 4 points (the casters' draws are no longer encoded); the game thread, the GX
worker and the helper are unchanged. Where the state runs below full speed the GPU stays saturated at the power
limit (Hyrule: 99 % busy, 15.2 W, 1,510 MHz, off and on) and the passes saved become more frames. In the Tower of
the Gods, at full speed either way, the profiler's GPU time a frame drops from 18.4 to 14.5 ms. (That total is not
comparable off against on in the other states: it sums only the passes whose timestamps resolved, and the real
frame's resolve more often with the switch on.)

With the switch off, the frames are the build's before this step: 12 of 12 dumped frames in slot 1 byte for byte
the same as the grid build's.

Pictures, game frames 600 to 605, off against on (pixels that differ, the largest difference of 255, PSNR):

| Scene | In-between frames | Real frames |
| --- | --- | --- |
| Sea, still (slot 1) | 0.04–0.06 %, 6–9, 77–81 dB | 0.02–0.03 %, 2–4, 84–88 dB |
| Hyrule, still (slot 2) | 0.04–0.05 %, 2–39, 71–86 dB | 0.03–0.04 %, 1–5, 85–86 dB |
| Hyrule, still: two runs with the switch off | 0.04–0.07 %, 3–10, 80–84 dB | 0.04–0.08 %, 2–10, 80–85 dB |
| Outset, Link running | 0.84–1.04 %, 88–106, 48–53 dB | 0.50–0.66 %, 18–92, 57–66 dB |
| Outset, Link running: two runs with the switch off | 0.00–0.37 %, 2–66, 61–91 dB | 0.00–0.20 %, 0–18, 71 dB to identical |

- Still scenes: the differences are the size of two runs of one setting (these scenes are not the same to the
  pixel from run to run), a pixel wide along shadow edges.
- A moving character: with Link running on the grass, his shadow in the in-between frame lies where the real
  frame has it, ahead of his feet by half a game frame's run. Shown in order, the shadow moves once a game frame
  while Link moves twice: a running character's shadow steps at 30 Hz under a body that moves at 60. That is the
  switch's cost in the picture, and why it is opt-in.
- The real frames differ more than two runs do when Link runs (57–66 dB against 71 dB and up). Not traced; the
  characters' shadow pre-pass can take the frame before's where it can't be made, and that frame is an in-between
  one.

![Outset, Link running, in-between frame 604: switch off, switch on, difference ×16](images/reuse-outset-run-between.jpg)

![The same frame around Link's shadow, twice the size](images/reuse-outset-run-between-zoom.jpg)

![Hyrule, still, in-between frame 602: switch off, switch on, difference ×16](images/reuse-hyrule-still-between.jpg)

![Sea by the Fortress, still, in-between frame 602: switch off, switch on, difference ×16](images/reuse-sea-still-between.jpg)

## Both steps against the original

The same build, the original (`DOL_AURORA_FRAME_INTERP_CENTRE_GRID=0`, the map switch off) against both steps
(the grid, the map switch on), interleaved, medians:

| | Slot 1 sea: original | both | Slot 2 Hyrule: original | both | Slot 3 sea: original | both | Slot 4 Cavern: original | both | Slot 5 Tower: original | both |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Rounds | 6 | 6 | 6 | 6 | 3 | 3 | 3 | 3 | 3 | 3 |
| Retraces a second | 48.4 | 49.7 | 45.5 | 46.6 | 48.3 | 49.5 | 53.1 | 53.8 | 59.9 | 59.9 |
| Draws a frame | 2,998 | 2,996 | 491 | 491 | 2,970 | 2,977 | 1,546 | 1,544 | 295 | 295 |
| Game thread busy | 98 % | 98 % | 66 % | 66 % | 98 % | 98 % | 92 % | 92 % | 59 % | 59 % |
| GX worker, share of a core | 79 % | 72 % | 81 % | 82 % | 78 % | 70 % | 59 % | 61 % | 24 % | 25 % |
| Smooth Motion's helper | 39 % | 26 % | 6 % | 6 % | 40 % | 26 % | 13 % | 13 % | 3 % | 3 % |
| Render worker | 40 % | 39 % | 56 % | 52 % | 39 % | 39 % | 47 % | 45 % | 37 % | 37 % |
| In-between frame's map passes (GPU) | 0.7 ms | 0 | 3.1 ms | 0 | 0.7 ms | 0 | 0.6 ms | 0 | 1.1 ms | 0 |

Both steps were ahead of the original in every round of slots 1 to 4 (6, 6, 3 and 3 rounds). Slot 5 holds full
speed either way; its profiled GPU time a frame goes from 18.8 to 14.5 ms.

The whole machine, two sampled runs of each:

| | Slot 1 sea: original | both | Slot 2 Hyrule: original | both |
| --- | --- | --- | --- | --- |
| CPU use, all cores | 39 % | 36 % | 36 % | 35 % |
| GPU busy | 93 % | 96 % | 99 % | 98 % |
| GPU clock | 1,083 MHz | 1,156 MHz | 1,508 MHz | 1,511 MHz |
| Power drawn | 15.6 W | 15.4 W | 15.1 W | 15.0 W |

## What would help more

Less power drawn by Smooth Motion as a whole, in the order the measurements suggest:
- The GPU's second frame (GPU 95 % busy, 17 ms a frame). Step 2 above takes its sun shadow map passes; the
  shadows' own pass over the screen and the scene's draws remain.
- A reuse of the far cascades only: from the third cascade on only the stage's own geometry casts
  (`encode_sun_map()`'s `bgOnly`), so an in-between frame could keep the real frame's far cascades and draw the
  near ones itself. A character's shadow would then move with it as now, and Hyrule's largest map pass (its
  fourth cascade, 2.0 of the 3.1 ms) would still be saved; the sea states' map passes are near cascades and would
  not be. Not written; the owner's decision.
- The GX worker (70 to 79 % of a core) and the render worker (40 %), which Smooth Motion loads with the capture
  and the second frame.
- Automatic render scale ([#659](https://github.com/chrissotraidis/bluewake/pull/659)).
