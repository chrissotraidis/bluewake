# Co-op enemy-death predicates — cleared 2026-12-04

## Positive finding

The enemy-death classification surface in
`runtime/host/src/coop_enemy_death.c` holds up under audit.
The file is stateless — it defines only read-only predicates
plus one mutator that honors the partial-write-on-error
contract, and one carefully-documented deliberate overwrite.
No table, no retrace timer, no lock, no scene-reset state.

Scope note: there is no `coop_actor_tombstone.c` as a
dedicated subsystem. Tombstone STATE lives in two already-
audited places:

- Client-side scene-prune helpers in
  `coop_actor_lifecycle.c` — cleared in
  `COOP_ACTOR_LIFECYCLE_NON_IDENTITY_HELPERS_CLEARED_2026-12-04.md`.
- Server-side shard tombstone masks in `coop_server.c` —
  cleared on disconnect, confirmed in
  `COOP_SERVER_RUNTIME_IDENTITY_EDGES_CLEARED_2026-12-04.md`.

What's left in `coop_enemy_death.c` (373 lines + 68-line
header) is classification logic that reads but never
accumulates state.

## What was checked

- **Read-only predicates** (bool-returning, no state):
  `bluewake_coop_enemy_tombstone_has_terminal_presentation`,
  `_moblin_tombstone_has_terminal_death`,
  `_darknut_tombstone_has_terminal_death`,
  `_runtime_enemy_tombstone_death_allowed`,
  `_scene_owner_terminal_death_may_apply`,
  `_enemy_replica_death_allowed`,
  `_stalfos_switch_proof_valid`,
  `_inheritance_supported`,
  `_enemy_death_switch`. All read from a snapshot and return
  a verdict; no mutation, no capacity, no retrace timer.
- **`bluewake_coop_enemy_tombstone_inherit_terminal_death`
  (lines 132-303)** — the one mutator. Copies validated
  fields from `previous` into `tombstone` across 7 enemy
  profile branches. Each branch validates first (early
  `return false`), then writes, then `return true`. The
  outer guard at lines 135-143 (`max_health <= 0 ||
  health != 0` etc.) gates everything. The partial-write-
  on-error contract is honored at every bail.
- **`bluewake_coop_enemy_death_switch` (lines 333-373)** —
  writes `*switch_out = 0u;` at line 342 BEFORE the
  `health != 0` check. This is not a partial-write bug:
  the in-file comment at lines 340-341 documents it
  deliberately — "Do not let a caller reusing its output
  buffer accidentally replay the previous actor's death
  switch after this sample is rejected." This is an
  intentional false-with-overwrite contract. Callers must
  not assume "false ⇒ untouched" here; the contract is
  "false ⇒ zero, true ⇒ populated".

## Scope limit

The fork hunted for `coop_actor_tombstone.c` and found no
such file. Remaining unaudited subsystem helpers are
`coop_wire_hash.c`, `coop_hash_ring.c`, `coop_sea_zone.c`,
`coop_pig_feed_txn.c`, `coop_actor_parent.c`,
`coop_actor_transform.c`, `coop_actor_index.c`. Those are
candidates for future ticks.

## Related

- `COOP_ACTOR_LIFECYCLE_NON_IDENTITY_HELPERS_CLEARED_2026-12-04.md`.
- `COOP_SERVER_RUNTIME_IDENTITY_EDGES_CLEARED_2026-12-04.md`.
- `COOP_ACTOR_BIRTH_TICKETS_CLEARED_2026-12-04.md`.

Fourteen positive-finding docs now (nine on 12-03, five on
12-04).

## Status

Captured from a fork audit on 2026-12-04. No change needed.
