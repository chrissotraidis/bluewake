# Co-op 2026-12-03 findings — one-page index

The 2026-12-03 audit round produced 24 docs. This page indexes
them by kind and area so the next agent reading this tree can
find what they need without scanning file names.

## By kind

### Root-cause docs (16) — have a fix lane, paired with a fix-contract test

**Client-side (`runtime/host/src/coop_client.c`)**

- [Late-frame reconnect gap](COOP_CLIENT_LATE_FRAME_RECONNECT_2026-12-03.md) — the `transport_ok && !valid_snapshot` branch just `break`s instead of reconnecting.
- [Reconnect flag leak](COOP_CLIENT_RECONNECT_FLAG_LEAK_2026-12-03.md) — `g_reconnect_in_progress` stuck true after terminal worker failure wedges `bluewake_coop_client_exchange` into local-only mode.
- [Reconnect replay wedge](COOP_CLIENT_RECONNECT_REPLAY_WEDGE_2026-12-03.md) — tbox-overflow mid-reconnect leaves `g_socket` set and beedle queue half-primed; all future reconnects refused.
- [Input-events FULL silent drop](COOP_INPUT_EVENTS_FULL_SILENT_DROP_2026-12-03.md) — sole caller `(void)`-casts the sample result; press→release pairs collapse to zero edges on network stall.
- [Simulator stale actor leak](COOP_CLIENT_SIMULATOR_STALE_ACTOR_LEAK_2026-12-03.md) — zero-actor publish gate leaks prior frame's actors to the server for one worker cycle.

**Server-side (`windows/src/coop_server.c`)**

- [Carrier handoff atomicity](COOP_SERVER_CARRIER_HANDOFF_ATOMICITY_2026-12-03.md) — `reconcile_actor_carry_report` revision-tear on `UINT32_MAX`.
- [Pig-carry handoff atomicity](COOP_SERVER_PIG_CARRY_HANDOFF_ATOMICITY_2026-12-03.md) — sibling of the actor-carry finding at `reconcile_pig_carry_report`.
- [Scene-authority epoch wedge](COOP_SERVER_SCENE_AUTHORITY_EPOCH_WEDGE_2026-12-03.md) — `scene_actor_authority_locked` bails on saturation without clearing `valid`; `(stage, room)` wedged for server lifetime.
- [Runtime-birth grant leak](COOP_SERVER_RUNTIME_BIRTH_GRANT_LEAK_2026-12-03.md) — `clear_player_key_auth_locked` and `clear_runtime_birth_grants_locked` never paired; new player inherits prior player's pending grants.

**Protocol / session-store (`runtime/host/src/coop_protocol.c`, `coop_session_store.c`, `coop_protocol.h`)**

- [Frame decoder partial-write](COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md) — `bluewake_coop_decode_frame` writes `*frame_out` field-by-field with ~12 bail sites.
- [Input decoder partial-write](COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md) — sibling, eight out-parameters.
- [Session-store encoder partial-write](COOP_SESSION_STORE_ENCODE_PARTIAL_WRITE_2026-12-03.md) — write-side sibling; `put_bytes` streams before the end-of-function `w.ok` gate.
- [World-event result single-slot loss](COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md) — shared-frame carries ONE result slot per player; back-to-back durable receipts clobber each other. Fix lane is a wire-format widen.

**Actor lifecycle (`runtime/host/src/coop_actor_lifecycle.c`, `main.c`)**

- [Actor-lifecycle resurrection invariant](COOP_ACTOR_LIFECYCLE_RESURRECTION_INVARIANT_2026-12-03.md) — `guest_actor != entry->guest_actor` guard pinned; load-bearing against a silent allocator refactor.
- [Actor-revision tracker no scene reset](COOP_ACTOR_REVISION_TRACKER_NO_SCENE_RESET_2026-12-03.md) — tracker fills at 8192 entries over a long session and fails-closed.
- [Guest-call-stage leak on door](COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md) — `g_coop_guest_call_stage` not reset on scene change; remote visual refresh stuck WAIT.
- [Identity/parent scene-cache divergence](COOP_SCENE_CACHE_DIVERGENCE_2026-12-03.md) — identity and parent scene gates paired at only 1 of 9 callsites; collapse into a shared wrapper.
- [Runtime spawn-override scene leak](COOP_RUNTIME_SPAWN_OVERRIDE_SCENE_LEAK_2026-12-03.md) — `g_coop_runtime_spawn_fields_overridden` survives scene change; allocator reuse of the same guest address writes prior-scene state into an unrelated actor.
- [Beedle-points baseline premature advance](COOP_BEEDLE_POINTS_BASELINE_PREMATURE_ADVANCE_2026-12-03.md) — the wallet-watch emit advances `g_coop_beedle_points_previous = current` before `submit_beedle_award`; on queue-full the delta is silently dropped and never retried.

**Carry gameplay (RecompCore-side explorations)**

- [Carry camera jump](COOP_CARRY_CAMERA_JUMP_ROOT_CAUSE_2026-12-03.md) — architectural, not a publisher bug.
- [Carry invisible stone](COOP_CARRY_INVISIBLE_STONE_ROOT_CAUSE_2026-12-03.md) — `0x0310` save-event latch below guard chain; one-time write.

**Door / boat cosmetic**

- [Boat rider deformation](COOP_BOAT_RIDER_DEFORMATION_ROOT_CAUSE_2026-12-03.md) — peer-side driver absence; no protocol bump.

### Audit docs (2) — narrow the search, no fix yet

- [Door black-void audit](COOP_DOOR_BLACK_VOID_AUDIT_2026-12-03.md) — handshake gate exists and is correct; the "black void" symptom is not a missing gate.

### Positive-finding / cleared docs (9) — audited area is sound

- [Actor transform wire symmetry](COOP_ACTOR_TRANSFORM_WIRE_SYMMETRY_CLEARED_2026-12-03.md) — 43-byte write/read pair symmetric; `transform_valid` sufficient.
- [Client frame-apply ordering](COOP_CLIENT_FRAME_APPLY_ORDERING_CLEARED_2026-12-03.md) — publish-point and primary-consumer paths are lock-serialized; no torn snapshot reads on the game thread.
- [Outbox ledger integrity](COOP_OUTBOX_LEDGER_INTEGRITY_CLEARED_2026-12-03.md) — tbox + beedle CRC, dedup, append-safety, idempotency all sound.
- [Premature-advance sibling hunt](COOP_PREMATURE_ADVANCE_SIBLING_HUNT_CLEARED_2026-12-03.md) — no other emit site matches the beedle-points pattern; progress dirty-mask, door-retry, pickup finalization, and post-award receipts all differ structurally.
- [Server join-handshake](COOP_SERVER_JOIN_HANDSHAKE_CLEARED_2026-12-03.md) — `decode_hello` bounds-check, admission-lock discipline, DUPLICATE_SLOT guard, and failure-path restorations all sound.
- [Server publisher_mask](COOP_SERVER_PUBLISHER_MASK_CLEARED_2026-12-03.md) — set/clear sites lock-guarded; admit/disconnect/failure paths symmetric; no cross-session bit leak.
- [Server shared-frame publish](COOP_SERVER_SHARED_FRAME_PUBLISH_CLEARED_2026-12-03.md) — sequence bumps, write-groups, and snapshot copies share one lock; no cross-lock composition.
- [Server simulator path](COOP_SERVER_SIMULATOR_PATH_CLEARED_2026-12-03.md) — publish/poll admit/disconnect lock discipline sound.
- [Small-key authorization](COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md) — triple-serialized; disconnect/reconnect credit-rollback correct.

## By area — one-line "what's known"

| Area                     | State                                                                            |
|--------------------------|----------------------------------------------------------------------------------|
| Client reconnect         | 4 open findings (late-frame, flag leak, replay wedge, stale-actor leak)          |
| Client input queue       | 1 open finding (FULL silent drop)                                                |
| Server carry authority   | 2 open findings (actor-carry, pig-carry revision-tear)                           |
| Server authority rows    | 1 open finding (scene-authority epoch wedge)                                     |
| Server player lifecycle  | 1 open finding (runtime-birth grant leak)                                        |
| Server simulator subsys  | Cleared                                                                          |
| Server outbox            | Cleared                                                                          |
| Server small-key auth    | Cleared                                                                          |
| Protocol decoders        | 2 open findings (frame, input)                                                   |
| Protocol encoders        | Mostly clean; session-store encoder has sibling partial-write                    |
| Session-store versioning | Pinned by whitelist test                                                         |
| Actor lifecycle          | Resurrection pinned; revision tracker needs scene-reset                          |
| Scene transition cleanup | 1 open finding (identity/parent cache divergence); 1 open (guest-call stage leak) |
| Transform wire format    | Cleared                                                                          |
| Carry gameplay           | 2 open (camera jump architectural; invisible stone fix hoist)                    |
| Boat / door cosmetic     | 1 open (boat rider deformation); 1 audit narrowed (door black void)              |

## How the fix-contract tests are wired

Every open-finding doc in `docs/status/` has a companion test
in `tests/coop_*_test.py` with:

- **Active tests** that pin the current vulnerable shape at
  the location the doc cites. If the function moves or the
  surrounding code changes shape, these fail and prompt the
  doc to be updated.
- **Skipped tests** (`@unittest.skipUnless(_FIX_APPLIED, ...)`)
  that auto-activate when a fix PR lands the expected shape
  in source. These lock the fix against future regression
  without shipping the fix themselves.

Cleared docs have no companion test; they document that an
area was audited and the search does not need to be re-run.

The meta-test `coop_root_cause_contract_pairing_test.py` pins
that every open-finding doc has a matching test file.

## Suite state

`py -3 -m unittest discover -s tests -p "coop_*.py"` reports
`OK (skipped=45)` across **499 tests** on this tree as of the
last run before this index was written.

## Follow-ons on 2026-12-04

Docs landed after the 12-03 round and not covered by this
page's drift-pinner. Listed here so they stay discoverable.

- [Family runbook landed](COOP_FAMILY_RUNBOOK_LANDED_2026-12-04.md) — contributor-side reference at [docs/CONTRIBUTING_COOP_FAMILIES.md](../CONTRIBUTING_COOP_FAMILIES.md) names all three families, grep signatures, fix-shape templates (pig_feed_txn, runtime_birth_authority, beedle_outbox, tbox_outbox, staged-local), and "stop and look when" checklists. Drift-pinner test gates the runbook's presence and references.
- [Server ack-advance / result-write atomicity — cleared](COOP_SERVER_ACK_RESULT_ATOMICITY_CLEARED_2026-12-04.md) — the mirror of the queue-FULL conflation ("ack-advance with no result") does not exist today. All 8 ack-advance sites in `coop_server.c` pair with a `world_event_result[slot]` write within the same critical section; the generic site gates both on `!durable_commit_failure` as a paired skip. Drift-pinner enforces the pairing on any future handler.
- [Cross-subsystem family-tree drift pinner](COOP_FAMILY_TREE_DRIFT_PINNER_2026-12-04.md) — one summary doc + one test gates all three 2026-12-04 bug families at once (6-site conflation, 14-site silent-drop, 3-site partial-write). Site-count asserts force a review when any family grows.
- [Main fire-and-forget emit family extension](COOP_MAIN_FIRE_AND_FORGET_EMIT_FAMILY_EXTENSION_2026-12-04.md) — 10 wrapper discard sites (pickup reservation x4, pickup claim x4, bomb finish x1, transient switch x1) extend the original 4-site silent-drop family; same caller-side fix lane.

- [`read_pose` partial-write on NaN/Inf bail](COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md)
  — inner sibling of the frame / input decoder partial-write
  findings. `pose->joint_count = count;` and per-word matrix
  writes land before the NaN/Inf check can bail at
  `coop_protocol.c:3023`. Fix lane stages into a local then
  publishes.
- [Session-store decode path — cleared](COOP_SESSION_STORE_DECODE_CLEARED_2026-12-04.md)
  — CRC gate ordering sound, bounds and truncation clean,
  version whitelist intentional. A mid-body partial-write
  shape exists but has no in-tree caller that reads out-params
  on false, so no game-visible effect today.
- [Actor-lifecycle non-identity helpers — cleared](COOP_ACTOR_LIFECYCLE_NON_IDENTITY_HELPERS_CLEARED_2026-12-04.md)
  — per-retrace idempotency on state machines, scene-prune
  handoff vs. despawn tombstone distinction honored, orphan
  reapers balanced, `actor_tombstone_was_sent` bounded at its
  single callsite. One sub-observation: `actor_leave_stage`
  null-checks five output pointers but writes only one.
- [Carry-unwind three-tuple scene leak](COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md)
  — `g_coop_carry_unwind_{link,actor,process}` at
  `main.c:1357-1359` cleared only on hook-12 return paths;
  no scene-reset / disconnect clear. Door-exit mid-grab
  persists previous-scene Link pointer; direct sibling of
  the spawn-override and guest-call-stage scene leaks, and
  co-located fix lane with them.
- [Shared scene-reset fix lane — diagnostic](COOP_SCENE_RESET_SHARED_FIX_LANE_2026-12-04.md)
  — names `host_coop_runtime_identity_update_scene` at
  `main.c:16619` as the shared cleanup block the three
  scene-leak findings should all land in. Pins the
  invariant: all three findings' globals cleared together,
  or none.
- [Chest-reward submit silent-drop](COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md)
  — `host_coop_authorize_shared_tbox_reward` at
  `main.c:25936` discards `submit_world_event`'s return
  and then blocks 1500ms on the server echo. On submit
  FULL the wait times out; the chest animates but no item
  is awarded. Sibling of the input-events-FULL silent-drop
  on the same `(void)`-cast shape.
- [World-event submit silent-drop family](COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md)
  — three more `(void)`-cast discards of
  `submit_world_event` in main.c at lines 25363
  (MOVEBOX_PATH_NODE), 25517 (SWHEAVY_TOGGLE), and 30918
  (PIG_HIT_RESULT). Fire-and-forget emits: silent desync
  on queue FULL rather than a visible missing reward.
  Test pins the family count so drift upward requires a
  doc update.
- [Server pig-hit queue-FULL conflated with invalid](COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md)
  — `coop_server.c:11907-11948` collapses lookup-failure
  and authority-queue-FULL into a single terminal
  REJECTED. Transient resource exhaustion retires a
  legitimate pig hit from the client FIFO; server-side
  counterpart of the `main.c:30918` fire-and-forget emit.
  Fix needs a RETRY_LATER variant that doesn't advance
  `world_event_acknowledged`.
- [Server bomb/beedle txn-ledger FULL conflated with invalid](COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md)
  — same conflation shape, two more sites:
  `bomb_transaction_apply_locked` ledger-FULL at
  `coop_server.c:6814` + handler at `:11850`, and
  `beedle_transaction_apply_locked` + handler at `:11867`.
  Transient ledger-FULL on the durable RESERVE/FINISH
  path terminal-rejects legitimate transactions. Shared
  RETRY_LATER fix lane with the pig-hit case.
- [Server ack-advance surface map — diagnostic](COOP_SERVER_ACK_ADVANCE_SURFACE_MAP_2026-12-04.md)
  — maps all 8 `world_event_acknowledged[slot]` write
  sites in `coop_server.c`: 3 banked open findings + 5
  verified correct. Drift-pinner catches a 9th site so
  a new conflation sibling can't sneak in undocumented.
- [Server runtime-identity tracker edges — cleared](COOP_SERVER_RUNTIME_IDENTITY_EDGES_CLEARED_2026-12-04.md)
  — admit/disconnect reset discipline sound, deliberate
  identity retention for same-identity reconnect
  authorization, generational guard against stale pointers.
  One sub-observation: admit zeros the world-event trio,
  disconnect zeros the input-event trio; symmetric today
  but a crash-safe-resume refactor would want a defensive
  admit-side redundant reset.
- [Actor-birth tickets — cleared](COOP_ACTOR_BIRTH_TICKETS_CLEARED_2026-12-04.md)
  — 128-entry linear table; record/peek/consume/expire/clear
  discipline sound, double capacity bound, append-only
  with memmove-compact on consume, full memset on clear.
  Two minor sub-observations: `resolve_parent` writes
  out-param before NULL check (unreachable today);
  header/impl disagree on root-parent sentinel convention
  (both work because `matches` is value-equal).
- [Enemy-death predicates — cleared](COOP_ENEMY_DEATH_PREDICATES_CLEARED_2026-12-04.md)
  — stateless classification surface in `coop_enemy_death.c`.
  Read-only predicates + one mutator that honors partial-
  write-on-error, plus one deliberate false-with-overwrite
  contract (documented in-file). No table, no scene-reset
  state. Tombstone STATE lives in two already-cleared files.
- [Actor-index lookup — cleared](COOP_ACTOR_INDEX_CLEARED_2026-12-04.md)
  — 2048-entry linear-probe hashtable, built once per
  frame. Deliberate `false ⇒ zeroed` contract on build
  failure (documented in-source), power-of-two mask,
  ambiguous-entry contract on collisions, lookup re-
  verifies against live snapshot. Build-on-every-frame
  sidesteps incremental-update races.
- [Actor-parent map — cleared](COOP_ACTOR_PARENT_MAP_CLEARED_2026-12-04.md)
  — 512-entry binding map + 1024-bucket indexes +
  512-entry rejection cache + 255-entry pending list.
  Dual-path bind (constant-time + linear fallback)
  maintains identical invariants; forget does
  swap-with-last + rejection reset + index rebuild;
  rejection cache has overflow guards and FIFO
  eviction. Three minor sub-observations (none
  reachable).
- [Pig-feed transaction ledger — cleared](COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md)
  — tri-state enum API with explicit `CAPACITY` return
  value structurally forecloses the bomb/beedle
  conflation pattern. Partial-write-on-error clean, 1024
  capacity for records + combat receipts, strict ID
  collision and ordering, authorization cross-verified
  against server-owned context not packet data.
- [Actor-transform helpers partial-write-on-error](COOP_ACTOR_TRANSFORM_PARTIAL_WRITE_ON_ERROR_2026-12-04.md)
  — `bluewake_coop_pose_spawn_offset` at
  `coop_actor_transform.c:297-327` and
  `bluewake_coop_actor_attachment_compose` at
  `:420-425` write output before the finite-value check,
  returning `false` with a mixed-coordinate skeleton /
  partial world position. Same shape as the banked
  `read_pose` finding; fix lane stages into a local.
- [Runtime/host partial-write family — remaining audit cleared](COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md)
  — tree-wide sweep of `runtime/host/src/coop_*.c` for the
  write-then-validate shape turns up no further in-scope
  siblings beyond `read_pose`, `decode_frame`,
  `decode_input`, and the two actor-transform helpers.
  Documents the three safe disciplines in use (pre-init
  sentinel, tail-write, staged tmp) and drift-pins
  the fix-contract tests of all five banked sites.
- [Actor-cache index — cleared](COOP_ACTOR_CACHE_INDEX_CLEARED_2026-12-04.md)
  — 8192-bucket open-addressed hashtable mapping
  `actor_id -> actor_index`, max 4096 entries (50% load
  ceiling). `encoded = index + 1u` discipline, no
  tombstones (rebuild-only), idempotent insert, defensive
  slot-vs-count validation on find and insert, zero-first
  build. Drift-pinner enforces capacities, encoding and
  memset-first discipline.
- [Placed-replica dual index — cleared](COOP_PLACED_REPLICA_INDEX_CLEARED_2026-12-04.md)
  — 2048-bucket dual table (`guest_actor` + `actor_id`)
  over 1023-capacity identities. Atomic rollback: any
  insert failure hits a shared `invalid:` label that
  memsets the whole index; `valid = true` is the final
  write on success. Duplicates are hard-fail, not
  first-wins. Both lookups re-verify `identity->valid`.
  One sub-observation: pointer-snapshot discipline for
  `index->identities` is undocumented in the header.
- [Beedle outbox — cleared](COOP_BEEDLE_OUTBOX_CLEARED_2026-12-04.md)
  — persistence outbox with validate-on-entry on every
  mutator, staged-copy appends (`next = *outbox` then
  publish), monotonic head-based acknowledge, explicit
  phase-FSM whitelist (RESERVE_PENDING / RESERVED /
  COMMIT_REQUESTED / CANCEL_REQUESTED), CRC-32 with the
  CRC slot zeroed during compute, and atomic
  temp+fsync+rename persistence. Load gate re-runs full
  validate before publishing to the caller. One sub-
  observation: `_acknowledge_trade` returns true on a
  not-found operation_id (idempotent-safe but hides a
  caller bug).
- [Tbox outbox — cleared](COOP_TBOX_OUTBOX_CLEARED_2026-12-04.md)
  — canonical-record dedup (strips per-emit event_id /
  origin_slot before comparison), stale-safe
  acknowledge (returns true on miss), dedup runs before
  capacity rejection so repeat emits stay idempotent
  even at full, strict receipt-kind whitelist, CRC
  with its slot zeroed during compute, and atomic
  persistence. Load re-decodes every record through
  the canonical world-event decoder and re-validates.
- [Pending-key-receipts queue-FULL conflated](COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04.md)
  — `bluewake_coop_pending_key_receipts_push` collapses
  invalid-receipt and 8-entry-queue-FULL into one `false`
  return. The caller at `main.c:26389` even logs
  "queue full or invalid"; no retry path exists, so a
  bursty chest sequence silently discards small-key
  receipts. Client-side sibling of the two server-side
  conflation findings; same tri-state fix lane with
  `coop_pig_feed_txn.c` as the in-tree template.
- [Save-progress apply-gates — cleared (scoped)](COOP_SAVE_PROGRESS_APPLY_GATES_CLEARED_2026-12-04.md)
  — scoped audit of the apply-side gates in
  `coop_save_progress.c`: letter-register two-bit mask,
  shared event-register policy table, event-flag Story
  preconditions (Met-Korl, Master-Sword-equipped,
  Zelda-awakened), SWHEAVY toggle gating, zone-slot "do
  not evict" bail, Movebox pair atomicity, source-epoch
  saturation. The file's deeper collect/apply halves
  below line 1064 are not covered by this doc; the
  C-level `tests/coop_save_progress_*_test.c` suite
  retains that responsibility.
- [Runtime birth-authority — cleared](COOP_RUNTIME_BIRTH_AUTHORITY_CLEARED_2026-12-04.md)
  — the primitive already sits on the tri-state-enum
  template that the pig-feed-txn doc holds up as the fix
  lane for the bomb/beedle conflations. Seven distinct
  result variants (GRANTED/REPLAYED/INVALID/
  TOKEN_CONFLICT/ORDINAL_EXHAUSTED/CAPACITY_EXHAUSTED/
  ID_COLLISION), `ledger_is_valid` guards init + every
  grant + export, `uint32_t next_ordinal` + `>
  UINT16_MAX` guards ordinal saturation, out-params
  zeroed at entry so a failure return never leaks state.
  Token capacity co-bounded with identity capacity so
  both saturate together.
- [Carry-binding predicates — cleared](COOP_CARRY_BINDING_PREDICATES_CLEARED_2026-12-04.md)
  — 77 lines of pure stateless predicate helpers. Both
  `0u` and `UINT32_MAX` are rejected as actor/process
  sentinels across all six predicates; `actor !=
  local_link` holds the "Link is not his own prop"
  invariant; `has_partial_match` is pointer-only AND
  excludes the full-match overlap; `is_candidate`
  explicitly `(void)`-casts its process-ID arguments
  so a future refactor cannot silently re-introduce the
  process-ID-as-identity failure mode.
- [Door-spends queue-FULL conflated with invalid](COOP_DOOR_SPENDS_QUEUE_FULL_CONFLATED_2026-12-04.md)
  — 5th member of the queue-FULL / invalid conflation
  family. `bluewake_coop_door_spends_note_with_switch`
  returns a single `bool` for three outcomes (invalid,
  room/key-conflict reject, 16-candidate queue FULL);
  the single caller at `main.c:9983-9989` logs "queue
  full or invalid" and early-returns, so a transient
  fill permanently loses door-spend attribution for
  that interaction. Fix lane: tri-state return
  mirroring `coop_pig_feed_txn.c`.
- [Actor-animation snapshot helpers — cleared](COOP_ACTOR_ANIMATION_CLEARED_2026-12-04.md)
  — 718 lines of `*_snapshot_apply` / `*_frame_read` /
  `*_frame_write` helpers. Uniform validate-first
  discipline (`pig_behavior_snapshot_apply` makes the
  rule explicit at line 301); `resolve_frame_address`
  writes `*out` only on the success path; every
  `*_frame_write` NaN/Inf-gates before writing; stalfos
  MORF component is already tri-state. Drift-pinned
  with five properties.
- [Ship-binding scope-stack — cleared](COOP_SHIP_BINDING_CLEARED_2026-12-04.md)
  — 16-entry LIFO of Link execution frames plus six pure
  owner/claim predicates. Validate-first on every mutator;
  zero-before-shrink on every pop/unwind/promote;
  `begin` enforces a two-axis collision check (ship-with-
  different-owner, same-actor-same-frame);
  `driver_slot` fails closed when two players claim the
  same boat; `control_slot` requires three conditions to
  grant provisional owner input. Cousin of
  `coop_carry_binding`; drift-pinned with seven properties.
- [Actor-input helpers — cleared](COOP_ACTOR_INPUT_CLEARED_2026-12-04.md)
  — three concerns in one file: scope stack keyed on the
  PPC stack pointer (not `actor` — comment at
  `scope_pop` is load-bearing); `consume_input_event`
  strict +1 monotonic with `UINT64_MAX` terminal sentinel
  (no silent gap skip); `simulator_actor_input` restricts
  the channel fallback to the explicit `SIMULATOR_SLOT`
  sentinel; scene-match rejects the zeroed-vs-zeroed
  cross-match; R-trigger-lock fires only on the rising
  edge. Drift-pinned with eight properties.
- [Crab visual-event queue — cleared](COOP_CRAB_EFFECT_CLEARED_2026-12-04.md)
  — 64-entry one-shot visual queue with idempotent
  (actor, kind) push, evict-oldest-not-in-flight on
  capacity (never evicts a live emit), 3-attempt budget
  per entry with retry support, inline expiry sweep
  during peek, and a pure retail-mode-transition
  classifier. The single `bool` return is NOT a
  conflation sibling because full-of-in-flight is a
  live-work wait-state, not transient resource
  exhaustion — contrast with the pending-key-receipts
  and door-spends findings. Drift-pinned with nine
  properties.
- [Tick-perf instrumentation — cleared](COOP_TICK_PERF_CLEARED_2026-12-04.md)
  — opt-in static-inline profiler (`BLUEWAKE_COOP_PROFILE_TICK=1`).
  Zero fast-path cost when disabled (3-state env cache),
  overflow-safe Windows QPC divmod, reversed-clock
  elapsed saturates at 0, 1-second window boundary with
  memset+reseed reset, divide-by-zero guard on empty-
  window summary, per-TU `static` window state (not
  cross-TU shared). Drift-pinned with ten properties.
- [Render-clone predicates — cleared](COOP_RENDER_CLONE_CLEARED_2026-12-04.md)
  — two pure predicates used by the remote-clone draw
  path. `can_replace_native_draw` is a three-way AND.
  `is_well_behind_camera` has per-axis and post-arithmetic
  `isfinite` gates, fails open on NULL / degenerate /
  near-camera, and uses the squared-cosine form with the
  explicit side-plane short-circuit `dot >= 0.0f`. No
  state, no `*_out` writes — not a conflation or
  partial-write candidate. Drift-pinned with seven
  properties.
- [Visual-refresh cache — cleared](COOP_VISUAL_REFRESH_CACHE_CLEARED_2026-12-04.md)
  — 1024-slot direct-mapped cache; `contains` verifies the
  full seven-field pose, so hash collisions cause
  unnecessary refreshes but never incorrect skips.
  Zero-key rejection on all three entry points.
  `forget_actor` actor-scoped (`entry->pose.actor ==
  actor`) so one actor's forget never evicts a colliding
  entry for another actor. Insert never fails — not a
  queue-FULL conflation candidate. Drift-pinned with seven
  properties.
- [Ship-visual helper — cleared](COOP_SHIP_VISUAL_HELPER_CLEARED_2026-12-04.md)
  — 57-line stateless file; three pure safety predicates
  (`models_are_isolated`, `ranges_are_isolated`,
  `range_contains_joint`) for the remote Red Lions visual
  recalc. Fail-closed on zero/identity/NULL;
  `ranges_overlap` fails SAFE (returns true) on degenerate
  or address+size overflow ranges; joint-index multiply by
  `0x30u` is overflow-guarded. No state, no out-param
  writes — not a conflation or partial-write candidate.
  Drift-pinned with six properties.
- [Client submit primitives — cleared (scoped)](COOP_CLIENT_SUBMIT_PRIMITIVES_CLEARED_2026-12-04.md)
  — scoped audit of the `bluewake_coop_client_submit_*`
  family in `coop_client.c` (lines 2690-2949+). Validate-
  then-publish ordering across all receipt primitives
  (stage candidate → encode-validate → persist to disk →
  publish to memory & mailbox); dedup-scan precedes
  capacity for tbox_reward and pickup_award; monotonic
  head-advance with explicit UINT64_MAX saturation gate;
  beedle-trade adds unresolved-transaction and 5000-rupee
  wallet-bounds guards. Primitives return `bool` honestly —
  the silent-drop problem documented in
  `COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`
  is caller-side `(void)`-cast discipline, not a primitive
  bug. One sub-observation (not a finding): tri-state
  upgrade would help retry-loop callers.

**`runtime/host/src/` helper sweep complete for 2026-12-04**:
all 32 `coop_*.c` files in that directory have a 2026-12-04
audit doc (finding or cleared).

- [Server generic world-reducer FULL conflated with invalid](COOP_SERVER_GENERIC_WORLD_REDUCER_FULL_CONFLATED_2026-12-04.md)
  — 6th member of the queue/ledger-FULL conflation family. The
  generic world-event dispatcher at `coop_server.c:11980-12511`
  collapses the tri-state `BlueWakeCoopWorldApplyResult` back
  to a two-state wire result, mapping `WORLD_FULL` (transient
  object-store saturation) to REJECTED and ack-advancing the
  event — so once the store saturates, every new-object world
  event (TBOX_OPEN, PICKUP_RESERVED, DOOR_UNLOCKED,
  SWHEAVY_TOGGLE, …) is permanently lost. Shared RETRY_LATER
  fix lane with the pig-hit / bomb / beedle siblings.

- [Server WORLD_FULL has no recovery path](COOP_SERVER_WORLD_FULL_NO_RECOVERY_PATH_2026-12-04.md)
  — follow-on to the generic-reducer conflation doc. Caller-chain
  audit: all three `WORLD_FULL` return sites flow into the generic
  dispatcher which ack-advances; the server has no rebroadcast,
  resync, or republish identifier anywhere in `coop_server.c`.
  Drift-pinner on the three return sites, the ack-advance gate,
  the REJECTED collapse, and the absence of a recovery-lane
  identifier.

## Status

This index is a roll-up. It is NOT authoritative over the
individual docs — each doc has the full mechanism, soft-edge
analysis, and fix lane. If this index and a doc disagree,
trust the doc.
