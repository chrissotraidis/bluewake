# Co-op boat rider arm & sail deformation — root cause, 2026-12-03

## Finding

The remote boat's sail flap and the remote Link's tiller-arm pose
deform on peers because the retail animation drivers that read
`ship_sail_angle`, `ship_state_flags`, and `ship_steering_angle`
are suppressed on peers along with the rest of `daShip_c::Execute`
and `daPy_lk_c::modeRideShip`. The snapshot carries the input
values; nothing on the peer side is running the code that turns
those values into bone matrices.

## What the schema already carries

From `runtime/host/src/coop_protocol.h:753–773`:

- `ship_sail_angle` (s16, retail `daShip_c` +0x364)
- `ship_steering_angle` (s16, retail `daShip_c` +0x366)
- `ship_head_angle_3a0`, `ship_head_angle_3a2`
  (s16, retail `daShip_c` +0x3A0 / +0x3A2)
- `ship_state_flags` (u32, retail `daShip_c` +0x358)
- `ship_target_speed_bits` (u32, retail `daShip_c` +0x3E0)
- `ship_mode`, `ship_next_mode`, `ship_part`
  (u8, retail `daShip_c` +0x34C / +0x34D / +0x34E)
- `ship_attention_flags` (u8, derived from retail +0x280 & 0x80)

The peer-side apply at `runtime/host/src/main.c:35776–35793` writes
sail / steering / head back onto the remote boat's guest memory
before its collision refresh. **The bytes land correctly; the
deformation is a MISSING DRIVER, not missing data.**

No arm/IK joint fields exist in the snapshot, and the audit
confirms none need to be added — the retail IK is parameterised by
the ship state the snapshot already carries.

## Why the remote animation does not run

Per comments at `main.c` ("Remote actor Execute is intentionally
suppressed so its independent physics, collision, and event logic
cannot run"), peers skip `daShip_c::Execute` to prevent duplicate
gameplay. The joint callback that consumes `+0x358 / +0x364 /
+0x3A0` lives inside Execute, so the sail mesh and head bone are
never recomputed. The remote Link's RideShip motion
(`daPy_lk_c::modeRideShip` / `LkMot_RideShip_c`) is likewise
suppressed; Link's tiller-arm IK reads the ship's `+0x366` each
retrace and that read never happens.

## Proposed peer-side fix (no protocol bump)

Two independent sub-fixes, both env-gated:

1. **Sail / head joint rebuild**. After the existing
   `main.c:35776–35793` field-writes, drive just the joint callback
   — either by a direct guest-call into the sail-joint entry point
   (equivalent of how `host_coop_remote_carryable_visual_refresh_
   begin` drives `COOP_GUEST_BOMB_SET_MTX`), or by writing the
   output matrix slot directly from the input angles the way the
   STONE2 base-matrix path already does.

2. **Remote Link tiller-arm IK**. When the local Link snapshot
   says a remote carrier has `carrier_player != 0 || ride_status`
   on a ship, force the Link actor's RideShip motion to drive
   locally for that bone chain only, keyed to the boat's
   `ship_steering_angle`. Scoped to the remote Link; the authority
   check that keeps gameplay off peers stays unchanged.

Both are env-gated (`BLUEWAKE_COOP_BOAT_VISUAL_RECON=1`) so the
shipped default behaviour is unchanged until the fix is proven
under a live session.

## Shipping lane

Runtime change to BlueWake's host rendering path → RecompCore
→ BlueWake pins the new commit. Not a server change; no session-
store format bump; no `BLUEWAKE_COOP_PROTOCOL_VERSION` bump.

## Prerequisites before coding

- A short two-PC ship session with the existing ship-joint trace
  (`g_coop_ship_joint_trace_actor` in `main.c:1505`) confirming the
  joint callback does not fire on the peer. The trace is already
  wired; just needs to be enabled.
- The regression test contract is a source-pattern test that pins
  the current ship-schema field list, so any widening to add an
  arm-IK field is visible as a pinned-field change (avoiding a
  silent protocol bump in the future).

## Test contract

A source-pattern test (shipped this tick as a companion to this
doc) that asserts `BlueWakeCoopActorSnapshot` in `coop_protocol.h`
carries exactly these ship-prefixed fields today. When the fix
lands, the test either stays as-is (peer-side reconstruction path
needs no schema change) or gets a deliberate update if a future
author decides to widen the schema.

## Status

Captured from a fork audit on 2026-12-03. No code change yet.
This is the strongest code-readable explanation of the
"boat looks wrong on the peer" symptom.
