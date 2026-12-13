# BlueWake 0.14.0 release record

The record for 0.14.0: what it contains, the exact artifacts, and every check with its status. Previous release:
[0.13.0](RELEASE_0.13.0.md), December 1. Only Chris publishes.

On December 13, 2026, Chris confirmed `884b1d8dc137cf36ab14db37888144c980e230f2` as the replacement freeze for build 16.
[BlueWake 0.14.0](https://github.com/chrissotraidis/bluewake/releases/tag/v0.14.0) was published
on December 13 at 05:01 UTC. The public tag matches the freeze and all six downloads were verified.
Both PadMint player checks passed, including the public build from an empty folder.

The original freeze `e90ebaca3e116cffa70ce5fb9b1280998b260371` (#700) is the candidate's only parent.
The complete diff matches [#703](https://github.com/chrissotraidis/bluewake/pull/703) byte for byte.
It prepares the Clear label before Swap resets the keyboard conflict in `input_remap.h`.
Both dependency pins and the Mac build use the RecompCore revision below. The Picto Box change
(#342, RecompCore `fe742392ce`) on main is outside this freeze.

## The release

| | |
| --- | --- |
| Version | 0.14.0, build 16 (`version.json`) |
| Release commit | `884b1d8dc137cf36ab14db37888144c980e230f2` |
| RecompCore | `a91a816ad76cd02115311f56d551ac324c741a14`: RecompCore#73's head, on `bluewake-next` after RecompCore#70 (patch 0222: drop held presents before ImGui and RmlUi shut down, #656) |
| Previous release | 0.13.0, December 1 (`c4167ab7`) |

## Artifacts

| Artifact | SHA-256 | Where it comes from | Content gate |
| --- | --- | --- | --- |
| `BlueWake-v0.14.0-ios-unsigned.ipa` | `60c670ed27c7131c7726a574776375190942fc314c1342bee986ec5d671ec295` | M3 Max, Xcode 27.2, fresh output folder and detached checkout. App-only provenance names `884b1d8d` for source and packaging, unmodified, no translated code | Both passed |
| `BlueWake-v0.14.0-source.zip` | `d3329d33ca145611c18d0281adfd2969babacb3613bfbfc5295188ba0c2fa4ef` | Git archive of `884b1d8d` with prefix `bluewake-0.14.0/`. ZIP comment matches the full commit | Both passed (11 address-named functions) |
| `BlueWake-v0.14.0-padmint.json` | `f9dcb0d04324e1fa94bb2e2aceb27f78c90f21e9cc6bff15711922275e7b5195` | Byte-identical to the checkout, the draft and v0.13.0 | Both passed |
| `BlueWake-v0.14.0-windows-x64.zip` | `ddce4f40d325e15ea07db537a9b109006ef9447af31b052bd9965aa22f1f703c` | CHRIS-MINI, Windows 11, clean `884b1d8d` per [#704](https://github.com/chrissotraidis/bluewake/pull/704). Verified embedded source commit and clean flag | Both exited 1 solely for the permitted `containsTranslatedGameCode: true` |
| `BlueWake-v0.14.0-linux-x86_64.AppImage` | `579f94923b6d69a4a546f474f4bf9efe386121071b70997e6835d6fb5d1950c6` | Native WSL, clang 22.1.8, `884b1d8d` per #704. GLIBC 2.38 maximum, headless title reached | Both passed on the AppImage. See unpacked results below |
| `SHA256SUMS` | `f5677c477b49cfce3e47b56ae814aa860a040930702680a5279fb572600b5f2b` | Five downloads from the draft | Both passed |

Both checks mean the maintainer's `check_public_assets.sh` and PadMint `audit` on the M3 Max.
The downloaded desktop hashes match [#704](https://github.com/chrissotraidis/bluewake/pull/704).
After extraction with 7zz, both tools passed 44 regular files and flagged only the translated
`usr/bin/gGZLE01_recomp.so` (708 address-named symbols, limit 50), as in [0.13.0](RELEASE_0.13.0.md).
All 708 matches of the gate's translated-function pattern were `func_` names in the ELF
symbol string table (`.strtab`). This is the translated game code allowed in the desktop builds.
Both unpacked scans exited 1. Neither reported any other finding.

## What it contains

Changes through #700 since `v0.13.0` (`c4167ab7`), plus #703. Desktop results in [#704](https://github.com/chrissotraidis/bluewake/pull/704) distinguish original build 16 checks from reruns on the replacement freeze.

| Change | Issue | Ships to | Checked | Not checked by hand |
| --- | --- | --- | --- | --- |
| **Settings menu in Wind Waker's style, drawn in code** (#618; Maxlemoar) | | Windows, Mac, Linux | Mac offscreen + scripted keyboard/controller/mouse in-game pass (Maxlemoar); Mac host build & unit tests (`f60b9111`) | Physical controller / human play on Windows |
| **Mods › HUD: hide each corner, Map only minimap, Dynamic HUD** (#695; pdale-boop) | #675 | Every platform (Better Wind Waker; all shown / Dynamic off by default) | Windows/Linux/Mac builds and settings tests. Windows corner and fade captures (#704) | |
| **Render resolution: 5x, 6x and 8x** (#680; Chris) | #544 | Every platform (default unchanged: Window) | Settings table/file tests; Mac host build. 5x rendered on the candidate | 6x/8x rendering on Windows |
| **Art fixes for flags, banners and capes (testing)** (#584; pdale-boop) | #545 | Every platform (Config › Fixes, off by default; `moduleart` mod) | Windows rendered warps (pdale-boop: cannon boat flag & Phantom Ganon cape fixed; others pixel-identical) | Barrels, caped Darknut, Forsaken Fortress flags, goal flag on screen |
| **Full keyboard remapping with Swap/Clear conflict handling & single-button invalid clear** (#686, #692, #703; Chris) | #683 | Windows, Mac, Linux | `bluewake_input_remap_test`, `bluewake_settings_state_test`, `bluewake_settings_file_test`, `bluewake_settings_table_test` on Mac and Windows/Linux CI. Windows Swap, Clear, persistence and Reset passed on the candidate (#704) | |
| **Controller save-state hotkeys: hold Back + X (save) or Y (load)** (#687; Chris) | #357 | Windows, Mac, Linux | `bluewake_desktop_controller_test` on Mac and Windows/Linux CI | Physical controller on Windows/Mac |
| **Direct right-stick camera: clear manual-camera zoom latch after bomb throw or dialogue** (#691; Chris) | #644 | Every platform | `bluewake_settings_state_test` and Mac host build | Physical controller on Windows |
| **Texture pack menu: renderer load status (green/red/amber), loaded count first, iOS/Android parity** (#696; Chris) | #336 | Every platform | `bluewake_texture_pack_status_test` under ASan/UBSan on Mac and CI; iOS `--app-only` compile | Visual check with packs on iOS and Android (Windows results in #704) |
| **F9 full performance panel: Windows GPU/APU (DXGI + PDH) and macOS IOKit machine counters** (#697; Chris) | #535 | Windows, Mac, Linux | `bluewake_perf_monitor_platform_test` & `bluewake_perf_monitor_test` live on Apple M3 Max + Windows/Linux CI. Radeon F9 panel verified on the candidate (#704) | |
| **Quit crash fix: drop held presents before ImGui and RmlUi shut down** (#685, `RecompCore#73`; Chris) | #656 | Every platform | `bluewake_pipeline_shutdown_test` on Mac and Windows/Linux CI. Five Windows quits passed | Steam Deck |
| **RecompLauncher support: `recomplauncher.json` in Windows zip & AppImage, `RECOMPLAUNCHER_DATA` fallback** (#694; Chris) | #671 | Windows, Linux | Schema + `tests/test_recomplauncher_manifest.py` + Linux CI AppImage extraction | Live launch inside RecompLauncher on Windows |
| **Linux: add BlueWake to the Steam library for SteamOS Gaming Mode** (#626; jkoehler11) | #581 | Linux | Unit tests + SteamOS path handling (jkoehler11) | Live Steam Deck Gaming Mode launch from 0.14.0 AppImage |
| **Android: performance overlay bar (#559; jkoehler11), Mods › Import from Wind Waker HD… (#347; Chris), disc-prepare signature fix (#672; jkoehler11)** | #535 | Android (experimental own-disc build) | Android 16 ARM64 emulator (all 3,546 HD keys byte-identical to Mac baseline, JNI & process-death recovery tests, CI green) | Physical Android phone run |
| **Mac/iPhone/Linux/Windows builder improvements**: return dispatch range tests on Mac/iOS (#681; pdale-boop), skip bundled PGO profiles unreadable by older Xcode (#684; Chris), Linux x86-64/ARM64 extractor-only iOS module source prep (#698; Chris), Windows packager sibling `_deps` license lookup (#699; Chris), README SunPad layout (#679), native-entry harnesses migrated to `direct_calls_v2` (#693) | #500, #682, #179 | Builders / docs / tests | #682 confirmed by reporter; unit tests & Windows/Linux/Mac CI | |

Not in 0.14.0: #677 (Less input delay; Windows D3D12 verified Dec 11, awaiting author's rebase onto `main`), #648
(Settings menu translations; awaiting rebase after #618 + `pt-br.txt`), #342 / `RecompCore#39` (Cold-cache Picto Box;
merged after the original freeze), #551 (GXSetDrawDone overlap; awaiting decision on non-bit-identical
opt-in bar + RecompCore pin), #562 (Stage select slot filter; unmeasured draft), #690 (Co-op snapshot; marked do not
merge).

## Checks before publishing

| # | Check | Status | Evidence |
| --- | --- | --- | --- |
| 1 | Scope | Passed | Above; every new gameplay/rendering setting is off or unchanged by default (`#680`, `#695`, `#584`, `#686`/`#692`, `#687`, `#694`), with `#691` and `#685` as targeted bug fixes and `#618`/`#696`/`#697` as UI/telemetry improvements |
| 2 | Windows tasks | Two hands-on checks open | [#704](https://github.com/chrissotraidis/bluewake/pull/704) covers a–j, including 31 matching guest checkpoints. **k** Physical Back+X/Y save/load, Back alone and right-stick tilt after a bomb or dialogue. **l** Distance blur starts, arrow/D-pad increments of 0.25× from 1× to 10×. Neither was checked by hand. |
| 3 | PadMint recipe | Passed | No diff from v0.13.0. Catalog check matched macos-arm64, windows-arm64 and windows-x86_64. |
| 4 | Artifacts | Checked with desktop exceptions | See hashes and exceptions above. |
| 5 | PadMint player check with checkout | Passed | M3 Max, PadMint main `2a6de0458004f92db7fd526c8491bca6c752d2d4`, Apple Python 3.9.6, empty PadMint folder, detached `884b1d8d`, rebuilt IPA and Chris's GZLE01 disc. Full local training, iOS module build, signing and verification completed in 2 h 49 min 11 s (exit 0). The personal app stayed local. The December 11 pass (11,224 s) applies only to `e90ebaca`. |
| 6 | Player-facing text | Passed | [#706](https://github.com/chrissotraidis/bluewake/pull/706) merged after the public downloads passed. All 13 filename references match the release. Both desktop links appear in the live README. |
| 7 | `SHA256SUMS` | Passed | All five downloads matched the checked copies byte for byte. Generated the manifest from those downloads. `shasum -a 256 -c` passed 5/5 before upload and again with the downloaded manifest. GitHub digests match all six files. |
| 8 | Tag and public downloads | Passed | The remote tag points to `884b1d8dc137cf36ab14db37888144c980e230f2`. GitHub marked v0.14.0 latest. All six files returned HTTP 200 without credentials via `releases/latest/download` and matched the checked copies byte for byte. The public manifest passed 5/5. |
| 9 | Player check without checkout | Passed | December 13, M3 Max, PadMint main `94b15d2c5569c9ea869e65438fa8d49da5c902a8`, Apple Python 3.9.6, empty folder and Chris’s GZLE01 disc. PadMint selected the public v0.14.0 release at `884b1d8d`. Local training, iOS module build, signing, verification and packaging completed in 1 h 43 min 24 s (exit 0). The private build folder went to Trash. No physical device test. |
| 10 | Published catalog | Passed | The initial run on `2a6de04` missed the tagged README’s explicit HTML anchor for `#install`. [PadMint #326](https://github.com/chrissotraidis/padmint/pull/326) fixed the audit. The rerun found zero problems. The published recipe matches all three catalog hosts and is unchanged from 0.13.0. No catalog or player update was needed. |
| 11 | Reports | Pending | Review BlueWake and PadMint issues, comments and Discord reports on December 14 and around December 16. |
| 12 | Issue replies | Pending | Request confirmation on #683, #671, #644, #535 and #336. |

## Pre-freeze Mac validation (M3 Max, December 11, 2026)

- **ASan/UBSan + Apple Python 3.9.6 audit suite** on `f60b9111`: all passed (`bmg_patch_test`, `sail_steady_test`,
  `audio_dma_stereo_test`, `settings_table_test`, `settings_file_test`, `wwhd_ios_import_operation_test`,
  `texture_pack_status_test`, `native_game_math_source_test`, `native_skin_source_test`, `test_native_generator_frame`,
  `test_recomplauncher_manifest`).
- **macOS arm64 host build + unit tests**: `bluewake_host` (`BlueWake.app`) compiled cleanly; **36/36** host tests
  passed on `f60b9111`, plus `bluewake_perf_monitor_platform_test` and `bluewake_perf_monitor_test` passed live on
  Apple M3 Max after `#697` merged (`cpu="Apple M3 Max"`, `gpu="Apple M3 Max" (iokit)`, unified/shared memory live).
- **4-run Mac headless tour** (`f60b9111` host vs Dec 5 `b8bd2e4e` baseline, same module `f5786a5f...`,
  `tour-setup.bwstate`): all 5 stops loaded in all 4 runs, `dips: none`, **all 31 guest checkpoints matched** across
  every pairing; quiet adjacent pair `-0.1%` to `+5.6%` (no regression).
- **iOS `--app-only --ipa` dry-run** on `f60b9111`: built `6.1 MB` unsigned IPA (`765/765` steps, Xcode 27.2) in
  1m21s; passed `scripts/release/check_public_assets.sh` and PadMint `audit`.
