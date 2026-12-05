# Co-op server publisher_mask bookkeeping — cleared 2026-12-03

## Positive finding

`g_player_actor_publisher_mask` bookkeeping in
`windows/src/coop_server.c` holds up under audit. No bits
left set across disconnect; no bits set without matching
generation protection; no race windows between concurrent
`serve_player` threads for the same slot.

## What was checked

- **Set site (line 12635)**: `|= (1u << slot)` fires inside
  `serve_player`'s actor-poll handler, under `g_state_lock`,
  only after the sequence-exhaustion guard passes.
- **Clear site (lines 13354-13357)**: `&= ~(1u << slot)` fires
  once in the `disconnected:` cleanup under lock, with the
  `simulator_active` recompute. The adjacent comment flags
  that this must precede carry-authority handoff.
- **Admission re-admit (around 13495)**: does not touch
  publisher_mask. Safe because admit only reserves the slot —
  the bit is set later by a successful actor publish. If the
  prior session's disconnect cleared it, a new admit starts
  with bit=0, as expected. The `DUPLICATE_SLOT` guard at
  13457 prevents concurrent `serve_player` threads for the
  same slot, so there is no overlap window.
- **Admission-failure cleanup** at lines 13556-13578 (malloc)
  and 13602-13624 (CreateThread): does not touch
  publisher_mask. Safe for the same reason — admit never
  sets it. The sibling mask
  `g_player_actor_resume_seed_pending_mask` IS mutated by
  admit and IS correctly restored on both failure paths.
- **Read sites** (lines 683, 5352, 5500, 9525, 9619, 9939,
  10097): all under `g_state_lock` and consistent with the
  "set once a shard is a live publisher, clear on disconnect"
  invariant.

## One sub-observation, not worth a doc of its own

On malloc/worker failure during admission,
`g_connection_generation[hello.slot]` is not rolled back — it
stays bumped. This is correct (invalidates any lingering
prior-session poll) but means every failed admit burns one
generation. Unreachable in practice (UINT64_MAX generations).

## Related

- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`.
- `COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md`.
- `COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md`.
- `COOP_SERVER_SIMULATOR_PATH_CLEARED_2026-12-03.md`.

Five positive-finding docs now.

## Status

Captured from a fork audit on 2026-12-03. No change needed.
