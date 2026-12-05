# Co-op actor-animation snapshot helpers — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_actor_animation.c` (718 lines) holds its
"validate everything first, then write" discipline uniformly across
every `*_snapshot_apply`, `*_frame_read`, and `*_frame_write` helper.
The file was the obvious next candidate for the partial-write-on-
error family just cleared tree-wide — none of its helpers slip the
discipline.

## What was checked

- **`bluewake_coop_crab_motion_snapshot_apply` (21-73)**: opening
  guard validates every callback, profile, state-flag, range check,
  and actor address at lines 31-42 before any `write8`/`write16`/
  `write32`. Per-field read-compare-write pattern is idempotent and
  only writes on real differences.
- **`bluewake_coop_kamome_target_snapshot_apply` (119-144)**: validates
  `kamome_target_valid`, the three position bits (NaN/Inf rejected at
  132-136) before the axis-write loop at 138-142. A partial-write on
  axis N is structurally impossible — all three axes pass the finite
  gate before any `write32`.
- **`bluewake_coop_kamome_motion_snapshot_apply` (146-190)**: the
  compound opening guard (154-165) includes a conditional
  finite-check on the optional `kamome_forward_target_bits` *before*
  any write; the writes at 167-188 are unconditional once past.
- **`bluewake_coop_pig_behavior_snapshot_apply` (192-367)**: the
  comment at line 301 is explicit: "Validate all destinations and
  values before the first write." The per-behavior gates at 217-289
  reject the whole snapshot, and the Inf check for `target_valid`
  behavior-0 pose (lines 295-298) runs before the actor_status write
  at 308.
- **`bluewake_coop_pig_unclassified_snapshot_apply` (369-419)**:
  opening guard + a second range-check block at 397-403 runs before
  any write. The early-return `true` at line 396 is a correct no-op
  bail (replica needs no transition).
- **`resolve_frame_address` (440-545)**: the only write to
  `*frame_address_out` is at line 543 on the success path. All profile
  branches, pointer-offset overflow checks, controller validation, and
  range checks happen first.
- **All `*_frame_read` / `*_frame_write` helpers (547-717)**: same
  pattern — resolve the frame address first (returns false on any
  failure), then NaN/Inf-check the bits, then write. No output pointer
  is touched until every precondition has passed.
- **`bluewake_coop_stalfos_animation_morf_component` (4-17)**: tri-state
  return (NONE/BODY/HEAD/AMBIGUOUS) already in place — the ambiguous
  case is distinguished rather than collapsed into NONE.
- **`bluewake_coop_actor_animation_snapshot_should_apply` (94-117)**:
  pure predicate, no mutation path, no output pointer.
- **`bluewake_coop_kamome_animation_matches` (422-438)**: pure
  predicate chain over authoritative fields.

## One sub-observation, not worth a doc

`pig_behavior_snapshot_apply` has a very large per-behavior guard
(lines 217-289) that handles five `pig_behavior` variants including
the `BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL` legacy value. Adding a
sixth behavior would require threading a new guard block *and* a new
write block at 329-356; a pair of per-behavior validator/projector
tables would make the invariant easier to prove. Not a correctness
bug today.

## Related

- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md` —
  the tree-wide sweep that this file came up clean under.
- `COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md`,
  `COOP_ACTOR_TRANSFORM_PARTIAL_WRITE_ON_ERROR_2026-12-04.md` — the
  three known partial-write sites the family protects against.

## Status

Captured from inline audit on 2026-12-04. No change needed.
