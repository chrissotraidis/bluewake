# SWHEAVY reconnect replay — November 28, 2026

## Finding

The transport reconnect path cleared every pending world event, then replayed
only durable Beedle and TBOX operations. A type-2 SWHEAVY update could therefore
be lost if its connection ended before the relay acknowledged it. The game
submits this event with an absolute on/off value, so retrying the value does not
replay a toggle edge.

## Change

Reconnect now retains unacknowledged SWHEAVY updates, coalesces updates for the
same stage, room, entity, and source parameters to the latest value, and assigns
fresh event IDs for the new connection generation. Other pending world events
and input edges are still cleared; Beedle and TBOX durable replay remains in
place.

## Checks and limits

- `coop_client_reconnect_recovery_test.py`: 5 source checks passed.
- `coop_switch_hook_test.py`: 7 source checks passed.
- `git diff --check`: passed.
- Windows BlueWake target rebuilt successfully.
- Refreshed the local test ZIP; all 471 entries passed CRC validation, required
  server/player launchers, ISO, and module entries were present, and no PDB,
  log, or dump entries were present.
- Current packaged client SHA-256: `1816CB0AC247EA35889C46AAABC5F988182692DD0DC820A579EEE99E1D105591`.
- Current packaged server SHA-256: `F07D5D2A21FED4B7BC4E5727C44EFECA9B46A627B16024418A77F0837A2ED97C`.
- Current test ZIP SHA-256: `41C1F202D0B70B3C1FA60B5609C3F19004C44DE4F3A90196FFD2D3BCAE5054FD`.
- No game was launched. This change is not yet confirmed in a live multiplayer
  session; it only covers transport reconnect while the client process remains
  alive.

## Remaining scope

This does not cover a full client-process restart, nor does it address the
separate held/released prop authority handoff gap found in the item-carry audit.
