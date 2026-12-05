# Boss animation frame protocol — November 28, 2026

## Finding and change

The client can capture verified primary MORF frame values for Gyorg and
Molgera, but actor snapshot validation did not allow either profile to carry
the `ANIMATION_FRAME` state flag. Valid snapshots were therefore rejected
before relay. The validator now admits both profiles.

## Verification

- Added Gyorg and Molgera to the protocol animation-frame round-trip cases.
- Rebuilt and ran `bluewake_coop_protocol_test`: passed.
- No game was launched. The check proves protocol acceptance and wire
  round-trip, not that the bosses render correctly in a live co-op session.
