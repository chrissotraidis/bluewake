# Co-op server scene-authority epoch wedge on saturation — 2026-12-03

## Finding

`scene_actor_authority_locked` at `windows/src/coop_server.c:5519-5529`
has a scene-authority row that wedges permanently when its
`epoch` counter saturates at `UINT32_MAX`.

```c
if (authority->owner_slot != owner_slot ||
    authority->owner_generation != owner_generation) {
    if (authority->epoch == UINT32_MAX)
        return false;        // 5521 — bail with authority->valid STILL true
    ++authority->epoch;
    if (authority->epoch == 0u)
        return false;        // 5524 — dead code (pre-check caught UINT32_MAX)
    authority->owner_slot = owner_slot;
    authority->owner_generation = owner_generation;
}
```

## Mechanism

1. Once `authority->epoch` reaches `UINT32_MAX` for a
   `(stage_name, room)` pair, every subsequent attempted
   owner change hits the match branch.
2. The owner mismatch path hits the saturation gate at line
   5521 and returns `false`.
3. **But `authority->valid` stays `true`.** The row is never
   torn down.
4. The free-index allocation path at line 5534 is never
   reached because the matching loop at 5507-5529 finds the
   stale row first.

Every future carry-report, player-actor publish, or placed-pig
reconcile for that scene silently fails for the life of the
server process. There is no reset call anywhere in the server
that sets `valid = false` back on a populated row.

Secondary: the `authority->epoch == 0u` check at line 5524 is
unreachable because the pre-increment gate at 5521 already
rejected `UINT32_MAX`. Dead code — the author once thought
about wrap-around; the fix didn't land.

## Soft edge

`UINT32_MAX` owner changes on a single `(stage_name, room)`
pair is astronomical under normal play (every handoff
increments epoch by 1). But a loop-session with an automated
test rig, or a deliberately misbehaving client that triggers
unlimited `claim`→`release` cycles, could reach it in hours.

The failure is silent and terminal — once wedged, only a
server restart clears it.

## Fix lane

Before `return false;` at line 5521, set
`authority->valid = false;`. The next call matching the
`(stage_name, room)` pair will then skip this row (it's no
longer `valid`), find a free index at line 5534, and rebuild
the row with `epoch = 1u`.

Alternative: on saturation, memcpy-zero the row in place.
Same effect, more explicit.

## Shipping lane

BlueWake-local. `windows/src/coop_server.c`.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; doc + fix-contract test.
