# Co-op session handoff — 2026-12-02

A concise status of what landed in this working tree since the shipped
11-28 package, and exactly what the next two-PC gameplay session needs
to produce for the next iteration to pick suspects.

## What's in the tree

1. **Host-side total-tick perf timer** — new header-only module.
   - `runtime/host/src/coop_tick_perf.h`: static-inline rolling-window
     timer; uses the clang `__cleanup__` attribute so any return path
     out of `host_coop_sample_impl` closes the measurement. Each
     translation unit gets its own copy of the window state, so a
     server process that includes the header can report independently
     without extra link work.
   - `runtime/host/src/coop_tick_perf.c`: compilable stub.
   - One opt-in env var: `BLUEWAKE_COOP_PROFILE_TICK=1`.
   - One call site: in `host_coop_sample_impl`, after the two early
     "nothing to do this retrace" returns, so idle retraces are not
     counted.
   - `runtime/host/CMakeLists.txt`: registers the new `.c`.

2. **Carry-rock end-to-end source test** — new.
   - `tests/coop_carry_rock_end_to_end_source_test.py`: 9 tests chain
     grab → remote-display → release → throw lifecycle, pinning the
     offsets (0x1F8/0x220/0x254), the save-event bit 0x0310 that retail
     `daThrowstone_c::_draw` reads, and the owner-post-release
     inertial-state trace.

3. **Repaired source-pattern tests** — 7 test files updated for drift
   that had accumulated since 11-28 (resolver moved from `_internal`
   to `_impl`, actor-manager PC list extended, deletion gate became
   bit-encoded, `send_all`/`append_scene_actors` signature changes,
   `VERIFY_CONFIRMED_DELETION.py` path absent in bare checkout).

4. **Drop-in profiler launcher** — new.
   - `scripts/windows/coop/PLAYER_PROFILE_ALL.bat`: sets the three
     relevant profile env vars (tick + exchange + actor-index), then
     chains to `PLAYER_JOIN.bat` with the slot argument.

5. **Runbook** — new.
   - `docs/status/COOP_FPS_AND_CARRY_DIAGNOSTIC_RUNBOOK_2026-12-02.md`:
     single page the next session follows to produce the exact log
     excerpts the next iteration needs; includes the decision tree.

6. **Per-feature status docs** — new.
   - `COOP_TICK_PERF_INSTRUMENTATION_2026-12-02.md`.
   - `COOP_CARRY_ROCK_END_TO_END_TEST_2026-12-02.md`.

## Test suite

`py -3 -m unittest discover -s tests -p "coop_*.py"` reports
`OK (skipped=50)` across **526 tests**. Zero failures.

Four 2026-12-04 docs have landed (two root-cause, two
cleared):
- [`COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md`](COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md)
  — inner `read_pose` partial-write on NaN/Inf bail.
- [`COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md`](COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md)
  — carry-unwind three-tuple survives scene change; direct
  sibling of the spawn-override and guest-call-stage scene
  leaks.
- [`COOP_SESSION_STORE_DECODE_CLEARED_2026-12-04.md`](COOP_SESSION_STORE_DECODE_CLEARED_2026-12-04.md)
  — decode path sound.
- [`COOP_ACTOR_LIFECYCLE_NON_IDENTITY_HELPERS_CLEARED_2026-12-04.md`](COOP_ACTOR_LIFECYCLE_NON_IDENTITY_HELPERS_CLEARED_2026-12-04.md)
  — non-identity helper surface sound.

Follow-on section at the bottom of
[`COOP_2026-12-03_FINDINGS_INDEX.md`](COOP_2026-12-03_FINDINGS_INDEX.md).

For a one-page roll-up of every 2026-12-03 finding (grouped
by kind and by area), see
[`COOP_2026-12-03_FINDINGS_INDEX.md`](COOP_2026-12-03_FINDINGS_INDEX.md). The
skipped tests are fix-contract tests that activate automatically
once the corresponding RecompCore / BlueWake fix lands.

### 2026-12-03 follow-ups

**Diagnostic-flow repairs**

- Fixed a real bug in the diagnostic wiring: the launcher and runbook
  were setting `BLUEWAKE_COOP_ACTOR_INDEX_PROFILE=1`, but main.c reads
  `BLUEWAKE_COOP_PROFILE_ACTOR_INDEX`. Without this fix, the actor-
  index profile would never fire during the gameplay session, and the
  arithmetic in the runbook would mis-attribute cost to frame-apply.
- Fixed a second launcher bug: `PLAYER_PROFILE_ALL.bat` was calling
  `PLAYER_JOIN.bat`, but the shipped package names its per-slot
  launchers `PLAYER<N>.bat`. The launcher now resolves the right
  file and errors cleanly if dropped in the wrong folder.
- Corrected the arithmetic note in the runbook: all three profiles
  report per-call microseconds; the previous "/ 5" normalisation step
  was wrong.
- Added a fallback stanza to the runbook for packages that don't
  ship `PLAYER<N>_TRACE_CARRY.bat` — operators can set
  `BLUEWAKE_COOP_TRACE_CARRY=1` and invoke the regular launcher.

**Root-cause design docs (not applied; captured from fork audits)**

- `COOP_CARRY_CAMERA_JUMP_ROOT_CAUSE_2026-12-03.md`: one-retrace
  camera jump after release is architectural (sample reads
  `speed_f_bits` BEFORE retail Execute writes the throw velocity).
  Fix lane: peer-side one-retrace smoothing, env-gated.
- `COOP_CARRY_INVISIBLE_STONE_ROOT_CAUSE_2026-12-03.md`: the
  retail `0x0310` save-event latch sits BELOW a wide validity-guard
  chain and is a one-time write; transient first-retrace failures
  can lock a stone permanently invisible. Fix lane: hoist the
  latch block above the guard chain (RecompCore change).
- `COOP_SERVER_CARRIER_HANDOFF_ATOMICITY_2026-12-03.md`:
  `reconcile_actor_carry_report` can leave the carry authority
  torn when `actor.revision == UINT32_MAX`. Cold corner; exactly
  fixable with a precondition hoist (BlueWake-local change).
- `COOP_BOAT_RIDER_DEFORMATION_ROOT_CAUSE_2026-12-03.md`: the
  remote boat's sail and Link's tiller arm deform because the
  retail animation drivers (`daShip_c::Execute`,
  `daPy_lk_c::modeRideShip`) are suppressed on peers. Fix lane:
  peer-side joint/IK reconstruction, env-gated,
  **no protocol bump needed** (all the fields the drivers read are
  already in the snapshot).
- `COOP_DOOR_BLACK_VOID_AUDIT_2026-12-03.md`: the
  scene-handshake gate exists and is correct; the "black void"
  symptom is NOT a missing gate. Negative-result doc that
  narrows the search.
- `COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md`: a remote-
  actor visual-refresh WAIT stage can be left in flight across a
  door transition; `hook_id==31u` never fires for its dead actor
  so `g_coop_guest_call_stage` sticks non-IDLE and every remote
  visual refresh blocks. Fix lane: one reset block inside
  `host_coop_transform` on the `!loaded_scene_matches` branch
  (RecompCore change, no env gate — strict-no-worse).
- `COOP_CLIENT_LATE_FRAME_RECONNECT_2026-12-03.md`: the
  `transport_ok && !valid_snapshot` branch in
  `coop_client.c:1737–1778` just sets `g_worker_failed` and
  `break`s instead of calling the reconnect path already used
  by the sibling branch; a late reply or a server that briefly
  rewound its frame counter wedges the worker permanently. Fix
  lane: replace `break;` with the sibling's shutdown + close +
  reconnect sequence (RecompCore change).
- `COOP_ACTOR_LIFECYCLE_RESURRECTION_INVARIANT_2026-12-03.md`:
  the same-revision tombstone→live guard in
  `bluewake_coop_actor_revision_update` relies on
  `guest_actor != entry->guest_actor` as evidence of a new
  incarnation. Correct today; the implicit allocator assumption
  it depends on is now pinned by a source-pattern test so a
  refactor cannot silently drop the guard.
- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`:
  positive-finding audit — small-key double-credit is prevented
  by three independent serialisations and the disconnect/
  reconnect credit-rollback is correct. No change needed.
- `COOP_SERVER_PIG_CARRY_HANDOFF_ATOMICITY_2026-12-03.md`:
  `reconcile_pig_carry_report` at `coop_server.c:5953` has the
  same revision-tear pattern as the actor-carry sibling —
  `authority->actor`, `owner_slot`, `scene_epoch` are
  overwritten before the saturation bail; on bail
  `publisher_*` and `release_pending` stay stale. Fix lane:
  staging struct or precondition hoist (BlueWake-local).
- `COOP_CLIENT_RECONNECT_FLAG_LEAK_2026-12-03.md`:
  `g_reconnect_in_progress` is set true at `coop_client.c:1761`
  before the arm split; two of three arms terminally `break`
  without clearing it, wedging `bluewake_coop_client_exchange`
  at `coop_client.c:2477` into the local-only arm forever.
  Fix lane: clear the flag at every terminal break, or move
  the `= true` store into the reconnect arm (RecompCore).
- `COOP_CLIENT_SIMULATOR_STALE_ACTOR_LEAK_2026-12-03.md`:
  `bluewake_coop_simulator_publish_actors` gates the count
  assignment behind `if (actor_count != 0u)`. A zero-actor
  publish (room transition, death, cutscene) leaks the
  prior frame's actor list to the server for up to ~33 ms
  at the simulator worker's 30 Hz. Fix lane: hoist the
  count assignment out of the gate (RecompCore).
- `COOP_SERVER_SIMULATOR_PATH_CLEARED_2026-12-03.md`:
  positive-finding — simulator publish/poll path audited;
  lock discipline, sequence gates, disconnect ordering all
  sound. Two sub-findings (dead `g_player_simulator_ack`,
  UINT64_MAX saturation) noted as unreachable.
- `COOP_SERVER_RUNTIME_BIRTH_GRANT_LEAK_2026-12-03.md`:
  `clear_player_key_auth_locked` and
  `clear_runtime_birth_grants_locked` are never paired. A
  slot re-admit with a new identity leaves the prior
  player's pending birth-grant array populated; the new
  player silently claims authorship of actors they didn't
  create. Fix lane: pair both helpers at line 13496 and
  in the disconnect cleanup block (BlueWake-local).
- `COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md`:
  positive-finding — tbox and beedle outbox ledgers audited;
  CRC round-trip, dedup, append-safety, acknowledge
  idempotency all sound. Two sub-findings (POINT_AWARD
  dedup, acknowledge_trade kind-mismatch) not worth
  separate docs.
- `COOP_SERVER_SCENE_AUTHORITY_EPOCH_WEDGE_2026-12-03.md`:
  `scene_actor_authority_locked` at `coop_server.c:5519`
  bails on `epoch == UINT32_MAX` without clearing
  `authority->valid`, wedging the (stage, room) pair for the
  server's lifetime. Fix lane: set `valid = false` before
  the saturation return (BlueWake-local).
- `COOP_SCENE_CACHE_DIVERGENCE_2026-12-03.md`:
  `host_coop_runtime_identity_update_scene` and
  `host_coop_actor_parent_stage_update` are paired at only
  one callsite (`main.c:22616`); the other eight sites
  invoke one or the other alone. Pairing discipline is
  fragile. Fix lane: shared `host_coop_scene_update(stage)`
  wrapper (RecompCore).
- `COOP_INPUT_EVENTS_FULL_SILENT_DROP_2026-12-03.md`:
  sole caller of `bluewake_coop_input_events_sample` at
  `coop_client.c:2568` casts the result to `(void)`. On a
  queue-FULL return, `sampled_buttons` baseline stays stale,
  and the next successful sample XORs against the pre-stall
  baseline — press-then-release pairs collapse to zero edges.
  Fix lane: hold baseline + retry (RecompCore).
- `COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md`:
  positive-finding audit — the 43-byte wire format is
  perfectly symmetric between `write_transform` and
  `read_transform`; `transform_valid` validates what matters.
  No change needed; future-proofing notes for `stage_name`
  and `sea_floor_group` if they become index keys.
- `COOP_CLIENT_RECONNECT_REPLAY_WEDGE_2026-12-03.md`:
  `reconnect_client_transport` assigns the new `g_socket`
  before replaying the beedle+tbox outboxes. A tbox-overflow
  failure returns without closing the socket or rolling
  back beedle writes, so the `g_socket != BW_INVALID_SOCKET`
  guard at `coop_client.c:1488` wedges every future reconnect.
  Fix lane: capacity precondition before any replay, or
  always close the socket on the failure arm (RecompCore).
- `COOP_SESSION_STORE_ENCODE_PARTIAL_WRITE_2026-12-03.md`:
  write-side sibling of the decode partial-writes.
  `bluewake_coop_session_store_encode_with_runtime_rewards`
  streams via `put_bytes` and only checks `w.ok` at the end;
  on `0u` return, payload bytes have been written with no
  magic/version/CRC. Latent. Fix lane: same contract comment
  pinning "undefined on 0u return" (RecompCore).
- `COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md`:
  sibling of the decode_frame finding — `bluewake_coop_decode_
  input` at `coop_protocol.c:4062` writes eight out-parameters
  field-by-field with five bail sites. Encode side was
  audited and is clean (validate-all-up-front). Fix lane:
  same contract comment at the function header (RecompCore).
- `COOP_ACTOR_REVISION_TRACKER_NO_SCENE_RESET_2026-12-03.md`:
  `bluewake_coop_actor_revision_reset` is wired to
  session-reset only. `main.c:16633`'s scene-change block
  resets the identity tracker but never the revision
  tracker; `entries[8192]` fills over a long session and the
  function then fails-closed. Fix lane: add a
  `*_scene_reset` sibling and pair the callsites (RecompCore).
- `COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md`:
  `bluewake_coop_decode_frame` at `coop_protocol.c:4440`
  writes field-by-field into `*frame_out` and bails via one of
  ~12 `return false` sites — leaving `*frame_out` in a mix of
  this-packet and stale fields. Latent today (no known caller
  reads after false), but the contract is undocumented. Fix
  lane chosen: a documentation-contract comment at the function
  header; larger lane (decode into a staging struct, memcpy on
  success) left unapplied.

**New source-pattern tests** (all file `tests/coop_*_test.py`,
all passing on this working tree)

- `coop_fps_diagnostic_contract_test.py` — 8 tests pin every token
  the runbook parses, every window-size constant, and every env
  var the launcher sets against the matching C-source emit site.
- `coop_invisible_stone_ordering_test.py` — 4 tests, 2 active + 2
  auto-skipped, that activate once the 0x0310-latch hoist lands
  and lock the ordering invariant.
- `coop_server_carrier_handoff_atomicity_test.py` — 4 tests,
  active until the dual-saturation-precondition hoist lands.
- `coop_remote_carryable_refresh_return_shape_test.py` — 3 tests
  pinning that every early return in
  `host_coop_remote_carryable_visual_refresh_begin` is `0u` or a
  guest-call-start whose return value is the fresh call id.
- `coop_guest_register_pairing_test.py` — 2 tests: file-level
  count parity (85 restores >= 47 saves today) and function-level
  "every save has a legitimate exit shape".
- `coop_tombstone_owner_unassigned_test.py` — 2 tests walking
  every tombstone/marker declaration and asserting an explicit
  `owner_slot` assignment within 100 lines.
- `coop_protocol_version_consistency_test.py` — 5 tests pinning
  the three-way consistency between the header define, every
  hardcoded `== <n>u` assertion in the C tests, and the server's
  `#include` chain.
- `coop_ship_snapshot_schema_pin_test.py` — 3 tests pinning the
  10 ship-prefixed snapshot fields and banning arm/IK field
  names, so a schema widening cannot land as a silent one-line
  change.
- `coop_guest_call_stage_reset_on_scene_change_test.py` — 4
  tests, 2 active sanity + 2 auto-skipping that activate when
  the scene-transition reset of `g_coop_guest_call_stage`
  lands. Includes a cross-check against the register-pairing
  test so the fix can't drop `host_coop_guest_restore_registers`.
- `coop_client_late_frame_reconnect_test.py` — 4 tests, 2
  active + 2 auto-skipping that activate when the
  `transport_ok && !valid_snapshot` branch gets its reconnect
  fallback.
- `coop_actor_lifecycle_resurrection_invariant_test.py` — 3
  active tests pinning the resurrection guard shape in
  `bluewake_coop_actor_revision_update`.
- `coop_protocol_decode_partial_write_test.py` — 4 tests, 2
  active + 2 auto-skipping that activate when the function-
  header contract comment lands. The active tests pin that the
  vulnerable field-by-field shape still exists at the fix
  location (so the doc is not stale).
- `coop_session_store_version_whitelist_test.py` — 3 active
  tests pinning three-way consistency between the session-
  store version header, every `STORE_VERSION_N` define, and
  the decoder's `data[9]` whitelist.
- `coop_root_cause_contract_pairing_test.py` — meta-test that
  every `docs/status/COOP_*_2026-12-03.md` root-cause / audit
  doc has a companion `tests/coop_*_test.py` (slug-token
  overlap or an explicit allowlist entry), except `_CLEARED_`
  positive findings which don't need a fix contract.

## What the next gameplay session must produce

**One FPS run** per the runbook: 60+ seconds of the problematic
scene with all three profilers on. Collect logs from both clients.
From each log, the triplet:

```
[coop-tick-perf] slot=N calls=C total_avg_us=... total_max_us=...
[coop-exchange-perf] slot=N ... frame_copy_avg_us=... cache_copy_avg_us=...
[coop-actor-index-perf] ... avg_wall_us=...
```

**One carry-rock run** per the runbook: P1 grabs a DRC stone, moves
visibly, throws it, both clients collect their logs. The runbook
names the three traces that must appear on P1 and the three on P2.

## What NOT to do until those logs arrive

- Do not pre-emptively tune `BlueWakeCoopFrame` layout or the 660 KB
  memcpy pair. The exchange-perf traces say directly whether that
  copy is on the hot path.
- Do not pre-emptively prune the ~1,474 inline `fprintf` sites in
  main.c. The tick-perf delta against exchange + actor-index numbers
  says whether they matter.
- Do not add a second layer of scope guards yet. One layer locates
  the floor of the shortest path; two layers at once over-constrain
  the carpentry and make each additional probe a build-risk without
  evidence that it's measuring anything.

## Known constraints for the agent that reads this next

- AGENTS.md: never add AI tool/model/bot as author or co-author; one
  concern per PR; never push to main. The 236 modified files on
  `codex/carry-item-guard` are the uncommitted co-op fork inherited
  on this branch and are not this agent's to re-author — treat them
  as the upstream of the branch, not as work in progress.
- The build happens on the user's Windows PC (clang 22.1.3, 17–45 min).
  Code that doesn't pass `py -3 -m unittest discover -s tests -p "coop_*.py"`
  on this tree does not get shipped to that build.
- The user is away from this session; proactive suggestions are
  fine but any new runtime code goes behind an env opt-in so the
  shipped binary's default behaviour cannot regress.
