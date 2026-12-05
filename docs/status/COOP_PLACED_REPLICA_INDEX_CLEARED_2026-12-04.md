# Co-op placed-replica dual index — cleared 2026-12-04

## Positive finding

The placed-replica index in
`runtime/host/src/coop_placed_replica_index.c` (153 lines
+ its header) is a dual open-addressed hashtable mapping
BOTH `guest_actor -> identity` and `actor_id -> identity`
over a shared identities[] array. It holds up under audit.

## What was checked

- **Dual-key atomicity**: `build` inserts each valid
  identity into both the guest-actor table and the
  actor-id table. If the actor-id insert fails after the
  guest-actor insert succeeded, the `goto invalid` leg at
  lines 90-92 **memsets the whole index to zero** and
  returns false. The caller never sees a half-indexed
  state where one table has an entry but the other
  doesn't. The `valid` flag is only set to true after
  both passes succeed.
- **Load factor is bounded**: table capacity is
  `BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY = 2048u`;
  the maximum populated identities is
  `BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY = 1023u`. Max
  load factor 49.95%, bounded probe worst case, insertion
  never exhausts the ring on valid inputs.
- **Encoding scheme is safe**: slots store
  `identity_index + 1` so `0` means empty; with max 1023
  identities, encoded `1024` fits in `uint16_t`.
- **Duplicate detection is hard-fail**: if the same
  `guest_actor` or `actor_id` appears on two valid
  identities, the duplicate hits the matching slot on its
  own probe chain and `goto invalid` fires, zeroing the
  index. Duplicates are treated as a build-time
  corruption, not a silent first-wins.
- **Zero-key rejection**: `identity->actor_id == 0 ||
  identity->guest_actor == 0` on a valid identity is
  treated as corrupt (jump to invalid). Matches the
  convention used throughout the code that id `0` is
  sentinel.
- **Invalid-flag discipline on lookup**: both finders
  verify the retrieved identity's `valid` AND that its
  key matches on return (lines 116, 146). A later mutation
  of `identity->valid = false` by a caller downgrades a
  hit to a miss rather than a stale return.
- **Pointer snapshot discipline**: `index->identities`
  stores the pointer to the caller's array at build time.
  Lookups use that stored pointer plus the recorded
  `identity_count`. As long as the caller keeps the array
  alive and immutable in size until the next rebuild,
  lookups are consistent. This contract is undocumented in
  the header — see the sub-observation.
- **Partial-write-on-error: clean**. `build` memsets
  first, inserts under failure-rollback, and only sets
  `valid = true` on success. If any insert fails, the
  `invalid` label memsets a second time. No
  `write-then-return-false` leaves the caller with a
  half-indexed state.

## One sub-observation, not worth a doc

The `index->identities` pointer snapshot discipline is not
documented in the header. If a caller rebuilds the
identities array (e.g., replaces the underlying storage)
without calling `build` again, lookups return stale
pointers. The three in-tree call sites pair build + find
correctly today, but a future caller could miss this. A
header comment would be cheap. Not a current bug.

Separately, the `identity_count >= UINT16_MAX` guard at
line 34 is dead code given the `> PLACED_REPLICA_CAPACITY
(1023)` guard a line earlier. Harmless; a future refactor
could drop it.

## Related

- `COOP_ACTOR_CACHE_INDEX_CLEARED_2026-12-04.md` — the
  sibling single-key cache index with the same probe style
  and encoding discipline.
- `COOP_ACTOR_INDEX_CLEARED_2026-12-04.md` — the 2048-entry
  actor index also using `encoded = index + 1` and no
  tombstones.
- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — tree-wide sweep of the partial-write family; this
  subsystem is covered there and reconfirmed here.

## Fix-contract test

`tests/coop_placed_replica_index_cleared_test.py` drift-pins:

- Table capacity constants: `INDEX_CAPACITY = 2048`,
  identity `CAPACITY = 1023`.
- The dual-table atomic rollback (`goto invalid` exists on
  both the guest-insert-failure leg and the id-insert-
  failure leg; the `invalid` label memsets the index).
- The `valid = true` write is the final write in `build`
  before return (atomic commit).
- Both lookup functions re-verify `identity->valid` before
  returning a pointer.
- The `encoded = i + 1u` encoding is present at both
  insert sites.

## Status

Captured from an audit on 2026-12-04. No change needed.
