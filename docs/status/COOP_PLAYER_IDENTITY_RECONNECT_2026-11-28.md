# Stable player identity for reconnect authorization — 2026-11-28

## Change

Each local player slot now has a persistent 16-byte identity generated with the
OS cryptographic random source and stored under the existing BlueWake co-op
user-data directory. The Windows player startup path loads this identity and
sends it in the protocol 141 hello packet. Simulator hellos carry no player
identity.

The server stores the identity beside its pending key reward and keyed-door
spend authorizations. A reconnect from the same identity retains an unconsumed
authorization. If that slot has pending key authorization and a different
identity tries to join, admission rejects it. When a slot has no pending key
authorization, a different identity can claim it and stale key state is
cleared. This preserves free slot reuse without transferring a pending spend.

Session-store version 24 persists the identity rows. Older versions decode
with zero identities; pending key authorization restored from those versions
is discarded the first time that slot is claimed, since its owner cannot be
verified.

## Verification

- Client API test: stable per-slot identity reload and slot isolation passed;
  malformed/zero identity files are rejected.
- Session-store test: v24 identity round-trip and v23 migration passed.
- Protocol test: protocol 141 hello identity round-trip and all reject-reason
  encodings passed, including the new identity-mismatch reason.
- Chest/key/door server integration: same-player reconnect completes the
  pending spend; a different identity is rejected. Passed.
- Focused protocol, session-store, persistence, boat-ownership and
  chest/key/door CTests passed (5/5).
- A same-player key spend now survives a process restart: the pending spend is
  identity-bound, its canonical pre-spend count restores the first fresh
  sample's baseline, and the debit plus receipt consumption are checkpointed
  before the server replies. If checkpointing fails, the client is dropped
  without acknowledgment; the prior atomic store can safely retry the spend.
- Teammates' key counts can advance to the exact verified canonical value
  without minting another reward. Counts above canonical still require a
  one-shot verified chest receipt.
- Chest/key/door integration exercises a forced checkpoint failure, restart,
  same-identity recovery, different-identity rejection, duplicate/stale
  sequence rejection, and consumed-receipt persistence. It passes.
- Boat ownership and chest/key/door focused CTests pass (2/2). The full
  headless server integration executable exits 0 with 137 PASS markers.
- No game was launched. This does not verify visual room transitions or
  multiplayer rendering.

## Package status

The ZIP at
`outputs/New folder/BlueWake-0.11.0-Coop-TestBuild-20261128.zip` contains the
rebuilt production server and matching build metadata. Its full 7-Zip CRC
check passed; it has 471 unique entries with no duplicate paths. The client
hash is unchanged and still matches the local build.

- Client SHA256:
  `07796D6F9ED636FD0A7DC4130550C4DDBF8053734AC369A4864FBF17133C41AE`
- Server SHA256:
  `85BB96F50D45ABAC50DC3E07203C2E3D80EBF4436587214B58AFC115BEB33526`

The ZIP is still an experimental test build. Its tests do not establish visual
room transitions, four-PC gameplay, or the boat-rider model appearance.
