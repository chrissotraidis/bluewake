# Current local co-op package — November 28, 2026

The current package is
`outputs/New folder/BlueWake-0.11.0-Coop-TestBuild-20261128-Current.zip`.
It preserves all 471 original entries, including the game ISO, `main.dol`,
dedicated server, and four player launchers; only the client, server, and
`BUILD-INFO.txt` were refreshed.

- Client SHA-256: `F8086643F773979B601C6BA69BB79EE49234EFA7322D2E887F5A9F45B9DEF3BD`
- Server SHA-256: `F4F4C7586DC751D60A47D1F9C712D206FC10E6888744BF201A6C1F8F6273581D`
- ZIP SHA-256: `B0F849500DAA332912B11D34F85E769E62FD74A25D4F51DEF167F1EAFF3326A3`
- All 471 entries passed CRC validation; there are no duplicate paths.

On the prior candidate, 144 selected Python source tests passed (12 skipped),
along with the client API harness, replay-capacity CTest, and headless server
integrations for carry/release epoch handling, runtime carry parameter changes,
and Armos terminal-pose replay. After the Morth patch, the focused Morth source
guard passed 5/5 and rebuilt server integrations passed for the same-poll
placed Morth zero-health tombstone and late-join replay. The broad 144-test
batch was not rerun after the Morth patch. No game or multi-PC gameplay run was
performed.

The build is experimental, not gameplay-verified. Door black-void behavior,
boat rider arm/sail deformation, carried-rock visuals/camera behavior, full
enemy/item presentation, and two-PC FPS remain unresolved or unverified.
Generated test executables and symbols from the focused server run were moved
to the Recycle Bin after verification. The active source and build cache remain.
