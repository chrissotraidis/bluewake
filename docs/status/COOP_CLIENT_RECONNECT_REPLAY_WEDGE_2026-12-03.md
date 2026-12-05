# Co-op client reconnect replay wedges on tbox overflow — 2026-12-03

## Finding

`reconnect_client_transport` at
`runtime/host/src/coop_client.c:1534-1555` does three things in
sequence after a successful reconnect handshake:

1. Assigns the new socket: `g_socket = reconnected;` (line 1534).
2. Replays the beedle outbox:
   `client_queue_beedle_replay_locked()` (line 1549). This
   appends to `g_pending_world_events[]`, bumps
   `g_pending_world_event_count`, and consumes
   `g_next_world_event_id`.
3. Replays the tbox outbox:
   `client_queue_tbox_replay_locked()` (line 1553). If this
   fails with `"durable TBOX receipts exceed the pending event
   queue"`, the function `mailbox_unlock()`s and `return false`.

**Three problems on the tbox-fail path:**

- **Beedle writes are not rolled back.** The N events appended
  in step 2 stay in `g_pending_world_events[]` with new IDs
  consumed from `g_next_world_event_id`. A subsequent reconnect
  attempt replays beedle again on top of these, duplicating the
  queue.
- **`g_socket` is never closed.** The new socket from step 1 is
  still open and assigned when the function returns false. The
  `reconnect_client_transport` guard at line 1488
  (`if (!g_client_hello_valid || g_socket != BW_INVALID_SOCKET)
  return false;`) now wedges every future reconnect call — the
  worker can never reconnect again.
- **`g_worker_failed` / `g_reconnect_in_progress` are not
  touched.** The success path clears both at lines 1564–1566;
  this failure path leaves them in whatever state the caller
  set, which combined with the sticky-flag bug covered by
  `COOP_CLIENT_RECONNECT_FLAG_LEAK_2026-12-03.md` compounds the
  silent-degrade.

## Soft edge

Tbox outbox overflow requires `beedle + tbox > pending-event
queue capacity`. In typical play that quota is comfortably
below the cap, but a long disconnect during a high-churn
beedle scene (DRC shop, Rock Spire, Windfall) could get close.
The failure mode is "reconnect appears to succeed once, then
silently refuses to reconnect ever again, with duplicated
beedle events queued."

## Fix lanes

1. **Capacity precondition**: compute
   `required = g_beedle_outbox.count + g_tbox_outbox.count` and
   bail with the clearer error BEFORE touching the socket or
   the pending queue, when
   `required > CLIENT_PENDING_WORLD_EVENT_CAPACITY - g_pending_world_event_count`.
2. **Snapshot + rollback**: capture
   `g_pending_world_event_count` and `g_next_world_event_id`
   before beedle; on tbox failure, restore both and zero the
   intermediate slots.
3. **Always clean up the socket on failure**:
   `close_socket(g_socket); g_socket = BW_INVALID_SOCKET;`
   before every `return false;` on the post-handshake arm.

Lane 1 alone removes the overflow case. Lane 3 is independent
and should land regardless — a failed post-handshake replay
must not wedge the reconnect guard.

## Shipping lane

RecompCore. `coop_client.c` is shared runtime.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; doc + fix-contract test lock the invariants.
