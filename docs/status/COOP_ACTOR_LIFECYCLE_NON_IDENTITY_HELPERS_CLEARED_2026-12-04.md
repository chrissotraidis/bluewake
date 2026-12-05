# Co-op actor-lifecycle non-identity helpers — cleared 2026-12-04

## Positive finding

The non-identity helper surface of
`runtime/host/src/coop_actor_lifecycle.c` holds up under
audit. Scene-prune helpers, orphan reapers, state-machine
updaters, the actor-tombstone scanner, and the simulator
follow-slot chain all behave as the surrounding code
requires. No state leak across scene transitions, no
unbalanced ref-count, no bounds gap, no silent-drop path.

The identity surface (resurrection invariant, revision
tracker) is covered by its own two docs and not re-scanned
here.

## What was checked

- **Per-retrace state machines** (`actor_angles_enter/_leave/
  _sync`, `actor_phase2_begin/_end`, `control_admission_
  update`, `control_phase_update`, `spawn_batch_update`,
  `spawn_registration_observe/_expired`): each guards a
  `*last_retrace != retrace` idempotency check, and the
  begin/end pairs scope by `(actor, thread)` discriminators.
  `_registration_expired` has both a short-timeout against
  the observer-refreshed `started_retrace` AND an
  unconditional outer timeout against the fixed
  `requested_retrace` — so the apparent "keeps getting
  refreshed" smell is bounded by a real cap.
- **Scene-prune helpers** (`prune_stale_actor_stages`,
  `prune_stale_actor_scene` at `coop_actor_lifecycle.c:1762`,
  `frame_filter_actor_stage`): the pruners deliberately keep
  stage/room/profile/position after zeroing `active` and
  `actor_id` — the in-file comment calls this a "temporary
  authority handoff, never a gameplay despawn tombstone".
  `frame_filter_actor_stage` properly `memset`s trailing
  entries.
- **Orphan reapers** (`bluewake_coop_actor_recover_stale` at
  line 2015, `bluewake_coop_actor_leave_stage` at line 2035):
  `_recover_stale` clears `process_id`, `actor_pointer`,
  `controller_initialized`, and conditionally
  `last_spawn_slot` / `spawn_gate_open`. `_leave_stage` only
  clears `controller_initialized` — the design comment at
  `main.c:40548-40554` says to retain actor handles across
  stage-exit so Link can re-enter.
- **`actor_tombstone_was_sent`**: linear scan over a caller-
  supplied array; the sole callsite at
  `coop_server.c:11218-11239` passes a per-tick array capped
  at `BLUEWAKE_COOP_ACTOR_MAX_ENTITIES` via a bounded push at
  `coop_server.c:13073-13074`. No overflow, no stale-list
  carryover.
- **`actor_find_process_slot`**: ambiguity path (`matched_
  slot != COOP_NO_SPAWN_SLOT`) leaves the out-param
  untouched. Correct contract.
- **`simulator_follow_slot`**: preferred / current / first-
  connected fallback chain preserves ownership across
  reconnect per in-file comment.

## One sub-observation, not worth a doc of its own

`bluewake_coop_actor_leave_stage` at line 2035 takes five
output pointers (`process_id`, `actor_pointer`,
`model_pointer`, `last_spawn_slot`, `spawn_gate_open`) and
null-checks every one, but only ever writes one field
(`controller_initialized`).

Today's only caller at `main.c:40560` passes non-null globals
for all five, so there is no in-tree exposure. A future
caller passing NULL for any of the four unused pointers
gets a silent no-op where it may have expected the
controller to be suspended.

Either direction of refactor is defensible — widen the
helper to clear what it already null-checks, or drop the
dead parameters. Noted here so the choice is deliberate when
it comes.

## Related

- `COOP_ACTOR_LIFECYCLE_RESURRECTION_INVARIANT_2026-12-03.md`
  — identity guard.
- `COOP_ACTOR_REVISION_TRACKER_NO_SCENE_RESET_2026-12-03.md`
  — revision tracker.
- `COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md` — door-
  specific state leak.
- `COOP_RUNTIME_SPAWN_OVERRIDE_SCENE_LEAK_2026-12-03.md` —
  main.c side spawn-override.

Eleven positive-finding docs now (nine on 12-03, two on
12-04).

## Status

Captured from a fork audit on 2026-12-04. No change needed.
