# Co-op client submit primitives — cleared 2026-12-04

## Scope

`runtime/host/src/coop_client.c` is 3,197 lines; this audit
covers one slice: the `bluewake_coop_client_submit_*` family
of exported functions (lines 2690-2949 and below), where
the caller side is already banked as
`COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`.
The primitives themselves are the signal-emitting side of
that doc.

## Primitive inventory

Five exported submit entry points plus the `_with_id` /
`_with_unit_price` variants:

| Entry point                                          | Return | FULL / wrap gate                          | Outbox staging |
|------------------------------------------------------|--------|-------------------------------------------|----------------|
| `submit_world_event` / `_with_id`                    | `bool` | `g_pending_world_event_count >=` mailbox cap | none |
| `submit_tbox_reward_receipt`                         | `bool` | same + `g_next_world_event_id == 0 \|\| UINT64_MAX` | staged tbox-outbox candidate |
| `submit_pickup_award_receipt`                        | `bool` | same                                      | staged tbox-outbox candidate |
| `submit_beedle_award`                                | `bool` | same                                      | staged beedle-outbox candidate |
| `submit_beedle_trade` / `_with_unit_price`           | `bool` | same + unresolved-txn guard + wallet bounds | staged beedle-outbox candidate |

## Why these are clean

### 1. Validate-then-publish ordering

The receipt primitives (tbox, pickup, beedle-award) all
stage an outbox candidate, encode-validate the pending
event, persist to disk, and only then publish to memory
and append to the in-RAM mailbox. The explicit comment at
line 2852 states the invariant:

> Publish to memory only after the operation ID and delta
> reached disk.

Any failure on the critical path returns `false` under the
lock with none of `g_tbox_outbox` / `g_beedle_outbox` /
`g_pending_world_events` mutated. This is the exact
staged-copy-then-commit shape the partial-write family doc
blessed.

### 2. Dedup before capacity

`submit_tbox_reward_receipt` (lines 2736-2747) and
`submit_pickup_award_receipt` (lines 2782-2793) scan the
pending-events array for an exact-match duplicate before
touching the capacity gate. A re-submit of an already-
pending event returns `true` without appending — idempotent
in the face of client-side retry loops.

### 3. Monotonic head-advance

`g_next_world_event_id++` is only reached after the
encode-validate and (where applicable) outbox persist both
succeed. `g_next_world_event_id == 0u || g_next_world_event_id
== UINT64_MAX` is an explicit saturation gate before every
assignment. The id space cannot regress or wrap.

### 4. Beedle-trade extra invariants

The trade primitive layers four more guards on top:

- Operation-kind whitelist (`BUY` or `SELL` only).
- Sale requires `unit_price != 0u`.
- Unresolved-transaction guard (lines 2896-2905): refuses
  a new BUY/SELL while another is still unresolved. This
  foresees the server-side ledger-FULL conflation the
  `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`
  doc flags, by ensuring the client never submits two
  concurrent trades.
- Wallet-bounds check (lines 2918-2926): precomputes the
  post-trade rupee count and refuses on overflow or the
  5000-cap break. The server will enforce this too, but
  catching it client-side avoids a server-side REJECT
  round trip.

### 5. Caller-side conflation is tracked separately

The primitives themselves return `bool`. From the
primitive's point of view that is correct — a caller that
reads the return has a single decision (retry later vs.
hard fail; the primitive is honest that something went
wrong). The problem the
`COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`
doc covers is callers that `(void)` the return entirely;
that's a caller discipline issue, not a primitive issue.

## One sub-observation, not a finding

The bool-only contract means callers CAN'T distinguish
"transient — retry later" from "permanent — give up". For
retry-loop callers that would benefit, a tri-state would
be cleaner (and the in-tree template
`COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md` shows exactly
how). But no current caller actually distinguishes, so this
is API-shape future-work, not a correctness bug.

## Drift pinner

`tests/coop_client_submit_primitives_cleared_test.py` pins:

1. Five bool-returning submit entry points at the expected
   line region (2690-2949).
2. Each receipt primitive stages a `candidate` of its outbox
   before persist (`BlueWakeCoopTboxOutbox candidate = g_tbox_outbox`
   and the beedle equivalent), and only assigns
   `g_tbox_outbox = candidate` / `g_beedle_outbox = candidate`
   after the persist succeeds.
3. The "Publish to memory only after... reached disk"
   comment is present at the beedle-award primitive.
4. The `g_next_world_event_id == 0u || g_next_world_event_id
   == UINT64_MAX` saturation gate appears at least in
   `submit_tbox_reward_receipt`, `submit_pickup_award_receipt`,
   `submit_beedle_award`, and `submit_beedle_trade_with_unit_price`.
5. The dedup-scan in `submit_tbox_reward_receipt` and
   `submit_pickup_award_receipt` precedes the capacity gate.
6. The beedle-trade unresolved-transaction guard and
   5000-rupee wallet-bounds check both exist in
   `submit_beedle_trade_with_unit_price`.

## Related

- `COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`
  — caller side: four `(void)` call sites that discard the
  return. The fix there is caller discipline or the tri-
  state upgrade this primitive could expose.
- `COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md` — tri-state API
  template.
- `COOP_BEEDLE_OUTBOX_CLEARED_2026-12-04.md` /
  `COOP_TBOX_OUTBOX_CLEARED_2026-12-04.md` — the outboxes
  these primitives stage candidates into.
- `COOP_CLIENT_FRAME_APPLY_ORDERING_CLEARED_2026-12-03.md`
  and the four other `COOP_CLIENT_*_2026-12-03` docs cover
  the rest of this file's surface.

## Status

Captured on 2026-12-04. No change needed. This closes the
`runtime/host/src/` helper sweep for 2026-12-04.
