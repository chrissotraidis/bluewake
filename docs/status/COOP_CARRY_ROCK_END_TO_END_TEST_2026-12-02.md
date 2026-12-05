# Carry-rock end-to-end source test — 2026-12-02

## Change

Added `tests/coop_carry_rock_end_to_end_source_test.py`, a 9-test source
pattern suite that chains the grab → remote-display → release → throw
lifecycle in one file. The 2026-11-28 code-only-fixes audit named this
gap:

> *Carried-item code already excludes physical props from reward pickup,
> identifies the carried actor through Link's held-actor pointer,
> refreshes remote prop drawing, and captures position/speed on release.
> The existing tests do not cover one complete grab-to-remote-display-
> to-throw flow, so the reported invisible rock/camera jump remains
> unlocalized.*

The new test does not fix the invisible-rock bug — only gameplay traces
can localize that. It prevents the wiring from silently drifting while
the investigation continues, and it names which stage regressed when
one does.

## What it guards

- Grab block sets `snapshot.carrier_player` from the local gameplay
  slot and `snapshot.carry_prop = 1u` under the carryable + binding
  guard.
- Release path fires the `[coop-carry-trace] player=%u released` trace
  when `held_process` clears, resetting the cached trace process id.
- Position and speed are captured from the retail actor offsets 0x1F8,
  0x220 and 0x254 in the same snapshot-building loop.
- The owner-post-release trace carries the full inertial state (pos,
  speed vector, speedF, status word).
- Remote peer latches THROWSTONE event bit 0x0310 for the DRC stone
  profile when a remote carrier is observed.
- The item replica draw-flags helper in `coop_actor_lifecycle.c`
  resolves to the authoritative carrier.
- `coop_protocol.c` serialises the carry_draw_visible bit and its valid
  bit in packet byte 187.
- Grab precedes position + speed capture inside one snapshot-building
  function (no intervening `static` definition between the markers).

## Verification

- `py -3 -m unittest tests.coop_carry_rock_end_to_end_source_test` —
  9/9 passed.
- No game was launched.

## Next concrete evidence

A short two-client run with `BLUEWAKE_COOP_TRACE_CARRY=1` on both
clients, saved via `COLLECT_COOP_LOGS.bat`, captures the lifecycle at
runtime. With the session logs on hand, the `[coop-carry-trace]
owner-post-release` line should show real pos/speed values; if the
remote peer's `[coop-carry-draw] DRCSTONE-dispatch` and
`[coop-carry-cull] remote-drcstone-draw-state` lines also appear but no
model is visible, the suspect narrows to the model matrix path
(`host_coop_remote_carryable_visual_refresh_begin`). If those lines
are missing, the carrier identity is lost at the server and the suspect
moves to `coop_server_persistence_integration_test`'s carry gates.
