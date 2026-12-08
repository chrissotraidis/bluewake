# Co-op runtime/host partial-write family — remaining audit cleared 2026-12-04

## Positive finding

A tree-wide sweep of `runtime/host/src/coop_*.c` for the
write-then-validate partial-write-on-error pattern — the
shape banked so far as `read_pose`, the two
`coop_actor_transform.c` helpers, `bluewake_coop_decode_frame`,
and `bluewake_coop_decode_input` — turns up no further
in-scope siblings outside those known sites. Most helpers
in the runtime/host tree that take output pointers follow
one of three safe disciplines; this doc names them so a
future audit does not re-hunt the same ground.

## Scope

`runtime/host/src/coop_*.c`, looking for any function that
takes a `*_out` / `*_bits_out` / struct-field-pointer
argument, writes into it, and then returns `false` on a
later validation step with the output partially populated.
Already covered by prior docs and therefore not re-triaged
here: `coop_protocol.c` (`read_pose`,
`bluewake_coop_decode_frame`, `bluewake_coop_decode_input`,
and the inner `read_transform` / `read_input_events` /
`read_player_input` helpers folded into `decode_frame`'s
finding) and `coop_actor_transform.c` (the pose-offset
and attachment-compose pair).

## Patterns observed (safe)

### 1. Pre-init to safe sentinel at entry

The helper writes a neutral default (`0u`, `UINT16_MAX`,
`BW_INVALID_SOCKET`, `false`, or `memset(out, 0, ...)`)
at function entry *before* any validation or scan, then
overwrites the slot only on success. Callers that read
the output on a `false` return see a well-defined
"no match / no value" state, not partial state.

Examples:
- `coop_actor_lifecycle.c` — `*actor_id_out = 0u;`
  (lines 582, 620, 628, 639, 771, 810, 823-827, 865-869,
  940-944, 959-961, 1105-1107, 1119-1121, 1199-1201,
  1235-1237, 1251-1253, 1265-1273, 1302-1304),
  `*empty_bucket_out = UINT16_MAX;` (line 1365).
- `coop_actor_parent.c` — `*bucket_out = UINT16_MAX;`
  (line 40), `*actor_id_out = 0u;` (lines 386, 412-414),
  `*process_id_out = 0u;` (line 453), `*guest_actor_out
  = 0u;` (line 541).
- `coop_client.c` — `*socket_out = BW_INVALID_SOCKET;`
  (line 1381, 1469).
- `coop_tbox_reward.c` — `memset(receipt_out, 0,
  sizeof(*receipt_out));` at entry of
  `bluewake_coop_tbox_reward_complete` (line 224).
- `coop_world_state.c` — `*refund_out = false;` at
  entry of `bluewake_coop_world_state_note_door_spend`
  (line 1478).

### 2. Write only at the tail, after all checks

The helper computes into locals or performs all
validation up-front, then writes the output pointer at
the very end of the success path. A failure before the
tail leaves the caller's buffer untouched.

Examples:
- `coop_actor_animation.c` — every `resolve_*_frame_address`
  helper (lines 543, 591, 639, 686, …) and every
  `*_frame_read` helper writes `*frame_address_out` /
  `*frame_bits_out` only after range/finite checks pass.
- `coop_protocol.c` `bluewake_coop_decode_ready` (lines
  3248-3265) performs the entire header + field
  validation before its first `ready_out->*` write.
- `coop_world_state.c` `bluewake_coop_world_rupee_pickup_amount`
  (lines 572-597), `bluewake_coop_world_resource_pickup_amount`
  (lines 621-642), and the apply/commit helpers that
  write `*authoritative_event_out` only on the
  `BLUEWAKE_COOP_WORLD_APPLIED` success leg (lines 1071,
  1102, 1137, 1174, 1216, 1249, 1299, 1413, 1461).

### 3. Staged outer wrapper + inner writes to tmp

The entry-point API allocates temporaries, calls the
real worker into them, and copies into the caller's
buffers only on success. Any partial write by the worker
stays contained in the throwaway tmp.

Examples:
- `coop_session_store.c` — the four entry-point
  variants (`bluewake_coop_session_store_decode`,
  `_with_runtime_identities`, `_with_enemy_tombstones`,
  `_with_runtime_rewards`) at lines 1322-1819 all
  funnel through `decode_session_store_into` which
  writes into `*_tmp` structs; outer copies to
  `*_out = *_tmp` only on `decoded` success
  (line 1805-1811).

## Files swept, no finding

- coop_actor_animation.c — pattern 2
- coop_actor_birth.c — pattern 1
- coop_actor_input.c — few output pointers, tail-write
- coop_actor_lifecycle.c — pattern 1 throughout
- coop_actor_parent.c — pattern 1 throughout
- coop_beedle_outbox.c — few output pointers, tail-write
- coop_client.c — pattern 1 or pattern 2 at each helper
- coop_crab_effect.c — value returns, no `*_out`
- coop_enemy_death.c — pattern 1
- coop_pickup_state.c — value returns, no `*_out`
- coop_pig_feed_txn.c — tri-state enum, no partial writes
- coop_runtime_birth_authority.c — pattern 1
- coop_runtime_identity_index.c — value returns
- coop_save_progress.c — pattern 2
- coop_session_store.c — pattern 3
- coop_ship_binding.c — value returns, no `*_out`
- coop_tbox_reward.c — pattern 1
- coop_world_state.c — pattern 1 + pattern 2; tri-state
  returns on apply/commit

## Related

- `COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md`
  — `read_pose` partial-write on NaN/Inf bail.
- `COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md`
  — the outer `bluewake_coop_decode_frame` that
  calls `read_pose` / `read_transform` as it walks
  the packet.
- `COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md`
  — sibling in `bluewake_coop_decode_input`.
- `COOP_ACTOR_TRANSFORM_PARTIAL_WRITE_ON_ERROR_2026-12-04.md`
  — the pair banked in `coop_actor_transform.c`.
- `COOP_SESSION_STORE_ENCODE_PARTIAL_WRITE_*.md` and
  `COOP_SESSION_STORE_DECODE_CLEARED_2026-12-04.md`
  — adjacent session-store findings.

## Fix-contract test

`tests/coop_runtime_host_partial_write_family_test.py`
drift-pins the known-site signatures (the three banked
on 2026-12-04 plus the two banked on 2026-12-03) so a
future rename or refactor cannot silently lose a
fix-contract test, and asserts that each of the three
safe discipline patterns above still appears somewhere
in the audited files (so a future regression that
swaps a helper to the vulnerable shape without
updating the family inventory is caught).

## Status

Clear of further in-scope siblings. Captured from a
sweep on 2026-12-04.

### Update 2026-12-05 — safe-pattern drift pins

`tests/coop_runtime_host_partial_write_entry_sentinels_test.py`
pins the entry-sentinel anchors this doc leans on (so a
refactor that strips them trips the suite instead of
drifting the doc). Current anchors:

- `coop_tbox_reward.c` `bluewake_coop_tbox_reward_complete`
  — entry `memset(receipt_out, 0, sizeof(*receipt_out));`.
- `coop_world_state.c` `bluewake_coop_world_state_note_door_spend`
  — `*refund_out = false;`.
- `coop_actor_parent.c` revision-bucket helper
  — `*bucket_out = UINT16_MAX;` precedes the UINT16_MAX bail.
- `coop_actor_lifecycle.c` — `*actor_id_out = 0u;` presence
  (count pin, ≥ 6 sites) and revision-bucket helper's
  `*empty_bucket_out = UINT16_MAX;`.
- `coop_client.c` join-helper
  — `*socket_out = BW_INVALID_SOCKET;`.

A new family-index test
(`tests/coop_partial_write_family_index_test.py`) also
pairs every `docs/status/*PARTIAL_WRITE*.md` with its
drift-pin test so a future bank without a pin (or a pin
without a doc) fails loudly at CI time.
