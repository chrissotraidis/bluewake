# Co-op actor-cache index — cleared 2026-12-04

## Positive finding

The actor-cache index in
`runtime/host/src/coop_actor_cache_index.c` (86 lines + its
header) is a small, open-addressed hashtable mapping
`actor_id -> actor_index` over a snapshot's actor array. It
holds up under audit.

## What was checked

- **Load factor is bounded**: table capacity is
  `BLUEWAKE_COOP_ACTOR_CACHE_INDEX_CAPACITY = 8192u`;
  maximum populated entries is
  `BLUEWAKE_COOP_ACTOR_CACHE_MAX_ENTRIES = 4096u` (file-
  local). That gives a max load factor of 50%, bounded
  worst-case probe length, and guarantees insertion always
  terminates with an empty slot before the probe loop
  exhausts.
- **Encoding scheme is safe**: slots store
  `actor_index + 1` so that `0` means empty, with no need
  for a sentinel slot or tombstones. With
  `actor_count <= 4096`, the encoded value `4096 + 1 =
  4097` fits in `uint16_t` with 60k+ headroom.
- **No tombstones needed**: there is no erase API — the
  index is rebuilt (via `build`) rather than mutated in
  place, so the probe chain never has a "deleted" slot that
  would break lookup.
- **Hash is a standard mixer**: the bucket function is the
  Murmur3 fmix64 finalizer, which has no known weaknesses
  for IDs produced by the server's actor-ID allocator.
- **Find rejects zero id up front** (line 22), matching the
  convention used everywhere else in the codebase that
  `actor_id == 0` means "unset".
- **Insert is idempotent** on an exact-match hit (lines
  62-63): re-insert of an already-present mapping returns
  `true` without a second write. Build is safe to re-run.
- **Defensive slot validation**: both find and insert check
  `actor_index >= actor_count` before dereferencing
  `actors[actor_index]` — i.e., a slot pointing past the
  caller's current snapshot is treated as "not found"
  rather than reading out-of-bounds. This also means that
  if the snapshot shrinks without a rebuild, lookups
  degrade to miss rather than UB.
- **Partial-write-on-error: clean**. `build` memsets to
  zero first, validates all preconditions, and only then
  inserts. If any insert returns false, the caller's index
  buffer is left in a zeroed-plus-partial-chain state —
  but it's also returned `false`, and no API read works
  against a stale zeroed index (all find/insert paths
  re-validate). No `write-then-return-false` pattern on
  the output.

## One sub-observation, not worth a doc

If `actors[]` contains duplicate `actor_id` values across
different indices (same id at positions `i` and `j`),
insert at `j` hits the existing-id slot at `i` and returns
`true` without recording `j`. Subsequent find-by-id returns
`i` — the first-wins choice. This is correct for the
unique-id contract this subsystem is used under; a future
duplicate would silently alias to the first copy's index.

## Related

- `COOP_ACTOR_INDEX_CLEARED_2026-12-04.md` — the larger
  2048-entry server-side actor index with the same
  `encoded = index + 1` discipline and no tombstones.
- `COOP_PLACED_REPLICA_INDEX_CLEARED_2026-12-04.md` — the
  sibling placed-replica dual index with the same probe
  style.
- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — tree-wide clear of the partial-write-on-error family;
  the actor-cache index is already covered by the sweep
  there, this doc is the subsystem-level confirmation.

## Fix-contract test

`tests/coop_actor_cache_index_cleared_test.py` drift-pins:

- Table capacity constant equals 8192.
- `MAX_ENTRIES` file-local constant equals 4096 (load
  factor ceiling).
- The `encoded = actor_index + 1u` encoding is still
  present at the single insert site.
- The find and insert functions both guard
  `actor_index >= actor_count` before dereferencing the
  snapshot.
- `build` calls `memset` before validating preconditions
  (zero-first discipline).

## Status

Captured from an audit on 2026-12-04. No change needed.
