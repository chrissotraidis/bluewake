# Co-op code-only fixes — 2026-11-28

## Implemented

- Runtime Keese deaths now enter the server's durable terminal-enemy path only
  for a verified identity and an inactive, zero-health tombstone. The replica
  is removed directly; the separately spawned drop remains handled by its own
  replicated actor path, avoiding duplicate native death/drop routines.
- Reversible type-2 `SWHEAVY` toggle receipts now survive session-store writes
  and server restarts. Serialization preserves the placement parameters and
  validates the stage, switch, room, and absolute on/off value on both encode
  and decode.
- The Windows session-store test now compiles against the synthetic generated
  switch-table fixture. Without that fixture, the toggle allowlist helper is
  intentionally fail-closed, making the test fail before it exercises storage.

## Code-level verification

Built the focused Windows test targets and ran six local checks:

- `bluewake_coop_protocol_test`
- `bluewake_coop_tbox_key_door_progression_integration_test`
- `bluewake_coop_runtime_enemy_secondary_birth_test`
- `bluewake_coop_server_persistence_integration_test`
- `bluewake_coop_save_progress_test`
- `bluewake_coop_session_store_test`

Result: 6/6 passed. No game process was launched. Generated test executables,
their debug symbols, and CTest logs from this run were moved to the Recycle Bin;
source tests and build inputs remain available.

The Windows client and dedicated server then rebuilt successfully from the
updated source. Their SHA-256 values are:

- Client: `F0BDE94E8DD6A028724BF355D16369582012F2134DAB0CA102AB2D3343EEA54A`
- Server: `7732D65F732458EB1D4D30175E9C42CC10D84433D7607E69E6C329FB44157A38`

The ZIP at `outputs/New folder/BlueWake-0.11.0-Coop-TestBuild-20261128.zip`
has now been refreshed with these binaries and matching `BUILD-INFO.txt`.
It has 471 unique entries, passed a full ZIP CRC check, and the client/server
hashes inside match the local Release outputs. ZIP SHA-256:
`B7D0279ECD2DB4D0DDE971B8D378840863EDD860159CB30C9A572D04CFCCF8DD`.
The prior package was moved to Recycle Bin.

## Additional source audits

- Carried-item code already excludes physical props from reward pickup,
  identifies the carried actor through Link's held-actor pointer, refreshes
  remote prop drawing, and captures position/speed on release. The existing
  tests do not cover one complete grab-to-remote-display-to-throw flow, so the
  reported invisible rock/camera jump remains unlocalized.
- Shared-health support is broader than verified generic terminal-presentation
  proof. Current safe terminal proofs cover Bokoblin, ChuChu, ReDead, Stalfos,
  Moblin, and Darknut; runtime Keese use a separate exact zero-health delete
  rule. At the time of this earlier audit, Armos was not covered; the later
  `COOP_ARMOS_TERMINAL_TOMBSTONE_2026-11-28.md` documents the retail action
  evidence and narrow session-tombstone fix. Other unsupported profiles remain
  fail-closed until their terminal states are confirmed.

## SWHEAVY server-restart integration

Extended `coop_server_persistence_integration_test.c` with a persisted
type-2 SWHEAVY toggle fixture. The test starts and stops the server, restarts
against the same session store, joins a player into the fixture stage, and
requires the exact toggle entity, stage, room, revision, value, and placement
parameters in the player's world frame.

- `bluewake_coop_server_persistence_integration_test` passed 1/1 after the
  extension.
- No game was launched. This proves the server restart and frame projection
  path for the synthetic switch-table fixture, not the retail in-game switch
  interaction or rendering.

After adding this case, all 45 registered `bluewake_coop_*` CTest checks
passed, including the extended restart integration and the boat, carry,
key/door, enemy, receipt, and source-guard checks. The generated test
executables, debug symbols, and CTest logs (44 files, about 16.6 MiB) were
moved to Recycle Bin after the run; source tests and reusable build inputs
remain. No game was launched.

The ZIP `BUILD-INFO.txt` was refreshed with the full 45/45 result and the
updated archive passed a second full CRC check with the executable hashes
unchanged. The two old recomp-core snapshot directories were compared with the
active source and retained because each contains unique Aurora changes; they
are not used by the current build configuration.

## Limits and next work

- This does not verify in-game presentation or multiplayer behavior.
- Boat rider arm/sail deformation, low FPS with a second client, item visuals,
  and the reported door black void remain unverified or unresolved at runtime.
- The refreshed ZIP is still experimental and code-only. Its multi-client FPS,
  boat rider, carried-item, door-rendering, and full enemy-presentation
  behavior have not been confirmed in-game.

## FPS source review — November 28

The retained local two-client run establishes a CPU-side limit (86–87% game
thread busy and median GPU wait of 0 ms), but its co-op sampling profiler was
off, so it does not identify the expensive operation. A focused source review
found:

- The rendered game thread reads the last published co-op frame; socket I/O,
  frame-page assembly, and the 33 ms worker pacing sleep are on the network
  worker. The main-thread mailbox lock is bounded and falls back to cached
  state. This rules out an ordinary synchronous network round trip as the
  direct cause, but not CPU cost from frame handling.
- Each exchange copies the full fixed-capacity frame to the game thread, and
  the network worker also copies received frames into shared state. This is a
  plausible cost, but no timing evidence shows its magnitude.
- The server's quadratic duplicate-actor diagnostic scan runs only after frame
  validation fails; it is not on the normal frame path and does not explain
  sustained low FPS.

No speculative performance patch was made. Next useful evidence is per-stage
timing for mailbox acquisition, frame copy, and cache copy, recorded alongside
actor/world-object counts during the same scene with one and two clients. The
existing broad co-op profiler is opt-in but does not separate those costs.

The current Windows target's Clang layout reports `sizeof(BlueWakeCoopFrame) =
660,720` bytes. On the successful exchange path, the game thread copies that
frame from the network snapshot to `frame_out` and then into its cache: about
1.32 MB per distinct retrace, or about 39.6 MB/s at 30 retraces/second. This is
measurable traffic, but code inspection alone does not show that it explains
the reported 7 FPS; the opt-in exchange profiler records each copy separately.
No change was made without timing evidence.

## Workspace cleanup review — November 28

The workspace's approximately 14 GB `build/windows-0.11.0-coop-localtest`
tree is the active BlueWake build cache, including generated mod assets and
composite inputs needed to rebuild; it was retained. The two recomp-core
snapshot directories also remain because both contain unique local source
edits. The remaining generated files explicitly named as test executables,
symbols, or logs account for only about 18.8 MiB inside the active CMake cache
and are build outputs rather than separate abandoned tests. No further
project file was moved to Recycle Bin in this review because the larger
candidates are inputs to continued 0.11.0 work, while the clearly temporary
test artifacts had already been recycled.

## Client exchange timing and reward-ledger capacity — November 28

Added `BLUEWAKE_COOP_PROFILE_EXCHANGE=1`, an opt-in client trace that reports
mailbox wait, full-frame copy, cached-frame copy, frame size, actor/object
counts, and bounded-lock misses once per second. With the variable unset, the
exchange path does not call the timing clock or print profiler output.

The direct client API harness exercised the trace over 2,057 mock exchanges:

- Frame size: 660,720 bytes.
- Average frame copy: 23.14 microseconds; average cache copy: 25.87
  microseconds.
- Two bounded mailbox misses; no blocking exchange failure.

This suggests those two copies alone are not the sustained 7 FPS cause, but
the harness uses a synthetic mostly-empty frame and is not a gameplay profile.
The source-level cause of the in-game slowdown remains unidentified.

The persisted runtime-reward ledger now covers
`BLUEWAKE_COOP_SIMULATOR_SHARDS * BLUEWAKE_COOP_ACTOR_MAX_ENTITIES` records,
so it can represent every actor slot in all four shards. The session-store
limit was raised to 1,000,000 bytes. `coop_session_store_test` now fills,
encodes, decodes, and verifies the final record at the full configured
capacity.

The focused client API, persistence integration, and session-store checks
passed 3/3 after these edits. The persistence integration proves existing
runtime-drop restart restoration; it does not yet prove that a runtime drop
claimed just before restart remains absent for a late join. No game was
launched. Generated test executables and CTest logs from this run were moved
to Recycle Bin after verification.

## Restored runtime-reward pickup authority — November 28

The persistence integration now reserves and claims a restored runtime rupee
before the simulator republishes its scene, commits the exact wallet receipt,
restarts the server, and verifies that a late join sees the claim without a
recreated reward actor. The server pickup authorization uses the exact durable
reward identity and refuses objects already held under carry authority.

The focused client API, full-capacity session-store, and persistence checks
passed 3/3 on the final source revision. The standalone socket server
integration suite also exited successfully. The trace harness remains
synthetic and does not establish a gameplay FPS result. No game was launched.

The refreshed package is
`outputs/New folder/BlueWake-0.11.0-Coop-TestBuild-20261128.zip`. It contains
470 files in one folder, and the full 7-Zip archive test passed. Its extracted
client and server SHA-256 values match the local Release outputs:

- Client: `B543A0B90F37FE727D3D349FF9B636B7C2F0F6A49643482100A06BDB39EF057D`
- Server: `09A6D5AAAD322CB17C27A84BE8312307782CEC4B9E9B24EC20AE3F6A6F1F2C68`

Package SHA-256: `DB16EF97FC9220059B0673CD22274F1E8D2BBD4FC20A9266B48A14BBEE7521C0`.
The prior ZIP and temporary packaging copies were moved to Recycle Bin after
the replacement passed validation. The 10 generated test executables, debug
symbols, and CTest logs from the final verification were also moved there.

This archive check verifies contents and CRCs, not gameplay. Multi-PC behavior,
FPS under co-op load, the boat rider deformation, carried-item visuals, door
rendering, and complete enemy presentation remain unresolved or unverified.

## Boat rider pose source audit — November 28

The retail riding-joint callbacks consult a process-global Red Lions pointer
and the player's ship-riding status. The co-op client temporarily binds the
assigned boat during Link's joint callbacks and local draw, then restores the
previous pointer. The remote Link frame publishes completed joint matrices;
the receiving client applies those matrices to its visual clone. Therefore, a
wrong boat context during pose calculation can be copied to other players, and
pose replay cannot correct it.

The ZeldaRET Wind Waker decomp shows the right-arm joint callback calls
`setShipRideArmAngle` only when `SHIP_RIDE` is set and the process-global ship
pointer is valid and in normal mode. That grounds the stale-boat-context path.
The client now temporarily clears `SHIP_RIDE` only when the rider is assigned
to a known teammate boat but co-op cannot resolve that boat for the joint
callback; the existing return hook restores the saved status exactly. This
avoids applying the wrong boat's arm-angle calculation in that failure case.

The Release client rebuilt successfully, and
`tests/coop_boat_snapshot_test.py` passed 109 cases (97 passed, 12 skipped).
The package was refreshed with this client and a revised `BUILD-INFO.txt`; its
470 entries passed a full 7-Zip integrity check, and extracted client/server
hashes match the local build outputs. This source regression does not prove
the boat looks correct in-game. Remote Red Lions body/head model calculation
remains a separate possible sail-visual issue, and no game was launched.
# Runtime enemy death retention — November 28

## Finding and change

The terminal-enemy ledger already persists deaths for canonical runtime
Bokoblins, Keese, Moblins, and Darknuts. Its identity matcher incorrectly
required every snapshot to be a placed room-root actor (`runtime_created == 0`),
so restored runtime death records did not count as durable while the server
retired acknowledged scene tombstones. A later join could then miss the death.

The matcher now validates placed actors as root placements and runtime actors
by their exact server-issued spawn ordinal and parent identity. This lets the
existing durable-ledger check retain matching runtime tombstones after cache
retirement. A source regression assertion covers both the identity rule and
retirement gate.

## Verification and limits

- `py -3 tests/coop_runtime_enemy_tombstone_server_gate_test.py` — 5 passed.
- Rebuilt and ran `bluewake_coop_server_integration_test.exe` — exited 0; its
  server-side cases passed, including a new runtime Moblin case that has both
  current players acknowledge the death, advances two actorless simulator
  frames beyond ordinary tombstone retirement eligibility, then verifies a
  third late-joining player still receives the exact inactive runtime actor.
- No game was launched. The test suite does not directly model a late join
  during real gameplay; this is server integration evidence for the
  acknowledgement/retirement/replay lifecycle.

# Door transition control readiness — November 28

The local-control gate previously required a valid synchronized stage and
matching stage name, but did not require the synchronized room to match the
retail-loaded room. A room transition can publish destination coordinates
before the retail room controller has loaded that destination. The gate now
also requires `host_coop_loaded_scene_matches`, which checks loaded stage,
loaded room, and idle overlap state before local control is admitted. Its
bounded diagnostic now reports `sync_scene_loaded` separately.

This closes a source-visible stale-room input window. It does not establish
that this caused the reported black void or prove the door transition works
in-game; no game was launched. Existing pure room-matching tests cover a
matching destination, wrong room, wrong stage, invalid room values, and null
stage names; the client source regression verifies that the control gate uses
the loaded-scene guard.

The refreshed test ZIP contains the rebuilt client and updated `BUILD-INFO.txt`.
All 471 entries passed CRC validation and the packaged client hash matches the
build output. Client SHA-256: `C316655640E557F39E33D9BDB13A39CED2148CB6289584EDFB5D272A31ECBD5C`;
server SHA-256: `676D91DCC1F1EF3D5563933BD8ED5787611721CBA544FA53E5B4CD3CBBB07B06`;
ZIP SHA-256: `5940DFE4CC640680C9C4BEF881944121A150F18C66099AF32AEE5E0B85DAA0B5`.
The focused source regression and actor lifecycle executable passed. These
checks do not exercise retail room transitions or prove the black-void issue
is fixed.

# Same-poll placed Morth death tombstone — November 28

The server could reject a placed Morth's deletion when a report contained the
death and inactive tombstone together. The client preserved the placed
identity and zero-health evidence, but the server compared the previous
positive-health cache and only accepted terminal proof already present there.
The server now accepts this narrow incoming proof only when the prior and
incoming actors have the same placed identity, the prior actor was active, the
incoming tombstone is inactive, max HP is positive and unchanged, and incoming
HP is zero. It persists the canonical zero-health proof without fabricating a
save switch. Positive-health room-unload tombstones remain rejected.

Verification: `coop_runtime_enemy_tombstone_server_gate_test.py` passed 5/5;
the rebuilt server integration executable passed both
`--unlisted-enemy-death-only` and `--moblin-switch-zero-only`, including the
Morth late-join tombstone assertion. No game was launched. This verifies the
server's same-poll death and replay path, not enemy presentation in retail
gameplay.
