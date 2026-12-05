# Co-op client worker wedges on stale server frame — 2026-12-03

## Finding

A late / out-of-sequence server reply permanently wedges
`coop_client.c`'s worker loop without triggering the reconnect
path that already exists immediately below the wedge site.

## Where the bug lives

`runtime/host/src/coop_client.c:1737–1778`.

The exchange gate:

```c
const bool transport_ok = !test_forced_disconnect
                       && local_encoding_ok
                       && actor_poll_sent
                       && events_sent
                       && send_all(...)
                       && recv_complete_frame(...);
const bool valid_snapshot = transport_ok
                         && snapshot.frame == g_next_frame;
if (!valid_snapshot) {
    ...
    if (transport_ok) {
        atomic_store_explicit(&g_worker_failed, true,
                              memory_order_release);
        fprintf(stderr, "[coop] %s\n", g_exchange_error);
        break;              /* exits the worker loop */
    }
    /* !transport_ok path at 1779+ performs shutdown / reconnect */
}
```

The `!transport_ok` branch at line 1779+ performs
`shutdown(SD_BOTH)`, `close_socket(...)`,
`reconnect_client_transport()`, and resumes. The comment there
makes the design intent explicit: dirty-transport cases are
handled by reconnect.

The `transport_ok && !valid_snapshot` branch at line 1773–1777
does NOT do this. It only sets `g_worker_failed = true`, prints
the error, and breaks out of the worker loop. There is no retry
and no reconnect, even though the server is still reachable.

## Failure scenario

Any of:

- A late server reply whose `snapshot.frame` is from the previous
  exchange.
- A server that briefly rewinds its frame counter after its own
  crash-recovery (within the chain-of-custody semantics the
  session store supports).
- A one-off framing glitch where the receiver reassembled a stale
  frame payload into a syntactically-valid snapshot.

Visible symptom: local play continues (the server is still
reachable), remote players freeze (the client worker is dead),
"reconnect" never fires. Only a game restart recovers.

## Fix sketch — not applied

Replace the `break` at line 1773–1777 with the same sequence the
`!transport_ok` branch already uses at 1779+:

```c
if (transport_ok) {
    fprintf(stderr, "[coop] %s\n", g_exchange_error);
    shutdown(g_client_socket, SD_BOTH);
    close_socket(g_client_socket);
    g_client_socket = INVALID_SOCKET;
    if (!reconnect_client_transport()) {
        atomic_store_explicit(&g_worker_failed, true,
                              memory_order_release);
        break;
    }
    continue;
}
```

The `g_worker_failed` latch is the last-resort path when the
reconnect itself fails. The success path should reuse the
existing reconnect logic without a new env gate — no behaviour
change on a successful run; strict improvement on a stale frame.

## Not relevant to this finding

- The exchange path is TCP (`shutdown SD_BOTH`), so UDP-style
  packet loss is not a concern here.
- `g_slot` can't drift silently across a reconnect: the server
  rejects a slot mismatch on the next HELLO and the client's
  `g_client_hello.slot` is a single source of truth.

## Shipping lane

RecompCore (runtime change). `runtime/host/src/coop_client.c` is
part of the shared runtime, so the PR lands in
`chrissotraidis/RecompCore` → `bluewake-next`; BlueWake pins the
new commit.

## Prerequisites before coding

- A short two-client session with `BLUEWAKE_COOP_PROFILE_EXCHANGE=1`
  that produces a `[coop] ...` stderr line whose message naming
  would narrow which of the three scenarios (late reply, rewound
  counter, framing glitch) triggers in the field. The exchange
  profile's `lock_miss` counter may also move when this fires.
- The regression test (source-pattern) is a short check that the
  `transport_ok && !valid_snapshot` branch calls a
  `reconnect_client_transport` or equivalent helper, not a bare
  `break;` — shipped this tick as a companion to this doc.

## Status

Captured from a fork audit on 2026-12-03. No code change yet.
