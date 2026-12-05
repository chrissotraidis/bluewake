# Co-op ship-binding — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_ship_binding.c` (231 lines) is a
mixed module: six pure predicates for ownership/claim
reporting plus a small LIFO scope-stack of 16 entries that
tracks Link execution frames while the native hooks rebind
the boat singleton. Cousin of the already-cleared
`coop_carry_binding.c`. The audit confirmed every mutator
validates before touching tracker state, and every
pop/unwind path memsets the freed slot before decrementing
`count`, so a stale pointer can never leak past the stack
top.

## What was checked

- **Validate-first on every mutator**. `begin`, `end`,
  `force_unwind`, and `promote_to_parent` all reject
  (NULL tracker, zero actor, zero stack pointer, invalid
  player number, `count > CAPACITY` corruption)
  *before* any write. The explicit `count > CAPACITY`
  check (lines 110, 150, 171, 202) is defensive against a
  corrupted tracker and is independent of the `==
  CAPACITY` overflow guard at line 111 — the pair is the
  write-safety contract.
- **LIFO zero-before-shrink discipline**. `end` calls
  `memset(top, 0, sizeof(*top))` at line 160 before
  `--tracker->count`, so the slot that is about to move
  out of the live window is already zeroed. Same shape in
  `force_unwind` (lines 188-190: clear every slot from
  `match` up to `count`, then truncate), and in
  `promote_to_parent` (line 227: zero nested before
  decrementing count). A later `count+` push cannot
  inherit an earlier scope's fields.
- **`begin` collision checks are two-axis**. A new frame
  is refused when either (a) the same `bound_ship_pointer`
  is already held for a *different* owner (defends against
  reused guest pointers claimed by two servers), or (b)
  the exact `(link_actor, guest_stack_pointer)` pair is
  already on the stack (defends against re-entry on the
  same call frame that would stack two saves of the same
  rebound singleton and then leak on single return).
- **`driver_slot` fails closed on duplicate claims**. The
  dual-owner guard at lines 56-62 scans every eligible
  slot and returns `BLUEWAKE_COOP_SHIP_NO_DRIVER` if any
  non-driver slot also claims the same `boat_owner_player`.
  Without this each simulator could independently accept a
  different rider for the same boat.
- **`owner_report` sticky-through-gaps**. The authoritative
  assignment is preserved through transient
  procedure/status drops; only a confirmed `GET_OFF` or
  leaving sea can release it. The two `0xFFu` legs make
  the "no new claim" semantic explicit in the return
  value rather than letting a gap become a dismount.
- **`control_slot` provisional-rider gate**. Owner input
  may bridge the next server poll only when
  `assigned_driver_player == 0u` (explicit "unassigned")
  *and* `owner_provisional_rider` *and* the owner slot is
  eligible. Any stale/malformed assignment value fails
  closed instead of granting owner input alongside a
  server-assigned different driver.
- **`valid_player_number` is [1, 4]**. Zero is reserved
  for "no claim" at the `owner_report` return level; the
  private helper enforces the invariant on every
  player/owner argument.
- **No partial-write-on-error**. Already observed by the
  tree-wide
  `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04`
  sweep; re-verified here — the only output pointer is
  `saved_pointer_out` and it is written only on the
  `return true` leg of `end`/`force_unwind`.

## Sub-observation, not worth its own doc

`begin` evaluates `tracker->count >= CAPACITY` as two
separate predicates joined with `||` (lines 110-111). A
single `>= CAPACITY` would collapse the two, but the pair
expresses intent (corruption vs. simple overflow) and is
harmless.

## Fix-contract test

`tests/coop_ship_binding_cleared_test.py` drift-pins:

- Four mutators present; each includes a
  `count > BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY`
  corruption guard.
- `memset(...` of a scope precedes every `--tracker->count`
  / `tracker->count = match` shrink (zero-before-shrink
  invariant).
- `begin` has the two-axis collision check (same ship with
  different owner AND same actor/frame pair).
- `driver_slot` scans every slot for a duplicate claim and
  returns `BLUEWAKE_COOP_SHIP_NO_DRIVER` on duplicate.
- `owner_report` routes through `valid_player_number` on
  both `local_override` and `authoritative_owner`.
- `control_slot` requires all three conditions
  (`assigned_driver_player != 0u`, `owner_provisional_rider`,
  valid owner) to grant provisional owner input.

## Related

- `COOP_CARRY_BINDING_PREDICATES_CLEARED_2026-12-04.md` —
  sibling predicate module (carry vs. ship).
- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — tree-wide sweep that already observes this file has no
  staged-write sites.
- `COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md` — adjacent
  "scope outlives frame" failure class; this file does not
  reproduce that pattern because every push is matched to
  a frame-key'd pop/unwind and the trackers live inside
  per-session state.

## Status

Captured from an audit on 2026-12-04. No change needed.
