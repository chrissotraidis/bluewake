# Co-op runtime birth-authority — cleared 2026-12-04

## Positive finding

The runtime birth-authority primitive in
`runtime/host/src/coop_runtime_birth_authority.c` (137 lines)
holds up under audit. It sits on the exact tri-state API
template that the pig-feed-txn doc holds up as the fix lane
for the conflation findings — a distinct enum value per
failure mode — and its mutations are gated behind both
ledger-wide validity and replay/capacity checks.

## What was checked

- **Tri-state API already in place**: the result enum
  distinguishes seven outcomes — `GRANTED`, `REPLAYED`,
  `INVALID`, `TOKEN_CONFLICT`, `ORDINAL_EXHAUSTED`,
  `CAPACITY_EXHAUSTED`, `ID_COLLISION`. Transient
  resource-exhaustion (`CAPACITY_EXHAUSTED`,
  `ORDINAL_EXHAUSTED`) is structurally distinct from
  permanent rejection (`INVALID`, `TOKEN_CONFLICT`,
  `ID_COLLISION`). The caller can route retry vs retire
  cleanly, so the conflation shape from the bomb/beedle
  server handlers cannot land here.
- **Replay idempotency**: the `(slot, connection_generation,
  token)` triple keys a stored token row. A replay returns
  `REPLAYED` with the original `spawn_ordinal` and
  `actor_id` — no new ordinal is consumed. A different
  `signature_id` with the same scoped token returns
  `TOKEN_CONFLICT`, not a silent overwrite.
- **Validate-before-every-mutation**: `ledger_is_valid` runs
  on `init`, on every `grant`, and on `export`. It enforces
  `count <= CAPACITY`, non-zero `signature_id`, exact
  `actor_id == instance_id(signature_id, spawn_ordinal)`,
  and pairwise uniqueness of both `(signature_id,
  spawn_ordinal)` and `actor_id` across rows.
- **Partial-write-on-error: clean**. On failure, `grant`
  returns early with `*spawn_ordinal_out = 0u` and
  `*actor_id_out = 0u` already zeroed at the top of the
  function. The two caller-visible mutations
  (`identities.count++` write then `tokens.token_count++`
  write) are sequenced with no failure point between them,
  and all capacity/collision checks run before either.
- **Ordinal exhaustion guard**: `next_ordinal` is a
  `uint32_t` so that `(uint16_t spawn_ordinal) + 1u` cannot
  silently wrap past `UINT16_MAX`; the explicit `>
  UINT16_MAX` check catches the saturating case before the
  insert.
- **ID collision check runs after ordinal selection**:
  before the insert, the function sweeps `identities` for
  either `(signature_id, ordinal)` or `actor_id` already
  present. Belt-and-braces with `ledger_is_valid`'s pairwise
  uniqueness, but cheap and forecloses any gap introduced
  by future refactors.
- **Aliased-init safety**: if the caller passes the
  authority's own `identities` ledger as the restored
  input, `init` preserves it and clears only the
  connection-scoped token table. Prevents a soft-restart
  from losing persisted identities.
- **Ledger export is read-only**: `export_ledger` validates
  before copying; a corrupt authority never exports a
  partial ledger.

## Sub-observations (not worth their own doc)

- **No explicit revoke**: there is no `revoke_token` /
  `drop_token` entry point. Tokens live for the authority
  lifetime (connection-scoped) and are cleared only on
  init-with-alias. This is by design — revoke under
  contention would reintroduce the race windows the replay
  table was built to foreclose. Worth flagging if a future
  task needs mid-connection token eviction.
- **No TTL**: tokens have no expiry other than connection
  end. `BLUEWAKE_COOP_RUNTIME_BIRTH_TOKEN_CAPACITY` is
  pinned to the identity capacity so both saturate
  together; if token capacity ever grows past identity
  capacity a leak becomes possible.

## Fix-contract test

`tests/coop_runtime_birth_authority_cleared_test.py` is a
drift-pinner that catches regressions in:

- The seven-variant result enum (if any variant is deleted
  or two variants are collapsed, the test fails).
- The `ledger_is_valid` call before every `grant` and
  before `export`.
- The out-pointer zeroing at `grant` entry (so a failure
  return never leaks caller-visible state).
- The `uint32_t next_ordinal` type and the `> UINT16_MAX`
  check.
- The capacity co-bound (`TOKEN_CAPACITY ==
  SESSION_RUNTIME_IDENTITY_CAPACITY`).

## Related

- `COOP_PIG_FEED_TXN_CLEARED_2026-12-04.md` — the
  in-tree tri-state-API template; this file matches the
  same shape independently.
- `COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`
  — the server-side counter-example whose fix lane this
  file already demonstrates.
- `COOP_ACTOR_BIRTH_TICKETS_CLEARED_2026-12-04.md` — the
  actor-birth tickets table this authority feeds into.
- `COOP_SESSION_STORE_DECODE_CLEARED_2026-12-04.md` —
  persistence of the identity ledger this authority exports.

## Status

Captured from an audit on 2026-12-04. No change needed.
