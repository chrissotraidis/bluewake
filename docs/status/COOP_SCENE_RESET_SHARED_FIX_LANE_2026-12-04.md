# Co-op shared scene-reset fix lane — 2026-12-04

## Why this doc exists

Three already-banked root-cause docs describe globals in
`main.c` that are mutated inside a scene but never cleared
on scene change. Each doc proposes a scene-reset clear, but
without a single named target the three fixes drift apart —
each lands in a different handler, the invariant is split,
and future globals get added without a home.

This doc names the target: **`host_coop_runtime_identity_
update_scene` at `main.c:16619`**. It is the existing,
already-called-on-every-scene-change cleanup block and the
natural home for every scene-sensitive `g_coop_*` global
that is not already there.

## The function as it stands

`main.c:16619-16652`:

```c
static void host_coop_runtime_identity_update_scene(
    const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE]) {
    // early return when stage matches
    memset(g_coop_placed_replica_identities, 0, ...);
    host_coop_placed_replica_index_invalidate();
    bluewake_coop_runtime_identity_scene_reset(
        &g_coop_runtime_identity_tracker);
    memset(g_coop_runtime_identity_last_seen, 0, ...);
    memset(g_coop_runtime_spawn_entries, 0, ...);
    g_coop_runtime_spawn_entry_count = 0u;
    memset(g_coop_runtime_create_calls, 0, ...);
    bluewake_coop_actor_birth_clear(&g_coop_runtime_birth_tickets);
    g_coop_runtime_birth_bind_reports = 0u;
    g_coop_runtime_identity_reports = 0u;
    g_coop_runtime_identity_match_reported = false;
    memset(g_coop_fast_untracked_process_ids, 0, ...);
    g_coop_fast_untracked_overflow = false;
    memcpy(g_coop_runtime_identity_stage, stage, ...);
    g_coop_runtime_identity_have_stage = true;
}
```

Twelve globals touched today. The early return on matching
stage is correct — the cleanup should fire only on a real
scene change.

## Globals the three open findings need added

Each of these three docs cites a global that is read in the
new scene from a value captured in the old scene. Pulling
all three into the same function is one concern (a single
scene-reset discipline), one shipped change.

1. **`COOP_RUNTIME_SPAWN_OVERRIDE_SCENE_LEAK_2026-12-03.md`**
   — `g_coop_runtime_spawn_fields_overridden` plus the
   per-field override backing (the doc names the specific
   fields). Add a clear here.
2. **`COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md`** —
   `g_coop_guest_call_stage`. Add a reset to IDLE here.
3. **`COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md`** — the
   three `g_coop_carry_unwind_{link,actor,process}`
   globals. Add clears here.

All three fix-contract tests (one per doc) already have
`_FIX_APPLIED` detectors that look for their global's clear
inside a function slice matching `scene_reset` / `on_scene_
change` / `coop_scene_cleanup`. The detectors do **not**
currently match `host_coop_runtime_identity_update_scene`
by name. When the fixes land here, the tests' detectors
should be widened to recognize this function too.

A fix-contract test shipping alongside the fix should
assert, in one test, that the function slice clears **all**
three globals — not just one. That pins the invariant as a
whole rather than piecewise.

## Scope limit

This doc is specifically about the three already-banked
scene-leak findings. It is **not** a claim that all 635
`g_coop_*` globals in `main.c` belong here — many are
init-once module ids, PC addresses, text ranges,
accumulator-style trace counters, or reconcile-scope
caches that outlive a single scene by design. A future
audit of the full enumeration is a separate tick.

## Fix-contract test

`tests/coop_scene_reset_shared_fix_lane_test.py` pins the
invariant:

- `host_coop_runtime_identity_update_scene` still exists at
  the documented location.
- The function currently clears the 12 globals it clears
  today (drift check — if any of them stop being cleared,
  the shared discipline weakened).
- The three leak globals are either all cleared in the same
  function slice, or none of them are. (Mixed state is the
  failure mode — one fix landed, two forgotten.)

## Related

- `COOP_RUNTIME_SPAWN_OVERRIDE_SCENE_LEAK_2026-12-03.md`.
- `COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md`.
- `COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md`.

## Status

Diagnostic contract, captured 2026-12-04. No fix shipped
here — this doc names the fix lane that the three open
scene-leak findings share.
