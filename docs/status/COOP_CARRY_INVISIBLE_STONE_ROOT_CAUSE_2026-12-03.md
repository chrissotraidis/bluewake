# Co-op invisible DRC stone on peers — root cause, 2026-12-03

## Finding

The retail `daThrowstone_c::_draw` skips model submission unless the
global save-event bit at `0x803C522Fu & 0x10u` is set (byte 0x0310,
bit 4). The co-op fork latches this bit for peers inside
`host_coop_remote_carryable_visual_refresh_begin`, but the latch
block sits BELOW the function's wide validity-guard chain. The chain
returns early on any of:

- `host_coop_guest_address(cpu, actor, actor_span)` failing — the
  stone's guest memory window is not yet mapped on this peer.
- `mem_read16(cpu, actor + 0x0Eu) != snapshot->profile_name` — the
  actor slot exists but has not been fully initialised to a
  THROWSTONE.
- `g_coop_guest_call_stage != COOP_GUEST_CALL_IDLE` — any pending
  guest call this retrace, including the bomb/item matrix calls from
  other actors.
- `snapshot->active == 0u` or actor-span overflow.

Every one of those conditions is transiently true during the first
retraces after a remote carrier starts walking around with a stone.

The latch write is a one-time `event_flags | 0x10u`; if the first few
retraces all hit one of those guards, the bit is never written at
all. The peer's `daThrowstone_c::_draw` then permanently skips model
submission, and the stone stays invisible for the rest of the
session.

## Where the code lives

- `runtime/host/src/main.c:19586` —
  `host_coop_remote_carryable_visual_refresh_begin` opens.
- `runtime/host/src/main.c:19640–19651` — the wide guard chain that
  can return early.
- `runtime/host/src/main.c:19680–19690` — the 0x0310 latch block,
  gated by `remote_carrier && profile == DRC_STONE_PROFILE`.

The latch block's own conditions already cover the gameplay-progress
preconditions: a snapshot exists, it is a remote carrier, and the
profile is DRC_STONE. It does not need the guest-memory validity
checks because the retail draw-skip test is a *global* event flag
read; actor-span and ship-sized memory checks are irrelevant to it.

## Fix sketch (not applied — runtime change goes via RecompCore)

Hoist the 19680–19690 block above the guard chain. Keep only:

```c
if (remote_carrier && snapshot != NULL &&
    !g_coop_simulator_mode && g_coop_enabled &&
    local_slot < BLUEWAKE_COOP_PLAYERS &&
    snapshot->profile_name == BLUEWAKE_COOP_DRC_STONE_PROFILE) {
    const u32 throwstone_event_byte = 0x803C522Fu;
    if (host_coop_guest_address(cpu, throwstone_event_byte, 1u)) {
        const u8 event_flags =
            host_coop_progress_read8(cpu, throwstone_event_byte);
        if ((event_flags & 0x10u) == 0u)
            mem_write8(cpu, throwstone_event_byte,
                       (u8)(event_flags | 0x10u));
    }
}
```

Then continue returning on the wider guard chain for the matrix
rebuild steps below, which do need valid guest memory. This keeps
the latch idempotent (already guarded by the `== 0u` check) and
removes its dependency on the stone's own actor memory being ready.

## Where the change ships

Per AGENTS.md this is a RecompCore change, not BlueWake. The
RecompCore branch would be `bluewake-next`; after landing there,
BlueWake pins the new commit.

## Prerequisites before coding

- A carry-trace log pair from P1 (thrower) and P2 (watcher) that
  shows the 0x0310 bit is still 0 on P2 even while the authority
  frame fires on P1. The runbook's `[coop-carry-cull]
  remote-drcstone-draw-state ... event0310=0` line would show this
  directly.
- A regression test (source-pattern): assert the 0x0310 latch block
  appears BEFORE any `host_coop_guest_address(cpu, actor, actor_span)`
  check in the function, so a future refactor cannot regress the
  ordering. Pin the test on the function `host_coop_remote_carryable_visual_refresh_begin`.
- An env guard is not necessary here because the write is itself
  idempotent and matches what retail does when the player completes
  the triggering gameplay event; this is a repair of the mirror on a
  peer that never saw the original event.

## Status

Captured from a fork audit on 2026-12-03. No code change yet. This
is the strongest code-readable candidate for the "invisible stone on
P2" symptom — stronger than the pose/matrix path, because this one
can lock in a permanent invisible state.
