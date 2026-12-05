# Opt-in carried-actor draw cull probe — 2026-11-27

## Code finding

The `fopAc_Draw` hook (hook 32, paired with hook 73) already has a scoped
override that temporarily clears the actor CULL status bit for a remotely
carried DRC stone, then restores the original bit on draw return. The actor
lifecycle helper recognizes four carryable profiles: ITEM, DRC stone, Stone2,
and player-created bomb. Before this change, the draw hook only queried the
authoritative carrier snapshot for DRC stones. That left a plausible gap for
other carried replicas whose local actor CULL bit is stale.

The hook now has an experimental path for the other carryable profiles. It is
enabled only with `BLUEWAKE_COOP_TRACE_CARRY=1`, and is disabled in simulator
mode. When enabled, it applies the same scoped CULL-bit override only if the
authoritative snapshot confirms another player is carrying that actor. The
original status bit is restored at the paired return hook. Generic actor
diagnostics are rate-limited to once per 120 retraces (or immediately when the
reported actor changes).

## Verification and limits

- `cmake --build build/windows-0.11.0-coop-localtest/app --target BlueWake -j 4`
  — passed; compiled the changed `main.c` and linked `BlueWake.exe`.
- `cmake --build build/windows-0.11.0-coop-localtest/app -j 4` — passed; built
  all configured targets.
- `ctest --test-dir build/windows-0.11.0-coop-localtest/app -R bluewake_coop
  --output-on-failure` — passed, 43/43 co-op tests.
- `py -3 tests/coop_carry_draw_probe_source_test.py` — passed (14 tests; also
  included in the 43-test co-op CTest run).
- Full CTest: 117/137 passed. Three disc fixture/import tests could not import
  the Python `Crypto` package; 17 RecompCore/Aurora tests were not built in this
  checkout. These are environment/build gaps, not co-op test failures.
- `git diff --check -- runtime/host/src/main.c` — passed; Git reported only its
  existing LF-to-CRLF working-copy warning.
- No game was launched. The override remains opt-in and is not established as
  a fix for invisible held items until a multiplayer visual check confirms it.
- The active `BlueWake.exe`, `BlueWakeServer.exe`, Windows local-test build
  inputs, and current test ZIP remain in place. After recording the results,
  90 generated test executables, 92 generated CMake test-object directories,
  and three CTest result logs were moved to Recycle Bin (about 62.1 MiB).
  The co-op source test itself remains in the repository. Emptying Recycle Bin
  is required to reclaim the disk space.
- Refreshed the private package as
  `outputs/New folder/BlueWake-0.11.0-Coop-TestBuild-20261128.zip`. The host
  executable hash in the package and provenance is
  `77979077858dea51a8d6bd59becb1a4f3b22895ac371468f1f1a31cf4c214a1c`.
  The package has 470 entries, no duplicate names, passes a full ZIP CRC check,
  and retains the game image, translated module, and all four carry-trace
  launchers. The prior 2026-11-27 ZIP was moved to Recycle Bin. This is a
  local diagnostic candidate; its rendering behavior still needs gameplay
  confirmation.

## Carry reservation race recheck — November 28

The existing item-carrier server integration covers a physical item being
reserved, then claimed as carried, released, and transferred to another
player. It requires the carried report to cancel the competing synthetic
pickup tombstone. The pickup-receipt unit test separately confirms carried
actor cancellation removes only an uncommitted reservation and preserves a
receipt-committed reward. This closes the proposed source-test gap; it does
not explain the reported invisible rock or camera jump.

- `bluewake_coop_item_carrier_authority_integration_test` passed 1/1.
- `bluewake_coop_world_pickup_receipt_test` passed 1/1.
- No game was launched. Held-item rendering and throw/drop visuals remain
  unverified.
