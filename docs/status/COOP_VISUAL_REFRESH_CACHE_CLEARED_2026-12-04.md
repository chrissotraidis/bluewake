# Co-op visual-refresh cache — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_visual_refresh_cache.c` is a 61-line
direct-mapped cache (capacity 1024, power of two) used to
skip redundant guest model-matrix refreshes when the exact
actor/model/pose binding matches a successful earlier one.

The naive-looking "store always overwrites slot" discipline
is sound under the cache's invariant (`contains` verifies the
full pose equals the stored entry via `visual_pose_equal`),
because collision-driven eviction only causes an unnecessary
refresh, not an incorrect skip.

## What was checked

- **Capacity and slot function**: 1024 is a power of two, so
  the `actor & (CAPACITY - 1u)` mask is a valid modulus. The
  slot hash is a Murmur-style fmix finalizer (two shifts and
  two multiplies) over the actor address, mixing low bits
  into high before the mask.
- **Zero-key rejection**: `contains` and `store` both reject
  `actor == 0u`, `process_id == 0u || UINT32_MAX`, `model ==
  0u`, `actor_id == 0u` before touching the cache. The
  `visual_refresh_cache_forget_actor` function likewise
  rejects `actor == 0u`.
- **Correctness-under-collision**: `contains` returns true
  only if `entry->valid && visual_pose_equal(&entry->pose,
  pose)`. `visual_pose_equal` checks all seven fields (actor,
  process_id, model, actor_id, position_bits, scale_bits,
  shape_angles) with `memcmp` on the three fixed-size arrays.
  A hash collision just means the stored entry belongs to
  another actor, `visual_pose_equal` returns false, and the
  caller re-refreshes. No incorrect cache-hit is possible.
- **`store` overwrite**: unconditional single-slot
  assignment (`*entry = { .pose = *pose, .valid = true }`).
  No atomicity concern because the cache is
  single-threaded (updated inside the host game loop under
  `g_state_lock`).
- **`forget_actor` scoped eviction**: only clears the slot
  when `entry->valid && entry->pose.actor == actor`. This
  prevents one actor's forget from accidentally evicting
  another actor's entry that happens to collide — the
  colliding entry remains valid for its real actor's
  `contains` check.
- **No `*_out` writes, no partial-write path**. `contains`
  returns bool, `store` and `forget_actor` return void. No
  partial-state visible to callers on any path.
- **No capacity conflation**: inserts never fail, so there is
  no transient-FULL / permanent-INVALID distinction to lose.
  This cache is not a member of the queue-FULL conflation
  family.
- **Pose fields are bit-exact**: `position_bits` and
  `scale_bits` are `uint32_t[3]` (float bit patterns), not
  `float[3]`. This means bit-identical repeated poses hit
  the cache, but NaN-bit-pattern differences still miss —
  the correct discipline for a "same pose as last time"
  predicate.

## Fix-contract test

`tests/coop_visual_refresh_cache_cleared_test.py` pins:
- Capacity 1024 constant and power-of-two mask.
- Zero-key rejection across all three entry points.
- `visual_pose_equal` compares all seven fields.
- `forget_actor` is actor-scoped (only clears when actor
  matches).
- `store` sets `valid = true` after writing pose (no
  partial-write shape).
- Pose uses bit-pattern fields (uint32 arrays for position
  and scale, int16 for shape angles).

## Related

- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — swept by the tree-wide family-cleared pass.
- `COOP_ACTOR_CACHE_INDEX_CLEARED_2026-12-04.md` and
  `COOP_PLACED_REPLICA_INDEX_CLEARED_2026-12-04.md` —
  sibling indexes in the same subsystem, also cleared.

## Status

Captured from an audit on 2026-12-04. No change needed.
