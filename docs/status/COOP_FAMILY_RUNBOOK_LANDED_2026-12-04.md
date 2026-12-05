# Co-op family runbook landed — 2026-12-04

## What landed

`docs/CONTRIBUTING_COOP_FAMILIES.md` is now the single
reference for the three known co-op anti-pattern families:

1. Queue-FULL/invalid conflation (6 banked sites).
2. Fire-and-forget emit silent-drop (14 banked call sites).
3. Partial-write-on-error (3 banked sites, family cleared
   tree-wide for `runtime/host`).

For each family the runbook names:
- The mechanism.
- Pattern signature (what to grep for in review).
- Fix-shape template (an existing in-tree file to copy).
- Checklist of "stop and look when …" triggers.
- Enforcement test
  (`tests/coop_family_tree_drift_pinner_test.py`).

## Why

The drift-pinner catches regressions at test time. The
runbook catches them at review time — before the PR lands.

## Fix templates named

- Family 1: `runtime/host/src/coop_pig_feed_txn.c`,
  `runtime/host/src/coop_runtime_birth_authority.c`.
- Family 2: `runtime/host/src/coop_beedle_outbox.c`,
  `runtime/host/src/coop_tbox_outbox.c`.
- Family 3: staged-local pattern (text template in the
  runbook; see also
  `COOP_ACTOR_TRANSFORM_PARTIAL_WRITE_ON_ERROR_2026-12-04.md`'s
  Fix lane section for the canonical staging shape).

## Fix-contract test

`tests/coop_family_runbook_landed_test.py` asserts:

- The runbook exists at `docs/CONTRIBUTING_COOP_FAMILIES.md`.
- It names all three families.
- It names the three fix-template files by basename.
- It references
  `tests/coop_family_tree_drift_pinner_test.py` as the gate.

If someone moves or truncates the runbook, this test flags
it; the fix is to restore the runbook, not loosen the test.

## Status

Reference doc landed. No source change. No commits this
tick.
