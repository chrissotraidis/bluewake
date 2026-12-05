# Co-op small-key authorization — cleared, 2026-12-03

## Scope

`windows/src/coop_server.c` lines ~3400–3700 (and the three
functions that gate small-key state: `grant_small_key_reward_locked`
at 1387, `authorize_small_key_progress_locked` at 3142, and the
door-spend path at 3400). Question: can a concurrent small-key
pickup from two players at the same moment double-credit a slot?

## Finding — area is clean for double-credit

Three independent serialisations hold:

1. **Single server mutex `g_state_lock`**. Every mutating call site
   runs under the same SRW lock. Two concurrent progress
   submissions serialise through it; there is no path that reads
   the key count outside the lock and then writes under it.
2. **Chain-of-custody check in `grant_small_key_reward_locked`**
   (line 1387–1422). A second grant for the same `(slot, stage)`
   requires both `before_sequence == stored after_sequence` AND
   `before_stage_keys == stored after_stage_keys`. Two parallel
   pickups in the same tick on the same slot both have
   `before_stage_keys = X`; after the first grant the stored
   `after_stage_keys = X+1` breaks the second grant's chain check
   at line 1410–1412 and the second is refused.
3. **Per-slot pickup reservation**. Small-key pickups are gated
   through the `BLUEWAKE_COOP_WORLD_PICKUP_RESERVED` world object
   with `claimant = slot` encoded in its `value`. The reservation
   commits in `commit_pending_pickup_progress_locked` *before*
   `grant_small_key_reward_locked` fires, so two players cannot
   both reserve the same key.

## Edge case checked

A player disconnects after `grant_small_key_reward_locked` fires
but before any of their progress samples consumes the credit:

- `release_unfinalized_pickups_locked` (line 3440) only clears
  `PICKUP_RESERVED` world objects whose
  `pickup_award_receipt_committed` is false. A committed small-key
  credit survives a disconnect intentionally.
- On reconnect, the `first_sample_reward_baseline` block
  (line 3252–3280) rolls `last_stage_keys[slot][stage]` back by
  `*stage_credit_count` so the next delta computation drains the
  outstanding credit without double-counting.

## Status

Audited from a fork on 2026-12-03. No change needed. This doc is
the deliverable: it tells a future agent "this area is already
analysed; look elsewhere first".

Not yet audited in this iteration and worth the next fork:

- `runtime/host/src/coop_actor_lifecycle.c` — "actor active but
  unmapped" / "resurrected tombstone" / "two owners same actor"
  invariants, with a focus on whether any such invariant is
  unprotected by a source-pattern test.
- `runtime/host/src/coop_client.c` — exchange retry / late ACK
  handling; whether a lost packet recovers cleanly or wedges a
  slot.
