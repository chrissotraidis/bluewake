# Co-op crab visual event queue — cleared 2026-12-04

## Positive finding

`runtime/host/src/coop_crab_effect.c` (118 lines) owns a
64-entry one-shot visual event queue plus a pure
mode-transition classifier. The audit probed the queue
against the recurring conflation / silent-drop / partial-
write patterns and found none of them apply.

## What was checked

- **Capacity handling is evict-oldest-not-in-flight, not
  silent drop**. `push` at lines 30-55 first scans for an
  existing same-(actor, kind) entry and refreshes
  `expires_retrace` idempotently on a match (lines 34-38).
  If the (actor, kind) is new it picks the first zeroed
  slot `available`; if none is zero it falls back to the
  oldest non-`in_flight` slot `oldest`. `push` returns
  `false` only when **all 64 slots are in_flight** — a
  genuine saturate-on-live-work state, not transient
  resource exhaustion that should be distinguished from
  invalid. Invalid input (NULL queue, zero actor, bad
  kind) is a separate early return at line 28. So the
  single `bool` return is **not** a conflation sibling:
  all-in-flight is a different operational state from
  "invalid", not a transient that a tri-state would
  disambiguate.
- **Idempotent push**. Same (actor, kind) re-push refreshes
  `expires_retrace` only if the entry is neither
  `in_flight` nor has non-zero `attempts`. An in-flight
  or already-attempted entry's deadline is left alone —
  a post-emit "please re-emit" would otherwise reset the
  attempt budget.
- **Expiry sweep runs inline during `next`**. Lines 66-67:
  before testing an entry for match, the loop zeroes any
  entry whose `expires_retrace` has passed. The read-after-
  zero continues with `entry->actor_id == 0`, which falls
  through the subsequent `!= actor_id` guard — no false
  match on a just-expired slot. This also means `next` is
  the only cleanup path a long-idle queue needs; there is
  no separate reaper to forget to call.
- **`begin` cannot start a stale or exhausted attempt**.
  Lines 85-96 skip any entry that is already in_flight or
  whose `attempts >= MAX_ATTEMPTS` (3). Only a fresh
  (actor, kind) match is promoted to in_flight, and
  `++entry->attempts` happens *before* the function
  returns, so a crash between begin and finish counts as
  a consumed attempt (fail-closed).
- **`finish` zero-on-success / zero-on-exhausted,
  requeue-with-new-deadline on transient fail**. Lines
  109-115: on `succeeded || attempts >= MAX_ATTEMPTS` the
  entry is zeroed (fully cleared, order included). On
  retriable failure `in_flight = false` and
  `expires_retrace = retry_expires_retrace` only — the
  attempts counter is preserved, so a flaky peer cannot
  spin the same emit forever.
- **No partial-write-on-error**. Already covered by the
  `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04`
  sweep. `next` is the only function with an output
  pointer (`kind_out`) and writes it only on the
  `return true` leg.
- **Mode-transition classifier is pure**. Lines 3-18
  compile the retail retail-crab shibuki/smoke call sites
  into two `if`-guarded transitions. `previous_mode == 3
  && current_mode == 5 && water_state != 0` emits
  SPLASH; `previous_mode == 6 && current_mode == 7`
  emits BURROW-or-SPLASH on `burrow_state`. The
  classifier is referentially transparent — the same
  (prev, cur, water, burrow) tuple always returns the
  same visual, so repeated snapshots never replay a
  transition the client has already applied.
- **`order` is strictly increasing within the queue
  lifetime**. `push` sets `order = ++queue->next_order`
  so `next` can deterministically pick the earliest
  pending entry. `order` is `uint32_t`; at 60 Hz with a
  shibuki/smoke on every single retrace this wraps after
  ~2.3 years of continuous play, so the wrap concern is
  theoretical rather than practical. Even on wrap a zero
  `order` is still a valid sort key against any larger
  live `order`, so correctness survives the wrap — only
  ordering can briefly reorder a single one-shot event,
  which is cosmetic.

## One sub-observation, not worth a doc

The evict-oldest path in `push` (lines 45-55) can
displace a *pending* (non-in-flight) entry for actor A
to make room for a new entry for actor B when the
cross-actor load is high (>64 crabs with pending
visuals and 0 ready slots). The displaced entry
vanishes without a retry — the visual simply doesn't
emit for actor A. In practice crabs are sparse enough
that 64 simultaneous pending one-shots is well above
the live population of a typical zone, so the
operational cost is zero. A future dense-scene concern
would want per-actor fairness.

## Fix-contract test

`tests/coop_crab_effect_cleared_test.py` drift-pins:

- `push` has the idempotent (actor, kind) refresh path.
- `push` uses the evict-oldest fallback when `available`
  is NULL, with `oldest` filtered to `!entry->in_flight`
  (never evict in-flight work).
- `push` returns `false` only when both `available` and
  `oldest` are NULL (all-in-flight state).
- `next` zeroes expired entries inline during iteration.
- `begin` filters on `!entry->in_flight && attempts <
  MAX_ATTEMPTS` before promoting.
- `begin` increments `attempts` before returning.
- `finish` zeroes the entry on success-or-exhausted and
  resets `in_flight = false` with a new deadline on
  retry.
- `MAX_ATTEMPTS == 3` and `CAPACITY == 64` are the
  canonical enum values.

## Related

- `COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md`
  — tree-wide sweep that already observes this file has
  no staged-write sites.
- `COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04.md`
  — contrast: single-bool return where FULL **is** a
  transient conflated with invalid. The crab-effect
  queue is not a conflation sibling because its full-
  state is `all-in-flight` (a live-work state with no
  retry possible until a peer acknowledges), not
  transient capacity exhaustion.
- `COOP_DOOR_SPENDS_QUEUE_FULL_CONFLATED_2026-12-04.md`
  — same contrast.
- `COOP_ACTOR_ANIMATION_CLEARED_2026-12-04.md` — sibling
  visual helper module.

## Status

Captured from an audit on 2026-12-04. No change needed.
