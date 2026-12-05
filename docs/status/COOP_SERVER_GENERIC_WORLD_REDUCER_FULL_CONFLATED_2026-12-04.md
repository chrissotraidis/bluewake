# Co-op server generic world-reducer FULL conflated with INVALID — 2026-12-04

## Mechanism

The generic world-event handler in `windows/src/coop_server.c`
at lines 11980-12511 dispatches to the `coop_world_state` tri-
state reducer and `stage_pickup_progress_commit_locked`. The
reducer's return type `BlueWakeCoopWorldApplyResult` is a true
tri-state (APPLIED / DUPLICATE / CONFLICT / FULL / INVALID) —
structurally sound at the reducer level — but the handler
collapses it back to a two-state wire result at
lines 12506-12510:

```c
g_shared_frame.world_event_result[slot] =
    (apply_result == BLUEWAKE_COOP_WORLD_APPLIED ||
     apply_result == BLUEWAKE_COOP_WORLD_DUPLICATE)
        ? BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED
        : BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
```

So `WORLD_FULL` (transient — object store or pending-pickup
table at capacity) and `WORLD_INVALID` (permanent) and
`WORLD_CONFLICT` (stale) all collapse to REJECTED.

Just above, at lines 12499-12502, the handler ack-advances the
event watermark whenever `durable_commit_failure == false`:

```c
if (!durable_commit_failure && proposal.event_id >
    g_shared_frame.world_event_acknowledged[slot])
    g_shared_frame.world_event_acknowledged[slot] =
        proposal.event_id;
```

`durable_commit_failure` is set only when a persistence flush
fails — not on `WORLD_FULL`. The event watermark advances on
transient FULL, the client retires the event from its retained
FIFO, and the world update is permanently lost.

### Two FULL return paths

`runtime/host/src/coop_world_state.c` has two FULL returns:

- Line 1264 — TRANSIENT_SWITCH kind, new object, store full
  (`state->object_count >= BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS`).
- Line 1311 — generic new-object path (TBOX_OPEN,
  PICKUP_RESERVED, SWHEAVY_TOGGLE, MOVEBOX_PATH_NODE,
  MUTABLE_STATE, DOOR_UNLOCKED, TRANSIENT_SWITCH, etc.), same
  capacity gate.

`windows/src/coop_server.c:2333` has a third FULL return in
`stage_pickup_progress_commit_locked`, when the pending-
pickup commits table is full. This one too reaches the same
conflation at line 12506-12510 when `pickup_finalization`
events (PICKUP_CLAIM) take the reducer path.

The handler's own `printf` at line 12540-12541 even names the
transient explicitly:

```c
else if (apply_result == BLUEWAKE_COOP_WORLD_FULL)
    printf("World-state object capacity reached; proposal rejected.\n");
```

— confirming the distinction exists at the log level but is
lost at the protocol level.

## Blast radius

On a loaded session where the world-state object store or
pending-pickup table has saturated (`WORLD_STORE_MAX_OBJECTS`
is a hard cap, and objects are never evicted in the generic
path), every subsequent new-object world event is terminal-
REJECTED and retired from the client FIFO:

- New TBOX_OPEN → chest stays unopened on authority; client
  retires the event, so its next retrace does not re-send.
- New PICKUP_RESERVED → pickup never finalizes; peer may
  observe a ghost claim.
- New DOOR_UNLOCKED → door spend is lost; the small-key may
  or may not refund depending on the duplicate code path.
- New SWHEAVY_TOGGLE / MOVEBOX_PATH_NODE → shared switch /
  box stays in its previous state on authority while the
  client already committed locally; peers observe divergence
  until the next full reconcile.

Because objects do not evict in the generic new-object path,
the FULL state is sticky across the whole session: once the
store saturates, every future unique shared-world event is
lost. In practice this is a soft session-length ceiling on
world-state throughput.

## Family picture

This is the **sixth** member of the queue/ledger-FULL vs
permanent-failure conflation family:

| Site                                   | Doc                                                          | Transient primitive                     |
|----------------------------------------|---------------------------------------------------------------|-----------------------------------------|
| server PIG_HIT_RESULT (11907-11948)    | `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md` | `queue_pig_hit_command_locked` FULL     |
| server BOMB RESERVE/FINISH (11850-11866)| `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`   | `bomb_transaction_apply_locked` FULL    |
| server BEEDLE TRADE RESERVE/FINISH (11867-11885) | `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`   | `beedle_transaction_apply_locked` FULL  |
| client small-key receipts              | `COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04.md`   | 8-entry pending-key queue FULL          |
| client door-spends                     | `COOP_DOOR_SPENDS_QUEUE_FULL_CONFLATED_2026-12-04.md`           | 16-slot door-spend ledger FULL          |
| **server generic world reducer (11980-12511)** | **this doc**                                                 | **`WORLD_STORE_MAX_OBJECTS` / pending-pickup** |

## Fix lane

**Template in-tree**: `coop_pig_feed_txn.c` uses a tri-state
enum with `CAPACITY` routed distinct from `INVALID`
(`COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md`). The world-state
reducer *already is* tri-state at the reducer level — the fix
is purely at the handler: route `WORLD_FULL` to a
`BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER` variant without
advancing `world_event_acknowledged`, so the client re-emits
on next retrace.

```c
if (apply_result == BLUEWAKE_COOP_WORLD_FULL) {
    // Transient — object store saturated; let the client retry.
    g_shared_frame.world_event_result_id[slot] = proposal.event_id;
    g_shared_frame.world_event_result[slot] =
        BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER;
    // Do NOT advance world_event_acknowledged[slot].
    ReleaseSRWLockExclusive(&g_state_lock);
    continue;
}
```

Same shared-concern fix lane as the pig-hit / bomb / beedle
docs: introducing one `RETRY_LATER` wire variant benefits all
server-side conflation sites at once, and closes the sticky
world-store saturation footgun.

Ships in BlueWake tree (`windows/src/coop_server.c`).

## Fix-contract test

`tests/coop_server_generic_world_reducer_full_conflated_test.py`
pins the vulnerable pattern:

- `apply_result` of `BLUEWAKE_COOP_WORLD_FULL` still collapses
  to `REJECTED` in the generic-dispatcher result mapping.
- The ack-advance at lines ~12499-12502 still fires when
  `durable_commit_failure == false`, so FULL events are
  retired from the client FIFO.
- Both reducer FULL returns (lines 1264, 1311 in
  `coop_world_state.c`) and the pending-pickup FULL return
  at `coop_server.c:2333` still exist.

`_FIX_APPLIED` detects any of:
- A distinct `RETRY_LATER` enum variant referenced in the
  generic handler slice.
- A `WORLD_FULL` check that short-circuits *before* the
  ack-advance.
- A separate `else if (apply_result == BLUEWAKE_COOP_WORLD_FULL)`
  branch in the result-mapping ternary that writes something
  other than `REJECTED`.

## Related

- `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`
  — first case of the pattern; same fix lane.
- `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`
  — bomb/beedle server-side conflation; same fix lane.
- `COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md` — in-tree tri-
  state API template.
- `COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md` —
  the shared-frame single-result-slot loss that must be
  addressed before a shared `RETRY_LATER` variant is
  reliable.
- `COOP_SERVER_ACK_ADVANCE_SURFACE_MAP_2026-12-04.md` — the
  8 ack-advance write sites; this doc is the generic one
  (3 of the 8).

## Status

Root cause confirmed from autonomous audit on 2026-12-04.
Ships in BlueWake tree (`windows/src/coop_server.c` +
`runtime/host/src/coop_world_state.c`).
