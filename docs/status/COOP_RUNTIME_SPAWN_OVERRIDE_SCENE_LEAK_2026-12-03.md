# Co-op runtime spawn-override scene leak — 2026-12-03

## Finding

`runtime/host/src/main.c:1400-1402` declares a one-shot spawn-
field override:

```c
static u32  g_coop_runtime_spawn_saved_actor;
static u8   g_coop_runtime_spawn_saved_fields[0x2Cu];   // 44 bytes
static bool g_coop_runtime_spawn_fields_overridden;
```

The snapshot path at `main.c:14122-14128` captures 44 bytes at
`saved_actor + 0x1F8u` and flips `overridden = true`. The restore
path at `main.c:14085-14091` writes those bytes back and flips
`overridden = false`.

The scene-reset block at `main.c:16619-16653` (where the identity
tracker, placed-replica identities, spawn entries, create calls,
birth tickets, and fast-untracked PIDs are all cleared) does NOT
include these three globals.

## Mechanism

The guard on the restore path at line 14086 is
`host_coop_guest_address(cpu, g_coop_runtime_spawn_saved_actor +
0x1F8u, sizeof(...))` — a host-side "address is mapped" check,
**not** an actor-identity check.

1. Snapshot runs during scene A for actor X at guest address P;
   `overridden = true`.
2. Scene A → Scene B before the restore path fires. The scene-
   reset block runs and tears down every identity-tracker state —
   but leaves `saved_actor = P`, `saved_fields[]` populated, and
   `overridden = true`.
3. The retail guest allocator in scene B recycles freed memory
   and places a fresh, unrelated actor Y at guest address P
   (routine with small-actor pool slots).
4. Next time the restore-path site fires, `host_coop_guest_
   address(..., P + 0x1F8u, 44u)` passes (memory IS mapped) and
   the code writes 44 bytes of actor X's state into actor Y at
   offset +0x1F8. That offset covers `speed_bits` /
   `position_bits` fields.
5. Downstream replication misattributes the write as actor Y's
   motion, and peers see Y snap to X's prior position/velocity.

## Soft edge

The window requires:
- An active override at scene-change moment (brief; the restore
  path usually fires within the same retrace).
- Allocator reuse of the exact guest address in the new scene
  (small, but Wind Waker's actor pool is small enough that
  reuse happens routinely).

Observable symptom would be a one-frame "ghost snap" on an
unrelated actor shortly after a scene transition. Unlikely to
be noticed without specifically looking for it.

## Fix lane

Add to the scene-reset block at `main.c:16619-16653`:

```c
g_coop_runtime_spawn_fields_overridden = false;
```

Clearing `saved_actor` and `saved_fields[]` too is optional;
the flag is the only gate.

Alternative: wrap the override trio in a helper
`host_coop_runtime_clear_pending_spawn_override(void)` and
call it from the scene-reset block. The helper also makes the
contract test easier to write.

## Shipping lane

RecompCore. `main.c` is shared runtime.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; doc + fix-contract test.
