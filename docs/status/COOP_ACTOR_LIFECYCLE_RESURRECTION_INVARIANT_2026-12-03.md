# Co-op actor-lifecycle resurrection invariant — 2026-12-03

## Finding

`bluewake_coop_actor_revision_update` at
`runtime/host/src/coop_actor_lifecycle.c:1400` allows a
same-revision tombstone → live transition when the local "new
incarnation" evidence is a different guest-memory pointer.

At lines 1446–1448:

```c
if (entry->active == 0u && active == 1u &&
    guest_actor != entry->guest_actor)
    goto accept_revision;
return false;
```

The comment at 1440–1445 documents the intent: when a death is
stamped with the next retrace's revision and the actor respawns
on that same retrace, the live snapshot can legitimately share
the tombstone's revision. The `guest_actor != entry->guest_actor`
check is the local evidence of a new incarnation.

## Soft edge

The guard depends on an implicit assumption about the retail
guest allocator: **it does not recycle the just-freed guest-
memory slot on the same retrace for a new runtime-spawned actor
that happens to reuse the same actor_id signature** (stage, room,
profile, parameters, spawn-pos).

If the allocator ever did recycle that fast, the guard `guest_actor
!= entry->guest_actor` would be false for a legitimate new
incarnation, the resurrection would be refused, and the new actor
would be silently invisible to peers until its next retrace bumped
the revision.

Today there is no test pinning this assumption. The assumption is
not wrong — `bluewake_coop_runtime_identity_forget` at
`main.c:16285` is called on deletion and normally rotates the
tracker before any same-retrace respawn — but nothing in CI tells
a future refactor that the `guest_actor != entry->guest_actor`
guard is load-bearing.

## Status — not a bug today, but a hidden invariant

The function is behaving correctly under the current allocator
semantics. The deliverable here is **making the invariant
visible**:

1. A root-cause doc (this file) explaining what the guard is
   doing and what breaks if it goes away.
2. A source-pattern test (shipped this tick) that pins the
   current guard shape so a refactor that drops the
   `guest_actor != entry->guest_actor` check has to update the
   doc deliberately, not silently.

If live play later surfaces a hang-in-tombstone-after-respawn
symptom (which would be a failure of the implicit allocator
assumption), the fix lane is one of:

- Track `runtime_created` explicitly in the entry so the "new
  incarnation" signal does not depend on a guest-pointer
  comparison.
- Have the deletion path rotate the tracker eagerly in the same
  retrace rather than only on identity-forget.

Both are RecompCore changes.

## Shipping lane

RecompCore. `runtime/host/src/coop_actor_lifecycle.c` is part of
the shared runtime.

## Status

Captured from a fork audit on 2026-12-03. No code change today.
