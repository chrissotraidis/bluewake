# Co-op server carrier-handoff atomicity — root cause, 2026-12-03

## Finding

`reconcile_actor_carry_report` in `windows/src/coop_server.c` can
leave the per-actor carry authority in a torn state on a carrier
handoff when the actor's revision has saturated at `UINT32_MAX`.

The carrier-change branch at **line 6216–6241** currently runs:

1. `ownership_epoch == UINT32_MAX` check (line 6218–6220): if true,
   returns without mutating.
2. **Mutations begin**: `++authority->ownership_epoch` at line 6220.
3. Copy the new carrier's actor snapshot into `authority->actor`,
   preserving the stone's revision (line 6224–6231). If the profile
   is carryable, set `carry_prop = 1u`.
4. Call `actor_carry_authority_next_revision(authority, actor->revision)`
   at line 6232–6234. If it returns `false`, return.
5. On success, update `publisher_slot`, `publisher_kind`,
   `publisher_generation`, `publisher_revision`, `held`,
   `release_pending`, `owner_slot` (line 6235–6241).

`actor_carry_authority_next_revision` (at line 6007) returns false
when `authority->actor.revision == UINT32_MAX`. When that fires, the
function has already bumped `ownership_epoch` and replaced
`authority->actor`, but the publisher identity and ownership fields
still describe the previous carrier. The authority is torn:

- Receivers read a snapshot claiming the new carrier.
- The previous carrier's subsequent reports still pass the publisher
  check and keep overwriting the stone's pose.
- The actual new carrier can't advance the authority.

## Failure scenario

In a long session, after a particular stone's `actor.revision`
reaches `UINT32_MAX`, the first carrier handoff on that stone splits
authority. The ex-carrier silently keeps driving pose; the real
carrier's updates are refused. Visible symptom: a stone that
"teleports back" to the previous carrier's position, or appears
stuck under the ex-carrier.

Low real-world incidence (sessions must be long enough for a stone
to accumulate ~4 billion revisions), but the bug is exact.

## Fix sketch — not applied

Hoist the saturation test above any mutation:

```c
if (authority->ownership_epoch == UINT32_MAX ||
    authority->actor.revision == UINT32_MAX)
    return true;
++authority->ownership_epoch;
const uint32_t prior_revision = authority->actor.revision;
authority->actor = *actor;
authority->actor.revision = prior_revision;
if (/* profile is carryable */)
    authority->actor.carry_prop = 1u;
(void)actor_carry_authority_next_revision(authority, actor->revision);
/* existing publisher/held/owner updates follow — no longer gated */
```

Under the precondition both saturation tests now guarantee,
`actor_carry_authority_next_revision` is infallible, so the
transition is atomic.

The release-path copy at line 6263 has the same shape; the
`next_revision` failure at line 6272 can leave the same torn state
after a full actor copy. Apply the same precondition pattern.

## Where the change ships

`windows/src/coop_server.c` is the dedicated server binary, local to
BlueWake. It is not part of the RecompCore runtime. A PR against
this repo (not RecompCore) that touches only this function and
`actor_carry_authority_next_revision`'s call site is the right lane,
one concern per PR per AGENTS.md.

## Prerequisites before coding

- A dedicated-server unit test or source-pattern test that the
  pre-mutation check exists at line 6217 (today it's at line 6218
  but only checks ownership_epoch, not actor.revision).
- The `authority->actor.revision == UINT32_MAX` branch is hard to
  trigger live. The regression test lane should be a source-pattern
  test asserting that both saturation checks appear BEFORE the
  first `++authority->ownership_epoch` inside
  `reconcile_actor_carry_report`.

## Status

Captured from a fork audit on 2026-12-03. No code change yet. This
is a cold-corner bug (needs ~4 billion revisions per actor) but
exactly fixable, and the fix has no runtime cost on the hot path.
