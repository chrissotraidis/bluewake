# Co-op server ack-advance surface map — 2026-12-04

## Why this doc exists

The three server-side transient/permanent-conflation
findings
(`COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`,
`COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`)
each pin ONE site that advances
`world_event_acknowledged[slot]` past a terminal-REJECTED
proposal. A new handler added later could silently
introduce a fourth sibling and nobody would notice until a
player's bomb/beedle/pig-hit gets eaten.

This diagnostic doc maps every current ack-advance site in
`windows/src/coop_server.c`, says why each one is correct or
why it needs a fix, and pins the count so an unreviewed
addition is caught.

## Current ack-advance sites

Eight sites touch `g_shared_frame.world_event_acknowledged[slot]`
on the write side.

| Line  | Shape                  | Status                                            |
|-------|------------------------|---------------------------------------------------|
| 11787 | `= 0u` on connect      | **Correct** — fresh session reset                 |
| 11838 | Slot-origin mismatch   | **Correct** — attacker claim, permanent reject   |
| 11857 | BOMB RESERVE/FINISH    | **Banked** — txn-ledger FULL conflation         |
| 11876 | BEEDLE RESERVE/FINISH  | **Banked** — txn-ledger FULL conflation         |
| 11895 | Legacy BEEDLE_TRADE    | **Correct** — deprecated kind, intentional reject |
| 11930 | PIG_HIT_RESULT         | **Banked** — queue-FULL conflation               |
| 11963 | PIG_HIT proximity      | **Correct** — pure validity, no transient queue   |
| 12501 | Generic apply-result   | **Correct** — guarded by `!durable_commit_failure` |

Three sites open (BOMB, BEEDLE, PIG_HIT_RESULT). Five
sites verified correct.

## Why the five "correct" sites are correct

- **11787** — this is the reset-to-zero on session start, not
  a mid-event advance. No rejection shape to analyze.
- **11838** — the slot-origin-mismatch leg is a permanent
  rejection (attacker claims someone else's slot). There is
  no transient path that could sneak through this test.
- **11895** — the legacy one-step `BLUEWAKE_COOP_WORLD_BEEDLE_TRADE`
  kind is explicitly rejected to force clients onto
  RESERVE/FINISH. Intentional terminal-reject by protocol
  design.
- **11963** — the `BLUEWAKE_COOP_WORLD_PIG_HIT` proximity
  proposal just validates `source_parameters == slot+1u`
  and calls `pig_hit_proposal_matches_locked`. No
  queue/enqueue in this path.
- **12501** — the generic apply-result ack-advance is
  explicitly gated on `!durable_commit_failure`. On
  durable commit failure the ack is NOT advanced, so the
  client retries. The guard is right there in comment
  lines 12495-12498: "Rejections are terminal too,
  otherwise one bad proposal wedges FIFO" — the one-case
  terminal-reject is intentional for `WORLD_INVALID`,
  while the retriable case is routed back into retry via
  the durable-commit-failure branch.

## Scope limit

This map is specific to `windows/src/coop_server.c`'s
`world_event_acknowledged[slot]` write sites today. It is
not a claim that the three open findings are the only
protocol-level retry issues — the client-side silent-drop
family (`COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`)
and the wire-level single-slot loss
(`COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md`)
are separate. All three layers need their fixes to
compose for the RETRY_LATER contract to work end-to-end.

## Fix-contract test

`tests/coop_server_ack_advance_surface_test.py` pins the
current count of ack-advance sites (8) and the four known-
correct line regions. If a new ack-advance appears outside
those regions, the test fails and prompts either an
addition to the map or a new conflation doc.

As fixes land (RETRY_LATER variant), the three "banked"
rows will move to "correct"; the test should still fail
only on NEW uncovered sites, not on fixed ones.

## Related

- `COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`.
- `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`.
- `COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`.
- `COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md`.
- `COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md`.

## Status

Diagnostic contract, captured 2026-12-04. No fix shipped
here — this doc confirms the three open findings cover the
full transient/permanent-conflation surface in the server
handler chain and pins against drift.
