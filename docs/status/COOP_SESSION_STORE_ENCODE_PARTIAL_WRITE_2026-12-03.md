# Co-op session-store encoder partial-write-on-error — 2026-12-03

## Finding

`bluewake_coop_session_store_encode_with_runtime_rewards` at
`runtime/host/src/coop_session_store.c:1148-1322` is the write-side
sibling of the frame-decoder partial-write finding. It validates
inputs up front, streams payload bytes into `output[STORE_HEADER_SIZE..]`
via `put_bytes`, and only evaluates whether the write succeeded
(and whether to stamp the header) at the end:

```c
if (!w.ok || w.offset > BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES ||
    w.offset - STORE_HEADER_SIZE > UINT32_MAX ||
    (output != NULL && capacity < w.offset)) return 0u;  // 1298-1300
```

`StoreWriter::put_bytes` (line 80) short-circuits with
`w->ok = false` the moment `n > w->capacity - w->offset`, but
earlier `put_bytes` calls in the same encode have already
written their payload bytes into the output buffer. The header
bytes 0..23 (magic / version / payload length / CRC) are
stamped only after the gate above passes.

So on a `0u` return, `output[0..STORE_HEADER_SIZE)` holds
whatever the caller passed in, and
`output[STORE_HEADER_SIZE..w.offset)` holds this-call's
half-serialized payload — payload bytes with no magic, no
version, no CRC, no stage/world counts.

## Soft edge

Known callers today always pass a full-size buffer
(`capacity >= bluewake_coop_session_store_max_size()`), and
`_decode` rejects missing magic, so the partial bytes are
unobservable in the normal flow. The bug is latent: it costs
nothing today, but a caller that persists or logs the output
buffer on a `0u` return (a server that snapshots the slot before
calling for diagnostic reasons, say) would record partial state
and consume it later.

## Fix lane

Same documentation-contract lane as the frame-decoder sibling
(`COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md`): document
at the function header that **`output[0..capacity)` is left in
an undefined state on `0u` return**, and callers MUST NOT
read from it or persist it after `0u`.

Larger lane: the function already supports `output == NULL`
sizing. A caller could do a sizing pass first, confirm
`capacity >= needed`, then do the real encode — but that
requires changing every caller. Not worth it today.

## Related

- `COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md`.
- `COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md`.

Same anti-pattern, now covered on the session-store write side.

## Shipping lane

RecompCore.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; doc + fix-contract test.
