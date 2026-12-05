# Released prop publisher disconnect — November 28, 2026

## Finding and change

Carry authority handoff on player disconnect only considered authorities still
marked held. A player who had already released a prop remained the recorded
publisher after disconnect, so updates from another live scene publisher could
not advance the prop. Disconnect handling now also transfers released
authorities published by that departing player when another connected shard
has the exact live actor. It preserves the canonical release pose and waits for
the replacement publisher to confirm that pose before accepting motion updates.

## Verification

- Rebuilt `bluewake_coop_server_integration_test` and ran
  `--actor-carrier-authority-only`: passed, including the new released-prop
  disconnect handoff case and the existing held-prop case.
- Ran the full server integration executable: exit code 0.
- No game was launched. This is relay-level evidence; live rendering and
  in-game throw physics still need confirmation.
