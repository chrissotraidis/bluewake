# Co-op guest-call-stage leak across scene change — root cause, 2026-12-03

## Finding

A remote-actor visual-refresh can start a guest call on an actor
that gets freed mid-call when the local player walks through a
door. The retail function the call targeted never returns — its
actor pointer is invalid in the new scene's heap, or retail's
control flow diverts. `hook_id == 31u` (the "guest function
returned" hook) never fires for that call site. The co-op
`g_coop_guest_call_stage` stays non-IDLE.

27+ downstream guards of the form `g_coop_guest_call_stage !=
COOP_GUEST_CALL_IDLE` then block every subsequent remote visual
refresh. On the client this reads as "remote Links stay invisible
after a door transition until the host process restarts".

This is the actual code-readable cause of the "black-void" and
"freeze that resolves after a remote PC pauses" symptoms that the
first door-void fork's negative result pointed to (see
`COOP_DOOR_BLACK_VOID_AUDIT_2026-12-03.md`).

## Audit summary

Of the ~130 writes to `g_coop_guest_call_stage` in main.c:

- Every reset to `COOP_GUEST_CALL_IDLE` is conditional on one of:
  `hook_id == 31u` (guest function returned) /
  `hook_id == 12u` /
  `cpu->exception != 0u`.
- `host_coop_transform` at `main.c:7535–7566` clears
  `transform.active` on scene / overlap-idle transition but does
  NOT touch `g_coop_guest_call_stage`.
- The three WAIT stages that can be in flight for remote visuals
  (set at `main.c:19720` BOMB_MATRIX, `main.c:19775` STONE_EXECUTE,
  `main.c:19798` ITEM_TIMER) are only cleared by the `hook_id==31u`
  return path at `main.c:28521 / 28553 / 28575 / 28606`. No
  timeout. No stage-change guard. No overlap-idle guard.
- The TBOX and DOOR-SET-KEY stages at `main.c:29469 / 29484` DO
  have a non-IDLE exit path, gated on `cpu->exception != 0u` —
  scene change is not an exception, so that path does not fire
  here.

## Fix sketch — not applied

Inside `host_coop_transform` at `main.c:7565–7566`, immediately
after the `transform.active = 0u;` branch on the scene-not-matched
path:

```c
if (!loaded_scene_matches) {
    transform.active = 0u;
    // Guest callees launched for the previous scene's actors may
    // never return; their hook_id==31u completion handlers then
    // leave g_coop_guest_call_stage stuck non-IDLE and every
    // remote visual refresh blocks for the rest of the session.
    // Reset at the scene-transition boundary.
    if (g_coop_guest_call_stage != COOP_GUEST_CALL_IDLE) {
        g_coop_guest_call_stage = COOP_GUEST_CALL_IDLE;
        host_coop_guest_restore_registers(cpu);
        g_coop_item_visual_pending_actor = 0u;
        g_coop_item_visual_pending_process = 0u;
        g_coop_item_visual_pending_id = 0u;
    }
}
```

Precedent for an unconditional reset at a transition boundary
exists at `main.c:29475 / 29489` (the exception-driven resets for
TBOX / DOOR-SET-KEY). This change extends that pattern to the
scene-change boundary for the three remote-visual WAIT stages.

## Why no env gate

Strict-no-worse. A stage stuck across a scene change is already a
bug; resetting it at that boundary either changes nothing (stage
was already IDLE) or restores the normal behaviour (unwedges the
remote visual refreshes). The existing exception-driven resets at
29475 / 29489 did not need a gate either.

## Shipping lane

RecompCore. `runtime/host/src/main.c` is part of the shared
runtime, so the PR lands in `chrissotraidis/RecompCore` →
`bluewake-next`, then BlueWake pins the new commit.

## Prerequisites before coding

- A short door-transition trace from a two-PC session that shows
  a remote-visual WAIT stage active at the moment of the fade.
  The existing `g_coop_door_transition_trace_enabled` paths
  (main.c:25688 et al) plus a one-off `[coop-guest-call-stuck]`
  stderr line in the follow-up WAIT guard would localise this
  directly.
- A regression test (source-pattern) pinning that, after the fix,
  the scene-not-matched branch of `host_coop_transform` resets
  `g_coop_guest_call_stage` to `COOP_GUEST_CALL_IDLE`.

## Status

Captured from fork audits on 2026-12-03. No code change yet.

This is the strongest code-readable candidate for the
"black-void / stuck-invisible-Links-after-a-door" symptom.
Combined with the earlier `COOP_CARRY_INVISIBLE_STONE` root cause,
every "invisible X on P2" complaint should now have a named cause
and fix sketch.
