# Co-op carry-unwind three-tuple survives scene change — 2026-12-04

## Mechanism

`main.c` tracks the synthetic-call context of an in-flight
guest `freeGrabItem` dispatch in three file-scope globals
declared at `main.c:1357-1359`:

```c
static u32 g_coop_carry_unwind_link;
static u32 g_coop_carry_unwind_actor;
static u32 g_coop_carry_unwind_process;
```

They are captured at `main.c:26816-26818`, immediately
before the host advances `g_coop_guest_call_stage` to
`COOP_GUEST_CALL_WAIT_LOCAL_CARRY_UNWIND` and hands the
guest a synthetic call frame. Hook 12 later observes the
guest's return in two paths — the exception path at
`main.c:31180-31182` and the normal-return path at
`main.c:31330-31332` — and both paths clear the three
globals.

**No other site clears them.** In particular:

- No scene-change cleanup block clears them.
- No disconnect handler clears them.
- No `g_coop_guest_call_stage` reset to IDLE from another
  pathway clears them.

If the guest's dispatched `freeGrabItem` never returns via
hook 12 before a scene boundary — a door exit mid-grab, a
remote-driven despawn of the held actor, a client
disconnect — the three globals persist from the previous
scene and `g_coop_guest_call_stage` stays
`WAIT_LOCAL_CARRY_UNWIND`. The next hook 12 in the new
scene reads the stale `link` at `main.c:31319` and probes
guest memory at `link + 0x3190u` at `main.c:31327`, where
`link` is the previous scene's Link pointer.

The `link_still_current` cross-check (comparing
`BLUEWAKE_GUEST_PLAYER` against the stored `link`) is
designed to catch stale references and defuses the probe's
downstream effects in typical cases, but
`host_coop_guest_address(cpu, link + 0x3190u, 4u)` still
reads from a pointer sourced from the old scene before the
detect fires. Two inter-locked guards are not a replacement
for a scene-reset sweep.

## Sibling pattern

This is a direct sibling of two already-banked state leaks:

- `COOP_RUNTIME_SPAWN_OVERRIDE_SCENE_LEAK_2026-12-03.md` —
  `g_coop_runtime_spawn_fields_overridden` survives scene
  change; same shape, different global.
- `COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md` —
  `g_coop_guest_call_stage` not reset on scene change;
  cross-coupled with this finding because the stage global
  gates whether the three carry-unwind globals are read.

Fixing either of the two siblings without fixing this one
leaves the carry-unwind three-tuple as the remaining leak
channel.

## Fix lane

Clear the three globals from the shared scene-reset path
(the same cleanup block that will own the door-stage leak
fix), and also clear `g_coop_guest_call_stage` back to
IDLE when it was `WAIT_LOCAL_CARRY_UNWIND` so the stale
reads cannot fire. One concern per change: ship these
clears alongside the door-stage fix, since they are the
same cleanup block.

```c
g_coop_carry_unwind_link = 0u;
g_coop_carry_unwind_actor = 0u;
g_coop_carry_unwind_process = 0u;
if (g_coop_guest_call_stage == COOP_GUEST_CALL_WAIT_LOCAL_CARRY_UNWIND)
    g_coop_guest_call_stage = COOP_GUEST_CALL_IDLE;
```

Ships in RecompCore.

## Fix-contract test

`tests/coop_carry_unwind_scene_leak_test.py` pins:

- The three globals exist with their current declaration
  shape at `main.c:1357-1359`.
- The six current touch sites (capture + 2 clear pairs) all
  exist.
- No scene-change cleanup block clears the three globals in
  the current tree.

`_FIX_APPLIED` detects a clear of `g_coop_carry_unwind_link`
appearing inside a scene-reset function slice (any function
whose name contains `scene_reset`, `on_scene_change`, or
`coop_scene_cleanup`).

## Related

- `COOP_RUNTIME_SPAWN_OVERRIDE_SCENE_LEAK_2026-12-03.md`.
- `COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md`.
- `COOP_CARRY_CAMERA_JUMP_ROOT_CAUSE_2026-12-03.md`.
- `COOP_CARRY_INVISIBLE_STONE_ROOT_CAUSE_2026-12-03.md`.

## Status

Root cause confirmed from fork audit on 2026-12-04. Ships
in RecompCore; one-concern change, co-located with the
door-stage fix.
