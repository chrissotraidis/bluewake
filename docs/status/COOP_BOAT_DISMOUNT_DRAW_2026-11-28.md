# Boat draw binding during dismount — November 28, 2026

## Source defect

The local Link draw callback temporarily binds the global Red Lions pointer to
the boat assigned to that Link. Its eligibility check accepted either the
retail ship-riding procedure or the global ship-ride status bit. During
`SHIP_GET_OFF` (procedure `0x90`), the status bit may still be set while retail
is completing the dismount, so the co-op draw path could keep binding Link to
the previous boat for that transition frame.

## Change

The draw-binding predicate now gives a valid, explicit `SHIP_GET_OFF`
procedure priority over both riding indicators. A small pure helper carries
that rule, and the ship-binding test covers normal procedure riding, status-
only riding, idle, and each stale-signal combination during confirmed
dismount.

## Evidence and limits

- The source audit established the predicate mismatch; the boat-owner report
  path already releases on confirmed dismount.
- `bluewake_coop_ship_binding_test` passed with stale procedure/status
  combinations covered; the Windows BlueWake client and dedicated server
  rebuilt successfully.
- This correction prevents a stale boat binding during dismount by code logic.
  It is a plausible contributor to the reported rider deformation, but it
  does **not** establish that it fixes the stretched arms or sail placement.
- The door-transition audit found no source-proven cause for the reported
  black void. A captured `BLUEWAKE_COOP_TRACE_DOOR_TRANSITION=1` run is needed
  to separate room-load, guest callback, and rendering failure.
- No game was launched for this change.
