# Co-op protocol decode partial-write-on-error — 2026-12-03

## Finding

`bluewake_coop_decode_frame` at
`runtime/host/src/coop_protocol.c:4440` writes field-by-field into
`*frame_out` as it walks the packet, and bails with `return false`
at any of roughly a dozen validity checks along the way. When any
bail fires after the first few writes have already run, `*frame_out`
is left holding a mix of this-packet fields and whatever was there
before the call — never a defined full-frame state, never a
guaranteed zeroed state.

At lines 4447–4470 (the first ~30 lines of the body), decoding
runs in this order:

```c
frame_out->frame              = read_u64(...);
frame_out->simulator_sequence = read_u64(...);
for (slot ...) read_input(..., &frame_out->players[slot]);
for (slot ...) {
    if (!read_transform(..., &frame_out->transforms[slot]))
        return false;   // partial write already landed.
}
```

By the time the first `return false` on a malformed transform
fires, `frame`, `simulator_sequence`, `players[0..N-1]`, and
some of `transforms[0..k]` have been clobbered. Subsequent
`return false` sites further down the function leave even larger
partial states: pose, progress, world-object-count, world-object
array, carry report, ship snapshot, etc.

## Soft edge

Every known caller (searched 2026-12-03: server
`reconcile_actor_carry_report` and client worker-exchange sites
in `coop_client.c`) checks the return value of
`bluewake_coop_decode_frame` and discards or re-reads `frame_out`
when `false` is returned. **No caller today reads from
`*frame_out` after `false`.** The bug is latent.

But the function never documents that contract. A new caller
written against the "fills `frame_out`, returns success/failure"
shape could quite reasonably read `frame_out->players[]` after
`false` to recover "what came through before the malformed
transform" for logging or heuristic recovery — and get a
mixture of this-packet and last-call fields with no indication
of the split.

## Fix lanes

Two shapes, in order of effort:

1. **Smaller lane (chosen for this tick)**: document the
   contract. Add a comment at the function header making it
   explicit that `*frame_out` is left in an **undefined state**
   on `return false`, and that callers MUST NOT read from it
   after the function returns `false`. Lock the comment with a
   source-pattern test so a refactor cannot drop it silently.

2. **Larger lane**: decode into a local
   `BlueWakeCoopFrame stage = {0};` and only
   `memcpy(frame_out, &stage, sizeof *frame_out)` on the
   final success path. One extra stack allocation (~tens of KB,
   consider whether to heap-allocate instead), one extra
   memcpy. The function becomes crash-safe for the mis-wired
   caller described above but the shipped runtime does not
   benefit today.

## Status

The smaller fix lane ships this tick: a source-pattern test
that pins the function-header contract comment. The test
starts as a fix-contract (`@unittest.skipUnless`) because the
comment is not yet present in `runtime/host/src/coop_protocol.c`;
a RecompCore PR adding the exact comment block activates the
test.

The larger lane is left unapplied today — it is a RecompCore
change and would land as a separate concern with its own PR.

## Shipping lane

RecompCore. `runtime/host/src/coop_protocol.c` is shared runtime.
The test ships in BlueWake, pinning the eventual RecompCore
comment from BlueWake's CI.

## Status

Captured from a fork audit on 2026-12-03. No runtime code change
today; docs + fix-contract test only.
