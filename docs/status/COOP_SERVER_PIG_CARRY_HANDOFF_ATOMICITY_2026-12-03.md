# Co-op server pig-carry handoff atomicity — 2026-12-03

## Finding

`reconcile_pig_carry_report` at
`windows/src/coop_server.c:5953-5979` writes five fields of a
`PigCarryAuthority` in sequence and bails with `return true` in
the middle when the revision counter saturates at
`UINT32_MAX`. On that bail, the shard is left with a torn
authority record.

## Mechanism

On the `authority != NULL && authority->held == 0u` release-
confirmation branch, the write order is:

```c
authority->owner_slot    = source_owner;      // 5961
authority->scene_epoch   = source_epoch;      // 5962
const uint32_t prior_revision = authority->actor.revision;
authority->actor         = *actor;            // 5964 — full overwrite
authority->actor.revision = prior_revision;   // 5965
if (!pig_carry_authority_next_revision(authority, actor->revision))
    return true;                              // 5967 — bail with half-written state
authority->release_pending = 0u;              // 5968
authority->publisher_slot = expected_carrier_slot;
authority->publisher_generation = publisher_generation;
authority->publisher_revision = actor->revision;
```

When `pig_carry_authority_next_revision` returns false (revision
at `UINT32_MAX`), the authority record is left in this state:

- `authority->actor` fully overwritten with the fresh actor
  (position, state flags, carrier offset, every replicated
  field).
- `authority->owner_slot` and `authority->scene_epoch` are the
  fresh source values.
- `authority->publisher_slot`, `authority->publisher_generation`,
  `authority->publisher_revision` are still the prior
  publisher's values.
- `authority->release_pending` still `1u`.

A client that reads the shard in that window sees a release
confirmation attributed to the wrong publisher.

## Soft edge

Revisions only saturate when a long-running session churns
revisions ~4 billion times. Cold corner, but also directly
fixable — the same anti-pattern is covered for actor carries
in `COOP_SERVER_CARRIER_HANDOFF_ATOMICITY_2026-12-03.md`; this
is the pig-specific sibling.

## Fix lanes

1. **Staging struct**: `PigCarryAuthority stage = *authority;`
   → modify `stage` → `if (!pig_carry_authority_next_revision(
   &stage, actor->revision)) return true;` →
   `*authority = stage;`. One extra local, one memcpy; writes
   become atomic from any peer's point of view.
2. **Precondition hoist**: add a
   `pig_carry_authority_can_next_revision(authority)` helper
   and branch on it at the top of the block so no field is
   touched when saturation would bail. Mirrors the shape that
   the actor-carry fix is expected to take.

Either lane removes the torn state. (1) is simpler; (2) is
consistent with the actor-carry sibling.

## Shipping lane

BlueWake-local. `windows/src/coop_server.c` is the server
binary this tree ships; no RecompCore change needed.

## Status

Captured from a fork audit on 2026-12-03. No code change today;
a fix-contract source-pattern test ships this tick so a fix PR
landing either lane auto-activates the pin.
