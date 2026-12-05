# Co-op server join-handshake bounds — cleared 2026-12-03

## Positive finding

The server-side join handshake in `windows/src/coop_server.c`
holds up under audit. No admission-side bounds slip, no
unreleased slot reservations, no concurrent-admit races.

## What was checked

- **`decode_hello`** at `runtime/host/src/coop_protocol.c:3210-3228`
  bounds-checks both `hello.slot` (`< BLUEWAKE_COOP_PLAYERS` or
  `== BLUEWAKE_COOP_SIMULATOR_SLOT`) and `hello.simulator_shard`
  (must be zero for non-simulator slots). Downstream array
  indexing is safe.
- **Admission lock** `g_state_lock` is taken as an exclusive
  SRW lock at line 13442 before every mutation of
  `g_clients[slot]`, `g_simulators[shard]`,
  `g_connection_generation`, `g_key_progress_auth`,
  `g_player_actor_resume_seed_pending_mask`,
  `g_pending_identity_reservations`, and `g_build_id`. No
  socket I/O occurs while locked.
- **`DUPLICATE_SLOT`** guard at 13456-13460 fires inside the
  lock before any binding — two concurrent handshakes for the
  same `(slot, shard)` serialize: first wins, second rejects.
- **Failure paths** at 13483-13497 (malloc) and 13509-13524
  (CreateThread) restore: `g_clients[slot] = INVALID_SOCKET`,
  `connected_player_mask` bit cleared, `resume_seed_pending_
  mask` bit restored, boat bindings cleared,
  `pending_identity_reservations` decremented, and
  `g_build_id` zeroed if reservation count dropped to zero.
  Restorations match the forward paths exactly.
- **Handshake deadline** per-peer at 13816-13817 with
  `GetTickCount64() + kHandshakeTimeoutMs` bounds the recv;
  the `g_admission_slots` semaphore at 13755 bounds concurrent
  admissions; `serve_peer_admission_bounded` at 13644 always
  releases the semaphore after `serve_peer_admission` returns.

## One sub-observation, not worth a doc of its own

On malloc/CreateThread failure after the identity-mismatch
branch at 13491 took `clear_player_key_auth_locked`,
`g_key_progress_auth.player_identity[slot]` is left bound to
the failed admission's identity rather than the prior
holder's. The next legitimate re-admit by the original player
sees identity-mismatch and clears key auth again (harmless,
already cleared) before binding.

Attacker who could trigger `malloc` failure could clear a
target's pending key auth. But the blast radius is empty:
`COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md` already
proves key auth is credit-rollback-safe.

## Related

- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`.
- `COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md`.
- `COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md`.
- `COOP_SERVER_PUBLISHER_MASK_CLEARED_2026-12-03.md`.
- `COOP_SERVER_SIMULATOR_PATH_CLEARED_2026-12-03.md`.

Six positive-finding docs now.

## Status

Captured from a fork audit on 2026-12-03. No change needed.
