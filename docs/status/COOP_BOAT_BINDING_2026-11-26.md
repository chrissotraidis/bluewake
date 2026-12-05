# Boat reference consistency — November 26

## Code correction

`host_coop_begin_link_ship_binding_with_tracker` previously recognized riding
from the global ride-status bit or a boarding transition with a local override.
The draw binder also recognized Link's active SHIP_READY through SHIP_CRANE
procedure. With the global bit temporarily absent and no local override, a
nested jointBeforeCB binding could therefore select the player's own boat while
the surrounding draw binding selected the authoritative assigned boat.

The generic binder now recognizes the same riding procedure range. It retains
the existing sea, connected-owner, scene, actor identity and guest-address checks.
GET_OFF and RESTART remain outside that procedure range.

## Evidence and limits

- Existing `tests.coop_boat_snapshot_test`: 107 tests, 12 skipped, no failures.
  These checks do not specifically reproduce the missing-status nested callback.
- Client compilation and linking succeeded using the existing
  `build/windows-0.11.0-coop-localtest/app` configuration. The executable was
  copied into the adjacent `BlueWake` local package and SHA-256 equality checked.
- No game launched. No claim that stretched arms or the sail attachment is fixed.
- Hooks 75/76 surround jointBeforeCB. jointCB0 is a separate callback; the
  full local-Link draw has its own ship-binding scope. Address order alone does
  not prove dynamic callback nesting or the exact ship fields read by jointCB0.

## Required later verification

After gameplay testing is authorized, board the other player's boat and sail
away from the local boat. Check both rider poses and sail attachment, then
dismount and leave the sea. Compare the selected boat reference during model
calculation with the assigned boat, including temporarily absent ride-status
bits. A successful boarding/steering test alone is insufficient visual evidence.
