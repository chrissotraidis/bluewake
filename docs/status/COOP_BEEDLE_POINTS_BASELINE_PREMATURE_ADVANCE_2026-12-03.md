# Co-op beedle-points baseline premature advance — 2026-12-03

## Finding

A periodic poll watching `wallet_points` at
`runtime/host/src/main.c:10305-10313` advances the baseline
BEFORE attempting to enqueue the point-award event:

```c
const u8 previous = g_coop_beedle_points_previous;
g_coop_beedle_points_previous = current;    // 10306 — baseline advances
if (award_return && current > previous) {
    const u8 delta = (u8)(current - previous);
    if (!bluewake_coop_client_submit_beedle_award(delta))
        fprintf(stderr,
                "[coop-beedle] durable award queue failed (delta=%u)\n",
                (unsigned)delta);           // logs; no retry, no rollback
}
```

## Mechanism

`g_coop_beedle_points_previous` is a co-op-local bookkeeping
variable. Its job is to track the last wallet value the server
was informed about, so that next-retrace `delta = current -
previous` captures the new earning to be submitted.

If `submit_beedle_award(delta)` fails (pending-event ring full —
reachable through the drift path in
`COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md` or the
overflow case in
`COOP_CLIENT_RECONNECT_REPLAY_WEDGE_2026-12-03.md`), the baseline
is already at `current`. Next retrace reads `previous = current`,
computes `delta = 0`, and never re-attempts.

The server never learns the player earned those points. Peer
pouches diverge silently until a session reset.

## Soft edge

Submit failure requires the pending-event queue to be at or
near capacity — not common in normal play, but the symptom
(silent peer pouch divergence) is one of the quieter failure
modes. The shared-frame single-slot loss finding
(`COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_...`) shows the
queue can drift to capacity under live load.

## Contrast with the tbox/pickup/key receipt sites

The tbox/pickup/key receipt emit sites in `main.c` (e.g.
around 26070) advance their own counters BEFORE the submit on
purpose: those are post-hoc receipts of state the game has
already applied unilaterally. The baseline for those is
"what the local game committed", not "what the server knows".

The beedle-points baseline is categorically different. It is
NOT a receipt of local commitment — it exists specifically to
feed the delta on each retrace. Premature advance breaks its
contract.

## Fix lane

Move the baseline advance to run only on successful submit:

```c
const u8 previous = g_coop_beedle_points_previous;
if (award_return && current > previous) {
    const u8 delta = (u8)(current - previous);
    if (bluewake_coop_client_submit_beedle_award(delta))
        g_coop_beedle_points_previous = current;
    else
        fprintf(stderr,
                "[coop-beedle] queue full; retry next retrace\n");
} else {
    g_coop_beedle_points_previous = current;   // no-award case
}
```

Next retrace reads the unchanged `previous` and re-computes
`delta` against the still-unreported wallet value.

## Shipping lane

RecompCore.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; doc + fix-contract test.
