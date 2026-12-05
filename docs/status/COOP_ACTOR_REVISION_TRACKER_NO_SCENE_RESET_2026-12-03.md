# Co-op actor revision tracker never scene-resets — 2026-12-03

## Finding

`runtime/host/src/coop_actor_lifecycle.c` exposes two reset
functions for the two actor-lifecycle trackers, but only one is
wired to scene change:

- `bluewake_coop_runtime_identity_scene_reset` at line 1388 —
  called from `runtime/host/src/main.c:16633` on **every scene
  change**.
- `bluewake_coop_actor_revision_reset` at line 1468 — called
  only from `main.c:7210` on **co-op session reconnect / full
  state reset**, never on scene change.

The revision tracker holds `entries[8192]` + `index[16384]`
keyed by canonical `actor_id`. Across a scene boundary the
identity tracker (keyed by guest-memory address, scene-local)
is cleared, but revision-tracker entries for every actor_id
observed in **every prior scene** remain.

## Mechanism

1. A long session cycles through many scenes. Each scene
   registers tens to hundreds of actor_ids via
   `bluewake_coop_actor_revision_update`.
2. Entries accumulate in `tracker->entries[]`; once
   `tracker->count >= BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY`
   (8192), every new `actor_revision_update` call takes the
   bail at line 1413:

   ```c
   if (tracker->count >= BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY ||
       empty_bucket == UINT16_MAX)
       return false;
   ```

   and silently refuses to register the new actor. Peers never
   see revision progress for those actors.
3. Secondary pressure: the open-addressed `index[]` fills to
   half-capacity (8192 entries in 16384 slots), so probe chains
   lengthen and hash-collision degeneracies worsen even before
   the hard cap hits.

The tracker fails closed: on cap exhaustion,
`actor_revision_update` returns `false` for new actors and they
are never revision-tracked. This is strictly worse than the
identity tracker, which is scene-reset on purpose.

## Soft edge

Today's longest sessions in play-testing do not exercise enough
scene churn to hit 8192 distinct actor_ids. The bug has never
been observed live. But it is a time-bomb — the counter only
goes up — and a fresh RecompCore change widening the retail
actor set, or a stage-pack mod, could bring the ceiling
within reach.

## Fix lane

1. Add `bluewake_coop_actor_revision_scene_reset(tracker)` that
   zeros `entries`, `count`, and `index`. No seeding from prior
   scenes — revisions always restart cleanly, same as identities.
2. Call it alongside the identity scene reset at
   `main.c:16633`.

A refactor that unifies the two scene-reset callsites into one
is also fine, as long as both clear on every scene change.

## Shipping lane

RecompCore. Both files are shared runtime.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; the doc + fix-contract test lock the contract so
a RecompCore PR adding the sibling helper and the matching
call auto-activates the pin.
