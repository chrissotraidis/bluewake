# Progress — Smooth Motion at sea without the slowdown

## Contents

- [Log](#log)

## Log

- 2026-12-01: the owner asked to look at the save states that run slow with their play settings. All five slots run
  on the Deck in Game Mode (the owner's launcher, the `BlueWake-input` build `9d0d5d5f5` with RecompCore
  `d733290f`, 2×, Smooth Motion on, docked), then with 1×, sun shadows off and Smooth Motion off in slots 1, 2
  and 4 (table in the [technical plan](TECH_PLAN.md#what-was-measured-first)). Slots 2 and 4 are GPU-bound; slot 1
  (and 3, the same place) is CPU-bound by Smooth Motion. `perf` on slot 1: Smooth Motion's helper 40 % of a core,
  87 % of it in the by-centre pairing loop of `match_draw()`. Clocks: 15.2 W and 3.08 GHz with Smooth Motion on,
  3.25 GHz off. The owner chose the exact grid, on by default with a switch back to the loop, as an upstream draft
  with this plan, and OK'd the desktop build for it.
- 2026-12-01: the grid written in RecompCore
  ([#72](https://github.com/chrissotraidis/RecompCore/pull/72), `cf4ae6fb4b`): `grid_centres()` and the
  shared scoring in `match_draw()`, the `DOL_AURORA_FRAME_INTERP_CENTRE_GRID` switch (`0`, `verify`), and tests
  in `frame_interp_test.cpp` (twelve random scenes in verify mode and grid on against off, the cube edges). Both
  files compile (syntax check with the build's flags); the tests run in CI and in the build. Pinned here.
- 2026-12-01: first build (`3d9dba4e062d`, a reuse of the input-delay build's profile) on the Deck, Game Mode,
  owner's settings. `verify` in all five slots: 0 different picks in 2.7 million draws (slot 1: 1,318,499,
  slot 3: 1,303,418, slot 4: 61,026, slot 5: 11,980; slot 2 pairs none by centre). Slot 1, six interleaved rounds:
  grid 45.25 retraces a second, scan 44.0, the grid ahead in every round; draws a frame (~2,990) and GPU time
  (~17 ms a frame) alike. But both were below the input-delay build's 48.7 in the same state: `perf` showed
  Smooth Motion's helper at twice its samples with either setting. The shared scoring lambda was not inlined
  (17.8 % of all samples in its `operator()`), and cubes as wide as the key's largest copy held most of the crests.
  Fixed in RecompCore#72's second commit (`cfe455fc44`): the scan restored line for line, the grid's score
  always inlined behind a squared-distance check, cubes the median reach, each draw looking only as far as it can
  be paired, and the scan when that would take more cubes than a quarter of the copies; verify mode also counts
  copies scanned, visited and near. Rebuilding.
- 2026-12-01: final code (`b44177f6de33`, RecompCore#72 at `cfe455fc44`; its head `4baab7c0ac` only enlarges the
  test's scenes) measured on the Deck; the numbers are in the
  [technical plan](TECH_PLAN.md#results). `verify`: 0 different picks in 2.36 million draws in the two sea states
  (the loop scores 2,000 copies a draw, the grid looks at 158 and scores 17); the other three states have no key
  large enough for the grid. Dumped frames 600 to 605 identical with the grid and with the loop (24 pictures).
  Slot 1: 48.35 to 48.85 retraces a second, ahead in six rounds of six; slot 3: 48.7 to 49.7, ahead in two of
  three and level in one. The helper thread from 40 % of a core to 25 %. `perf stat` on the game thread: the same
  instructions a retrace with Smooth Motion on and off; on, its clock is 11 % lower (3.07 against 3.45 GHz, the
  15 W limit) and its instructions a cycle 6 % lower, which is the whole gap from 59.0 to 48.8. The power the grid
  frees goes mostly to the GPU's clock (1,074 to 1,172 MHz). So the grid is a small gain, and the sea states need
  Smooth Motion as a whole to draw less power: the GPU's second frame first. CI passes with the tests on Linux
  and Windows.
- 2026-12-01: the owner asked for the shadow map reuse (opt-in). Written as step 2 in the same two PRs:
  RecompCore#72 `522bfb8306` (`RealFrameShare` in `frame_interp.hpp` with its cases in `frame_interp_test.cpp`,
  `post_fx::sun_map_reuse()` for `DOL_AURORA_FRAME_INTERP_SUN_MAP_REUSE`, and `render()` keeping the real frame's
  map and matrices in an in-between frame), and here the pin, the menu switch (Config, "Smooth Motion reuses the
  sun shadow map") and its place in `settings_table_test.cpp` (passes locally). The changed files compile (syntax
  check with the build's flags). Not built or measured yet; the plan is in the
  [technical plan](TECH_PLAN.md#how-it-will-be-measured).
- 2026-12-01: step 2 built and measured. The first build's switch did nothing: `RealFrameShare` was keyed by the
  packet's `gameFrame`, which is set when recording ends, after the real frame's first passes can be encoded
  (the in-between frame's map passes were still in the GPU profile); keyed by `frameId` in RecompCore#72
  `7893dfa99`, build `1757738ff629`, with a smoke run before the series that checks those passes are gone.
  Switch off against on, and the original against both steps, in the five slots; the tables are in the
  technical plan ([step 2](TECH_PLAN.md#step-2s-results),
  [both](TECH_PLAN.md#both-steps-against-the-original)). Both steps: 48.4 to 49.7 (slot 1), 45.5 to 46.6
  (slot 2), 48.3 to 49.5 (slot 3), 53.1 to 53.8 (slot 4) retraces a second, ahead in every round; slot 5 at full
  speed with 18.8 to 14.5 ms of GPU time a frame. Pictures: still scenes differ as two runs of one setting do
  (checked with a second switch-off run; the cascades' follow state, turned off for a pair, is not the cause of
  the real frames' small differences); with Link running on Outset's grass his shadow leads his feet in the
  in-between frames, so it moves at 30 Hz. A far-cascades-only reuse that would leave characters' shadows as they
  are is noted for the owner's decision.
