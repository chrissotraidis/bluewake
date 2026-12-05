# Co-op actor-input helpers — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_actor_input.c` (304 lines) owns
three concerns: a small frame-keyed scope stack for the
per-actor CPAD override, the CPAD-info encoder, and the
scene-scoped simulator input routing. The audit probed
each concern independently; all three hold up.

## What was checked

- **Scope stack keyed on stack pointer, not actor**. The
  guest return hook may expose a caller's saved `r30`
  rather than the actor passed at entry, so
  `bluewake_coop_actor_input_scope_pop` matches on
  `stack_pointer` alone (line 36) and keeps `actor` only
  as diagnostic evidence. The pop path writes the freed
  slot to all zeroes before decrementing count (line 39
  happens after `--*count` at line 38, so the write is to
  `scopes[*count]` which is now the new-top+1 — correct).
  `scope_unwind` clears every removed slot before
  truncating count (lines 63-65).
- **`consume_input_event` is strict +1 monotonic**. The
  loop at lines 292-301 skips every event with sequence
  `<= *consumed_sequence` (already-consumed), and the
  first unconsumed event *must* have sequence exactly
  `*consumed_sequence + 1u`. A gap (sender dropped a
  frame, or local client missed one) returns `false` with
  `*consumed_sequence` unchanged — the client cannot
  silently advance past a gap. `UINT64_MAX` is an explicit
  terminal sentinel at line 289.
- **`simulator_actor_input` only `SIMULATOR_SLOT` falls back
  to channel**. Any `active_actor_slot` outside
  `[0, BLUEWAKE_COOP_PLAYERS)` that is not the explicit
  sentinel returns the neutral input. Comment at lines
  272-278 spells the invariant out: an invalid slot must
  not accidentally borrow another player's controls and
  drive an unrelated actor.
- **Scene-match is four-way**. `simulator_scene_input` and
  `simulator_player_shares_scene` both require
  `scene_has_name && simulator_scene->active &&
  player->active && simulator_scene->room == player->room
  && memcmp(stage_name, stage_name) == 0`. Stage name has
  its own emptiness check so a zeroed scene buffer can't
  silently cross-match a zeroed player buffer.
- **No partial-write-on-error**. Already observed by the
  tree-wide
  `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04`
  sweep. The only in-function output pointers here are
  `event_out` / `consumed_sequence` in
  `consume_input_event` (both written only on the
  `return true` leg), `outermost` in the two scope
  helpers (only on `return true`), and `saved_pointer_out`
  patterns from the related ship-binding file.
- **CPAD button translation is a dense bit map**. The
  `translate_buttons` helper at lines 107-122 covers the
  12 retail buttons with explicit mask→mask mappings and
  returns `hold` directly; the caller derives `trigger`
  by `hold & ~previous_hold` so a pressed-and-released
  button in a single frame registers once and only once.
- **R-trigger-lock synthesis is edge-precise**. A digital
  R press forces `trigger_right = 1.0f`, sets
  `HOLD_LOCK_R = 1`, and sets `TRIGGER_LOCK_R = 1` only on
  the rising edge (`(previous_hold & 0x0400u) == 0u`).
  This matches `daPy_lk_c::setStickData`'s expectation
  that the lock bit mirrors `mDoCPd_Read`'s derivation
  from the analog trigger, which the per-Link override
  otherwise bypasses.
- **`spawn_transform_apply` writes shape_angle.y = 0**.
  Comment at lines 203-204 is explicit: the owner's
  current yaw belongs at `+0x0E`, never in
  `shape_angle.y`. The three-write sequence
  (`0x0C=0, 0x0E=yaw, 0x10=0`) pins the convention.

## Sub-observation, not worth its own doc

The scope-stack `scope_pop` writes `scopes[*count] = (…
){0};` *after* `--*count`, so the cleared slot is
"scopes[new_count]" (the old top). Order is correct but
subtle — a future refactor that reorders these lines would
instead zero the wrong slot. The drift-pinner holds the
exact two-line shape.

## Fix-contract test

`tests/coop_actor_input_cleared_test.py` drift-pins:

- `scope_pop` keys only on `stack_pointer` (actor is kept
  as evidence but does not gate the pop).
- The two-line `--*count; scopes[*count] = (…){0};`
  shape in `scope_pop` (zero the vacated slot).
- `consume_input_event` has the two-step gap/monotonic
  check (`<= consumed → continue`, `!= consumed+1 → false`).
- `UINT64_MAX` is still the terminal sentinel at the entry
  gate.
- `simulator_actor_input` routes through the explicit
  `BLUEWAKE_COOP_SIMULATOR_SLOT` sentinel and *only* that
  value falls back to the gamepad channel.
- Scene-match includes the empty-stage-name rejection in
  both the entry and helper.
- `translate_buttons` has 12 distinct button mappings.
- The R-trigger-lock rising-edge compare against
  `previous_hold & 0x0400u` is present.

## Related

- `COOP_CARRY_BINDING_PREDICATES_CLEARED_2026-12-04.md` —
  sibling pure-predicate module.
- `COOP_SHIP_BINDING_CLEARED_2026-12-04.md` — sibling
  scope-stack module (16-entry LIFO, same zero-before-
  shrink discipline).
- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — tree-wide sweep that already observes this file has no
  staged-write sites.

## Status

Captured from an audit on 2026-12-04. No change needed.
