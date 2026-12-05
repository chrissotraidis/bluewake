# Carried pickup reservation across a room change — November 28

## Source issue

When the authoritative carry report confirms a physical `ITEM` is held, the
server cancels any pending synthetic pickup reservation. The actor snapshot
uses Link's current room because the held item may retain a stale room byte.
The old cancellation routine also required that current room to match the
reservation's room. A carry report arriving after a room transition could
therefore leave the old reservation and pending commit behind.

## Change

Cancellation now finds a unique uncommitted reservation by actor entity ID and
stage, then clears its pending commit using the reservation's stored room.
Committed award receipts remain intact. If multiple eligible reservations for
the same actor/stage exist in different rooms, cancellation fails closed rather
than choosing one. Ordinary pickup and receipt validation remain room-scoped.

## Verification and limits

- The focused world-pickup receipt test passed, including the room-change case,
  original-room pending-commit removal, unrelated committed-receipt
  preservation, and ambiguous-match rejection.
- Item carrier source checks passed 20/20.
- `BlueWake.exe` and `BlueWakeServer.exe` rebuilt successfully.
- The updated 0.11.0 ZIP passed full 7-Zip CRC verification; it has 471 unique
  entries and embedded client/server hashes matching the build.
- No game was launched. The fix is verified at the world-state unit and server
  compile/source levels, not through gameplay or multi-PC testing.
