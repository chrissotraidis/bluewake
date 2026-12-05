# Armos terminal death replay — November 28, 2026

The retail-source audit identified Armos action 2 with modes 22–25 as its
zero-health terminal sequence. The server previously had no Armos terminal
presentation predicate, so an inactive replicated Armos could be retired
without preserving the action and pose.

The server now recognizes only a placed Armos with zero health, action 2, and
mode 22–25 as terminal presentation evidence. When actor memory disappears
before deletion is reported, inheritance copies that exact actor's verified
action, mode, animation fields, and spawn yaw into the tombstone. Armos death
is retained as a session tombstone; this change does not infer or write a save
switch.

Verification: `bluewake_coop_enemy_death_test.exe` passed. The headless server
integration regression confirmed the terminal Armos tombstone is relayed and
available to a later joining player without setting a save switch. Relevant
Python source suites passed (143 tests, 12 skipped across the selected suites).
No BlueWake game was launched. This does not verify the Armos animation or
death presentation in retail gameplay.
