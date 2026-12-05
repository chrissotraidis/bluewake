# Co-op main.c fire-and-forget emit family extension — 2026-12-04

## Mechanism

The already-banked family
(`COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`)
captured four direct `(void)bluewake_coop_client_submit_world_event(...)`
call sites in `runtime/host/src/main.c`. The hunt left the
*wrapper* sites untreated: `main.c` defines three static
helpers that themselves end in
`return bluewake_coop_client_submit_world_event(&event);`,
and every caller of each wrapper discards the return with
`(void)`. The bomb transaction submit discard is in the same
shape via a `coop_client.c` wrapper.

Same mechanism, different surface: a submit that fails on
outbox-FULL returns `false`, every caller throws the bool
away, the emit is lost with no retry.

## New sites

### 1. `host_coop_pickup_submit_reservation` at `main.c:24347-24358`

Body:

```c
static bool host_coop_pickup_submit_reservation(
    const BlueWakeCoopPickupTxn* txn) {
    ...
    return bluewake_coop_client_submit_world_event(&event);
}
```

Called `(void)` at: `main.c:24650, 24765, 24945, 25037`
(PICKUP_RESERVED emit for every pickup txn transition).

### 2. `host_coop_pickup_submit_final_claim` at `main.c:24360-24382`

Returns the submit result. Called `(void)` at
`main.c:24652, 24809, 25039, 26183` (PICKUP_CLAIM
finalize). The wrapper itself sets `note_finalization`
only on a *true* submit — so caller-side `(void)` loses
the retry signal the wrapper carefully preserved
internally.

### 3. `host_coop_submit_transient_switch` at `main.c:25520-25563`

Body ends `return bluewake_coop_client_submit_world_event(&event);`.
Called `(void)` at `main.c:28855` (TRANSIENT_SWITCH emit on
scene-switch toggle).

### 4. `bluewake_coop_client_finish_bomb` (`coop_client.c:3110-3118`)

Wraps `client_submit_bomb_transaction`. Called `(void)` at
`main.c:27043` (BOMB_FINISH after an actual detonation).

## Blast radius

**Pickup reservation (4 sites)**: a lost RESERVED means the
pickup is never visible to the server, so no other client
sees it reserved; the local player holds the item
locally, peers see it still on the ground. Next resync
papers over.

**Pickup claim (4 sites)**: a lost CLAIM is worse. The
server still holds a RESERVED for this player's slot.
Until the server GCs the reservation (session-length
state), the item is locked: peers see the reservation,
and the reserving player's claim never advances past the
reserved-but-not-claimed state. `note_finalization` only
runs on success, so the next retrace *will* retry — but
the retry is itself fire-and-forget, so under sustained
outbox pressure the claim can be lost for many retraces.

**Transient switch (1 site)**: a dropped TRANSIENT_SWITCH
means the server never sees the toggle; peer worlds keep
the old switch state until the player hits it again or a
full-state resync replays it. For one-way state changes
(gates, bridges) peers remain desynced in the meantime.

**Bomb finish (1 site)**: a dropped BOMB_FINISH leaves the
bomb's outcome unreconciled on the server. The
reservation is already stored (via `reserve_bomb`); the
finish is what proves the detonation (committed vs
cancelled) and reveals the post-inventory sequence. A
lost finish leaves an "unresolved bomb transaction" in
the client's outbox that the submit-primitives doc
(`COOP_CLIENT_SUBMIT_PRIMITIVES_CLEARED_2026-12-04.md`)
noted as a hard guard against further beedle trades —
dropping the finish also permanently pins the beedle
trade path until the client reconnects.

## Fix lane

Same shape as the original 4-site family: the fix is
*caller-side* — adopt a `consume_return + retry_later`
pattern, routing failed submits through the same retry
queue that would land as part of a shared fix for the
original family (likely a new
`BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER` variant on
the server — see
`COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`
option 2). For pickup claim, `note_finalization` must move
inside the retry path so a successful resend re-marks it.

## Fix-contract test

`tests/coop_main_fire_and_forget_emit_family_extension_test.py`
pins:

- All 4 wrapper-function definitions still exist at their
  lines.
- All 10 `(void)`-cast call sites still exist and still
  discard the wrapper return (lines 24650, 24652, 24765,
  24809, 24945, 25037, 25039, 26183, 27043, 28855).
- The 4 original direct sites still exist (25363, 25517,
  25975, 30918) — same guarantee as the original family's
  test.

`_FIX_APPLIED` detects:

- A retry-queue helper such as `host_coop_retry_submit_*`
  or `bluewake_coop_retry_queue_push`; OR
- `RETRY_LATER` string mentioned in the extended slice; OR
- All 10 new sites rewritten to capture the bool and route
  on false.

## Related

- `COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`
  — the original 4-site family this extends.
- `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`,
  `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`,
  `COOP_SERVER_GENERIC_WORLD_REDUCER_FULL_CONFLATED_2026-12-04.md`
  — server-side cross-coupling; a `RETRY_LATER` variant
  there is the shared fix target for both sides.
- `COOP_CLIENT_SUBMIT_PRIMITIVES_CLEARED_2026-12-04.md`
  — the submit primitives themselves are clean; this
  finding is pure caller-side.

## Status

Root cause confirmed from `main.c` call-site sweep on
2026-12-04. Ships in BlueWake tree
(`runtime/host/src/main.c` + `coop_client.c` call sites).
