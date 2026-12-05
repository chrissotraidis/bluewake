# Co-op server ack-advance / result-write atomicity — cleared 2026-12-04

## Why this doc exists

The queue-FULL/invalid conflation family bites when a
server handler advances `world_event_acknowledged[slot]`
past an event whose outcome was a transient failure (the
ack retires the client FIFO, the event is lost).

A distinct, worse shape would be: an ack-advance that
runs **without** writing a matching
`world_event_result[slot]` on the same leg. In that case
the client advances its FIFO and no RESULT ever appears —
no ACCEPTED, no REJECTED, nothing to retry against. The
event is lost silently.

This diagnostic enumerates all eight ack-advance sites in
`windows/src/coop_server.c` and confirms each one writes
a result in the same critical section, so the mirror of
the conflation family does not exist today.

## Ack/result pairing table

All eight sites hold `g_state_lock` exclusively from
ack-advance through result write, so the triple
(`world_event_acknowledged`, `world_event_result_id`,
`world_event_result`) lands atomically from any observer's
point of view.

| Ack line | Result line | Handler                     | Shape                                                                 |
|----------|-------------|-----------------------------|-----------------------------------------------------------------------|
| 11787    | 11789       | Session-start reset         | Both `= 0u` / `UNKNOWN` under lock before worker reads first frame    |
| 11838    | 11842       | Slot-origin mismatch        | Both written on every exit leg                                         |
| 11857    | 11861       | BOMB RESERVE/FINISH         | Both written; result = `accepted ? ACCEPTED : REJECTED`               |
| 11876    | 11880       | BEEDLE RESERVE/FINISH       | Both written; result = `accepted ? ACCEPTED : REJECTED`               |
| 11895    | 11899       | Legacy BEEDLE_TRADE         | Both written; result = `REJECTED` (deprecated kind)                   |
| 11930    | 11934       | PIG_HIT_RESULT              | Ack gated on `!duplicate`; result written on every leg (`valid`)      |
| 11963    | 11967       | PIG_HIT proximity           | Ack gated on `!duplicate`; result written on every leg (`accepted`)   |
| 12501    | 12506       | Generic apply-result        | Both gated on `!durable_commit_failure` — paired skip, paired retry   |

## Why "pair-skip" is correct for the generic site

Lines 12499-12511 hold the generic world reducer's exit.
The guard `!durable_commit_failure` wraps BOTH the
ack-advance (12499-12502) AND the result write
(12503-2511). On durable commit failure the client's FIFO
head stays in place AND no result lands — the client's
next retrace re-emits the same event. This is the only
legitimate "no result this round" exit, and it is
deliberately paired so the client knows to retry.

The six non-reset mid-event legs (11838, 11857, 11876,
11895, 11930, 11963) each write a result unconditionally;
ack-advance is gated (on `event_id > acknowledged` or
`!duplicate`) but the result write is not. A duplicate
event that arrives below the watermark still gets a fresh
`world_event_result_id[slot] = proposal.event_id` and a
result code, so the client learns the outcome.

## Pattern distinction from the conflation family

The conflation family (6 banked sites) is: result **is**
written, but as `REJECTED` on a transient failure, which
the client treats as terminal. The mirror pattern "ack
without result" would silently advance without giving the
client any signal at all. The ack/result pairing above
rules that mirror pattern out across the current handler
chain.

A future handler that writes
`world_event_acknowledged[slot] = …` on a leg that does
not also write `world_event_result[slot]` would introduce
the mirror pattern. The drift-pinner test enforces that
every ack-advance keeps a result write within ~15 lines
in the same block.

## Fix-contract test

`tests/coop_server_ack_result_atomicity_cleared_test.py`
pins the 8 ack-advance/result pairings by line proximity
and asserts the triple-slot update (`acknowledged`,
`result_id`, `result`) is co-located in each region. Also
pins the generic site's paired-skip gate on
`!durable_commit_failure` for both the ack and result
writes.

## Related

- `COOP_SERVER_ACK_ADVANCE_SURFACE_MAP_2026-12-04.md`
  — enumerated the 8 ack-advance sites by status
  (banked / correct). This doc is the next layer:
  confirming no ack-without-result mirror shape exists.
- `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`,
  `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`,
  `COOP_SERVER_GENERIC_WORLD_REDUCER_FULL_CONFLATED_2026-12-04.md`
  — the conflation family this pattern would mirror if
  present.
- `COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md`
  — the single-result-slot wire-level loss is the other
  axis a RETRY_LATER contract has to compose with.

## Status

Cleared on 2026-12-04. The mirror anti-pattern
"ack-advance without result" is not present in
`windows/src/coop_server.c` today. Drift-pinner guards
against a future handler introducing it.
