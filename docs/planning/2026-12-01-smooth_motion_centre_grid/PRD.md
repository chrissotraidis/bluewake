# PRD — Smooth Motion's by-centre pairing through a grid

## Contents

- [Why](#why)
- [What changes for players](#what-changes-for-players)
- [Not in scope](#not-in-scope)
- [Success](#success)
- [Where it stands (2026-12-01)](#where-it-stands-2026-12-01)

## Why

The owner keeps save states of scenes that run slow on the Steam Deck with their play settings (2× render scale,
Smooth Motion on, docked). Two of them are at sea by the Forsaken Fortress: about 48 retraces a second where 60 is
full speed, and 59 with Smooth Motion off.

A profile there found Smooth Motion's helper thread spending 87 % of its time in one loop: the one that pairs each
copy of a shape drawn many times with its copy in the frame before, by their centres. One shape in that scene has
about 2,000 copies (two thirds of the frame's draws), and each was scored against all 2,000.

Measuring the game thread then showed what Smooth Motion costs the game there: no extra work (the same
instructions per retrace), but an 11 % lower clock, because the Deck is at its 15 W limit, and 6 % fewer
instructions per cycle, from sharing cores and caches with the extra threads. The helper's loop is one part of
that load, not most of it.

## What changes for players

- Smooth Motion finds those copies through a grid of where they are. It picks exactly the same copy as before, so
  every picture is the same.
- At sea by the Fortress on the Deck, Smooth Motion's helper uses about a third less CPU (40 % of a core down to
  25 %), and the game runs 1 to 2 % faster (48.35 to 48.85 and 48.7 to 49.7 retraces a second).
- On by default. `DOL_AURORA_FRAME_INTERP_CENTRE_GRID=0` keeps the old loop (for before/after runs), and `=verify`
  runs both and logs any copy they pick differently.

## Not in scope

- Bringing those scenes to full speed with Smooth Motion on. That needs less power drawn by Smooth Motion as a
  whole: mostly the GPU's second frame, and the GX and render workers' share of it.
- Scenes where the GPU is the limit (the owner's Hyrule and Dragon Roost Cavern states reach 60 at 1×, with sun
  shadows off or with Smooth Motion off). The in-between frame draws the sun-shadow maps again there; reusing the
  real frame's is a separate change that alters the in-between pictures, and needs the owner's decision.

## Success

- The grid and the old loop pick the same copy: in a unit test over random scenes, and with zero differences in
  `verify` runs of the owner's states. **Met.**
- The same pictures: dumped in-between frames identical with the grid and with the old loop. **Met.**
- The helper thread's CPU time in the sea states drops. **Met** (a third less).
- Retraces a second in the owner's sea states go up, ahead of the old loop in every launch of an interleaved
  series; no state gets slower. **Met in slot 1** (6 of 6 rounds); **slot 3**: ahead in 2 rounds of 3, level in
  the third.

## Where it stands (2026-12-01)

- Written, tested and measured on the Deck. See the [technical plan](TECH_PLAN.md#results) for the numbers and
  [progress](PROGRESS.md) for the log.
