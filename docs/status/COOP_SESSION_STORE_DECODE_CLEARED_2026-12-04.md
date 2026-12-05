# Co-op session-store decode path — cleared 2026-12-04

## Positive finding

The decode path in
`runtime/host/src/coop_session_store.c`
(`bluewake_coop_session_store_decode` → the internal
`decode_session_store_into` body at lines 1322-1737) holds
up under audit. No CRC-after-trust ordering, no bounds-check
gap, no truncation-silent-accept, no version-silent-accept.

## What was checked

- **CRC check ordering is correct.** At line 1381 the full
  payload CRC is verified against the file's CRC header
  before any `*reducer_out`/`*world_out`/`*key_auth_out`
  memset lands at line 1383. A corrupted file returns `false`
  before any out-param is touched.
- **Length-prefix bounds are enforced.** `stage_count`,
  `world_count`, and `pig_feed_count` are checked against
  `STORE_MAX_STAGES`, `STORE_MAX_WORLD`, and
  `BLUEWAKE_COOP_PIG_FEED_TXN_CAPACITY` at lines 1376-1378
  before the loop that consumes them. `payload` is checked
  for an exact header/body-size match (`payload != size -
  STORE_HEADER_SIZE`).
- **Truncation yields clean false.** `get_bytes` at
  `coop_session_store.c:104-108` sets `r->ok = false` on
  short read; the `!r.ok` checks at lines 1533, 1689, 1712
  and the terminal `if (!r.ok) return false` at line 1733
  catch a mid-body truncation. No silent half-decode past
  the cut.
- **Version handling is an intentional whitelist.** Lines
  1353-1365 accept `data[9]` values 1..24 as a strict
  whitelist (not `>= v24`), with per-field migration gates
  (`data[9] >= STORE_VERSION_N`) controlling optional fields.
  This is deliberate backward-compat, not a silent-accept
  bug.

## One sub-observation, not worth a doc of its own

After the CRC gate passes at line 1381, the decode body
starts with `memset(reducer_out, 0, ...)` at lines 1383-1388
and then streams fields with ~30 `return false` bail points.
On any mid-body bail the out-params are half-populated from
the (CRC-validated) file contents, not from the caller's
prior state.

This does violate the "false ⇒ untouched" contract that the
in-protocol decoders also violate (see
`COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md`,
`COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md`,
`COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md`).

**But the single in-tree caller at
`windows/src/coop_server.c:1003` immediately `free()`s its
heap-allocated restore struct on false and never reads any
field.** The vulnerable shape exists but has no caller that
exercises it: no game-visible blast radius today.

A publish-on-success staging refactor would still be a
cleaner contract, but is lower priority than the in-protocol
decoder findings whose out-params ARE consumed on failure. A
fix-contract test is not practical — the caller tolerates
the vulnerable shape, so a pin would fire on the current
caller behavior rather than on a real bug.

## Related

- `COOP_SESSION_STORE_ENCODE_PARTIAL_WRITE_2026-12-03.md` —
  the write-side sibling.
- `COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md`,
  `COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md`,
  `COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md` —
  the in-protocol decoder siblings whose callers DO consume
  out-params on false.

## Status

Captured from a fork audit on 2026-12-04. No change needed.
