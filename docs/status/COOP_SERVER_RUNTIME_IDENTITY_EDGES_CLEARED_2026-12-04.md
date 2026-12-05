# Co-op server runtime-identity tracker edges — cleared 2026-12-04

## Positive finding

The runtime-identity tracker edges in
`windows/src/coop_server.c` hold up under audit. Admit,
disconnect, and reconnect discipline is sound; no cross-
slot leakage, no stale identity carryover that is not
deliberate, no revision-tear or lock-discipline gap.

## What was checked

- **Admit reset path** at `coop_server.c:11785-11810`:
  zeroes `world_event_acknowledged[slot]`,
  `world_event_result_id[slot]`,
  `world_event_result[slot] = UNKNOWN`,
  `player_simulator_ack[slot]`, progress-reducer per-slot
  reset, last-progress mask bit cleared, tombstone-ack
  masks cleared per shard. All under `g_state_lock`
  exclusive.
- **Disconnect cleanup** at `coop_server.c:13324-13378`:
  releases unfinalized pickups and baselines, cancels bomb
  reservations with a persistence flush, clears the
  `publisher_mask` bit, releases carry authorities, clears
  `connected_player_mask`, zeroes
  `players`/`transforms`/`poses`/`hashes`,
  `simulator_ack`, and the input-event trio
  (`g_input_event_highest_relayed[slot]`,
  `g_input_event_acknowledged[slot]`,
  `g_shared_frame.input_event_acknowledged[slot]`). All
  under `g_state_lock` exclusive.
- **Deliberate identity retention** at
  `coop_server.c:13345-13347` + `13497-13498`:
  `g_key_progress_auth.player_identity[slot]` is kept
  across disconnect so a same-identity reconnect inherits
  authorization. A different identity triggers
  `clear_player_key_auth_locked` at line 13496. Beedle
  reservations are retained by durable-outbox replay
  design, not a leak.
- **Generational guard**: `g_connection_generation[slot]`
  bumps on each admit. Stale cached pointers compare-fail
  on mismatch. Not cleared on disconnect — correctly, to
  distinguish "same slot, new session" from "stale
  reference to old session".
- **Scene-change**: the server does not track per-player
  scene identity in `coop_server.c`. Scene is implicit in
  the transforms it accepts. No server-side scene reset
  needed; the main.c side is where the three open scene-
  leak docs live (spawn-override, guest-call-stage,
  carry-unwind).

## One sub-observation, not worth a doc of its own

Admit zeros the `world_event_*` trio; disconnect zeros
the `input_event_*` trio. Each path covers only its half.
This works today because every admit is preceded by a
complete disconnect cleanup — a server-process lifetime
has symmetric pairing.

If a disconnect handler crashed partway through its
cleanup, however, the next admit on that slot could inherit
stale input-event watermarks. The window is narrow (the
disconnect block is all under one lock acquisition and
runs straight-line) and nothing in the current tree can
reach it, but a defensive redundant-reset in admit would
harden it against a future crash-safe-resume refactor.

Not worth a fix-contract test — this is a brittleness
smell, not a reachable bug.

## Related

- `COOP_SERVER_RUNTIME_BIRTH_GRANT_LEAK_2026-12-03.md` —
  birth-grant leak specifically.
- `COOP_SERVER_PUBLISHER_MASK_CLEARED_2026-12-03.md`.
- `COOP_SERVER_JOIN_HANDSHAKE_CLEARED_2026-12-03.md`.
- `COOP_SERVER_SHARED_FRAME_PUBLISH_CLEARED_2026-12-03.md`.
- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`.

Twelve positive-finding docs total now across the audit
campaign (nine on 12-03, three on 12-04).

## Status

Captured from a fork audit on 2026-12-04. No change needed.
