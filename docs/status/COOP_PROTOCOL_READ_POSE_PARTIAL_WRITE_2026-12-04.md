# Co-op `read_pose` partial-write on NaN/Inf bail — 2026-12-04

## Mechanism

`read_pose` at `runtime/host/src/coop_protocol.c:3008-3030`
writes to `*pose` before the loop can decide the frame is
valid.

Line 3016 commits `pose->joint_count = count;` before any
matrix word is decoded. The loop at 3018-3027 then decodes
each 48-byte matrix one word at a time, writing
`pose->matrices[joint][word]` first and only afterwards
testing the bit pattern for IEEE-754 Inf/NaN at line 3023
(`(bits & 0x7F800000u) == 0x7F800000u`). On a hit, the
function `return false`s.

The contract `read_pose` offers its callers — `return true`
means `*pose` was written, `return false` means it was not —
is broken by this path. On a NaN/Inf bail, `joint_count` is
set and some prefix of `matrices[]` is populated with the
toxic value plus any already-decoded clean values. If the
caller treats failure as "left untouched" (as the frame and
input decoders do; see the related docs below), the pose slot
carries whatever the struct held before plus the partial
prefix the loop wrote.

## Call sites exposed

- `bluewake_coop_decode_input` at `coop_protocol.c:4087`
  — the outer-function partial-write is already banked in
  `COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md`.
  That doc covers the eight out-params of `decode_input`
  itself, treating `read_pose` as an opaque bail-point. The
  inner `read_pose` writing through `joint_count` + per-word
  stores before the NaN check is not pinned there.
- Frame-decode poses loop at `coop_protocol.c:4470`, which
  passes `&frame_out->poses[slot]` directly. A later success
  for another slot still commits the frame with one torn pose
  in it.

## Why the writer is clean

`write_pose` at `coop_protocol.c:2993-3006` emits
`2 + count * BLUEWAKE_COOP_MATRIX_BYTES` bytes with the field
order the reader expects. The surrounding packet bound is
upheld by the reader checking `available` against the exact
same expression at line 3014. No wire drift, no overflow
gap, no symmetry bug.

## Fix lane

Decode into a local staging struct, then publish on success:

```c
static bool read_pose(const uint8_t* in, size_t available,
                      BlueWakeCoopPose* pose, size_t* consumed) {
    if (available < 2)
        return false;
    const uint16_t count = read_u16(in);
    if (count > BLUEWAKE_COOP_MAX_JOINTS ||
        available < 2u + (size_t)count * BLUEWAKE_COOP_MATRIX_BYTES)
        return false;
    BlueWakeCoopPose staging;
    staging.joint_count = count;
    in += 2;
    for (uint16_t joint = 0; joint < count; ++joint) {
        for (unsigned word = 0; word < BLUEWAKE_COOP_MATRIX_WORDS; ++word) {
            const uint32_t bits = ((uint32_t)in[0] << 24) |
                                  ((uint32_t)in[1] << 16) |
                                  ((uint32_t)in[2] << 8) | in[3];
            if ((bits & 0x7F800000u) == 0x7F800000u)
                return false;
            staging.matrices[joint][word] = bits;
            in += 4;
        }
    }
    *pose = staging;
    *consumed = 2u + (size_t)count * BLUEWAKE_COOP_MATRIX_BYTES;
    return true;
}
```

Ships in RecompCore. One-concern change.

## Fix-contract test

`tests/coop_protocol_read_pose_partial_write_test.py` pins
the vulnerable shape: the `pose->joint_count = count;` line
appears above the NaN-check `return false` in the `read_pose`
function slice, and `pose->matrices[joint][word] = ...`
appears before the NaN check inside the loop.

`_FIX_APPLIED` detects the staged-write pattern — a local
`BlueWakeCoopPose` (name ending in `staging`, `tmp`, `local`,
or `out`) declared inside the function slice, written to, and
assigned into `*pose` only after the loop.

## Related

- `COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md` — outer
  frame decoder.
- `COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md` —
  outer input decoder (uses `read_pose` as a bail-point).
- `COOP_SESSION_STORE_ENCODE_PARTIAL_WRITE_2026-12-03.md` —
  write-side sibling of the same pattern.
- `COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md`
  — transform wire pair, cleared (no partial write; writes
  go through a local then publish).

## Status

Root cause confirmed from fork audit on 2026-12-04. Ships
in RecompCore; one-concern change.
