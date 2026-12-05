# Co-op door black-void — audit, 2026-12-03

## Hypothesis tested

The "black void after going through a door" symptom was suspected
to be a missing scene-handshake gate: the host might be rendering
the new scene before its geometry and models are loaded. Fix would
have been "add and read a handshake flag".

## Finding

**The handshake flag already exists and is correct.** This is not
the root cause.

- `host_coop_scene_overlap_idle` (main.c:7440) reads retail's
  overlap controller at `0x803F6160u`: returns true iff no overlap
  is in progress.
- `host_coop_loaded_scene_matches` (main.c:7634) combines
  `scene_overlap_idle()` with byte-level compares of the guest
  stage name (`0x803C9D3Cu`) and loaded room (`0x803F6A78u`)
  against the target transform.
- `host_coop_transform` (main.c:7535–7566) clears
  `transform.active = 0u` whenever `overlap_idle` is false or the
  loaded scene does not yet match. That is the host's "I am not
  in a stable scene yet" signal, and it is correctly propagated to
  the server; publishing of the local transform is correctly held
  until the scene is stable.
- `host_coop_refresh_loaded_door_key` (main.c:25669) uses
  `host_coop_door_refresh_transition_idle`, which defers door-key
  refreshes until retail is back at idle.
- `host_coop_render_next` (main.c:39912) gates remote-Link
  submission on `g_coop_frame.transforms[slot].active == 0u`
  being false. Correct.

Local rendering during a stage load is retail's own fade / loading
screen behaviour. Co-op does not suppress it and is not supposed
to; suppressing it would make transitions worse, not better.

## What the real root cause might be

Three candidates named by this audit:

1. **Stuck guest-call stage across a scene change.** If a remote-
   actor visual-refresh guest call (BOMB_MATRIX / STONE_EXECUTE /
   ITEM_TIMER) is in flight at the moment the local player
   triggers a door, and the stage-change path does not reset
   `g_coop_guest_call_stage` back to IDLE, retail's own fade
   controller may never advance. This matches the "freeze that
   resolves after a remote PC pauses" symptom shape. **Being
   audited by a follow-up fork on this working tree.**
2. A cached `g_coop_remote_models[slot]` pointer into the freed
   previous scene's heap.
3. The local client's `g_coop_have_frame` gate blocks the local
   tick's early-return path on the first retrace of the new
   scene (main.c:10440 area).

## Status

Captured from a fork audit on 2026-12-03. No code change yet.

This doc is itself a useful deliverable because it narrows the
search space: a future agent that sees "black void" should not
re-chase the handshake-flag angle. The actual leak, if confirmed
by the follow-up fork, gets its own root-cause doc and
fix-contract test.
