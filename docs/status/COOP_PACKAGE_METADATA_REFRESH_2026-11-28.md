# Co-op package metadata refresh — November 28, 2026

## Finding and correction

The local test ZIP contained the same client and server binaries as the current
Windows build, but its embedded `BUILD-INFO.txt` listed hashes from an older
build. The package metadata was misleading even though the packaged binaries
were current. Rewrote that entry to identify the current client/server hashes
and to state the remaining gameplay verification limits.

## Verification

- Streamed all 471 ZIP entries through CRC verification; no duplicate paths.
- Confirmed the archive contains the ISO, translated game module, dedicated
  server launcher, and all four player launchers.
- Hashed the client and server directly from the refreshed ZIP and matched
  both against the local build and the embedded `BUILD-INFO.txt` values.
- Client SHA-256:
  `1816CB0AC247EA35889C46AAABC5F988182692DD0DC820A579EEE99E1D105591`
- Server SHA-256:
  `F07D5D2A21FED4B7BC4E5727C44EFECA9B46A627B16024418A77F0837A2ED97C`
- ZIP SHA-256:
  `9DCABE88DE013603212D2BBCEF75E11BD2CA5596D9620A4F8CB036C190D6D7A6`
- No game was launched.
- Rebuilt the absent registered test executables and ran the co-op CTest group:
  **45/45 passed**. The first invocation had 31 tests marked `Not Run` because
  their executables had previously been removed during cleanup; those were
  build-artifact absences, not test failures. The complete rerun passed.
- After recording the result, moved 92 generated test/helper executables and
  three CTest result files (about 10.2 MiB) from the local build tree to
  Recycle Bin, following the requested cleanup practice. Source and packaged
  game files were not moved. Emptying Recycle Bin is required to reclaim space.

## Follow-up package refresh — November 28

Rebuilt the Windows client and dedicated server after the boat dismount draw
guard and runtime Bokoblin tombstone persistence fixes. Replaced only those
two binaries and `BUILD-INFO.txt` in the existing local test ZIP.

- ZIP: `outputs/New folder/BlueWake-0.11.0-Coop-TestBuild-20261128.zip`
- The archive has 471 unique entries; embedded client and server SHA-256 values
  match the rebuilt binaries.
- Client SHA-256:
  `640AE20DDBADABCE65DE5570810DA5092D8C846A0B5B1E8580240C5D3C97F72A`
- Server SHA-256:
  `6BEA8F47D2B881CC1716F45F6614F8EABC56A1EA524905A26163D4DF592508CA`
- ZIP SHA-256:
  `3F274A50DAE3E6B1985A827BBF56360DF4BC176FBCCF3B74CB6DDECA2C891B77`
- Focused code tests passed 9/9. No game was launched.
- The package remains experimental. Boat deformation, item visuals, door
  transitions, and multi-PC gameplay are not verified by this refresh.

## Carry capability source audit

Stone2 (the heavy boulder) reports require both Bracelet-owned and Bracelet-
equipped capability bits, plus server-observed Bracelet ownership. The local
client derives those bits from the player save and selected equipment. The
relay does not independently receive the selected equipment slot, so it
cannot verify the equipped bit itself. This is an authority-trust limitation,
not evidence that an ordinary player can bypass the retail gauntlet rule.
Gameplay still needs to confirm heavy-rock handling and remote carry visuals.

## Package status

The ZIP remains an experimental local test build. Boat-rider deformation,
carried-item visuals, and the keyed-door room transition have not been
confirmed in gameplay. The package correction fixes its identity metadata; it
does not claim those gameplay issues are solved.

## Restart-receipt and Morth update — November 28

Rebuilt the client and server after the small-key restart recovery and placed
Morth zero-health inheritance changes. Refreshed both executable entries and
`BUILD-INFO.txt` in the existing local ZIP. The metadata now states the exact
focused test coverage and keeps the remaining gameplay limitations explicit.

- ZIP: `outputs/New folder/BlueWake-0.11.0-Coop-TestBuild-20261128.zip`
- 471 unique entries; no duplicate paths.
- Client SHA-256:
  `88E8F657666BE410E1CE86CC6F44A40BD6788C142560E0BB5DE2EBEEB8BE9B15`
- Server SHA-256:
  `346564633CF2CD49A261315BE954BF1E24296F24E3E2CF21B79DCBDB841DA4B6`
- Translated module SHA-256:
  `9A4E73D033DD32E04A9BB0705C6831BFB7D0A24E1B2C7547DB07E2F839294FF6`
- ZIP SHA-256:
  `19247C4EAECF1763E619219B5691905B451576FAE846E97593B2A6A5AC2BEF08`
- Seven focused CTest targets passed, covering progress, session-store,
  pickup receipts, restart persistence, enemy death, unlisted death-switch
  tombstones, and item-carrier authority; enemy snapshot source checks passed
  28/28. No game was launched.
- The staged package directory's executables were synchronized with the build.
  Full boat, carried-item, door-transition, enemy-presentation, and multi-PC
  gameplay verification remains open.
