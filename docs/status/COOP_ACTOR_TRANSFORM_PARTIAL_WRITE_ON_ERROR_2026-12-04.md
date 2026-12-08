# Co-op actor-transform partial-write-on-error pair — 2026-12-04

## Mechanism

Two helpers in `runtime/host/src/coop_actor_transform.c`
write the caller's output buffer and only *then* fail the
finite-value check. On failure they return `false` with the
output partially filled — the same shape as the already-
banked `read_pose` finding
(`COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md`).

### 1. `bluewake_coop_pose_spawn_offset` (lines 297-327)

```c
*offset_pose_out = *pose;                       // line 309
for (uint16_t joint = 0; joint < pose->joint_count; ++joint) {
    // ... read x_bits, z_bits and reject non-finite inputs ...
    offset_pose_out->matrices[joint][3]  =
        coop_spawn_f32_bits(coop_spawn_f32(x_bits)  + offsets[player_slot][0]);
    offset_pose_out->matrices[joint][11] =
        coop_spawn_f32_bits(coop_spawn_f32(z_bits)  + offsets[player_slot][1]);
    if ((offset_pose_out->matrices[joint][3]  & 0x7F800000u) == 0x7F800000u ||
        (offset_pose_out->matrices[joint][11] & 0x7F800000u) == 0x7F800000u)
        return false;                            // line 324
}
```

If joint *N*'s offset sum becomes Inf (coordinates near
`FLT_MAX`), joints `0..N-1` hold offset coordinates, joint
`N` holds *one* offset coordinate plus one NaN bit pattern,
and joints `N+1..joint_count-1` hold the original pose. A
caller that reads `offset_pose_out` on a `false` return
gets a mixed-coordinate skeleton.

### 2. `bluewake_coop_actor_attachment_compose` (lines 420-425)

```c
for (unsigned axis = 0u; axis < 3u; ++axis) {
    world_position_bits_out[axis] =
        coop_spawn_f32_bits(world_position[axis]);
    if (!coop_actor_float_bits_finite(world_position_bits_out[axis]))
        return false;
}
```

If axis 2 fails the finite check, axes 0 and 1 have been
written to the caller's buffer. The world-yaw output is
also never written on this failure leg while the position
is partially written, so caller state becomes inconsistent.

This helper is the transform engine behind
`bluewake_coop_pig_attachment_compose` and
`bluewake_coop_actor_carrier_compose`, both of which flow
up through `bluewake_coop_actor_carrier_pose_resolve`
(lines 511-534). The resolver seeds the output with the
actor's own `position_bits` first, then calls
`carrier_compose` which may overwrite it; if
`attachment_compose` partial-writes and then returns
false, the resolver keeps going (since `carrier_compose`
returned false, `used_carrier_transform_out` stays false
and the output is advertised as the self-position
fallback). But the output buffer no longer contains the
self-position — it contains two carrier-composed axes
and one original axis.

## Blast radius

**Pose path**: the caller's bail on `false` cleanly
discards the half-offset skeleton most of the time. But
any caller that "best-effort renders" the offset pose
(for example a debug visualizer, a late-join catch-up
that applies the offset then patches up failures) will
render a joint chain with partially-applied spacing —
visually a broken skeleton near the origin stretching
toward infinity.

**Attachment-compose path**: this is the carrier-math
output for pig-carry and generic actor-carrier
resolution. A partial-write path leaves the caller's
`world_position_bits_out[]` holding one axis of the
*self*-position fallback that the resolver pre-loaded
and two axes of the composed world position. A client
that commits this to the actor transform via
`actor_transform_apply` writes a hybrid world position
to the guest, placing the actor at an impossible
intermediate point.

## Fix lane

Pattern matches the `read_pose` fix: compute the full
output into a local, validate, then commit on success.

```c
// pose_spawn_offset — one option:
BlueWakeCoopPose staged = *pose;
for (uint16_t joint = 0; joint < pose->joint_count; ++joint) {
    // ... finite checks and offset math into staged ...
    if (!finite(staged.matrices[joint][3]) || !finite(staged.matrices[joint][11]))
        return false;  // caller's buffer untouched
}
*offset_pose_out = staged;
return true;

// attachment_compose — stage into a local float[3] and
// verify ALL three axes finite before writing the output
// buffer at all.
```

Both helpers are in-tree
(`runtime/host/src/coop_actor_transform.c`), not
RecompCore — straightforward BlueWake fix.

## Fix-contract test

`tests/coop_actor_transform_partial_write_on_error_test.py`
pins:

- `pose_spawn_offset` still has the "copy pose then write
  per-joint then finite-check" pattern (`*offset_pose_out =
  *pose;` before the loop, and inside the loop the
  `offset_pose_out->matrices[joint][…]` writes come before
  the Inf/NaN check).
- `attachment_compose` still writes into
  `world_position_bits_out[axis]` inside the axis loop
  and checks finiteness *after* the write.

`_FIX_APPLIED` detects either staged-write patterns: a
local buffer or temporary allocated before the loop that
is only `memcpy`'d or assigned into the output pointer
*after* the loop ends, OR an initial finite-check pass
over all axes/joints before any output is touched.

## Related

- `COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md`
  — the sibling at the wire layer; same partial-write
  shape, same fix pattern.
- `COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md`
  — wire-format helpers cleared; this doc covers the
  non-wire helper API of the same subsystem.

## Status

Root cause confirmed from fork audit on 2026-12-04. Ships
in BlueWake tree
(`runtime/host/src/coop_actor_transform.c`).

### Update 2026-12-05

- `bluewake_coop_actor_attachment_compose` — **fixed**. The
  axis loop now writes into a local `uint32_t staged[3]`
  and commits to `world_position_bits_out[0..2]` only after
  every `coop_actor_float_bits_finite(staged[axis])` check
  has succeeded. `AttachmentComposeStagedFixContractTest`
  pins the ordering: last finite check precedes the first
  output store, so a future refactor cannot interleave them
  back without tripping the regression.
- `bluewake_coop_pose_spawn_offset` — **still open**. The
  joint-loop writes `offset_pose_out->matrices[joint][…]`
  before the finite check and keeps the `*offset_pose_out =
  *pose;` prelude; a NaN at joint *N* still leaves joints
  0..N partially written. Suggested fix in "Suggested shape"
  above: stage a `uint32_t staged[BLUEWAKE_COOP_MAX_JOINTS][2]`
  (x_bits, z_bits) buffer, validate every entry, then commit
  via `*offset_pose_out = *pose;` plus a second commit loop.
- Pin plumbing — `tests/coop_actor_transform_partial_write_on_error_test.py`
  now carries per-helper `_POSE_FIX_APPLIED` and
  `_COMPOSE_FIX_APPLIED` flags. The earlier single
  `_FIX_APPLIED` flag was `True` as soon as compose landed,
  which silently skipped the pose drift tests even though
  pose still has the bug. The split surfaces it.
