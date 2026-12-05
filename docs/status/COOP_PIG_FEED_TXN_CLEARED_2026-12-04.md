# Co-op pig-feed transaction ledger — cleared 2026-12-04

## Positive finding

The pig-feed transaction subsystem in
`runtime/host/src/coop_pig_feed_txn.c` (306 lines + 154-line
header) holds up under audit. Notably, the API already uses
a tri-state enum return, which structurally forecloses the
conflation pattern that bit the bomb/beedle server-side
handlers (`COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`).

## What was checked

- **Tri-state API already in place**: `BlueWakeCoopPigFeedResult`
  directly distinguishes `ACCEPTED`, `DUPLICATE`, `INVALID`,
  `UNAUTHORIZED`, `STALE`, `CONFLICT`, `CONTEXT_CHANGED`,
  `NOT_FOUND`, `CAPACITY`. `CAPACITY` is its own return value.
  The conflation pattern the fork hunted — transient
  resource-exhaustion collapsed into terminal REJECTED — is
  **structurally impossible at this primitive**.

  Any server-side handler wrapping this API gets the signal
  cleanly. A grep confirms no `coop_server.c` handler calls
  these primitives today; all callers are in `main.c` under
  `g_state_lock` and the result is enum-switched.
- **Partial-write-on-error: clean**. `start` (lines 53-133),
  `complete` (lines 188-233), and `receipt_record`
  (lines 248-306) each gate every mutation behind
  validation+ownership+idempotency checks. All failure paths
  return before any `record->*` write or `store->count++`.
  No "write then return false" patterns.
- **Capacity**: fixed 1024 for both `records[]` and
  `combat_receipts[]`, with the header comment explicit
  that entries are never evicted. Defensive `count >
  CAPACITY` checks at entry, strict `== CAPACITY → return
  CAPACITY` at insert. No off-by-one; no silent drop.
- **ID collision**: `start` rejects `pig_actor_id ==
  bait_actor_id`, duplicate `bait_actor_id` in any state
  (`bait_was_used`), and an existing active pair for the
  same pig with a different bait (CONFLICT). Combat
  receipts enforce `event_sequence` strict ordering per
  pig with equal-sequence-must-match-exactly.
- **Begin-without-finish**: records never auto-evict. A
  scene-leaving mid-feed leaves an `ACTIVE` record in the
  store. But the store is session-scoped, not per-scene,
  and 1024 is deliberate per header comment.
- **`snapshot_authorized` (lines 135-186)**: read-only;
  respects active-pair-blocks-completion-tombstone
  ordering at lines 165-169.
- **Authorization**: `authorized()` at line 14 enforces
  valid-slot and exact `owner == authenticated` match. The
  combat path cross-verifies against server-owned
  `authenticated` context, never against packet data (per
  header comment lines 142-143).

## One sub-observation, not worth a doc

`find_pair`, `latest_pig_revision`, and the combat-receipt-
latest scan are O(n) per call with n up to 1024. Hot-path
cost on a loaded store; not a correctness bug. A future
indexed lookup would pay for itself if the store fills,
but today's gameplay does not accumulate 1024 live
transactions.

## Related

- `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`
  — the server-side bomb/beedle conflation that this
  subsystem's tri-state API design foresees and avoids.
- `COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md` —
  client-side outbox siblings.
- `COOP_SERVER_PIG_CARRY_HANDOFF_ATOMICITY_2026-12-03.md`
  and `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`
  — adjacent pig-state issues, different mechanisms.

Seventeen positive-finding docs now (nine on 12-03, eight
on 12-04).

## Status

Captured from a fork audit on 2026-12-04. No change needed.
