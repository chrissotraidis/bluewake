# Co-op render-clone predicates — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_render_clone.c` is a 43-line pair of
pure, stateless predicates used by the remote-clone draw
path. Both helpers are safe under the shapes relevant to this
subsystem's family of concerns.

## What was checked

- **`bluewake_coop_clone_can_replace_native_draw`**: a plain
  three-way AND of booleans. Nothing to go wrong.
- **`bluewake_coop_clone_is_well_behind_camera`**: conservative
  camera-space rejection. Verified:
  - NULL-ptr inputs fail open (`return false`, player stays
    visible).
  - Per-axis `isfinite` check on all three inputs before any
    arithmetic — NaN/Inf on any axis fails open.
  - Post-arithmetic `isfinite` guard on all three derived
    scalars — overflow during the squared-length / dot
    accumulation fails open.
  - Degenerate camera (`view_length_squared <= 0.0f`) and
    near-camera (`player_length_squared <= 1.0f`) both fail
    open — the clone stays drawn.
  - Side-plane short-circuit at `dot >= 0.0f` returns false
    without evaluating the squared-cosine test, preserving the
    angular margin invariant.
  - Final comparison uses the squared-cosine form
    `dot*dot >= 0.0625 * view_sq * player_sq` so the sign of
    `dot` does not matter at that point (already caught by the
    earlier `dot >= 0.0f` test) and no `sqrt` is needed.
- **No `*_out` writes**: both predicates return `bool`. The
  partial-write-on-error family cleared tree-wide last tick
  does not apply here.
- **No state**: no globals, no caches, no capacity. Not a
  conflation-family candidate.

## Fix-contract test

`tests/coop_render_clone_cleared_test.py` pins:
- The three-way AND shape of `can_replace_native_draw`.
- NULL-pointer fail-open return in `is_well_behind_camera`.
- Per-axis `isfinite` guard before the arithmetic loop.
- Near-camera/degenerate `<= 1.0f` / `<= 0.0f` thresholds.
- Side-plane `dot >= 0.0f` early-return.
- Angular margin constant `0.0625f`.

## Related

- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — this file was swept by that family-cleared sweep.

## Status

Captured from an audit on 2026-12-04. No change needed.
