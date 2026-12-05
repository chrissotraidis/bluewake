# Co-op server shared-frame publish ordering — cleared 2026-12-03

## Positive finding

The shared-frame publish paths in `windows/src/coop_server.c`
hold up under audit. No field advances before its dependents
under a visible sequence bump; every write-group and the
snapshot that feeds a given send cycle share one lock
acquisition; no cross-lock composition.

## What was checked

- **Simulator-path publish** at lines 11484 and 11510:
  `++g_shared_frame.simulator_sequence` and
  `snapshot = g_shared_frame` are both under `g_state_lock`,
  in the correct bump-then-snapshot order.
- **Player actor-poll publish** at lines 12630-12638:
  `UINT64_MAX` check, `publisher_mask |= bit`,
  `simulator_active = 1`, and the sequence bump all run in
  one lock scope.
- **serve_player writes** at lines 12800-12968:
  `players[slot]`, `game_info_hashes[slot]`, `poses[slot]`,
  `transforms[slot]`, `sea_spawn_anchor`, and `progress` all
  written under `g_state_lock`.
- **serve_player snapshot copy** at line 12969:
  `snapshot = g_shared_frame` under lock; the local snapshot
  is then mutated by `append_scene_actors` /
  `copy_simulator_actor_cache` outside the shared frame.
- **Lock release** at line 13081 before any socket I/O:
  encoding at line 13085+ consumes only the local snapshot.
- **Disconnect cleanup** at lines 13354-13374:
  `publisher_mask` clear → `simulator_active` recompute →
  `connected_player_mask` clear →
  `players/transforms/poses/hashes` zero — all under lock,
  released at line 13375.

## One sub-observation, not worth a doc of its own

Between the snapshot copy at line 12969 and the lock release
at line 13081, a few trace prints read
`g_shared_frame.connected_player_mask` /
`g_shared_frame.simulator_active` directly rather than from
the already-captured local `snapshot`. All still under lock,
so safe — a readability smell, not a bug.

## Related

- `COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md`.
- `COOP_CLIENT_FRAME_APPLY_ORDERING_CLEARED_2026-12-03.md`.
- `COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md`.
- `COOP_PREMATURE_ADVANCE_SIBLING_HUNT_CLEARED_2026-12-03.md`.
- `COOP_SERVER_JOIN_HANDSHAKE_CLEARED_2026-12-03.md`.
- `COOP_SERVER_PUBLISHER_MASK_CLEARED_2026-12-03.md`.
- `COOP_SERVER_SIMULATOR_PATH_CLEARED_2026-12-03.md`.
- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`.

Nine positive-finding docs now.

## Status

Captured from a fork audit on 2026-12-03. No change needed.
