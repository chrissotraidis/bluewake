# Co-op outbox ledger integrity — cleared 2026-12-03

## Positive finding

Both `runtime/host/src/coop_tbox_outbox.c` and
`runtime/host/src/coop_beedle_outbox.c` hold up under a ledger-
integrity read. No high-signal bug and no unpinned invariants
worth a fix-contract test.

## Tbox outbox

- `_append` deduplicates by canonical record (lines 128-130).
  A repeat-append with the same record is a no-op.
- `_acknowledge` is idempotent and index-safe — the count
  decrement before the memmove math is correct for i=0,
  i=last, and i=middle.
- Save/load uses a `.tmp` + atomic rename pattern. The CRC
  pre-image zeroes the CRC window so that stored-and-reloaded
  CRC is stable across endian-indifferent storage.
- `_load` validates by round-tripping through `_validate`
  before publishing to `*outbox`; a corrupt file never
  replaces an in-memory ledger.

## Beedle outbox

- Strict `operation_id` monotonicity is enforced in
  `_validate` at line 122
  (`op->operation_id <= prior || >= next_operation_id`
  rejects).
- `_append*` never mutates `*outbox` before validating the
  candidate — writes go through a local `next` copy and are
  committed only on success. Partial-write-on-error cannot
  happen here.
- `_acknowledge`, `_acknowledge_trade`, and
  `_acknowledge_points_through` each memset the tail slot(s)
  so the validator's "unused slots zero" invariant holds.
- v1 → v2 → v3 file-version migration preserves field
  invariants: `_save` picks `has_unit_price` and bumps to v3
  whenever any op carries a non-zero unit_price, so v2 cannot
  store SELL operations.

## Two sub-findings, not worth a doc of their own

1. `beedle _acknowledge_trade` returns `false` (not `true`)
   when the named `operation_id` exists but has the wrong
   kind (`POINT_AWARD` rather than `BUY/SELL`). Idempotency
   breaks here if the server retries after a protocol-level
   kind mismatch — but that is a protocol-side bug, not a
   ledger bug, and the false return is informative. Current
   callers in `coop_client.c` treat `false` conservatively.
2. `beedle _append` (POINT_AWARD) has no dedup. Two
   consecutive calls with the same semantic action produce
   two operations with distinct ids. Fine at the ledger
   level — dedup is the game's responsibility (currently a
   per-event flag). Worth noting if a future author expects
   tbox-style dedup, but not a bug.

## Related

- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`.
- `COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md`.

Three positive-finding docs now. Pattern: audits that find no
bug get recorded so the search is not re-run.

## Status

Captured from a fork audit on 2026-12-03. No change needed.
