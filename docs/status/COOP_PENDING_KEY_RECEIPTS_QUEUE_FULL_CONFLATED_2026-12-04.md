# Co-op pending-key-receipts queue-FULL conflated with invalid — 2026-12-04

## Mechanism

`bluewake_coop_pending_key_receipts_push` in
`runtime/host/src/coop_pending_key_receipts.c` returns a
single `bool` that collapses two distinct failure modes into
one indistinguishable "false":

```c
// lines 12-36
bool bluewake_coop_pending_key_receipts_push(
    BlueWakeCoopPendingKeyReceipts* queue,
    const BlueWakeCoopTboxRewardReceipt* receipt,
    uint64_t expiry_retrace) {
    if (queue == NULL || receipt == NULL || !receipt->key_before_valid ||
        receipt->key_stage_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return false;                                    // (A) invalid

    BlueWakeCoopPendingKeyReceiptEntry* free_entry = NULL;
    // ... scan all entries ...
    if (free_entry == NULL)
        return false;                                    // (B) queue full
    // ...
}
```

Branch (A) is **permanent** — the receipt itself is
malformed (null pointer, cleared `key_before_valid`, or
stage slot out of range). Retrying would never help.

Branch (B) is **transient** — the fixed 8-entry queue
(`BLUEWAKE_COOP_PENDING_KEY_RECEIPT_COUNT`) is full right
now because the stage-key poll loop has not drained yet;
the next `_poll` will reap confirmed/expired entries and
free slots. A retry of the same receipt after the next
poll would succeed.

The caller at `main.c:26375-26395` cannot distinguish the
two. Its error log even acknowledges the conflation:

```c
// main.c:26389-26394
} else if (receipt.key_before_valid) {
    fprintf(stderr,
            "[coop-tbox-reward] pending key receipt queue full or "
            "invalid; chest=%016llX stage=%.8s\n",
            (unsigned long long)receipt.chest_entity_id,
            (const char*)receipt.stage_name);
```

"queue full or invalid" — the message itself says the
caller cannot tell which. There is no retry path; the
chest-reward evidence is discarded on queue-FULL identical
to invalid, and the small-key receipt is lost.

## Blast radius

Each tbox small-key chest opens exactly once per player per
stage. When the queue is full (8 outstanding receipts, e.g.
a player opening a stage's chest cluster in rapid
succession or during a high-ping burst where poll is late
to drain), subsequent chest rewards are dropped without
the server ever being able to confirm their key count
deltas. The player's local game may advance (local key
count ticks up on pickup), but the shared/canonical
`inventory_key_sequence` and server-reconciled key totals
may never observe the increment, because confirmation is
gated on the pending receipt's `key_after_*` evidence
written during `_poll`.

Effect on the player: keys they just picked up never
appear in the shared canonical pool, so another client
cannot spend them on a locked door the server shares; the
chest reward is effectively invisible to co-op reconcile
until a wholesale resync papers over the loss.

## Cross-coupling

This pattern is the client-side analogue of the two
already-banked server-side conflations:

- [`COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`](COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md)
  — pig-hit server handler conflates queue-FULL with
  invalid hit via `duplicate || (A && B)`.
- [`COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`](COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md)
  — bomb/beedle server handlers share the same single-bool
  conflation shape.

All three findings call out
[`COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md`](COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md)
as the in-tree template whose tri-state enum return
structurally forecloses this bug class.

## Fix lane

Promote the single-bool return to a tri-state enum:

```c
typedef enum BlueWakeCoopPendingKeyPushResult {
    BLUEWAKE_COOP_PENDING_KEY_PUSH_ACCEPTED = 0,
    BLUEWAKE_COOP_PENDING_KEY_PUSH_INVALID,
    BLUEWAKE_COOP_PENDING_KEY_PUSH_CAPACITY,
} BlueWakeCoopPendingKeyPushResult;
```

The caller in `main.c` can then route `CAPACITY` to a
retry-on-next-poll path (defer the receipt, pop it back
into a bounded retry queue, or fast-call `_poll` to drain
stale/expired entries and reattempt once). `INVALID` stays
terminal with its existing log line.

Alternatively: keep the bool return and expose a tiny
`pending_key_receipts_is_full(queue)` probe the caller can
check first; either works, but the tri-state shape is
consistent with `coop_pig_feed_txn`'s established
discipline and the parallel server-side fix target.

Both files (header + source) live in-tree under
`runtime/host/src/`, so this ships in BlueWake, not
RecompCore.

## Fix-contract test

`tests/coop_pending_key_receipts_queue_full_conflated_test.py`
pins the vulnerable shape:

- The function signature in the header still returns `bool`
  (not an enum variant).
- Both `return false` sites still exist in the function
  slice: one gated on validation (`!receipt->key_before_valid`
  or slot-out-of-range), one gated on `free_entry == NULL`.
- The `main.c` caller still emits the "queue full or
  invalid" string acknowledging the collapsed signal.

`_FIX_APPLIED` detects any of: an enum/typedef named
`...PushResult` in the header, the symbol `CAPACITY` /
`PENDING_KEY_PUSH_CAPACITY` added to the file, OR a
`pending_key_receipts_is_full` probe helper in the header.

## Related

- [`COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`](COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md)
  — server-side sibling conflation.
- [`COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`](COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md)
  — bomb/beedle server conflation; same tri-state fix lane.
- [`COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md`](COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md)
  — the in-tree tri-state API template.
- [`COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md`](COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md)
  — adjacent chest-reward silent-drop in the same
  tbox-reward authorize path; different mechanism but
  overlapping blast surface.

## Status

Root cause confirmed from a direct source audit on
2026-12-04. Ships in BlueWake tree
(`runtime/host/src/coop_pending_key_receipts.{c,h}`).
