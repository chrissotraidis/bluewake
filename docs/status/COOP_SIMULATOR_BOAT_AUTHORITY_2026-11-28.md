# Boat-claim authority and stale shard validation — November 28

## Source issue

Rendered-client boarding claims used the mapped owner cache and a proximity
check. The simulator path accepted a less restrictive current-shard claim,
while the client proximity check did not verify the runtime spawn ordinal. A
stale or mismatched ship snapshot could therefore authorize the wrong boat.

## Change

Both claim paths resolve the owner's current authoritative cache through the
simulator follow-slot mapping (or the existing owner-publisher fallback) and
require an active runtime-created sea boat with the expected owner and spawn
ordinal. The client path also requires the boat to be near the rider. The prior
behavior remains for temporary missing boat snapshots: an established rider
assignment is retained until an authoritative dismount or disconnect.

## Verification and limits

- `BlueWakeServer` rebuilt successfully from the edited server source.
- Focused source regression checks passed 6/6.
- Boat-ownership and keyed-door progression server integration tests passed
  2/2. Cases cover stale unrelated-shard claims, mismatched spawn ordinals,
  distant boats, non-sea snapshots, temporary cache loss, and explicit
  dismount.
- The full headless server integration executable exited 0 with 137 PASS
  markers.
- The refreshed 0.11.0 test ZIP passed a full 7-Zip CRC check with 471 unique
  entries. Embedded client/server hashes match the local build; the server
  SHA-256 is
  `85BB96F50D45ABAC50DC3E07203C2E3D80EBF4436587214B58AFC115BEB33526`.
- No game was launched. This verifies the authority logic in source and the
  relay harness, not the visual boat behavior or multi-PC gameplay.

## Resolved related issue

Pending door-spend authorization now survives disconnect and server restart
only for the stable player identity that opened the door. Its pre-spend
baseline is recovered from canonical state, and one-use consumption is stored
before the reply. The forced checkpoint-failure/restart integration scenario
passes; details are in `COOP_PLAYER_IDENTITY_RECONNECT_2026-11-28.md`.

## Local boat-binding regression registration

The existing `tests/coop_ship_binding_test.c` covered sea-only claims,
server-confirmed driver selection, and nested/forced-unwind singleton binding,
but the Windows CMake test configuration did not build or register it. Added
`bluewake_coop_ship_binding_test` to the local Windows co-op test suite.
The newly registered C test passed, along with the 7 sea-scope source checks
and 6 server claim-precedence source checks. This increases regression
coverage; it does not establish the boat rider/sail visual in gameplay.
