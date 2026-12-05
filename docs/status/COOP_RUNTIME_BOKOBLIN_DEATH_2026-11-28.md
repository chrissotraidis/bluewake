# Runtime Bokoblin terminal-death replication — November 28

## Defect

The server's cross-shard tombstone path already required an exact match to the
cached runtime enemy (actor ID, spawn ordinal, parameters, stage, room, and
spawn position). The shared terminal-presentation validator also recognizes a
Bokoblin death only with zero health, positive maximum health, inactive actor
state, an accepted terminal action, and an explicit death reaction. However,
the runtime-enemy allowlist admitted only Moblins and Darknuts. A valid
runtime-created Bokoblin death could therefore be rejected at that gate.

## Fix and verification

Added Bokoblin to the allowlist that is applied after the exact cached-identity
check. Added regression coverage for accepted terminal death and rejected
identity mismatch, missing death reaction, and non-runtime actor.

- `bluewake_coop_enemy_death_test`: passed.
- Rebuilt `BlueWake.exe`, `BlueWakeServer.exe`, and the server integration
  executable successfully.
- Server integration executable exited 0 with 137 PASS markers.
- Related focused tests passed 5/5 before the fix; the updated enemy-death
  regression passed after the fix.
- Refreshed `outputs/New folder/BlueWake-0.11.0-Coop-TestBuild-20261128.zip`.
  ZIP verification found 471 entries, no duplicate paths, and embedded client
  and server SHA-256 hashes matching the rebuilt binaries.
- No game was launched. This does not prove the runtime Bokoblin visual death
  presentation or four-PC behavior.

## Follow-up: durable ledger gate — November 28

The earlier note above missed a second allowlist: after the server accepted a
runtime Bokoblin tombstone, the session-store validator still refused to encode
it. Added Bokoblin to that runtime-profile allowlist and extended the real
server integration scenario to verify canonical identity, Player 2 fan-out,
and a read-back of the durable tombstone (including its death-proof kind).

- `bluewake_coop_runtime_enemy_secondary_birth_test`: passed after rebuilding
  the integration/server test targets.
- `bluewake_coop_server_persistence_integration_test`: passed after building
  its previously absent executable.
- The integration fixture now advances the secondary simulator poll sequence
  past the added Bokoblin case; this fixed a test-harness sequence mismatch.
- No BlueWake game was launched. These results verify the relay and persistence
  paths only, not the in-game death animation or multi-PC behavior.
