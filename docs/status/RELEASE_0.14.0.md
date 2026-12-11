# BlueWake 0.14.0 release record

The record for 0.14.0: what it contains, the exact artifacts, and every check with its status. Previous release:
[0.13.0](RELEASE_0.13.0.md), December 1. Only Chris publishes.

**Status, December 11, 2026:** frozen as **build 16** (merge commit `e90ebaca3e116cffa70ce5fb9b1280998b260371` of #700, "Freeze 0.14.0, build 16"). The Apple-side files (`BlueWake-v0.14.0-ios-unsigned.ipa`, `BlueWake-v0.14.0-source.zip`, `BlueWake-v0.14.0-padmint.json`) are in the `v0.14.0` draft release and passed the release gate, PadMint's `audit` and its full `player-check.sh` (11,224 s, Apple Python 3.9.6, empty PadMint folder). Next: the Windows zip and the Linux AppImage on Chris's PC ([WINDOWS_BUILD_0.14.0.md](WINDOWS_BUILD_0.14.0.md)), then Mac release gate on both desktop files, `SHA256SUMS`, and Chris publishes.

## The release

| | |
| --- | --- |
| Version | 0.14.0, build 16 (`version.json`) |
| Release commit | `e90ebaca3e116cffa70ce5fb9b1280998b260371`, the merge of the freeze pull request #700 |
| RecompCore | `a91a816ad76cd02115311f56d551ac324c741a14`: RecompCore#73's head, on `bluewake-next` after RecompCore#70 (patch 0222: drop held presents before ImGui and RmlUi shut down, #656) |
| Previous release | 0.13.0, December 1 (`c4167ab7`) |

## Artifacts

| Artifact | SHA-256 | Where it comes from | Content gate |
| --- | --- | --- | --- |
| `BlueWake-v0.14.0-ios-unsigned.ipa` | `a8db9332cc7bc4f667f948a55b9a1710bad0308241b8d4bd1f19c082c852962a` | `build.sh --app-only` on the Mac into a fresh build folder from a clean detached checkout of `e90ebaca` (765 build steps, Xcode 27.2, 1m21s); its provenance names `e90ebaca`, `source_modified: false`, `containsTranslatedGameCode: false`; RecompCore `a91a816ad7` | Pass (`check_public_assets.sh`); PadMint `audit` pass (0 address-named functions) |
| `BlueWake-v0.14.0-source.zip` | `492f90a600e7aaa03029c07ea1d46b3c7e60e9d172fd6768a70246e5ec04eb31` | `git archive --format=zip --prefix=bluewake-0.14.0/` of `e90ebaca` (20 MB) | Pass (`check_public_assets.sh`); PadMint `audit` pass (11 address-named functions, as 0.12.0's and 0.13.0's) |
| `BlueWake-v0.14.0-padmint.json` | `f9dcb0d04324e1fa94bb2e2aceb27f78c90f21e9cc6bff15711922275e7b5195` | `padmint.json` at `e90ebaca`, byte for byte 0.12.0's and 0.13.0's | Pass (`check_public_assets.sh`); PadMint `audit` pass (0 address-named functions) |
| `BlueWake-v0.14.0-windows-x64.zip` | Pending ([WINDOWS_BUILD_0.14.0.md](WINDOWS_BUILD_0.14.0.md)) | Chris's PC (CHRIS-MINI), clang 22, local training, from `e90ebaca` and his own disc | Pending |
| `BlueWake-v0.14.0-linux-x86_64.AppImage` | Pending ([WINDOWS_BUILD_0.14.0.md](WINDOWS_BUILD_0.14.0.md)) | WSL with Docker on Chris's PC, the CI container (clang 22), from `e90ebaca` and the same disc | Pending |
| `SHA256SUMS` | Pending | Made from all five files downloaded back from the `v0.14.0` draft | Pending |

## What it contains

Everything merged to `main` between `v0.13.0` (`c4167ab7`) and the 0.14.0 freeze.

| Change | Issue | Ships to | Checked | Not checked by hand |
| --- | --- | --- | --- | --- |
| **Settings menu in Wind Waker's style, drawn in code** (#618; Maxlemoar) | | Windows, Mac, Linux | Mac offscreen + scripted keyboard/controller/mouse in-game pass (Maxlemoar); Mac host build & unit tests (`f60b9111`) | Physical controller / human play on Windows |
| **Mods › HUD: hide each corner, Map only minimap, Dynamic HUD** (#695; pdale-boop) | #675 | Every platform (Better Wind Waker; all shown / Dynamic off by default) | Windows/Linux/Mac builds and settings tests | Windows release build rendered pass |
| **Render resolution: 5x, 6x and 8x** (#680; Chris) | #544 | Every platform (default unchanged: Window) | Settings table/file tests; Mac host build | 5x/6x/8x rendered on Windows |
| **Art fixes for flags, banners and capes (testing)** (#584; pdale-boop) | #545 | Every platform (Config › Fixes, off by default; `moduleart` mod) | Windows rendered warps (pdale-boop: cannon boat flag & Phantom Ganon cape fixed; others pixel-identical) | Barrels, caped Darknut, Forsaken Fortress flags, goal flag on screen |
| **Full keyboard remapping with Swap/Clear conflict handling & single-button invalid clear** (#686, #692; Chris) | #683 | Windows, Mac, Linux | `bluewake_input_remap_test`, `bluewake_settings_state_test`, `bluewake_settings_file_test`, `bluewake_settings_table_test` on Mac and Windows/Linux CI | Pressed by hand on Windows |
| **Controller save-state hotkeys: hold Back + X (save) or Y (load)** (#687; Chris) | #357 | Windows, Mac, Linux | `bluewake_desktop_controller_test` on Mac and Windows/Linux CI | Physical controller on Windows/Mac |
| **Direct right-stick camera: clear manual-camera zoom latch after bomb throw or dialogue** (#691; Chris) | #644 | Every platform | `bluewake_settings_state_test` and Mac host build | Physical controller on Windows |
| **Texture pack menu: renderer load status (green/red/amber), loaded count first, iOS/Android parity** (#696; Chris) | #336 | Every platform | `bluewake_texture_pack_status_test` under ASan/UBSan on Mac and CI; iOS `--app-only` compile | Visual check with packs on Windows, iOS and Android |
| **F9 full performance panel: Windows GPU/APU (DXGI + PDH) and macOS IOKit machine counters** (#697; Chris) | #535 | Windows, Mac, Linux | `bluewake_perf_monitor_platform_test` & `bluewake_perf_monitor_test` live on Apple M3 Max + Windows/Linux CI | Visual F9 check on Chris's Radeon Windows PC |
| **Quit crash fix: drop held presents before ImGui and RmlUi shut down** (#685, `RecompCore#73`; Chris) | #656 | Every platform | `bluewake_pipeline_shutdown_test` on Mac and Windows/Linux CI | Repeated Smooth Motion quits on Steam Deck / Windows |
| **RecompLauncher support: `recomplauncher.json` in Windows zip & AppImage, `RECOMPLAUNCHER_DATA` fallback** (#694; Chris) | #671 | Windows, Linux | Schema + `tests/test_recomplauncher_manifest.py` + Linux CI AppImage extraction | Live launch inside RecompLauncher on Windows |
| **Linux: add BlueWake to the Steam library for SteamOS Gaming Mode** (#626; jkoehler11) | #581 | Linux | Unit tests + SteamOS path handling (jkoehler11) | Live Steam Deck Gaming Mode launch from 0.14.0 AppImage |
| **Android: performance overlay bar (#559; jkoehler11), Mods › Import from Wind Waker HD… (#347; Chris), disc-prepare signature fix (#672; jkoehler11)** | #535 | Android (experimental own-disc build) | Android 16 ARM64 emulator (all 3,546 HD keys byte-identical to Mac baseline, JNI & process-death recovery tests, CI green) | Physical Android phone run |
| **Mac/iPhone/Linux/Windows builder improvements**: return dispatch range tests on Mac/iOS (#681; pdale-boop), skip bundled PGO profiles unreadable by older Xcode (#684; Chris), Linux x86-64/ARM64 extractor-only iOS module source prep (#698; Chris), Windows packager sibling `_deps` license lookup (#699; Chris), README SunPad layout (#679), native-entry harnesses migrated to `direct_calls_v2` (#693) | #500, #682, #179 | Builders / docs / tests | #682 confirmed by reporter; unit tests & Windows/Linux/Mac CI | |

Not in 0.14.0: #677 (Less input delay; Windows D3D12 verified Dec 11, awaiting author's rebase onto `main`), #648
(Settings menu translations; awaiting rebase after #618 + `pt-br.txt`), #342 / `RecompCore#39` (Cold-cache Picto Box;
still draft pending Windows/Linux hardware check), #551 (GXSetDrawDone overlap; awaiting decision on non-bit-identical
opt-in bar + RecompCore pin), #562 (Stage select slot filter; unmeasured draft), #690 (Co-op snapshot; marked do not
merge).

## Checks before publishing

| # | Check | Status | Evidence |
| --- | --- | --- | --- |
| 1 | Scope | Passed | Above; every new gameplay/rendering setting is off or unchanged by default (`#680`, `#695`, `#584`, `#686`/`#692`, `#687`, `#694`), with `#691` and `#685` as targeted bug fixes and `#618`/`#696`/`#697` as UI/telemetry improvements |
| 2 | Windows tasks | Pending | [WINDOWS_BUILD_0.14.0.md](WINDOWS_BUILD_0.14.0.md) |
| 3 | What changed for PadMint | Passed | `git diff v0.13.0 HEAD -- padmint.json` is empty; `check_padmint_catalog.py`: recipe and PadMint both offer `macos-arm64`, `windows-arm64`, `windows-x86_64` |
| 4 | Artifacts | Apple/source passed; desktop pending | Above: `check_public_assets.sh` and PadMint `audit` (PadMint `origin/main` `e912d84a`, Apple Python 3.9.6) passed on `BlueWake-v0.14.0-ios-unsigned.ipa`, `BlueWake-v0.14.0-source.zip` and `BlueWake-v0.14.0-padmint.json`. All three are uploaded to the `v0.14.0` draft targeting `e90ebaca` with matching GitHub SHA-256 digests. Windows zip and Linux AppImage pending |
| 5 | PadMint player check, with the checkout | Passed | PadMint `origin/main` `e912d84a`, Apple Python 3.9.6, an empty PadMint folder, clean detached checkout of `e90ebaca`, the release IPA and Chris's GZLE01 disc: passed in `11,224 s` (`3 h 7 min`, December 11), with full local training, `923/923` iOS module steps (including `#584` `moduleart` and `#695` `hud`), signing and verification (`exit 0`). No catalog changes listed. Private personal build kept local and its temporary folder moved to the Trash |
| 6 | Player-facing text | Pending | README and guides update PR to merge after publishing |
| 7 | `SHA256SUMS` | Pending | After Windows zip and Linux AppImage are uploaded and gated |
| 8–12 | After publishing | Pending | |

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
