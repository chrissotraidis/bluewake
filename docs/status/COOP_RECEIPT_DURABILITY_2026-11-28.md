# Shared receipt durability — November 28, 2026

The Windows co-op server now checkpoints accepted chest-open events, chest
reward receipts, typed pickup award receipts, and finalized pickup claims
before advancing their world-event ACK. If that checkpoint fails, it restores
the pre-event world, progress reducer, and key authorization state and closes
the sender connection without acknowledging the update. The client can then
replay its durable event outbox.

The progress-sample path also closes the sender connection without publishing
the resulting frame when a confirmed pickup cannot be checkpointed. This
removes the previous warning-only behavior that continued after a failed
immediate save.

## Small-key recovery across restart

The durable key authorization ledger preserved an unconsumed reward credit,
but the one-sample catch-up flag was transient. Session restore now rebuilds
that flag from the restored per-player/per-stage reward counts, including on
rollback after a failed store write. The server also validates the incoming
stage/save-slot pair against the compiled stage-switch allowlist before the
progress reducer has rebuilt its dynamic stage map; otherwise the first fresh
post-reconnect frame could be rejected as unmapped.

Regression coverage seeds a Cave02 key receipt, restarts the server, sends a
fresh baseline followed by the exact delayed award sample, and verifies the
canonical key count. The same restarted-server scenario continues through the
Heart Container receipt and Beedle replay checks.

- Focused Windows checks passed: server persistence integration, save progress
  mapping, session-store round-trip, and pickup-receipt tests (4/4).
- Production `BlueWakeServer.exe` rebuilt. Its SHA-256 matches the server entry
  in the refreshed local test ZIP.
- No game was launched. This verifies the server reconciliation path, not
  visible chest behavior or cross-PC gameplay.

## Evidence

- Windows Release `BlueWakeServer.exe`, `BlueWakeServerTest.exe`, and the
  progression integration target compiled from the edited source.
- All 45 `bluewake_coop_*` CTest checks passed in the local Windows build,
  including chest/key/door progression, item-reward receipts, enemy and boat
  integration, and session-store restart coverage.
- The package's server SHA-256 matches the rebuilt executable; the archive has
  471 entries and exactly one `BlueWake/BlueWakeServer.exe` entry.
- No game was launched. This does not verify an in-game room transition, visual
  actor behavior, or multi-PC play. Checkpoint-failure injection was not run.

## Remaining concerns

The door black-void report still needs a real in-game reproduction and visual
validation. Boat rider deformation and remote carried-item appearance also
remain unverified. The failure branch is code-reviewed and compiled, but still
needs an injected storage-failure integration case.
