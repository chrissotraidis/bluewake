# Co-op ship-visual helper — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_ship_visual.c` (57 lines, 3 exported
functions) is three pure stateless predicates used by the
remote Red Lions visual-recalc pass to prove the recalc
cannot overwrite another actor's joint matrices. The
helper has no state, no I/O, no partial-write surface, no
capacity concept. All three helpers are closed to the
conflation and silent-drop families the recent sweep has
been chasing.

## What was checked

- **`bluewake_coop_ship_visual_models_are_isolated`** (lines 4-18):
  fail-closed on any zero model id, `body == head` identity,
  non-NULL-required-when-count-nonzero contract violation, and
  on any collision with a protected model. Loop skips zero
  protected-model slots (the sparse-array discipline).

- **`ranges_overlap`** (static, lines 20-28):
  fail-SAFE on zero-sized or zero-addressed ranges, and on
  address+size overflow (`address > UINT32_MAX - size`). A
  degenerate range is treated as overlapping, which is the
  conservative default for a safety predicate.

- **`bluewake_coop_ship_visual_ranges_are_isolated`** (lines 30-45):
  fail-closed on the same non-NULL contract, bails on
  body/head self-overlap first, then iterates protected
  ranges against both body and head.

- **`bluewake_coop_ship_visual_range_contains_joint`** (lines 47-57):
  fail-closed on zero address or size, on `address + size`
  overflow, and on `joint_index * 0x30` overflow
  (`joint_index > UINT32_MAX / matrix_size`). Final return
  checks both lower bound (`offset <= size`) and the
  3x4-matrix slot fits (`matrix_size <= size - offset`) —
  the latter is overflow-safe because the earlier bail
  guaranteed `offset <= size`.

## Not a conflation sibling

The helpers return `bool` with ONE meaning per call site
("isolated / not isolated", "contains / does not contain"),
so there is no transient-vs-permanent axis to collapse.
The caller (`host_coop_remote_ship_visual_begin` in
`main.c`) bails on `false` without side effects, which is
the correct response to a safety predicate.

## Not a partial-write site

No output pointer is written. All three helpers return a
single scalar.

## Fix-contract drift pinner

`tests/coop_ship_visual_helper_cleared_test.py` drift-pins:

1. Three exported functions, each returns `bool`.
2. `models_are_isolated` fails closed on zero body, zero
   head, body==head, and NULL-with-nonzero-count.
3. `ranges_overlap` is static and fails SAFE (returns true)
   on zero size or address+size overflow.
4. `ranges_are_isolated` guards NULL-with-nonzero-count and
   checks body/head self-overlap before the protected loop.
5. `range_contains_joint` guards `joint_index * 0x30u`
   overflow with `joint_index > UINT32_MAX / matrix_size`.
6. The matrix element size literal is `0x30u` (3x4 float
   J3D transform) in both header and source.

Existing `tests/coop_ship_visual_source_test.py` covers
the call-site integration in `main.c`; this new test pins
the helper's own invariants.

## Related

- `tests/coop_ship_visual_test.c` — pre-existing C-level
  assertion harness on the three predicates.
- `tests/coop_ship_visual_source_test.py` — pre-existing
  source-pattern test on the caller `host_coop_remote_ship_visual_begin`.
- `COOP_BOAT_SNAPSHOT_*` — adjacent remote-ship visual
  state; the predicates here are the safety gate before
  those recalcs run.

## Status

Captured on 2026-12-04. No change needed.
