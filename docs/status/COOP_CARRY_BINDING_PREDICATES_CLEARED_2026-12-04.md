# Co-op carry-binding predicates — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_carry_binding.c` (77 lines, six pure
predicates) is a stateless helper module. No I/O, no
globals, no mutation of caller buffers. The audit focused on
whether the predicates correctly reject the confusing-near-
identity cases they were built to handle.

## What was checked

- **Pure functions only**: all six entry points take
  scalars by value and return `bool`. No output pointer,
  no partial-write-on-error class risk. The
  `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04`
  drift-pinner already observes that this file has no
  staged-write sites.
- **Invalid-sentinel discipline**: every predicate rejects
  both `0u` and `UINT32_MAX` as actor/process sentinels.
  The `matches` and `is_locally_held` predicates also
  reject `actor == local_link` so Link himself never
  classifies as a carried prop.
- **`has_partial_match` is pointer-only**: the function
  returns `pointer_matches && !process_matches`. The
  header and inline comment both make the design choice
  explicit — process IDs name an actor type (shared by
  multiple same-type props), so a process-only match would
  bind every rock on screen to Link. The predicate exists
  solely to bridge a short-lived process-ID update where
  the pointer is stable but the process ID has flipped.
- **`is_candidate` ignores process ID**: it deliberately
  `(void)`-casts `held_process_id` and `actor_process_id`
  and routes through `is_locally_held`, which is
  pointer-only. Defensive against future callers who might
  try to tighten the check and accidentally re-introduce
  the process-ID-as-identity failure mode.
- **`identity_matches` requires both axes**: the cached
  room-correction match requires `cached_process_id ==
  process_id` AND `cached_actor_id == actor_id`. Guest
  pointers are reused across spawns, so stable
  network-identity and process-identity must both agree.
- **`local_carry_unwind_may_run` guards are explicit**:
  requires `coop_enabled`, not `simulator_mode`,
  `live_local_link`, `exact_actor_identity`,
  `carry_profile`, `canonical_active`, both player slots
  in `[1, BLUEWAKE_COOP_PLAYERS]`, and
  `canonical_carrier != local_player` so a player's own
  unwind path is not taken against themselves.

## Sub-observations (not worth their own doc)

- The module is under 80 lines and all six predicates are
  independently verifiable. Any subtle future bug in this
  area is more likely to land in the callers (`main.c`'s
  carry-authority block or the carry-unwind globals
  already banked in
  `COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md` and
  `COOP_SCENE_RESET_SHARED_FIX_LANE_2026-12-04.md`) than
  in this predicate layer.

## Fix-contract test

`tests/coop_carry_binding_predicates_cleared_test.py`
drift-pins:

- Both `0u` and `UINT32_MAX` are explicitly checked in
  every predicate (invalid-sentinel discipline).
- `actor != local_link` appears in `matches` and
  `is_locally_held` (Link-is-not-a-prop invariant).
- `is_candidate` discards its process-ID arguments via
  `(void)`-cast.
- `has_partial_match` returns `pointer_matches &&
  !process_matches` (not just `pointer_matches`).
- `identity_matches` requires both the process-ID equality
  AND the actor-ID equality.

## Related

- `COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md` — carry-
  unwind global-state lifecycle (the callers of
  `local_carry_unwind_may_run`).
- `COOP_SCENE_RESET_SHARED_FIX_LANE_2026-12-04.md` — shared
  reset target for scene-leak carry globals.
- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — the tree-wide partial-write sweep that confirmed this
  file has no staged-write sites.

## Status

Captured from an audit on 2026-12-04. No change needed.
