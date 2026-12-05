# Door refresh waits for the loaded room — November 28

## Finding

The shared keyed-door refresh already waited for the event manager and room
overlap to become idle. It did not also verify the retail room controller had
finished loading the door's stage and room before calling the guest `setKey`
method. The player-scene path already checks that controller because Link's
room field can change before the destination room is loaded.

## Change

The door refresh now constructs its target scene from the authoritative door
snapshot and calls the same loaded-scene check used by player transforms. When
stage or room do not match the retail-loaded scene, the refresh defers and
retries from the door's later execute pass. Optional door-transition tracing
reports the target and loaded room for that defer. A shared pure stage/room
comparison helper makes the room-controller rule directly testable.

## Verification and limits

- `bluewake_coop_actor_lifecycle_test.exe` rebuilt and passed with cases for
  matching room, stale room, wrong stage, invalid room bounds, and null inputs.
- `coop_door_hook_test.py` passed all four source checks, including that the
  loaded-scene gate precedes the guest `setKey` call.
- `coop_simulator_follow_slot_test.py` and
  `coop_scene_arrival_settle_test.py` passed their existing source checks.
- The BlueWake client rebuilt successfully. No game was launched. The change
  closes a transition-timing gap but does not prove it caused or fixes the
  reported black void; that still needs an in-game door transition check.
- Refreshed `outputs/New folder/BlueWake-0.11.0-Coop-TestBuild-20261128.zip`.
  The ZIP passed a full CRC check and retains the ISO, translated module, and
  all four player launchers. Its client executable SHA-256 is
  `8f4a7a0ef3083df0411859f32260f27d885fbd59ffb68dabef6ce6a541268f0a`.
