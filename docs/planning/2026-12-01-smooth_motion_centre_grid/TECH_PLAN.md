# Technical plan — Smooth Motion at sea without the slowdown

## Contents

- [What was measured](#what-was-measured)
- [The loop](#the-loop)
- [The grid](#the-grid)
  - [Why it picks the same copy](#why-it-picks-the-same-copy)
  - [When the old loop is kept](#when-the-old-loop-is-kept)
- [Switches](#switches)
- [Tests](#tests)
- [Measurement](#measurement)
- [Risks and open questions](#risks-and-open-questions)

Code references are RecompCore at BlueWake's pin,
[`d733290f`](https://github.com/chrissotraidis/RecompCore/tree/d733290f1d47acc12a464c77de5e50099b680890).

## What was measured

The owner's five save slots, each run 40 s in Game Mode on the Deck with the owner's build and settings (2×,
Smooth Motion on, docked at 1080p), then again with one setting changed. Retraces a second, median (60 is full
speed):

| State | Play | 1× | Sun shadows off | Smooth Motion off |
| --- | --- | --- | --- | --- |
| Slot 1, sea room 1 | 48.7 | 53.9 | 52.0 | 59.0 |
| Slot 2, Hyrule | 46.2 | 59.9 | 59.9 | 59.9 |
| Slot 3, sea room 1 | 48.5 | | | |
| Slot 4, Dragon Roost Cavern | 52.6 | 59.9 | 59.7 | 59.9 |
| Slot 5, Tower of the Gods | 59.9 | | | |

Slot 1 under `perf` (20 s, user space, share of one core): game thread 98 %, GX worker 76 %, Smooth Motion's
helper 40 %, render worker 38 %. Of the helper's samples 87 % fall in `frame_interp::blend_draw`, and nearly all of
those in one loop inlined into it (below). Clocks: with Smooth Motion on the Deck draws 15.2 W (its limit) and the
CPU averages 3.08 GHz, the four busy threads often on SMT siblings; with it off, 3.25 GHz on average and 3.5 GHz on
the busiest core. The game thread is busy in both, so it is slowed by sharing, not by waiting.

## The loop

`match_draw()` ([frame_interp.cpp:1945–1985](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/graphics/aurora/lib/gfx/frame_interp.cpp#L1945-L1985)) pairs a draw with its copy in the frame before.
Copies that share one block (the sky's clouds, the wave crests at sea) and copies whose vertices are blended one by
one (a ripple's rings) are paired by their vertices' centre: for each copy of the key in the frame before that has a
centre and was not taken yet, it scores

    d = |centre - their centre| + |radius - their radius|

skips it when `d > min(1000, 25 + 0.5 · min(radius, their radius))`, adds the colour difference when both have
pixel constants, and keeps the lowest score (the first, on a tie). Every copy of the key is scanned for every draw
of it: with n copies a frame, n² scores. In the profile the scan's inner loop (88-byte records, two flag tests, the
distance, the bound) is about 95 % of `blend_draw`'s samples.

## The grid

The first time a key is paired by centre in a frame, its copies in the frame before that have a centre go into a
hash grid of cubes (the same structure `grid_copies()`/`find_carried()` use for the camera's path,
[frame_interp.cpp:531–577](https://github.com/chrissotraidis/RecompCore/blob/d733290f1d47acc12a464c77de5e50099b680890/GXRuntime/graphics/aurora/lib/gfx/frame_interp.cpp#L531-L577)). The cube's side is the key's largest bound,
`min(1000, 25 + 0.5 · their largest radius)`, plus a margin. A draw then scores only the copies in its own cube and
the 26 around it, with the same code as the loop. The grid is cleared with the others at the end of each game frame.

### Why it picks the same copy

- A copy is accepted only if `d` is within its bound, and `d` is at least the centres' distance, so an accepted
  copy's centre is within its bound, which is at most the cube's side. Its cube is the draw's or one beside it.
  The margin covers rounding at the cube's edges.
- Each copy in those cubes gets the score the loop gives it, by the same code.
- The grid visits them in another order, so a tie goes to the lowest index explicitly (score, then index): the
  copy the loop keeps.
- Taken copies stay in the grid and are skipped as in the loop.

### When the old loop is kept

For a key with few copies the grid costs more than the scan, so below a threshold (to be set from the profile,
around 16 copies) the loop runs as now.

## Switches

`DOL_AURORA_FRAME_INTERP_CENTRE_GRID`: unset or `1` the grid, `0` the old loop, `verify` both, the loop's pick
used, and a count of draws where the grid picked otherwise (in the `[frame-interp]` log line and at exit).

## Tests

Added to `tests/frame_interp_test.cpp` (existing checks unchanged):
- Random scenes: many copies of one key at random centres, radii and colours, some taken, ties on purpose; each
  draw paired with the grid and with the loop (through the switch), the same pick each time.
- The cube edges: copies exactly at the bound, just inside and just outside, across a cube boundary.
- The existing cloud, ripple and wave-crest cases pass with the grid on and with it off.

## Measurement

On the Deck in Game Mode with the owner's settings, through the launcher's state hook:
1. `verify` runs in all five slots: zero differences.
2. Slots 1 and 3, grid against old loop, six interleaved launches each, retraces a second and the helper's CPU.
3. Slots 2, 4 and 5 once each, to see nothing got slower.

## Risks and open questions

- The gain in retraces depends on how much of the slowdown is the helper's CPU time (power and shared cores)
  rather than the GPU's second frame. The profile says it is the largest single CPU item; only the measurement
  will say how many retraces it is worth.
- The grid's memory is one link per record of the frame before and a hash entry per used cube, reused each frame.
