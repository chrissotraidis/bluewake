# Co-op simulator stale actor leak on zero-publish — 2026-12-03

## Finding

`bluewake_coop_simulator_publish_actors` at
`runtime/host/src/coop_client.c:2317-2322` wraps the global
state write behind an `if (actor_count != 0u)` gate:

```c
mailbox_lock();
if (actor_count != 0u) {
    g_simulator_outgoing_actor_count = actor_count;
    memcpy(g_simulator_outgoing_actors, actors,
           (size_t)actor_count * sizeof(g_simulator_outgoing_actors[0]));
}
mailbox_unlock();
```

A caller that publishes `actor_count == 0` (every actor just
despawned — room transition, cutscene start, death, Wind
Waker → Great Sea seam) hits the gate, skips the assignment,
and leaves `g_simulator_outgoing_actor_count` at the prior
frame's N with `g_simulator_outgoing_actors[0..N]` still
holding the prior frame's snapshots.

Contrast `bluewake_coop_simulator_publish_boat_owner` on line
2328-2335: that writer assigns `g_simulator_boat_owner_player`
unconditionally, so the zero-value publish works there. The
two publishers have different idioms; the actors publisher
has the bug.

## Mechanism

The simulator worker at `coop_client.c:1041-1048` reads these
globals under the mailbox lock:

```c
mailbox_lock();
actor_count = g_simulator_outgoing_actor_count;
if (actor_count != 0u)
    memcpy(actors, g_simulator_outgoing_actors, ...);
mailbox_unlock();
simulator_poll_socket(g_simulator_next_sequence, actors,
                      actor_count, ...);
```

So it ships the stale N actors to the server as if they were
still live. The server sees phantom actors for the scene the
game just left — snapshot ownership, replication state, and
authority rows all attach to the prior scene's actor_ids in
the new scene. Observable at the simulator worker's 30 Hz
period until the next non-zero publish lands.

## Soft edge

The window is bounded by how quickly the game thread produces
a non-zero publish after transitioning. In most retail scene
transitions a fresh populated frame lands within 1-2 game
ticks, so the leak window is usually brief. But any
transition where the new scene is slow to populate, or that
sits on a zero-actor frame for several retraces (indoor
dungeon load, cutscene prelude), extends the window.

## Fix lane

Move the count assignment outside the `if`:

```c
mailbox_lock();
g_simulator_outgoing_actor_count = actor_count;
if (actor_count != 0u)
    memcpy(g_simulator_outgoing_actors, actors,
           (size_t)actor_count * sizeof(g_simulator_outgoing_actors[0]));
mailbox_unlock();
```

This matches the idiom used by
`bluewake_coop_simulator_publish_boat_owner` and leaves the
memcpy gated only on the "no data to copy" case, not on the
"state to publish" case.

## Shipping lane

RecompCore. `coop_client.c` is shared runtime.

## Status

Captured from a fork audit on 2026-12-03. No runtime code
change today; doc + fix-contract test.
