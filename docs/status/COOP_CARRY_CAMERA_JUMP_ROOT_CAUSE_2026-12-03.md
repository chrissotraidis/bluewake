# Co-op carry-release camera jump — root cause, 2026-12-03

## Finding

The one-retrace camera stutter on peers after a carrier releases a
stone is not a publishing ordering bug. It is architectural.

Each retrace on the owning client:

1. `host_coop_sample_impl` reads the actor's current state at
   offsets 0x1F8 (position), 0x220 (speed), and 0x254
   (`speed_f_bits`) and publishes the snapshot.
   See `runtime/host/src/main.c:32716` for the fresh read:
   `snapshot.speed_f_bits = mem_read32(cpu, actor + 0x254u);`.
2. The retail `daThrowstone_c` / `daItem_c` Execute runs AFTER
   sampling and writes the release velocity into 0x254.

So the first post-release snapshot legitimately ships with the
pre-throw `speed_f` (often 0), and the throw velocity only appears
one retrace later. This is exactly one tick of peer camera stutter.

## Why the publish side cannot cleanly fix it

Re-ordering sample-vs-Execute would move the sample point for every
actor in the frame, not just carryables. That changes the observed
retrace for ships, bombs, remote enemies, and every placed actor in
scope, and would invalidate the existing exchange-perf numbers.

The release-latch trace block at `main.c:32591–32602` observes
`held_process_id` dropping to 0 and emits `owner-post-release`, but
it intentionally writes nothing to the actor — the retail Execute is
still the authority for that field.

## Proposed peer-side one-retrace smoothing

In the remote carryable / throwstone pose-apply path, when ALL of
these are true in a given incoming snapshot:

- `held_process` was non-zero in the previous snapshot and is zero
  in the incoming one (just-released).
- `speed_f_bits == 0` in the incoming snapshot.
- The position delta over one retrace period is non-trivial (say
  `|pos_new - pos_prev| > ε` where ε is the usual position-noise
  floor the pose smoother already uses).

Then for that single retrace, derive a synthetic `speed_f` as
`|pos_new - pos_prev| / retrace_period` and feed it into whatever
camera-follow input or audio-cue input consumes `speed_f_bits` on
this peer. Do not write it back into the authoritative snapshot or
into guest memory; keep it as a peer-local one-retrace adjustment.

On the next retrace the authoritative snapshot already carries the
real throw velocity and the smoother turns itself off.

## Prerequisites before coding this

- A carry-trace log pair (one from the thrower, one from a watcher)
  that confirms the one-retrace gap is what the peer sees. The
  runbook's carry session produces exactly this.
- The `owner-post-release` trace already captures the needed
  evidence: a line where `held-process cleared=1 speedF=0.00` with a
  moving position between retraces.
- A guard env var (e.g. `BLUEWAKE_COOP_CARRY_CAMERA_SMOOTHING=1`)
  so the shipped binary's default behaviour cannot regress.

## Scope

This finding does not require a protocol-version bump or a server
change; the smoothing is entirely peer-local. The test contract that
will lock it in once implemented:

- A source-pattern test asserting the env var is read and
  three-state-cached in the same shape as the other opt-in profilers.
- A source-pattern test asserting the smoothing block appears inside
  the remote carryable pose-apply, after the pose has been applied
  but before any camera-follow consumer reads `speed_f`.
- The test asserts no mem_write to the guest actor at 0x254 inside
  the smoothing block.

## Status

Captured from a fork audit on 2026-12-03. No code change yet, by
design: the loop's running task constraint is to add no runtime code
behind no gate, and the carry session has not yet produced evidence
that the one-retrace gap is what the player perceives as the jump.
