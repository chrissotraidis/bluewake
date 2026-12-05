# Co-op client snapshot-ingest / frame-apply ordering — cleared 2026-12-03

## Positive finding

The snapshot-ingest and frame-apply paths in
`runtime/host/src/coop_client.c` hold up under audit. No
publish-before-validate ordering gap; no cross-thread torn
reads on the frame-apply path; no race where the game thread
could see a partially-updated snapshot.

## What was checked

- **Publish point at line 1876**: the worker executes
  `g_network_frame = snapshot;` under `mailbox_lock()`
  (acquired at 1812, released at 1880). Whole-struct
  assignment is serialized with any reader that also takes
  the lock.
- **Primary consumer at line 2595** inside
  `bluewake_coop_client_exchange`: `*frame_out = g_network_frame;`
  under `mailbox_lock()` acquired at 2516. The full struct
  copy happens under lock, then any local-slot overlay runs
  on `frame_out` (thread-local) after unlock.
- **Cross-thread pending state** —
  `g_pending_input`/`_transform`/`_pose`/`_progress`/`_hash`/
  `_simulator_ack`/`g_have_outgoing`: writer at 2584-2592 and
  reader at 1629-1637 both run under `mailbox_lock()`.
- **`g_last_host_frame`, `g_have_cached_frame`,
  `g_cached_frame`**: touched only on the game thread. No
  cross-thread race.
- **`client_ack_world_events_locked`** at line 1880 reads
  `g_network_frame.world_event_result_id[g_slot]` immediately
  after the 1876 assignment inside the same lock scope.
  Ordered.

## One sub-observation, not worth a doc of its own

The profile telemetry at `coop_client.c:2544-2546` and
`coop_client.c:2617-2618` reads `g_network_frame.actor_count`
and `g_network_frame.world_object_count` **outside** the
mailbox lock. A concurrent `g_network_frame = snapshot;` on
the worker could produce a torn-read value here.

Those fields feed only `client_exchange_profile_record`, not
frame-apply. The blast radius is wrong telemetry numbers at
most — not a game-visible effect. Fixing would move the two
reads inside the already-held critical section a few lines
earlier. Trivial, low priority.

## Related

- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`.
- `COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md`.
- `COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md`.
- `COOP_SERVER_PUBLISHER_MASK_CLEARED_2026-12-03.md`.
- `COOP_SERVER_SIMULATOR_PATH_CLEARED_2026-12-03.md`.
- `COOP_SERVER_JOIN_HANDSHAKE_CLEARED_2026-12-03.md`.

Seven positive-finding docs now.

## Status

Captured from a fork audit on 2026-12-03. No change needed.
