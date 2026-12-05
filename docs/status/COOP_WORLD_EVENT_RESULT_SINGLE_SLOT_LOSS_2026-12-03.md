# Co-op world-event result single-slot loss — 2026-12-03

## Finding

`BlueWakeCoopSharedFrame` in
`runtime/host/src/coop_protocol.h:904-905` carries exactly ONE
result slot per player:

```c
uint64_t world_event_result_id[BLUEWAKE_COOP_PLAYERS];
uint8_t  world_event_result[BLUEWAKE_COOP_PLAYERS];
```

Every world-event arm in `serve_player`
(`windows/src/coop_server.c:11836-11899` and sibling arms
through ~12506) overwrites both unconditionally under
`g_state_lock`. The player-packet loop decodes world events
serially as they arrive on TCP, so N events in one client
frame all overwrite the same slot — **only the last survives
until the next shared-frame publish.**

The client worker at `coop_client.c:1812-1831` reads
`snapshot.world_event_result_id[g_slot]` once per poll and
ingests it into the `g_world_event_result_ids[64]` cache.
A compaction at line 706-718 requires `receipt_result_known`
(via `client_world_event_result_locked`) to compact durable-
receipt kinds listed at lines 514-518.

## Mechanism

1. A client submits two durable-receipt events in the same
   frame — e.g. a `TBOX_SMALL_KEY_RECEIPT` and a
   `PICKUP_AWARD_RECEIPT`, or a bomb RESERVE+FINISH pair
   chased by a beedle TRADE in <16 ms.
2. The server dispatches both and writes the second's result
   into the shared-frame slot, clobbering the first's.
3. The client worker polls once, sees only the second
   result, and the first event's `receipt_result_known`
   never flips to `true`.
4. The first event sits pending forever; since
   `event_id <= acknowledged` is true, the server treats
   resends as idempotent and re-overwrites the shared slot
   with the newer event's result on each resend.
5. The client resends the first event every frame. The
   pending queue grows until it hits
   `CLIENT_PENDING_WORLD_EVENT_CAPACITY` — at which point
   the reconnect-replay-wedge path at
   `COOP_CLIENT_RECONNECT_REPLAY_WEDGE_2026-12-03.md`
   becomes reachable through live play.

## Soft edge

Players typically fire durable receipts seconds apart, so
sub-frame doubles are rare. Play that could trigger it:

- Chest + nearby pickup in the same frame (open + pick up).
- RESERVE + FINISH for a bomb use.
- A beedle TRADE that overlaps a bomb RESERVE.

## Fix lane

Widen the shared-frame slot to a small ring (8 entries is
plenty) and publish each dispatched event's result into the
next ring position under lock. Client-side, ingest every
unseen ring entry per poll rather than just one. This is a
wire-format change — bump the protocol version.

Smaller intermediate: change the shared-frame slot to a
counter + queue of pending results per slot, with a cursor
the client acknowledges — still wire-breaking.

No known fix lane that avoids a wire-format bump.

## Shipping lane

RecompCore (protocol change) + BlueWake (server shared-frame
schema). This will land together with a protocol version
bump.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; doc + fix-contract test lock the invariant so
a wire-schema widen auto-activates the pin.
