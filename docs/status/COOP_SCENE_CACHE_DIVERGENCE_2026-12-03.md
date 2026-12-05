# Co-op identity/parent scene-cache divergence — 2026-12-03

## Finding

`runtime/host/src/main.c` has two scene-stage gates that each
reset a different piece of co-op state on stage change, and
they are not paired at every callsite:

- `host_coop_runtime_identity_update_scene` at line 16619 —
  gated on `g_coop_runtime_identity_have_stage` /
  `g_coop_runtime_identity_stage`. Clears identity tracker,
  placed-replica identities, spawn entries, create calls,
  birth tickets, fast-untracked PIDs.
- `host_coop_actor_parent_stage_update` at line 16333 — gated
  on `g_coop_actor_parent_have_stage` /
  `g_coop_actor_parent_stage`. Clears the actor-parent map
  and pending registrations.

Callsite pairing today (verified 2026-12-03):

| Line  | Identity | Parent |
|-------|:--------:|:------:|
| 16735 |    Y     |        |
| 17441 |          |   Y    |
| 17842 |    Y     |        |
| 17872 |          |   Y    |
| 22297 |    Y     |        |
| 22581 |    Y     |        |
| 22616 |    Y     |   Y    | (paired)
| 23932 |          |   Y    |
| 24237 |          |   Y    |
| 32481 |          |   Y    |

Only the 22616–22617 call pair invokes both. Every other site
calls one or the other alone.

## Mechanism

A scene change observed only through an identity-only site
advances `g_coop_runtime_identity_stage` but leaves
`g_coop_actor_parent_stage` at the prior stage. The next
parent-gate invocation sees its own stage cache mismatch, resets,
and catches up.

But in a scene A → scene B → scene A sequence:

1. Enter A. Both caches hold A.
2. Enter B. Identity cache advances to B via an identity-only
   site. Parent cache still holds A.
3. Later in B, a parent-only site runs. Parent cache advances
   to B and resets the parent map.
4. Return to A. Identity cache advances to A via an identity-
   only site; its reset fires. Parent cache still holds B;
   next parent-only site sees `memcmp == 0` to the current A
   stage... no — it sees B vs A, so it DOES reset. Actually
   the hazard materializes in the subsequent same-stage
   round-trip or when the two gates fire out of order relative
   to the actual scene transition.

More pragmatically: the pairing discipline is fragile. Any new
callsite that touches only one of the two gates can introduce
a cache divergence whose symptom (an actor attributed to a
parent from a prior scene visit) is almost impossible to debug
after the fact.

## Soft edge

The 22616-22617 pairing is the canonical scene-change site.
The unpaired sites exist because the two caches each have their
own invariant (identity ownership vs parent attribution) and
were introduced incrementally. The bug has not been reported
live — all historical scene transitions happen to flow through
the pairing site or a benign ordering.

A future refactor that adds a tenth callsite on either side is
the real risk.

## Fix lane

Collapse the two gates into one `host_coop_scene_update(stage)`
wrapper that calls both unconditionally. Replace all ten
direct callsites with the wrapper. The two `_have_stage` caches
can no longer diverge because they always advance together.

## Shipping lane

RecompCore. `runtime/host/src/main.c`.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; doc + fix-contract test lock the unification.
