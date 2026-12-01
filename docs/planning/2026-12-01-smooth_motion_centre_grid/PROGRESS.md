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
