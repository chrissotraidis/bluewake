# Durable event replay capacity — November 28, 2026

The client replay queue was capped at 64 while its durable outboxes could
expand to 144 queued events: up to 64 Beedle operations, each replaying as a
reserve plus finish event, and 16 TBOX reward receipts. On reconnect, a full
valid backlog could therefore fail setup before the client received the
server's canonical inventory/progression snapshot.

The queue capacity now derives from both outbox capacities. The bound is
checked against the `uint8_t` count range, and the C regression plus Python
source guard are registered in the Windows CTest suite.

Verification: the replay-capacity CTest and source guard passed; the rebuilt
`bluewake_coop_client_api_test` passed its reconnect and durable Beedle/pickup
receipt checks; the full Release client linked successfully. No game was
launched. This addresses a reconnect queue-capacity failure, not all
inventory/progression semantics or in-game late-join behavior.
