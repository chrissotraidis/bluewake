# Co-op server simulator publish/poll path — cleared 2026-12-03

## Positive finding

The simulator subsystem in `windows/src/coop_server.c` holds up
under audit. No high-signal bug and no unpinned invariants worth
a fix-contract test.

## What was checked

- `serve_simulator` at line 11312 — admit/poll/disconnect is
  lock-guarded correctly.
- Per-connection `expected_sequence` (line 11340) is reset to
  0 on new connection; strict equality gate at line 11360
  prevents sequence inversion.
- `g_shared_frame.simulator_sequence` is bumped atomically
  under `g_state_lock` at line 11484 and symmetrically at the
  disconnect tombstone-bump at line 11730.
- `g_simulators[shard] == peer` cross-check at line 11718
  prevents a replaced socket's disconnect from clobbering a
  fresh admission.
- `g_simulator_connection_generation[shard]` and
  `g_shared_frame.simulator_active` are stamped under lock at
  admit and cleared symmetrically at disconnect.
- `reconcile_simulator_actors` writes cache entries only after
  the sequence increment and under lock.

## Two sub-findings, not worth their own doc

1. **`g_player_simulator_ack[slot]` is dead state.** Written at
   lines 12963-12964
   (`simulator_ack > g_player_simulator_ack[slot]` → update)
   and reset at 11786 / 13371, but no read site. Latent — a
   future reader would bank on monotonicity that only holds
   across a single connection lifetime. Low priority.

2. **UINT64_MAX sequence saturation has asymmetric cleanup.**
   At lines 11398-11402 the poll loop breaks before reaching
   the increment. At line 11729 the disconnect-cleanup
   `if (g_shared_frame.simulator_sequence != UINT64_MAX)`
   gate skips the tombstone-bump entirely — so every
   `active=1u` actor in that shard's cache stays "live" until
   server restart. Reaching UINT64_MAX requires ~2^64 polls
   (~584,000 years at 1M polls/sec); unreachable in practice.

## Related

- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`.
- `COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md`.
- `COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md`.

Four positive-finding docs now, covering: credit rollback,
transform wire symmetry, outbox ledger integrity, and the
simulator publish/poll path.

## Status

Captured from a fork audit on 2026-12-03. No change needed.
