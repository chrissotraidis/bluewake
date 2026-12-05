# Co-op server bomb/beedle txn-ledger FULL conflated with invalid — 2026-12-04

## Mechanism

Two handlers in `windows/src/coop_server.c` share the same
conflation shape found in the pig-hit case: a single-bool
`accepted` return collapses permanent failure (bad proposal,
missing session-store, reducer-not-ready) and transient
failure (txn-ledger FULL) into one terminal REJECTED.

### Bomb transactions

Primitive `bomb_transaction_apply_locked` at
`coop_server.c:6773-6835`. The RESERVE path at line 6814-6816:

```c
if (g_key_progress_auth.bomb_transaction_count >=
        BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY)
    return false;
```

returns `false` when the server-side bomb-transaction ledger
is full — a transient (the ledger drains as transactions
settle).

Caller handler at `coop_server.c:11850-11866`:

```c
const bool accepted = bomb_transaction_apply_locked(slot, &proposal);
if (proposal.event_id > g_shared_frame.world_event_acknowledged[slot])
    g_shared_frame.world_event_acknowledged[slot] = proposal.event_id;
g_shared_frame.world_event_result[slot] = accepted
    ? BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED
    : BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
```

On ledger-FULL, `accepted = false`, the ack advances past
the event, and the result is terminal REJECTED. The client
retires the RESERVE from its FIFO and never retries.

### Beedle transactions

Identical shape. Primitive `beedle_transaction_apply_locked`
at `coop_server.c:6983-7020`. Caller handler at
`coop_server.c:11867-11885`.

## Why this bites

The legacy one-step trade kind `BLUEWAKE_COOP_WORLD_BEEDLE_TRADE`
at `coop_server.c:11886` is explicitly rejected to force
clients onto the durable RESERVE/FINISH path. That path is
the only way to complete a transaction under the current
protocol. If RESERVE is terminal-rejected on transient
ledger-FULL, the player cannot complete the transaction
until a full-state resync papers over the lost reservation.

## Family picture

Three server-side handlers now have the same conflation
pattern:

| Handler            | Lines         | Transient primitive                    |
|--------------------|---------------|---------------------------------------|
| PIG_HIT_RESULT     | 11907-11948   | `queue_pig_hit_command_locked` FULL   |
| BOMB_RESERVE/FINISH | 11850-11866  | `bomb_transaction_apply_locked` FULL  |
| BEEDLE_TRADE_*     | 11867-11885   | `beedle_transaction_apply_locked` FULL |

The pig-hit one has its own doc
(`COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`)
because its mechanism uses a `lookup_fn && queue_fn`
composite and merits its own test. The bomb and beedle
cases share a simpler primitive shape so one doc covers
both.

## Fix lane

**Template already in-tree**: the pig-feed transaction
subsystem shows the exact fix shape. See
`COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md` —
`coop_pig_feed_txn.c` returns a tri-state
`BlueWakeCoopPigFeedResult` enum with `CAPACITY` as its own
distinct value, so callers can route resource exhaustion
separately from invalid without any ambiguity. The bomb
and beedle primitives should adopt the same contract.

Two options:

1. **Minimum fix** — per primitive, return a tri-state
   (`enum { TXN_OK, TXN_REJECTED, TXN_RETRY_LATER }`) and
   route `TXN_RETRY_LATER` in the handlers to a new
   `BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER` variant
   without advancing `world_event_acknowledged`.
2. **Broader fix** — introduce the `RETRY_LATER` variant
   once, at the shared-frame level, and have every world-
   event handler emit it on transient resource exhaustion.
   This also benefits the pig-hit handler and any future
   additions.

Option 2 is the shared-concern target; option 1 lets the
two handlers ship independently if the shared variant lands
later. Either way, co-located fix lane with the pig-hit
doc.

## Fix-contract test

`tests/coop_server_txn_ledger_full_conflated_test.py` pins:

- The two primitives still exist and still return `bool`.
- Both ledger-FULL checks still exist (bomb and beedle).
- Both handlers still have the single-bool `accepted`
  mapping where false → REJECTED + ack-advance.

`_FIX_APPLIED` detects either:
- A tri-state return from the primitives (the string
  `TXN_RETRY_LATER`, `TXN_FULL`, or similar enum variant
  in the function slice); OR
- A `RETRY_LATER` branch in either handler.

## Related

- `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`
  — the first case of this pattern; same fix lane.
- `COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`
  — client-side silent-drop family that this server-side
  terminal-REJECT pattern cross-couples with.
- `COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md`
  — the single-slot wire loss that must be addressed before
  a `RETRY_LATER` variant is reliable.

## Status

Root cause confirmed from fork audit on 2026-12-04. Ships
in BlueWake tree (`windows/src/coop_server.c`).
