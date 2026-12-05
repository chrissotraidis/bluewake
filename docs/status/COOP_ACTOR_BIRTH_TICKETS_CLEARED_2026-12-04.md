# Co-op actor-birth tickets — cleared 2026-12-04

## Positive finding

The actor-birth-ticket subsystem in
`runtime/host/src/coop_actor_birth.c` (+ `.h`) holds up
under audit. Ticket issue/consume/expire/clear discipline
is sound, the data structure (128-entry linear table keyed
by `process_id`) is correctly bounded, and the "false ⇒
untouched" out-param contract is honored on every API call
except one minor case noted below.

## What was checked

- **`record` (lines 6-23)**: rejects zero and `UINT32_MAX`
  `process_id`, zero `profile_name`; duplicate
  `process_id` rejected (never replaced, per header
  comment); capacity enforced twice (defensive `count >
  CAPACITY` on entry, strict `count == CAPACITY` before
  insert). Append-only via `tickets->entries[count++]`.
- **`peek` (lines 25-40)**: read-only linear scan; non-
  match leaves `*ticket_out` untouched.
- **`consume` (lines 61-85)**: captures entry by value
  BEFORE the `memmove`-compact, then writes `*ticket_out`
  only on success; `memset`s the newly-trailing slot. On
  failure, `*ticket_out` untouched. No consume-of-
  unissued path.
- **`matches` (lines 87-115)**: signature-vs-actor-
  pointer precedence is deliberate per header lines
  22-23: "nonzero tickets may tolerate initialization-
  time changes to signature fields, but only for this
  actor". Value-equal comparison works for both the
  header's documented root-parent sentinel and the
  implementation's accepted zero.
- **`expire` (lines 117-141)**: wrap-safe (`current_
  retrace >= created` guard prevents underflow); same
  `memmove`-compact pattern as consume. A clock
  regression retains entries, but the header's monotonic-
  clock contract is explicit and the scene-reset
  `bluewake_coop_actor_birth_clear` bounds the leak.
- **`clear` (lines 143-146)**: full
  `memset(sizeof(*tickets))`, not just `count = 0`.
  Correct — no stale trailing entries after scene change.
- **No internal lock discipline**: the subsystem is pure
  data manipulation. Locking is the caller's
  responsibility, and every in-tree caller holds
  `g_state_lock` (per the `g_coop_runtime_birth_tickets`
  touch pattern).

## Two sub-observations, not worth a doc

1. `resolve_parent` writes `*parent_actor_id_out = 0u`
   at line 47 before the NULL-ticket check, breaking the
   "false ⇒ untouched" contract. Blast radius is minor:
   the only in-tree caller discards the value on false.
   Not reachable as a bug today; worth a readability
   cleanup if the API grows.
2. Header/impl comment inconsistency on the root-parent
   sentinel (header names `UINT32_MAX`, impl accepts
   `0`). Both work because `matches` is value-equal.
   Pick one convention when the file next gets touched.

## Related

- `COOP_ACTOR_LIFECYCLE_RESURRECTION_INVARIANT_2026-12-03.md`.
- `COOP_ACTOR_REVISION_TRACKER_NO_SCENE_RESET_2026-12-03.md`.
- `COOP_ACTOR_LIFECYCLE_NON_IDENTITY_HELPERS_CLEARED_2026-12-04.md`.
- `COOP_SERVER_RUNTIME_BIRTH_GRANT_LEAK_2026-12-03.md` —
  the server-side grant-leak that this client-side ticket
  table does NOT have.

Thirteen positive-finding docs now (nine on 12-03, four on
12-04).

## Status

Captured from a fork audit on 2026-12-04. No change needed.
