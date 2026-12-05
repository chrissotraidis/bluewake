# Co-op client reconnect-in-progress flag leaked on terminal failure — 2026-12-03

## Finding

Inside the `!valid_snapshot` branch of the exchange loop at
`runtime/host/src/coop_client.c:1761-1778`, the worker eagerly sets

```c
atomic_store_explicit(&g_reconnect_in_progress, true,
                      memory_order_release);  // line 1761
```

**before** deciding which of three arms it will take. Two of those
three arms `break` out of the worker loop without clearing the
flag:

- Arm 1 — `!transport_ok && !local_encoding_ok`: sets
  `g_worker_failed = true`, prints, `break;` (lines 1767–1771).
- Arm 2 — `transport_ok`: sets `g_worker_failed = true`, prints,
  `break;` (lines 1773–1777). (Covered separately by
  `COOP_CLIENT_LATE_FRAME_RECONNECT_2026-12-03.md` as a reconnect-
  path gap; this doc covers the *flag-leak* consequence that
  survives either fix of that gap.)
- Arm 3 — the reconnect path at 1783+: clears
  `g_reconnect_in_progress = false` at 1803 on reconnect failure,
  and `reconnect_client_transport` itself clears it on success.

Only arm 3 ever clears the flag. Arms 1 and 2 leave
`g_reconnect_in_progress` stuck at `true` forever after a terminal
worker failure.

## Mechanism

On the game thread, `bluewake_coop_client_exchange` at
`coop_client.c:2477` checks `g_reconnect_in_progress` first. A
stuck-true flag forces it into the "serve a local-only frame"
arm indefinitely — zeroing out every remote player every
retrace — instead of ever reaching the clean "co-op client is
disconnected" error path at line 2500.

Players stop seeing each other but get no error line, so they
keep playing on a dead worker until they notice peers frozen.
This hides what is actually a hard failure behind a silent
degrade.

## Sequence to reproduce

1. Force a local-encoding failure (arm 1) or a `transport_ok &&
   !valid_snapshot` (arm 2).
2. `bluewake_coop_client_exchange` serves local-only frames from here
   on. No `[coop]` error prints again until the player restarts
   the game.

The arm-2 gap is also covered by the late-frame reconnect doc;
both findings land in the same ~50-line block but describe
independent fix contracts — arm 2 needs a reconnect call to
replace the `break`, and both terminal `break`s (arm 1 and
arm 2) need to clear the reconnect flag before they fire.

## Fix lane

Clear the flag immediately before each terminal `break`:

```c
atomic_store_explicit(&g_reconnect_in_progress, false,
                      memory_order_release);
atomic_store_explicit(&g_worker_failed, true,
                      memory_order_release);
```

Or, equivalently, move the `g_reconnect_in_progress = true`
store down into the reconnect-attempt arm only. Both shapes
make the invariant "every terminal exit clears the flag"
textual.

## Shipping lane

RecompCore. `runtime/host/src/coop_client.c` is shared runtime.

## Status

Captured from a fork audit on 2026-12-03. No code change today.
A source-pattern fix-contract test ships this tick so a fix PR
auto-activates the pin.
