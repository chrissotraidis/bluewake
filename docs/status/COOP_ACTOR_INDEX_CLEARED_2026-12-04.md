# Co-op actor-index lookup — cleared 2026-12-04

## Positive finding

The actor-index subsystem in
`runtime/host/src/coop_actor_index.c` holds up under audit.
It is a 2048-entry linear-probe hashtable built fresh once
per frame; the "build once, read many" model sidesteps the
usual incremental-update races, stale-entry leaks, and
despawn-leaves-stale-pointer concerns that the fork's
prompt listed.

## What was checked

- **`bluewake_coop_actor_index_build` (lines 16-72)**: opens
  with a full `memset(index, 0, sizeof(*index))` at line 21
  BEFORE the bounds check at 26-28. This is a **deliberate
  inverted partial-write contract**, documented in-source
  at the comment on lines 22-25: "A failed frame build must
  invalidate the previous frame's authority lookups too."
  `false ⇒ zeroed`, not `false ⇒ untouched`. Intentional,
  not a bug.
- **Capacity is `2048`, power-of-two**, compile-time
  asserted at `coop_actor_index.h:14-17`.
  `BLUEWAKE_COOP_ACTOR_MAX_ENTITIES` fits under 50% load
  per the header comment. The bucket mask `& (CAPACITY -
  1u)` is correct for both initial hash and probe
  wraparound.
- **Collision handling**: linear probe bounded by
  `probe < CAPACITY`. On a duplicate `actor_id` the entry
  is marked `ambiguous = true` and lookup at line 88-89
  returns NULL rather than silently choosing one — exactly
  the right contract for a duplicate.
- **Lookup (lines 74-101)**: early-returns on
  `entry->actor_index_plus_one == 0u` (empty slot, probe
  chain ended), re-verifies `actors[idx].actor_id ==
  actor_id` at lines 92-94 against the live snapshot
  (catches stale-index-vs-snapshot drift), and respects
  the `ambiguous` bit.
- **Carried-actor sidelist (lines 31-42)**: bounded at
  `BLUEWAKE_COOP_PLAYERS`. Overflow sets
  `carried_actor_overflow = true` so callers fall back to
  a full scan — explicit degradation, not a silent drop.
- **Ship-lookup helpers (lines 103-195)**: four unbatched
  linear scans with duplicate detection (two matches →
  NULL), stable-identity-only matching (mutable home /
  position excluded per header), and strict
  owner/parent/stage/room/parameters gating. No partial-
  write, no stale-pointer path.

## Why no stale-entry concerns

The build-on-every-frame model means there is no
incremental-update path to race, no despawn-leaves-stale-
entry case, and the re-verify-against-snapshot step in
lookup guarantees that any index-vs-snapshot drift inside
a single frame is caught.

## Related

- `COOP_ACTOR_LIFECYCLE_RESURRECTION_INVARIANT_2026-12-03.md`.
- `COOP_ACTOR_REVISION_TRACKER_NO_SCENE_RESET_2026-12-03.md`.
- `COOP_ACTOR_LIFECYCLE_NON_IDENTITY_HELPERS_CLEARED_2026-12-04.md`.
- `COOP_ACTOR_BIRTH_TICKETS_CLEARED_2026-12-04.md`.
- `COOP_ENEMY_DEATH_PREDICATES_CLEARED_2026-12-04.md`.

Fifteen positive-finding docs now (nine on 12-03, six on
12-04).

## Status

Captured from a fork audit on 2026-12-04. No change needed.
