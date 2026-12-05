# Co-op input-events FULL/SEQUENCE_EXHAUSTED silently swallowed — 2026-12-03

## Finding

The sole caller of `bluewake_coop_input_events_sample` at
`runtime/host/src/coop_client.c:2568-2569` casts its return
to `(void)`:

```c
(void)bluewake_coop_input_events_sample(&g_input_event_queue,
                                         sampled_buttons);
```

The function (declared in `coop_input_events.c:20-32`) can
return `FULL` or `SEQUENCE_EXHAUSTED`. Both outcomes leave
`queue->sampled_buttons` unchanged — the internal baseline is
NOT advanced to the new value. The caller never learns the
sample was refused.

## Mechanism

The input-event queue is a 64-entry ring with cumulative
server-side acknowledgement
(`BLUEWAKE_COOP_INPUT_EVENT_CAPACITY`). When the server stops
acking (network stall, high replay-queue depth) the ring fills.
In that window, every retrace the caller:

1. Calls `_sample(queue, new_buttons)`.
2. `_sample` observes `queue->count == CAPACITY`, returns
   `FULL` without touching `sampled_buttons`.
3. Caller ignores the return. Still ships
   `input_with_events.buttons = sampled_buttons;` (line 2574),
   so the server sees the current held-state.
4. **But** when the queue later drains and a sample succeeds,
   the XOR diff is computed against the pre-stall baseline.
   Any press-then-release that fully completed during the
   stall shows `changed = sampled_buttons ^ new_buttons = 0`
   and is collapsed into **zero edges**.

Game logic that reacts to press-edges — throw-stone cancel,
item use, menu confirm, sword-swing timing — silently misses
these transitions.

Secondary: `g_input_event_queue_full` is set at line 2571 but
read only for telemetry; no callsite retries or back-pressures.

## Soft edge

Under stable network conditions the server acks keep the ring
below capacity and the bug never fires. The severity scales
with network stalls and replay-queue depth — the same
conditions that already exercise the reconnect-replay wedge
(see `COOP_CLIENT_RECONNECT_REPLAY_WEDGE_2026-12-03.md`).

## Fix lanes

1. **Hold baseline on FULL**: on a `FULL` or
   `SEQUENCE_EXHAUSTED` return, the caller must suppress the
   current frame's physical `buttons` field to
   `queue->sampled_buttons` (hold the last acknowledged
   baseline until drain) and retry next retrace. The server
   still sees a coherent held-state, and the next successful
   `_sample` XORs correctly.
2. **Widen the ring**: increase `_CAPACITY` to 256 and keep
   the silent-drop semantics. Still loses press-then-release
   transitions on deep stalls, but the window shrinks.

Lane 1 is closer to correct and has no wire-format change.
Lane 2 is a workaround.

## Shipping lane

RecompCore. `coop_client.c` and `coop_input_events.c` are both
shared runtime.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; doc + fix-contract test.
