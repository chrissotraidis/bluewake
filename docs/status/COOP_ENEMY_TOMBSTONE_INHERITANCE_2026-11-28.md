# Placed-enemy tombstone proof inheritance — November 28

## Finding

When a placed enemy is deleted after terminal death, its actor memory may
already be gone by the time the simulator records the deletion. The fallback
recovers terminal proof from the prior snapshot, but the caller previously
allowed only Bokoblin, Moblin, and Darknut profiles. The existing proof helper
also supports ChuChu and ReDead, so those two could lose the death evidence and
be removed remotely without their terminal presentation.

## Change

The caller now asks the proof helper whether a profile supports inheritance.
The helper permits Bokoblin, Moblin, Darknut, ChuChu, and ReDead. It still
requires a prior active placed actor with the same identity and profile,
terminal action evidence, and valid zero-health/inactive state. Runtime-created
actors and unsupported profiles remain excluded.

## Verification and limits

- Rebuilt the BlueWake client and focused enemy-death test from the current
  source.
- `bluewake_coop_enemy_death_test` passed, including supported-profile and
  unsupported-profile checks.
- `coop_enemy_snapshot_test.py` passed all 28 tests, including a source guard
  that checks the deletion handler uses the shared eligibility helper.
- No game was launched. This verifies the proof policy and source wiring, not
  live enemy death animations or persistent behavior in a multiplayer session.

## Rupee receipt audit

The wallet-cap concern was reviewed and did not establish a false receipt path.
The client receipt is emitted only after the exact placed actor's item-get
callback returns, its identity resolves to a matching finalizing transaction,
and the reservation matches that item and claimant. It then checks the expected
rupee balance (capped at wallet capacity) and an advanced local progress
sequence. The server independently checks the same entity/item, claimant,
reservation-time balance and sequence baseline, and capped result before
committing. At a full wallet, unchanged rupees are expected; the exact actor
callback plus advanced sequence are the available evidence that the capped
reward path ran. No code change was made from this audit.

## Placed Morth zero-health inheritance — November 28

When a placed Morth is deleted after its previous snapshot already showed
positive maximum health and zero health, the delete frame can omit those health
fields. The host now inherits only that exact actor's health pair into its
tombstone. This preserves zero-health evidence for the relay; it does not add
Morth to the terminal-presentation predicate or invent a death action.

- Added regression cases for successful inheritance and rejection of positive
  health and actor-ID mismatch.
- `bluewake_coop_enemy_death_test` passed; `coop_enemy_snapshot_test.py` passed
  28/28.
- `bluewake_coop_unlisted_enemy_death_session_tombstone_test` passed 1/1,
  confirming an unlisted Moblin death switch stays out of player saves while
  the already verified enemy tombstone remains shared.
- Rebuilt the BlueWake client and server. The local ZIP contains those exact
  executable hashes, keeps the matching translated module, and has 471 unique
  entries.
- No game was launched. Morth's death animation and cross-PC presentation are
  still unverified.
