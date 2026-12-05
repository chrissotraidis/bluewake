# Co-op door-spend candidate queue-FULL conflated with invalid — 2026-12-04

## Mechanism

`bluewake_coop_door_spends_note_with_switch` in
`runtime/host/src/coop_door_spends.c` returns a single `bool` that
collapses three distinct outcomes into one `false`:

1. **Permanent invalid** — `queue == NULL`, `actor_id == 0`, `stage_name
   == NULL`, `retrace == 0`, `key_stage >= STAGES`, or a malformed
   switch metadata (lines 42-45).
2. **Intentional conflict reject** — an existing candidate for the same
   `actor_id` + `stage_name` with different `room`, `key_stage`, or
   `switch_metadata` (lines 61-63). Deliberate per the comment at lines
   58-60: "Conflicting room/key metadata must not create a second spend
   candidate for that door (and thereby inflate a multi-key
   confirmation count)."
3. **Transient queue FULL** — no free candidate slot among 16
   (`BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES`); lines 69-70.

The single caller at `runtime/host/src/main.c:9983-9989`:

```c
if (!bluewake_coop_door_spends_note_with_switch(
        &g_coop_door_spends, actor_id, stage, room, key_stage,
        switch_metadata, g_host_retrace_count)) {
    fprintf(stderr,
        "[coop-world] keyed-door interaction queue full or invalid; "
        "spend attribution remains disabled\n");
    return;
}
```

The log message literally spells out the ambiguity: "queue full or
invalid". The caller then early-returns with no retry path — the
door-spend attribution for this interaction is permanently lost.

## Blast radius

The queue has 16 candidates and candidates expire at 600 retraces
(~10 s at 60 Hz). In a dungeon segment where multiple players open
keyed doors in rapid succession, the queue can plausibly fill. When it
does, the next keyed-door interaction's spend candidate is silently
dropped; the subsequent `bluewake_coop_door_spends_confirm` cannot
match it, and `BLUEWAKE_COOP_DOOR_SPEND_MATCH_NONE` is returned at the
confirm site. Downstream the spend attribution is treated as "player
had no outstanding candidate" — the small-key decrement on the shared
dungeon counter can be misattributed, double-counted on the ambiguous
leg, or dropped entirely.

This is the 5th member of the **queue-FULL / invalid conflation**
family:

| Finding doc                                                        | Primitive                                  |
|--------------------------------------------------------------------|--------------------------------------------|
| `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`  | server `queue_pig_hit_command_locked` FULL |
| `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`     | server bomb/beedle txn-ledger FULL         |
| `COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04.md`     | client small-key receipt queue FULL (8)    |
| `COOP_DOOR_SPENDS_QUEUE_FULL_CONFLATED_2026-12-04.md` (this doc)   | client door-spend candidates FULL (16)     |

## Fix lane

The in-tree template is `coop_pig_feed_txn.c`, which returns the
tri-state enum `BlueWakeCoopPigFeedResult` with `CAPACITY` as its own
distinct variant (see `COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md`). The
door-spend primitive should adopt the same contract:

```c
typedef enum BlueWakeCoopDoorSpendNote {
    BLUEWAKE_COOP_DOOR_SPEND_NOTE_OK = 0,
    BLUEWAKE_COOP_DOOR_SPEND_NOTE_INVALID = 1,
    BLUEWAKE_COOP_DOOR_SPEND_NOTE_CONFLICT = 2,
    BLUEWAKE_COOP_DOOR_SPEND_NOTE_CAPACITY = 3,
} BlueWakeCoopDoorSpendNote;

BlueWakeCoopDoorSpendNote bluewake_coop_door_spends_note_with_switch(
    BlueWakeCoopDoorSpends* queue, …);
```

The caller at `main.c:9983` then routes `CAPACITY` to a retry path
(for instance a bounded per-retrace reattempt of the deferred note)
rather than a terminal "spend attribution disabled" early return.

This ships in the BlueWake tree
(`runtime/host/src/coop_door_spends.c` + its single `main.c` caller),
not RecompCore.

## Fix-contract test

`tests/coop_door_spends_queue_full_conflated_test.py` pins:

- `bluewake_coop_door_spends_note_with_switch` still returns `bool`.
- The capacity-exhaustion leg at line 69-70 still exists (`if
  (free_candidate == NULL) return false;`).
- The caller at `main.c` still has the "queue full or invalid" log
  line that proves the two legs are conflated.

`_FIX_APPLIED` detects a tri-state return by looking for a `CAPACITY`
or `NOTE_CAPACITY` enum variant or return-type changed off `bool`.

## Related

- `COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04.md` —
  prior client-side sibling in the same subsystem area (small-key
  receipts versus door spends).
- `COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md` — in-tree template.
- `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`,
  `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md` —
  server-side siblings of the same pattern.

## Status

Root cause confirmed from inline audit on 2026-12-04. Ships in
BlueWake tree (`runtime/host/src/coop_door_spends.c` +
`runtime/host/src/main.c:9983`).
