# Co-op tbox outbox — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_tbox_outbox.c` (292 lines) holds up
under audit. Append is idempotent via canonical-record
dedup, acknowledge is stale-safe, and CRC + campaign-id +
tail-zero checks cover the on-disk format.

## What was checked

- **Canonical-record dedup**: `canonical_record` (lines
  67-76) encodes a world event with its `event_id` set to 1
  and `origin_slot` to 0 before producing bytes. Because
  `same_receipt` (lines 78-85) compares two canonicalized
  records, a repeat emit of the same receipt event (same
  entity, same stage, same observed_revision, same kind)
  always matches regardless of the per-emit event_id. The
  `_append` path (lines 128-130) early-returns success on
  match, so the outbox cannot grow duplicates.
- **Receipt-kind gate**: `receipt_kind` (lines 59-65)
  whitelists exactly the five retained-receipt world-event
  kinds the subsystem is for; other kinds are rejected.
- **Append contract** (lines 121-138):
  - Validates event + outbox before any write.
  - Dedup check runs before the capacity check, so a
    full outbox still accepts a repeat (idempotent) without
    corrupting state.
  - Stores the event with `event_id = 0, origin_slot = 0`
    so the on-disk shape matches the canonical form; no
    ambient per-emit identifier leaks into the retained set.
- **Stale-safe acknowledge** (lines 140-157): matches by
  canonical receipt; on a hit removes-and-compacts, on a
  miss returns `true` (idempotent). A late echo of an
  already-retired receipt cannot retire the wrong entry.
- **Validate** (lines 96-119): count bound, campaign-id
  non-zero, every live event passes `canonical_record` +
  stage-name + entity_id/observed_revision non-zero, no two
  entries share a canonical form, and the tail of
  unused slots is strictly zero.
- **CRC format**: 4-byte CRC at offset 12, zeroed during
  computation (`file_crc32`, lines 40-51). CRC covers magic
  + version + count + reserved + CRC-slot + campaign + all
  records.
- **Atomic persistence** (`_save`, lines 159-225): writes
  to `<path>.tmp`, fsync/FlushFileBuffers, rename on
  success; removes temp on any failure.
- **Load gate** (`_load`, lines 237-292): reads full file,
  verifies magic + version + count bound + reserved zero +
  campaign match + CRC, decodes every record through
  `bluewake_coop_decode_world_event`, re-checks receipt
  invariants, then re-runs `validate` before publishing to
  the caller. Missing file (ENOENT) returns init'd outbox;
  any other open failure returns false. Tail bytes after
  the live records must be zero (lines 281-284).

## One sub-observation, not worth a doc

`_save` calls `strlen(path)` three times (lines 161, 164,
171, 172). Microscopic, not a bug.

## Related

- [`COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md`](COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md)
  — earlier pass over the same outbox pair.
- [`COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md`](COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md)
  — a separate chest-reward silent-drop at the `main.c`
  authorize helper, not in this outbox. The outbox itself
  is not the dropping layer.
- [`COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`](COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md)
  — the broader submit-return-discard family on the client
  side.
- [`COOP_BEEDLE_OUTBOX_CLEARED_2026-12-04.md`](COOP_BEEDLE_OUTBOX_CLEARED_2026-12-04.md)
  — sibling outbox under the same audit.

## Status

Captured from a fork audit on 2026-12-04. No change needed.
