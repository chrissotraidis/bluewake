# Premature-advance sibling hunt — cleared 2026-12-03

## Positive finding

A focused audit of `runtime/host/src/main.c` for siblings of
the beedle-points premature-advance pattern (see
`COOP_BEEDLE_POINTS_BASELINE_PREMATURE_ADVANCE_2026-12-03.md`)
finds no other emit site with the same shape.

## What was checked

- `g_coop_beedle_points_previous`: the known case. Already
  banked.
- `g_coop_have_previous_*` at `main.c:11260-11300`: these feed
  the progress dirty-mask on an outgoing full-state snapshot
  via `bluewake_coop_client_exchange`. The baseline advances
  unconditionally, but the data is not a durable delta — it
  is a diff signal riding a full-state transfer. A failed
  frame does not lose state because the next frame carries
  the full progress snapshot.
- Door-unlock emits at `main.c:10136` and `main.c:10190` set
  `retry->last_attempt_retrace = host_retrace` before the
  submit. On failure the retry row remains populated with a
  120-retrace backoff. Not a lost-delta pattern — the retry
  is persistent.
- `host_coop_pickup_submit_final_claim` at `main.c:24378` is
  structured correctly:
  `bluewake_coop_pickup_note_finalization(txn, ...)` runs only
  on `submitted == true`.
- Tbox and pickup *receipt* emits at `main.c:26070` and
  `main.c:26270` are post-award receipts of unilaterally
  committed state. The baseline advancement is deliberate
  there, as the beedle-points doc already noted in its
  "Contrast" section.

## No fix-contract test practical

The one candidate (progress dirty-mask) runs on a full-state
transfer, so a failed frame does not cause the data loss the
beedle-points case exhibits. Nothing new to pin.

## Related

- `COOP_BEEDLE_POINTS_BASELINE_PREMATURE_ADVANCE_2026-12-03.md`.
- `COOP_SMALL_KEY_AUTHORIZATION_CLEARED_2026-12-03.md`.

Eight positive-finding docs now.

## Status

Captured from a fork audit on 2026-12-03. No change needed.
