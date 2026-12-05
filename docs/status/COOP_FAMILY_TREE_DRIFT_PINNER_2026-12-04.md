# Cross-subsystem family-tree drift pinner — 2026-12-04

Three recurring correctness-bug patterns were mapped across the
2026-12-04 audit sweep. Each has its own per-site doc and
per-site fix-contract test, but the sites themselves are scattered
across `windows/src/`, `runtime/host/src/`, and the server. A
future regression — a seventh conflation handler, a fifteenth
fire-and-forget emit site, a fourth partial-write helper — could
easily slip in without re-reading every doc.

`tests/coop_family_tree_drift_pinner_test.py` is the one place
that gates all three families at once: a change that reintroduces
any family shape must either update this test or stage a real fix
that the test's `_FIX_APPLIED` recognizes.

## Family 1 — Queue-FULL / invalid conflation (6 sites)

A single-bool return (or a tri-state collapsed in the caller)
maps transient resource exhaustion (queue / ledger full) and
permanent rejection (invalid proposal) to the same terminal
outcome, usually while advancing an ack so the client retires
the event from its retained FIFO.

Sites:

| Scope  | File                                                              | Function / anchor                                  |
|--------|-------------------------------------------------------------------|----------------------------------------------------|
| server | `windows/src/coop_server.c:11907-11948`                           | PIG_HIT_RESULT handler                             |
| server | `windows/src/coop_server.c:11850-11866`                           | bomb_transaction_apply_locked handler              |
| server | `windows/src/coop_server.c:11867-11885`                           | beedle_transaction_apply_locked handler            |
| server | `windows/src/coop_server.c:11980-12511`                           | generic world-event dispatcher (WORLD_FULL)        |
| client | `runtime/host/src/coop_pending_key_receipts.c`                    | `_push` (8-entry queue; caller `main.c:26389`)     |
| client | `runtime/host/src/coop_door_spends.c`                             | `note_with_switch` (16-slot FULL; caller 9983)     |

Fix-shape template: `runtime/host/src/coop_pig_feed_txn.c` —
tri-state `BlueWakeCoopPigFeedResult` with `CAPACITY` as its own
return value, routed separately from invalid. See
`docs/status/COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md`.

Per-family fix recognition: a `RETRY_LATER` world-event result
variant, OR every site adopts a tri-state primitive, OR a
server-side rebroadcast lane.

## Family 2 — Fire-and-forget emit silent-drop in main.c (14 sites)

A `(void)` discard — or a bare-statement discard — of a submit
return value in `windows/src/main.c`. The submit primitive honestly
returns `false` on outbox-FULL; the caller never sees it, so the
emit is lost until the next full-state reconcile papers over it.

Direct sites (`(void)bluewake_coop_client_submit_world_event(&…)`):

| Line  | Event kind       |
|-------|------------------|
| 25363 | MOVEBOX          |
| 25517 | SWHEAVY_TOGGLE   |
| 25975 | TBOX             |
| 30918 | PIG_HIT_RESULT   |

Wrapper-discard sites (wrappers return `bool` honestly; callers
`(void)` them):

| Line  | Wrapper                                     | Event kind        |
|-------|---------------------------------------------|-------------------|
| 24650 | `host_coop_pickup_submit_reservation`       | PICKUP_RESERVED   |
| 24765 | `host_coop_pickup_submit_reservation`       | PICKUP_RESERVED   |
| 24945 | `host_coop_pickup_submit_reservation`       | PICKUP_RESERVED   |
| 25037 | `host_coop_pickup_submit_reservation`       | PICKUP_RESERVED   |
| 24652 | `host_coop_pickup_submit_final_claim`       | PICKUP_CLAIM      |
| 24809 | `host_coop_pickup_submit_final_claim`       | PICKUP_CLAIM      |
| 25039 | `host_coop_pickup_submit_final_claim`       | PICKUP_CLAIM      |
| 26183 | `host_coop_pickup_submit_final_claim`       | PICKUP_CLAIM      |
| 27043 | `bluewake_coop_client_finish_bomb`          | BOMB_FINISH       |
| 28855 | `host_coop_submit_transient_switch`         | TRANSIENT_SWITCH  |

Fix-shape template: capture the submit return and route a
`false` through a retry-queue helper, or expose a `RETRY_LATER`
state the caller can observe.

Per-family fix recognition: the appearance of
`host_coop_retry_submit_*` or `bluewake_coop_retry_queue_push`
identifiers, or a `RETRY_LATER` variant surfaced to `main.c`.

## Family 3 — Partial-write-on-error (3 sites)

A helper takes an output pointer, writes into `*out` (or
`out->field`), then returns `false` on a later validation error
with the output partially populated. Callers that read `*out`
on a `false` return see inconsistent / mixed state.

Sites:

| File                                           | Function                                      |
|------------------------------------------------|-----------------------------------------------|
| `runtime/host/src/coop_protocol.c` ≈ L3023     | inner `read_pose`                             |
| `runtime/host/src/coop_actor_transform.c`      | `bluewake_coop_pose_spawn_offset`             |
| `runtime/host/src/coop_actor_transform.c`      | `bluewake_coop_actor_attachment_compose`      |

Family is cleared tree-wide for `runtime/host/src/` by
`COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`,
which also pins the three sites. This cross-family test
re-pins the count so a fourth in-tree sibling can't land
silently.

Fix-shape template: stage into a local (or do a finite-check
pre-pass) and only commit on success. See the sibling doc.

Per-family fix recognition: either `_FIX_APPLIED` sibling in
per-site tests, or a count change via explicit test-file update.

## Related

- Per-family per-site tests remain the primary gate. This test
  is a sentinel counter: it fails when a count changes without
  an update here.
- `COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md` — tri-state template
  referenced by Family 1 fix lane.
- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — tree-wide clear + per-site pin for Family 3.
- `COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md` and
  `COOP_MAIN_FIRE_AND_FORGET_EMIT_FAMILY_EXTENSION_2026-12-04.md`
  — per-site walks for Family 2.

## Status

In place 2026-12-04. The test fails loudly on count drift; each
family's `_FIX_APPLIED` retires its class automatically once the
corresponding fix shape lands.
