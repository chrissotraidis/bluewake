# PRD — Smooth Motion at sea without the slowdown

## Contents

- [Why](#why)
- [What changes for players](#what-changes-for-players)
- [Not in scope](#not-in-scope)
- [Success](#success)
- [Where it stands (2026-12-01)](#where-it-stands-2026-12-01)

## Why

The owner keeps save states of scenes that run slow on the Steam Deck with their play settings (2× render scale,
Smooth Motion on, docked). Two of them are at sea (room 1): 48.7 retraces a second where 60 is full speed. With
Smooth Motion off the same scene runs at 59.0; at 1× scale it only reaches 53.9, and with the sun shadows off 52.0.
So the cost there is Smooth Motion's, and it is CPU work, not GPU work.

A profile on the Deck found where: Smooth Motion's helper thread spends 87 % of its time in one loop, the one that
pairs each copy of a shape drawn many times (wave crests, clouds) with its copy in the frame before by their
centres. Each copy scans every copy of the frame before, so the work grows with the square of their number. The
helper runs beside the game, but the Deck is at its 15 W limit and its busy threads share cores: the game thread
runs at a lower clock and gets less done each second.

## What changes for players

- Smooth Motion pairs those copies through a grid of where they are instead of scanning them all. It picks exactly
  the same copy as before, so every picture is the same; only the CPU time changes.
- On by default. `DOL_AURORA_FRAME_INTERP_CENTRE_GRID=0` keeps the old loop (for before/after runs), and
  `=verify` runs both and logs any copy they pick differently.

## Not in scope

- Scenes where the GPU is the limit (the owner's Hyrule and Dragon Roost Cavern states reach 60 at 1×, with sun
  shadows off or with Smooth Motion off). The in-between frame draws the sun-shadow maps again there; reusing the
  real frame's is a separate change that alters the in-between pictures, and needs the owner's decision.
- The rest of Smooth Motion's CPU cost (the GX worker's capture of each draw, the render worker's second frame).

## Success

- The grid and the old loop pick the same copy: in a unit test over random scenes, and with zero differences in
  `verify` runs of the owner's states.
- The helper thread's CPU time in the sea state drops by most of that loop's share.
- Retraces a second in the owner's sea states (slots 1 and 3) go up, ahead of the old loop in every launch of an
  interleaved series on the Deck in Game Mode; no state gets slower.

## Where it stands (2026-12-01)

- Measured and profiled on the Deck; the plan is written. Code next. See [progress](PROGRESS.md).
