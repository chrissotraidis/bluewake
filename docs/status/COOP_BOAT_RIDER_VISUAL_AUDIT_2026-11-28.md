# Boat rider visual audit — November 28, 2026

Inspected the Link-to-boat binding scopes and remote Red Lions body/head
calculation path in `runtime/host/src/main.c`, the pure binding and visual
helpers, and their focused source/unit tests.

No source-proven arm or sail attachment defect was identified, so no runtime
behavior was changed and no speculative regression was added. Existing captured
two-client evidence records Link's displaced joint before `jointBeforeCB`, with
the callback leaving that matrix unchanged; that rules out the callback body as
the writer, but does not identify the earlier matrix-calculation writer. The
remote boat path already rejects model identity and writable-matrix-range
overlap with Link before recalculating the boat. These guards are code evidence,
not proof of correct rendered output.

Focused checks passed: `py -3.8 -m unittest tests.coop_ship_visual_source_test
tests.coop_boat_snapshot_test` (118 tests, 12 skipped). No game was launched.
The stretched-arm/sail visual remains unresolved pending evidence identifying
the Link matrix writer or a fresh gameplay trace.
