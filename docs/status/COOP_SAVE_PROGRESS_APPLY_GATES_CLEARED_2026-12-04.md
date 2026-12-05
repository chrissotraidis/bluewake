# Co-op save-progress apply-gates — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_save_progress.c` (2186 lines) is
too large to audit end-to-end in one tick, so this pass is
scoped to the *apply-side gates* most likely to produce a
user-visible save-state corruption: letter-register merge,
shared event-register merge, event-flag merge with local
precondition gates, authoritative/toggle switch apply, and
the Movebox path-switch pair. These gates all hold up.

## What was checked

- **Letter-register bit-mask discipline**
  (`bluewake_coop_progress_apply_letter_registers`, lines
  219-240). All 12 letter registers use a two-bit `0x03`
  mask (`LETTER_REGISTER_MASK`): both local and shared
  values are masked before a max-merge, and the merge is
  OR'd back into the untouched upper six bits of the live
  byte. Only a write is emitted when `merged != current`.
  Requires `gameplay_idle` AND `canonical->ready == 1`
  before any read8/write8 at all — a dormant/
  initializing canonical snapshot cannot force letter
  state.

- **Shared event-register policy table**
  (`apply_shared_event_registers`, lines 242-265). Each
  of the 24 policies in `kSharedEventRegisterPolicies`
  names its id, its bit mask, and its merge kind (OR vs.
  max). The merge respects the mask on both sides and OR's
  the merged value back into the untouched bits. No
  policy admits a register beyond its enumerated mask.

- **Event-flag precondition gates**
  (`apply_event_flags`, lines 616-650). Shared bits at
  `0x08:0x09`, `0x24:0x01`, `0x2D:0x10`, and `0x38:0x04`
  are cleared from `shared` when the local save has not
  yet observed the prerequisite (met Korl, equipped
  Master Sword, Zelda first-awakened). A remote client
  cannot force these progression bits onto a save that
  has not reached the gating story state.

- **Latching-vs-toggle switch split**
  (`switch_is_latching` lines 374-410, `switch_is_toggle`
  lines 412-431). Latching path admits only exact
  generated whitelist entries, cross-gated by the save-
  slot's memory-switch-exclusion mask; toggle path is
  limited to the generated `toggle_memory_words` and is
  explicitly room-independent (`(void)room`). The two
  paths are orthogonal, and `switch_is_latching` returns
  false for `switch_id >= 0xF0u` (reserved).

- **Authoritative-switch-value apply**
  (`bluewake_coop_progress_apply_authoritative_switch_value`,
  lines 733-817). Gated on `switch_is_toggle` (not just
  latching) and a valid save-slot mapping. For memory
  switches it writes to the saved address, then conditionally
  mirrors to the live working-copy only when the active
  save slot matches. For DAN and zone switches it short-
  circuits if the active slot does not match (DAN/zone
  live in the active working copy only).

- **Zone-slot "do not evict" invariant**
  (`apply_stage_switches` lines 549-581). When a shared
  zone switch applies to a room not currently materialized
  in the 32-entry live zone table, the function scans for
  a free entry (`room == -1`). If all 32 slots are
  occupied, it **returns false** instead of evicting an
  existing entry — the GZLE01 retail init path's "-1
  marks unused" convention is respected and the function
  bails cleanly without overwriting another room. (This
  is the exact `write-then-return-false` surface that the
  banked `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  sweep inventoried and determined to be a side-effect
  apply rather than a caller-visible partial-write.)

- **Movebox path-switch pair atomicity**
  (`bluewake_coop_progress_apply_movebox_path_switch_pair`,
  lines 929-993). Validates both switch IDs, their
  domains, and (when a zone switch is involved) room
  range AND active save-slot. A valid-switch pair with
  `switch1 == switch2` is rejected explicitly. The zone-
  entry materialization happens once before the per-
  switch loop, so the pair writes either both switches
  on one zone record or neither.

- **Source-epoch saturation discipline**
  (`bluewake_coop_progress_set_source_epoch`, lines 998-
  1005). Saturates the 64-bit epoch to `UINT32_MAX` so
  the high half of `snapshot_sequence` cannot wrap back
  behind an older receipt. Collection (`_collect`, lines
  1007-) increments `g_progress_snapshot_sequence` only
  while it is strictly less than `UINT32_MAX`, so a
  saturated epoch combined with a saturated low half
  simply stops advancing rather than wrapping.

## Sub-observations, not worth individual docs

- `apply_stage_switches` returns `bool` and writes before
  the "no free zone slot" return-false path. This surface
  is already inventoried under the banked family-cleared
  sweep: the function is a side-effect apply, not a
  caller-visible buffer fill, so it doesn't fit the
  partial-write-on-error pattern at the *API-shape* level.
- The letter-register ID table and the shared event-
  register policy table are indexed as parallel arrays;
  their lengths are bound by
  `BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS` and
  `BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS`
  respectively. A mismatch (e.g. adding a shared register
  without resizing the policy table) would be a build-time
  error, not a runtime bug.

## Scope deliberately not covered

- `_collect` and `_apply` of the full progress structure
  below line 1064 (bag/resource/bomb/rupee/key merge
  and apply halves, including the reducer's per-slot
  baseline logic). Individual subsystems here are
  already covered by targeted docs
  (`COOP_SESSION_STORE_DECODE_CLEARED_2026-12-04.md`,
  `COOP_BEEDLE_OUTBOX_CLEARED_2026-12-04.md`, the bomb-
  txn / beedle-trade conflation docs) and by the file-
  level C unit test tree
  (`tests/coop_save_progress_*_test.c`).

## Related

- [`COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`](COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md)
  — the tree-wide partial-write-on-error inventory that
  already covers this file.
- [`COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04.md`](COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04.md)
  — sibling finding from the same /loop tick on the
  pending-key-receipts queue that persists tbox-chest key
  deltas into this save-progress structure.
- [`COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`](COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md)
  — the sibling bomb/beedle conflation whose canonical
  effects land in this progress structure via the
  reducer.

## Status

Captured from a direct source audit on 2026-12-04. No
change needed in the audited scope.
