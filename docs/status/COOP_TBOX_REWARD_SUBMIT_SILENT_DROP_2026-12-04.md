# Co-op chest-reward submit silently drops FULL — 2026-12-04

## Mechanism

`host_coop_authorize_shared_tbox_reward` at
`runtime/host/src/main.c:25936-25995` is called synchronously
from the chest-reward authorization path. The caller must
decide authorize/deny within a single game-thread frame, so
the function submits a TBOX_OPEN world-event and then
blocks up to 1500ms waiting for the server's committed
world-object echo.

At line 25975 the submit discards its return value:

```c
(void)bluewake_coop_client_submit_world_event(&event);
```

The next statement at 25977-25979 blocks:

```c
BlueWakeCoopWorldObject committed = {0};
const bool received = bluewake_coop_client_wait_for_world_object(
    entity_id, BLUEWAKE_COOP_WORLD_TBOX_OPEN, stage, room, 1500u,
    &committed);
```

If the submit returns `false` — world-event queue full,
transient backpressure, or a mid-reconnect state that
slipped past the `connected()` check at line 25947 (the
three reconnect findings can race the cheap connected
check, see
`COOP_CLIENT_RECONNECT_FLAG_LEAK_2026-12-03.md`,
`COOP_CLIENT_RECONNECT_REPLAY_WEDGE_2026-12-03.md`,
`COOP_CLIENT_LATE_FRAME_RECONNECT_2026-12-03.md`) — the
host still waits the full 1500ms. The wait inevitably
times out (`"server claim timed out"` log at line 25993),
`authorized` resolves to `false`, and the chest visually
opens via its retail callback **but no item is awarded**.

Game-visible result: a disappeared reward. The player sees
the chest animation complete; nothing is in Link's hand.

## Why the (void) was chosen

The same `(void)`-cast-swallows-FULL shape appears at
`coop_client.c:2568`, banked as
`COOP_INPUT_EVENTS_FULL_SILENT_DROP_2026-12-03.md`. That
finding is about press/release pair loss on input events.
The shape here is the same, but the loss cost is higher: a
one-shot game reward rather than a dropped input edge.

The cast likely reflects an assumption that "the wait will
tell us anyway." It does not — the wait only reports
whether a committed world-object arrived, not whether the
submit got on the wire in the first place.

## Fix lane

Two options, in increasing order of change:

1. **Minimum fix** — consume the return at line 25975:
   ```c
   if (!bluewake_coop_client_submit_world_event(&event)) {
       fprintf(stderr, "[coop-world] chest reward deferred "
               "(submit queue full)\n");
       return false;  // caller's retry path handles it
   }
   ```
   Caller retries on the next retrace. A denied authorize
   does not burn the chest — the retail chest-open gate at
   the callsite is driven by `authorized == true`.
2. **Richer contract** — return a tri-state
   (authorize/deny/retry-later) so the caller can
   distinguish "server said no" from "submit backpressure,
   try again next frame."

RecompCore fix. One-concern change — the input-events-FULL
sibling can ship separately.

## Fix-contract test

`tests/coop_tbox_reward_submit_silent_drop_test.py` pins:

- The `(void)bluewake_coop_client_submit_world_event(&event);`
  line still exists inside
  `host_coop_authorize_shared_tbox_reward`.
- The surrounding function still waits 1500ms via
  `bluewake_coop_client_wait_for_world_object` with that
  timeout.

`_FIX_APPLIED` detects the submit's return value being
consumed in a conditional (`if (!...submit_world_event`),
`bool x = ...submit_world_event`, or similar) inside the
same function slice.

## Related

- `COOP_INPUT_EVENTS_FULL_SILENT_DROP_2026-12-03.md` —
  same `(void)`-cast shape, different callsite, different
  loss cost.
- `COOP_CLIENT_RECONNECT_FLAG_LEAK_2026-12-03.md`,
  `COOP_CLIENT_RECONNECT_REPLAY_WEDGE_2026-12-03.md`,
  `COOP_CLIENT_LATE_FRAME_RECONNECT_2026-12-03.md` — the
  reconnect-side races that make the `connected()` guard
  insufficient.
- `COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md`
  — adjacent protocol-wire issue on the same TBOX_OPEN
  event.

## Status

Root cause confirmed from fork audit on 2026-12-04. Ships
in RecompCore; one-concern change.
