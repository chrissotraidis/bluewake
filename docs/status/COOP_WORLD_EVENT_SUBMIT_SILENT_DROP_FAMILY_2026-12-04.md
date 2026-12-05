# Co-op world-event submit silent-drop — family audit — 2026-12-04

## Mechanism

Four `(void)`-cast discards of
`bluewake_coop_client_submit_world_event` exist in
`runtime/host/src/main.c`. One is already banked
(`COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md`,
line 25975). The other three share the same shape with a
different blast radius and so belong in one family doc.

```
main.c:25363 — (void)bluewake_coop_client_submit_world_event(&event);
main.c:25517 — (void)bluewake_coop_client_submit_world_event(&event);
main.c:25975 — (void)bluewake_coop_client_submit_world_event(&event);   [banked separately]
main.c:30918 — (void)bluewake_coop_client_submit_world_event(&result);
```

## Why 25975 is a doc of its own

The TBOX_OPEN path at 25975 is **synchronous** — the host
blocks up to 1500ms waiting for the server echo
immediately after the discarded submit. A submit FULL
there resolves to `authorized = false` and the chest
visually opens with no item awarded. That blast radius
earned its own doc.

## The three fire-and-forget siblings

The other three sites are fire-and-forget: the local
action commits to the host's own world immediately and
the submit is the only channel that tells the server and
peers what happened.

- **`main.c:25363`** — `BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE`
  emit in the push-block path-node callback. Discarded
  submit means the pushed moveblock advances locally but
  peers never see the authoritative node change. Downstream
  puzzle state diverges until a full-state snapshot
  resynchronizes (if one does).
- **`main.c:25517`** — `BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE`
  emit on a heavy-switch toggle. Discarded submit means
  the switch flips locally but peers observe the switch
  as still in its prior state. Dungeon/door logic gated on
  the switch desynchronizes.
- **`main.c:30918`** — `BLUEWAKE_COOP_WORLD_PIG_HIT_RESULT`
  emit after a locally-resolved pig hit (in the attacker-
  slot handler, synchronous-call unwind). Discarded submit
  means the pig's hp/behavior/mode transition is applied
  locally but no result receipt reaches the server. If the
  server is in simulator mode for pigs, authoritative state
  silently diverges.

## Blast radius summary

| Site          | Emit kind              | On drop                     |
|---------------|-----------------------|-----------------------------|
| 25363         | MOVEBOX_PATH_NODE     | Local moveblock desync      |
| 25517         | SWHEAVY_TOGGLE        | Heavy-switch state desync   |
| 25975 (banked) | TBOX_OPEN            | Chest opens with no reward  |
| 30918         | PIG_HIT_RESULT        | Pig hp/behavior desync      |

The TBOX_OPEN case is louder (visible missing item). The
other three are quieter desyncs that accumulate until a
full-state snapshot papers them over or until a player
observes the mismatch.

## Why this is a family audit, not three root-cause docs

The structural pattern is identical: a durable world-event
is built from local state, submitted, and the submit's
return is discarded. The fix lane is identical: consume
the return and route failure to a retry list (or at minimum
log so the divergence is observable).

Three separate root-cause docs would just repeat the same
three paragraphs with the entity name swapped. One family
doc + one source-pattern test keeps the invariant pinned
without doc sprawl.

## Fix lane

Two options, same as the TBOX doc:

1. **Minimum fix** — per-site: consume the return and log
   on drop so divergence is observable:
   ```c
   if (!bluewake_coop_client_submit_world_event(&event)) {
       fprintf(stderr, "[coop-world] <kind> submit dropped\n");
   }
   ```
2. **Richer contract** — route failed submits into a bounded
   retry list that the next retrace drains. Avoids the
   silent desync at the cost of a small queue.

Three separate one-concern changes, co-located in this
family doc.

## Fix-contract test

`tests/coop_world_event_submit_silent_drop_family_test.py`
pins the current count of `(void)bluewake_coop_client_
submit_world_event` discards in main.c: **exactly 4 today**.
If the count drops below 4, at least one site was fixed and
the index should be updated. If it rises above 4, a new
silent-drop sibling has been added and needs a doc.

`_FIX_APPLIED` is per-site: the test enumerates the four
line hotspots and reports which ones were fixed. The
expectation is that all four get fixed over time.

## Related

- `COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md` —
  the blocking-wait site; its own doc because the loss
  shape is different (visible missing reward vs. silent
  desync).
- `COOP_INPUT_EVENTS_FULL_SILENT_DROP_2026-12-03.md` —
  input-side sibling of the `(void)`-cast-swallows-FULL
  pattern on a different submit API.

## Status

Audit doc, captured 2026-12-04. Three sites (25363, 25517,
30918) are open and tracked by this doc; the fourth
(25975) is tracked by its own.
