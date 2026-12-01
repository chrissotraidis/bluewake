# Progress — Smooth Motion at sea without the slowdown

## Contents

- [Log](#log)

## Log

- 2026-12-01: the owner asked to look at the save states that run slow with their play settings. All five slots run
  on the Deck in Game Mode (the owner's launcher, the `BlueWake-input` build `9d0d5d5f5` with RecompCore
  `d733290f`, 2×, Smooth Motion on, docked), then with 1×, sun shadows off and Smooth Motion off in slots 1, 2
  and 4 (table in the [technical plan](TECH_PLAN.md#what-was-measured)). Slots 2 and 4 are GPU-bound; slot 1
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
