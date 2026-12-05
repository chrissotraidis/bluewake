# Co-op server pig-hit queue-FULL conflated with invalid-hit — 2026-12-04

## Mechanism

The PIG_HIT_RESULT handler in `windows/src/coop_server.c` at
lines 11907-11948 collapses two distinct failure modes into
a single `REJECTED` outcome.

The `valid` expression at lines 11915-11919:

```c
const bool valid = duplicate ||
    (pig_hit_result_command_locked(slot, &proposal, &command, &target_shard) &&
     queue_pig_hit_command_locked(target_shard, &command));
```

`pig_hit_result_command_locked` returning false means the hit
itself is invalid (bad proposal, bad target, revision
mismatch) — a permanent rejection.

`queue_pig_hit_command_locked` returning false, at the
primitive at `coop_server.c:10870-10898`, means the target
shard's `g_pending_pig_hit_commands[shard][]` array has no
free entry (line 10889-10890, capacity
`BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY`). This is a
transient resource-exhaustion state — the next shard tick
drains entries, so the same command would succeed moments
later.

Both failures land in the same leg: `valid = false`. The
handler then:

1. Line 11929-11931: advances
   `world_event_acknowledged[slot] = proposal.event_id`.
   The client retires this event from its retained FIFO.
2. Line 11932-11936: writes
   `world_event_result[slot] = REJECTED`.

The comment at lines 11925-11928 shows the terminal-REJECTED
is deliberate for an invalid hit — "rejected observations
are terminal so an invalid hit cannot pin the client's
retained event FIFO" — but the authors did not separate
transient resource exhaustion from invalid.

## Blast radius

On transient queue FULL (target shard busy, many concurrent
hits), a legitimate pig hit is:

1. Applied locally on the attacker's client (the local
   health/behavior transitions, per the fire-and-forget
   PIG_HIT_RESULT emit at `main.c:30918` — already
   banked).
2. Terminal-rejected by the server with no authority
   command reaching the target shard.
3. Retired from the client FIFO, never retried.

Peers observe the pig at full health until the next
full-state reconcile overwrites the attacker's view. For a
lethal hit the pig is "dead on one client, alive on
everyone else" until the discrepancy resolves.

## Cross-coupling

This finding pairs with
`COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`:
the `main.c:30918` PIG_HIT_RESULT fire-and-forget emit
discards submit FULL on the client side; this finding is
its server-side counterpart, where even a successful
submit can lose the hit on a server queue FULL.

Both paths need to retry. The client side needs
`consume-return + retry-later`; the server side needs a
`RETRY_LATER` result variant that leaves the client's FIFO
head unadvanced.

## Fix lane

The pig-feed transaction subsystem
(`COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md`) is the
in-tree template for the fix shape: its primitives
return a tri-state enum with `CAPACITY` as its own value,
so transient and permanent failures never collapse. The
pig-hit handler should adopt the same contract.

Introduce (or re-purpose) a
`BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER` enum variant.
On `queue_pig_hit_command_locked` returning false with a
valid lookup, map to RETRY_LATER instead of REJECTED, and
**do not advance `world_event_acknowledged`** so the client
re-emits on its next retrace.

```c
bool lookup_ok = pig_hit_result_command_locked(slot, &proposal,
                                               &command, &target_shard);
bool queue_ok = lookup_ok && queue_pig_hit_command_locked(target_shard,
                                                          &command);
if (lookup_ok && !queue_ok) {
    // Transient — hit will retry.
    g_shared_frame.world_event_result_id[slot] = proposal.event_id;
    g_shared_frame.world_event_result[slot] =
        BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER;
    // Do NOT advance world_event_acknowledged[slot].
    continue;
}
```

RecompCore-adjacent — this is `windows/src/coop_server.c`,
so it ships in the BlueWake tree.

## Fix-contract test

`tests/coop_server_pig_hit_queue_full_conflated_test.py`
pins the vulnerable `duplicate || (A && B)` expression at
`coop_server.c:11915-11919` where both A-false and B-false
map to REJECTED.

`_FIX_APPLIED` detects a separate branch in the function
slice that distinguishes `pig_hit_result_command_locked`
failure from `queue_pig_hit_command_locked` failure — the
presence of two separate `if`/`else` tests on the two
predicates, OR a reference to a RETRY_LATER result variant.

## Related

- `COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`
  — client-side sibling for the same PIG_HIT_RESULT emit.
- `COOP_SERVER_PIG_CARRY_HANDOFF_ATOMICITY_2026-12-03.md` —
  adjacent pig-state issue, different mechanism.
- `COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md`
  — shared-frame carries one result slot per player; a
  RETRY_LATER landing here can still be clobbered by a
  back-to-back result unless that finding is fixed first.

## Status

Root cause confirmed from fork audit on 2026-12-04. Ships
in BlueWake tree (`windows/src/coop_server.c`).
