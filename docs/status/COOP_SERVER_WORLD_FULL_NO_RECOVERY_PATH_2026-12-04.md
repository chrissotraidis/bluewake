# Co-op server WORLD_FULL has no recovery path — 2026-12-04

## Mechanism

Follow-on to `COOP_SERVER_GENERIC_WORLD_REDUCER_FULL_CONFLATED_2026-12-04.md`.
That doc proves transient `WORLD_FULL` is wire-encoded as terminal
REJECTED. This doc audits the server's recovery surface and shows
the ceiling is sticky end-to-end: the server emits no periodic
full-state rebroadcast that would let a client re-observe the
world and re-emit the dropped event.

### Three FULL return sites

| File                                   | Line  | Caller / scope                                      |
|----------------------------------------|-------|-----------------------------------------------------|
| `runtime/host/src/coop_world_state.c`  | 1264  | TRANSIENT_SWITCH new-object insert                  |
| `runtime/host/src/coop_world_state.c`  | 1311  | Generic new-object insert (TBOX, DOOR, SWHEAVY, …)  |
| `windows/src/coop_server.c`            | 2333  | Pending pickup-progress commits table               |

### Caller chain on FULL

All three paths flow into the generic dispatcher
(`coop_server.c:~11980-12511`). On `apply_result == WORLD_FULL`:

1. `coop_server.c:12499-12502` — `world_event_acknowledged[slot]`
   advances to `proposal.event_id` on any non-durable-failure
   result. The client retires the event from its retained FIFO.
2. `coop_server.c:12506-12510` — `world_event_result[slot]` is
   written to `ACCEPTED` only for APPLIED/DUPLICATE; everything
   else (including FULL) lands as REJECTED.
3. `coop_server.c:12540-12541` — a `printf` names it transient
   ("World-state object capacity reached; proposal rejected."),
   acknowledging the mislabel, but the wire-visible state has
   already collapsed.

### No recovery lane

Grepped `coop_server.c` for `world_resync`, `republish`,
`world_state_broadcast`, `send_world_state`, `full_state_sync`,
`full_world_state`, `world_objects_broadcast` — zero matches.
The only hit in the whole file is a comment at `:10504` using the
word "republishes" to describe simulator behavior, not a server
broadcast.

The practical consequence: once `g_world_state.object_count ==
BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS` in a long session, every
new-object world event (TBOX_OPEN, PICKUP_RESERVED, DOOR_UNLOCKED,
SWHEAVY_TOGGLE, MOVEBOX_PATH_NODE, …) proposed from that moment on
is terminal-REJECTED, with no path for the client to try again
except a full reconnect. TRANSIENT_SWITCH insert is identical.

## Blast radius

**Sticky soft session-length ceiling** that cannot be lifted by
any in-protocol action. In retail terms: after enough of a
dungeon run, pressing a floor switch, opening a chest, or
unlocking a door becomes a no-op on peer clients. The acting
player sees the local effect; peers see nothing. Session has to
be torn down and rebuilt to clear `g_world_state.object_count`.

The 16-slot `g_pending_pickup_commits[]` at `coop_server.c:2333`
hits this sooner than the main store, since it only drains once
each pickup's receipt-chain settles.

## Fix lane

Two companion fixes needed, both already named in the
generic-reducer-conflation doc:

1. Introduce `BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER` and
   route FULL to it without advancing
   `world_event_acknowledged[slot]`. Client re-emits on its next
   retrace.
2. Introduce an eviction lane in the reducer for TRANSIENT_SWITCH
   and the long-tail new-object kinds, or a periodic full-state
   rebroadcast keyed off a low-watermark so the ceiling drains.

This doc adds no new fix — the generic-reducer doc already names
the shape. This doc pins the "no recovery lane" surface so a
future change that adds a rebroadcast is detected and the test
retires automatically; and so a future change that adds *another*
FULL return site without a recovery lane is caught.

## Fix-contract test

`tests/coop_server_world_full_no_recovery_path_test.py` pins:

- Exactly three `BLUEWAKE_COOP_WORLD_FULL` return sites exist in
  the server tree — the two in `coop_world_state.c` and the one
  in `coop_server.c:2333`.
- The generic dispatcher at `coop_server.c` still advances
  `world_event_acknowledged[slot]` on any non-durable-failure
  result (line 12499-12502 shape).
- The generic dispatcher still maps non-APPLIED/non-DUPLICATE
  results — including WORLD_FULL — to REJECTED.
- `coop_server.c` still contains no identifier matching
  `world_resync`, `world_state_broadcast`, or `republish_world`
  that would indicate a client-triggered re-observe lane.

`_FIX_APPLIED` detects either:
- A `RETRY_LATER` wire variant used in the generic dispatcher; OR
- A rebroadcast or resync identifier wired into the server tree.

## Related

- `COOP_SERVER_GENERIC_WORLD_REDUCER_FULL_CONFLATED_2026-12-04.md`
  — the primary conflation finding; names the fix shape.
- `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`
  and `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`
  — the first server-side conflation members; same wire-result
  terminal pattern.
- `COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md` — the
  single-slot wire result that must be addressed before a
  RETRY_LATER variant is reliable.

## Status

Caller-chain audit on 2026-12-04. No change needed in this
doc; it hardens the surface so any future addition of a recovery
lane (or a fourth FULL return site) is caught by the drift-pinner.
