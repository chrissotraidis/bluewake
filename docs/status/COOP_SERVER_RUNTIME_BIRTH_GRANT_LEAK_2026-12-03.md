# Co-op server runtime-birth grants leak across slot re-admission — 2026-12-03

## Finding

`windows/src/coop_server.c` has two independent cleanup helpers
for a joining player's slot but they are called from different
places, leaving one piece of state leaked across player-identity
change.

- `clear_player_key_auth_locked(slot)` at line 859 — clears
  key progress, reward counts, catchup pending, and
  player_identity.
- `clear_runtime_birth_grants_locked(slot)` at line 7163 —
  zeros `g_pending_runtime_birth_grants[slot][]` and
  `g_pending_runtime_birth_grant_counts[slot]`.

Callsites today:

- Simulator disconnect path at line 11704: calls
  `clear_runtime_birth_grants_locked` only.
- Admission identity-mismatch arm at line 13496: calls
  `clear_player_key_auth_locked` only.
- Player-disconnect cleanup block around line 13324: calls
  neither.

The two helpers are never paired.

## Mechanism

1. Player A disconnects while holding N pending runtime-birth
   grants (runtime actor-births authorized to A pending client
   ack). Those grants sit in
   `g_pending_runtime_birth_grants[slot][0..N]`.
2. Server's player-disconnect cleanup at 13324 releases
   pickups, authorities, publisher_mask, boat bindings,
   and shared-frame slots — but does NOT touch the birth-
   grant array.
3. Player B joins the same slot with a different
   `hello.player_identity`. Admission at 13496 sees the
   identity mismatch, calls `clear_player_key_auth_locked`,
   bumps `g_connection_generation[slot]`, but leaves the
   birth-grant array populated with A's pending tokens.
4. B's next frame-exchange consumes those grants. The server
   frame-apply reads `g_pending_runtime_birth_grants[slot]`
   into `frame->runtime_birth_grants[]`, and B is now
   attributed as the author of actors A caused the server
   to allocate. Replication state, snapshot ownership, and
   any durable identity (session-store runtime-actor rows)
   are misattributed.

## Soft edge

The window requires:
- A disconnects mid-flight with unacknowledged birth grants.
- B joins the same slot number fast enough that no
  intervening clean-slot admission with the same identity
  clears the grants (same-identity re-admit does not reach
  line 13496).

In the shipped co-op package this is rare — identities are
sticky and slot assignment is stable. But a session with
rapid reconnect churn (dev testing, flaky network) can
trigger it, and the symptom is silent misattribution.

## Fix lane

1. Add `clear_runtime_birth_grants_locked(hello.slot);`
   inside the identity-mismatch arm at line 13496, alongside
   `clear_player_key_auth_locked`.
2. Add both helpers to the player-disconnect cleanup block
   around line 13324 so the disconnect path is symmetric
   with the simulator-disconnect path.

Both are small localized edits.

## Shipping lane

BlueWake-local.

## Status

Captured from a fork audit on 2026-12-03. No code change today;
doc + fix-contract test.
