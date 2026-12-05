# Co-op change families — contributor runbook

Three recurring correctness anti-patterns have been found and
banked across this tree. This page names each one, shows what
to grep for, points at an in-tree fix template, and tells you
when to stop and look.

A single gate guards against regressions:
`tests/coop_family_tree_drift_pinner_test.py`. If it goes red,
you touched a family site; read its message before "fixing"
the test.

Site inventory is maintained in
`docs/status/COOP_FAMILY_TREE_DRIFT_PINNER_2026-12-04.md`.

---

## Family 1 — Queue-FULL/invalid conflation

**Mechanism.** A primitive returns a two-state signal (bool,
or an enum with no distinct `CAPACITY`/`FULL`/`RETRY_LATER`
variant) that collapses transient resource exhaustion
(ledger/queue/table full) with permanent failure (invalid
proposal, bad authority, revision mismatch). The caller
terminal-rejects both the same way, so a transient-FULL
turns into permanent data loss. World event handlers also
ack-advance past the failed event, so the client retires it
from its retained FIFO and never retries.

**Pattern signature.**
- A function returning `bool` whose body has both a
  capacity check (`count >= CAPACITY`, `slot == NULL`,
  table-full) and an invariant check (authority, revision,
  proposal validity), with `return false` on both.
- A server-side handler that writes
  `world_event_result[slot] = REJECTED` AND advances
  `world_event_acknowledged[slot]` on the same `false`.
- A caller logging `"X queue full or invalid"` — the log
  message is the giveaway.

**Fix template.**
- `runtime/host/src/coop_pig_feed_txn.c` — `BlueWakeCoopPigFeedResult`
  tri-state enum with distinct `CAPACITY` variant.
- `runtime/host/src/coop_runtime_birth_authority.c` — 7-variant
  tri-state (TOKEN_CONFLICT, REPLAYED, FULL, …).
- Server handlers also need a `RETRY_LATER` world-event-result
  wire variant, and the handler must NOT ack-advance on it.

**Checklist — stop and look when:**
- Adding a new ledger/queue/table (any `_CAPACITY`,
  `count >=`, fixed-size array with an index pointer).
- Adding a new `*_apply_locked`, `*_command_locked`,
  `_push`, `_submit_locked` primitive.
- Adding a new case to the world-event dispatch in
  `windows/src/coop_server.c`.
- Touching any site enumerated in Family 1 of the
  drift-pinner.

---

## Family 2 — Fire-and-forget emit silent-drop

**Mechanism.** A client-side submit function returns a bool
saying whether the emit was buffered. The caller casts the
return to `(void)` (or discards it as a bare statement), so
when the outbox is full the emit is silently dropped. The
local-world mutation has already landed, so client and server
diverge until a full-state resync papers over it.

**Pattern signature.**
- `(void)bluewake_coop_client_submit_<kind>(...)` — the
  explicit `(void)` cast is the strongest signal.
- `(void)host_coop_<kind>_submit_<action>(...)` — same shape
  via a wrapper.
- A bare-statement call to any submit/emit function whose
  declared return is `bool` and which can return false.

**Fix template.**
- Wrappers that already handle retry: `coop_beedle_outbox.c`,
  `coop_tbox_outbox.c` — append is validated, dedup'd, and
  staged; a FULL outbox is a real backpressure signal.
- The missing primitive for the raw `submit_*` path is a
  retry queue (e.g. `bluewake_coop_client_submit_retry_queue_push`);
  on `submit_*` returning false, enqueue and drain on the
  next tick.

**Checklist — stop and look when:**
- Writing a new `bluewake_coop_client_submit_*` call.
- Writing a new `host_coop_*_submit_*` wrapper call.
- Adding a world event kind that emits from the client.
- Reviewing any new line in `windows/src/main.c` whose shape
  matches `(void)<ident>_submit_<ident>(`.

---

## Family 3 — Partial-write-on-error

**Mechanism.** A helper takes an output pointer, writes into
`*out` or `out->field`, then runs a validation check and
returns `false` on failure, leaving the caller's buffer
holding partial/inconsistent state. A caller that reads `*out`
on a `false` return gets mixed-coordinate skeletons, hybrid
world positions, or half-decoded wire frames.

**Pattern signature.**
- A `bool`-returning helper with an `out` or `_out` pointer
  parameter.
- Writes into `*out`, `out->field`, or
  `out_bits[axis]` BEFORE the finite/sanity check.
- Common shapes: loop that writes element N then validates;
  a `*out = *in;` then per-field rewrites; an axis loop with
  per-axis write + per-axis check.

**Fix template.**
- Stage into a local, validate fully, assign to `*out`
  only on the success path. Example: a `BlueWakeCoopPose
  staged = *pose;` pattern, fill `staged.matrices[joint]`,
  finite-check the whole loop, then `*offset_pose_out = staged`.
- An initial finite-sweep pass over all inputs before any
  output mutation is also acceptable.

**Checklist — stop and look when:**
- Writing any helper with an `out` or `_out` pointer that
  can return `false`.
- Any `_decode`, `_compose`, `_resolve`, `_apply`, `_read`
  helper on a wire or math path.
- Touching `coop_protocol.c`'s `read_*` helpers or
  `coop_actor_transform.c`'s `*_compose` / `*_offset`
  helpers.

---

## Enforcement

`tests/coop_family_tree_drift_pinner_test.py` walks every
banked site in all three families. Any of these trip it:

- A banked site is moved or renamed.
- A banked site is fixed (test auto-skips — update site
  counts).
- A new site in any family lands without a doc update (the
  test asserts an exact site count per family).

If the pinner goes red, read its assertion message; do not
loosen the assertion without also updating the index and the
family's own doc.
