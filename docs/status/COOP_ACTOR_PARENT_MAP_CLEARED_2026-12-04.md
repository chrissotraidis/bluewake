# Co-op actor-parent map — cleared 2026-12-04

## Positive finding

The actor-parent subsystem in
`runtime/host/src/coop_actor_parent.c` (584 lines + header)
holds up under audit. Bind/forget/reject/pending discipline
is sound; the dual-path (constant-time via indexes vs.
linear fallback) maintains the same invariants on both
paths; rejection cache has overflow guards; pending list
is idempotent.

## What was checked

- **Binding map (512 entries) + process/guest/actor
  indexes (1024 buckets, linear-probe) + rejection cache
  (512 entries + 1024-bucket index) + pending list (255
  entries)** — all four structures bounded, no unbounded
  accumulation.
- **`bluewake_coop_actor_parent_bind` (lines 288-380)**:
  dual-path (constant-time via indexes when
  `indexes_valid`, linear fallback otherwise). Both paths
  enforce the same invariants: identity-match required for
  refresh, duplicate process/guest/actor rejected via
  `goto reject`, capacity bound honored, process-id
  refresh only when guest+actor_id match AND no other
  entry already owns that process. No partial-write path
  leaves the map inconsistent — mutations happen after
  the reject fork.
- **Rejection cache (lines 25-151, 244-286)**: hash-probed
  with mask-correct wraparound, FIFO-ish eviction at
  `rejected_next` with proper old-bucket cleanup via
  `rejection_find` + clear. Retry interval has an
  overflow guard at lines 261-262 and 267-268
  (`UINT64_MAX - retrace < retry_interval`). Tombstone-
  aware insert (first_tombstone preference) at lines
  76-96.
- **`parent_indexes_rebuild` (lines 167-196)**: full
  memset of all three index arrays + validity flag reset
  before rebuild; fail-on-ambiguity leaves `indexes_valid
  = false` so callers fall back to linear scans. The
  defensive `count > CAPACITY` check at line 173 is dead
  code (the entries array is exactly CAPACITY) but
  harmless.
- **`forget` (lines 473-507)**: swap-with-last compact +
  full memset of newly-trailing slot + rejection-cache
  full reset + index rebuild. Both paths (index-aware
  and linear) do the same work.
- **`reset` (lines 509-514)**: full memset + sets
  `indexes_valid = true` on empty map (correct — empty
  indexes are trivially valid).
- **Pending list (lines 516-584)**: capacity check,
  idempotent add (returns `parent_process_id ==
  existing`), `UINT32_MAX` sentinel bypasses parent
  resolution, standard swap-with-last forget, full
  memset reset. `*guest_actor_out = 0u` cleared at the
  top of `take_resolvable` per header's documented
  contract.

## Three sub-observations, not worth doc

1. **Heavy-handed rejection reset**: every successful
   process-id refresh calls `rejection_cache_reset(map)`
   at lines 316 and 359, wiping ALL cached rejections not
   just related ones. Correct (the map changed) but
   broader than strictly needed. Could cost a frame of
   re-scans on a stable conflict next to an unrelated
   refresh. Low priority.
2. **`(void)rejection_index_insert` at line 150**
   silently tolerates index-full-with-no-tombstones: the
   entry is stored but un-indexed, so subsequent
   `rejection_find` misses it and the cache fails to
   suppress repeated tries for that tuple. Graceful
   degradation, worth a note for the next maintainer.
3. **`parent_index_find32` key_kind == 2 branch** at
   lines 215-216 returns `candidate = 0`. Dead code
   (callers always pass 0 or 1), defensive.

## On scene-reset

The subsystem's `reset` is caller-driven; the shared
scene-reset `host_coop_runtime_identity_update_scene` at
`main.c:16619` does NOT currently call this reset. Entries
drain naturally via `forget` as actors despawn, so there is
no scene-leak in practice. If a future tick adds the
parent-map reset to the shared cleanup block (the one
`COOP_SCENE_RESET_SHARED_FIX_LANE_2026-12-04.md` names), it
would harden against partial-forget scenarios. Not a bug
today.

## Related

- `COOP_ACTOR_LIFECYCLE_RESURRECTION_INVARIANT_2026-12-03.md`.
- `COOP_ACTOR_REVISION_TRACKER_NO_SCENE_RESET_2026-12-03.md`.
- `COOP_ACTOR_LIFECYCLE_NON_IDENTITY_HELPERS_CLEARED_2026-12-04.md`.
- `COOP_ACTOR_BIRTH_TICKETS_CLEARED_2026-12-04.md`.
- `COOP_ACTOR_INDEX_CLEARED_2026-12-04.md`.
- `COOP_SCENE_RESET_SHARED_FIX_LANE_2026-12-04.md` — the
  shared cleanup block that could optionally gain this
  subsystem's reset.

Sixteen positive-finding docs now (nine on 12-03, seven on
12-04).

## Status

Captured from a fork audit on 2026-12-04. No change needed.
