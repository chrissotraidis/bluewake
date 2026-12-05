# Co-op beedle outbox — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_beedle_outbox.c` (411 lines) holds up
under audit. All public mutators are validate-gated,
staged-copy on append, FSM-gated on phase transitions, and
monotonic on acknowledgement. CRC + campaign-id + tail-zero
checks cover the on-disk format.

## What was checked

- **Validate-on-entry discipline**: every public mutator
  (`_append`, `_append_transaction_with_unit_price`,
  `_acknowledge`, `_acknowledge_points_through`,
  `_acknowledge_trade`, `_set_trade_phase`) calls
  `bluewake_coop_beedle_outbox_validate(outbox)` before
  touching state. A caller that hands in a corrupted outbox
  gets `false` without any write.
- **Staged-copy append** (lines 143-150, 183-188): both
  append paths build a local `BlueWakeCoopBeedleOutbox next
  = *outbox;`, mutate `next`, and assign back only on the
  success leg. No partial-write-on-error risk (the family
  cleared in
  `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`).
- **Monotonic event-id**: `_append` paths take their id
  from `outbox->next_operation_id` and bump it; `validate`
  pins strict ordering (`op->operation_id <= prior` ⇒
  invalid). Combined with the tail-zero check (lines 126-132),
  a stale ack cannot retire the wrong row.
- **Head-based batch acknowledge** (`_acknowledge`, lines
  190-203): retires contiguous head ops with
  `operation_id <= remove_up_to`, memmoves the tail, zeroes
  the vacated slots. Correct given the validate invariant.
- **Points-through acknowledge** (lines 205-222):
  filters only POINT_AWARD ops with id ≤ cutoff; trade ops
  survive. `kept` rebuild then zero-tail then re-validate.
- **Trade-targeted acknowledge** (lines 224-241): single-op
  removal keyed by operation_id with kind guard. Benign
  stale ack returns `true` after no-op (idempotent).
- **Trade-phase FSM** (`_set_trade_phase`, lines 259-284):
  explicit whitelist —
  `RESERVE_PENDING → { RESERVED, CANCEL_REQUESTED }`,
  `RESERVED → { COMMIT_REQUESTED, CANCEL_REQUESTED }`.
  Self-transition is no-op success. No back-transitions.
- **Operation-shape validator** (`operation_valid`, lines
  86-107): per-kind field constraints; POINT_AWARD must
  have `delta == quantity` and zero transaction fields;
  BUY/SELL must have non-zero item_id/quantity/price with
  5000-rupee caps; SELL must have a sale-shaped message_id.
  The caps match the in-game max rupee wallet.
- **CRC format** (`file_crc32`, lines 52-62): the 4-byte CRC
  slot at offset 20 is zeroed during computation; CRC covers
  magic + version + count + reserved + next_id + campaign +
  all records. Both v1 (legacy point-only), v2 (trade),
  and v3 (unit-price) are read-accepted; writer picks v2 or
  v3 by whether any op has a non-zero unit_price.
- **Atomic persistence** (`_save`, lines 286-336): writes
  to `<path>.tmp`, fsync/FlushFileBuffers, rename. Cleans
  up the temp on any failure.
- **Load gate** (`_load`, lines 347-411): reads full file
  into a buffer, verifies magic + count bound + reserved
  zero bytes + CRC + campaign match, then decodes into a
  temp outbox and runs the full `validate` before publishing
  to the caller. On any failure the caller's outbox is
  untouched. For a missing file (ENOENT) returns an init'd
  outbox with the campaign set, not an error.

## One sub-observation, not worth a doc

`_acknowledge_trade` returns `true` for a not-found
operation_id (line 240) instead of `false`. The behavior is
idempotent-safe for stale acks but hides a caller bug where
a trade was never appended. Not a correctness issue; a
tightening worth noting if a future refactor touches the
acknowledge contract.

## Related

- [`COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md`](COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md)
  — earlier pass over the same outbox. This doc is the
  finer-grained follow-up.
- [`COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`](COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md)
  — server-side beedle counterpart where ledger-FULL collapses
  into REJECTED. Client-side outbox mechanics here are sound;
  the conflation lives on the server handler.
- [`COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`](COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md)
  — the family drift-pinner; this outbox's staged-copy
  discipline is one of its anchors.

## Status

Captured from a fork audit on 2026-12-04. No change needed.
