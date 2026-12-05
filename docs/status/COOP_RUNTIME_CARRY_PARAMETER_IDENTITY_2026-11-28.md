# Runtime carry identity parameter transition — November 28, 2026

Server carry authority now follows the shared runtime-actor identity rule: a
runtime ITEM/stone may change its live parameters while its authenticated actor
ID, profile, parent, spawn room, stage, and birth position remain fixed. Placed
actors and non-carryable runtime profiles still require exact parameter
equality.

The focused two-client/server integration regression changes a runtime stone's
parameters after the simulator publishes its birth, then confirms the carrier
state with that same actor ID reaches the other client. This verifies relay
acceptance only; no game was launched, so visible carried-object rendering and
the user's reported camera behavior remain unverified.

The rebuilt headless regression passed on November 28. The broader carry relay
also exposed a source-tombstone epoch bug: the server accepted the new per-actor
epoch but its final metadata pass replaced it with the older room epoch. The
server now preserves the higher validated epoch for an inactive source
tombstone, while active actors continue to use the room epoch. The carry relay
regression verifies that stale tombstones are rejected and current-epoch
tombstones are retained. Both the broad relay and parameter-transition tests
pass after rebuilding the server integration harness. This is headless relay
evidence only; live object visuals and separate-PC gameplay remain unverified.
