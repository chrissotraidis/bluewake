# Windows build for BlueWake 0.14.0

Written for the agent on Chris's Windows PC to run on its own as a goal loop, as for 0.13.0
([WINDOWS_BUILD_0.13.0.md](WINDOWS_BUILD_0.13.0.md)). Chris only has to say:

> Pull the latest chrissotraidis/bluewake and follow docs/status/WINDOWS_BUILD_0.14.0.md as a goal loop until its
> hand-off is done.

**What Chris does:** keep the PC plugged in and awake while it builds (about 1.5 to 2 hours for Windows, then about
2 hours for the Linux AppImage in WSL), and look at the screen or try a physical controller if asked (step 4). The test
card and tour state from earlier releases are already on the PC (`C:\BlueWake-private\GZLE01.card`,
`C:\BlueWake-private\tour-0.11.0.bwstate`).

**What happens after:** the agent uploads the Windows zip and the Linux AppImage to the existing **draft** `v0.14.0`
release and opens a pull request with the results. The Mac checks both files with the release gate, generates
`SHA256SUMS`, and Chris publishes.

## What is new on Windows and Linux in 0.14.0

- **Wind Waker-styled desktop settings menu** (#618): the F1 menu on Windows, Mac and Linux is redrawn in code with
  the game's stitched green panel, wooden tab plaque, gold gliding cursor, Off/On pills, dotted choosers, diamond
  sliders, and cream note slip at the bottom.
- **Mods › HUD** (#695, #675; opt-in, all shown / Dynamic off by default): hide each HUD corner individually, keep
  only the minimap with **Map only**, or turn on **Dynamic HUD** to fade corners out until needed (requires Better
  Wind Waker on).
- **Render resolution up to 8x** (#680, #544): F1 › Display › **Render resolution** now offers **5x**, **6x** and
  **8x** beside Window and 1x–4x. Default stays Window (`0`).
- **Art fixes for flags, banners and capes (testing)** (#584, #545; opt-in in Config › Fixes): draws low-linked module
  art (`moduleart` mod: cannon boat flags, floating barrel banners, Darknut/Phantom Ganon capes, goal flag) with their
  own art instead of garbage.
- **Full keyboard remapping with conflict handling** (#686, #692, #683): Controls › **Keyboard mapping** now includes
  movement (Control stick), camera (C-stick), D-pad, Jump and Sprint alongside A/B/X/Y/Z/L/R/Start; only Esc,
  F1–F12, Alt and Cmd/Win stay reserved; picking a key already in use prompts **Swap** or **Clear**; an invalid saved
  key clears only its own button.
- **Controller save-state hotkeys** (#687, #357): hold **Back** and press **X** to save or **Y** to load; Back alone
  still opens F1 settings.
- **Direct right-stick camera zoom-latch fix** (#691, #644): clears `dCamera_c::m144` when the controller drives the
  right stick and resets transient stick/zoom state across camera transitions, dialogue and state loads.
- **Texture pack menu load status** (#696, #336): F1 › Mods shows green only when Aurora registered replacements, red
  when 0 loaded or the folder is empty (never green over red), and amber while a newly chosen folder waits for next
  launch.
- **F9 full performance panel on Windows and macOS** (#697, #535): Windows reads CPU name from the registry, full
  user+kernel CPU load, GPU name and VRAM or `SHARED` APU memory via DXGI `IDXGIAdapter3`, and 3D GPU load via PDH
  (fixing the dashes on Chris's integrated Radeon APU).
- **Quit crash fix** (#685, `RecompCore#73` `a91a816ad7`, #656): Aurora drops held presents before ImGui and RmlUi shut
  down, preventing intermittent shutdown crashes with Smooth Motion.
- **RecompLauncher support** (#694, #671): ships `recomplauncher.json` at the top of both the Windows zip and Linux
  AppImage, and honours `RECOMPLAUNCHER_DATA` as a data-folder fallback.
- **Linux SteamOS Gaming Mode shortcut** (#626, #581): adds BlueWake to the Steam library on Linux/SteamOS so Gaming
  Mode can launch it.
- **Builder & packager fixes** (#698, #699): Linux x86-64/ARM64 extractor-only iOS module source prep, and
  `scripts/windows/package_release.py` now automatically resolves sibling `<out>/app/_deps` dependency licenses for
  versioned build folders.

## Rules for the agent

- Read [AGENTS.md](../../AGENTS.md) first. Do only what this file says: no code edits, no refactors. If anything in
  "Stop and ask Chris" happens, stop, show the error with your best read of the cause, and wait.
- Use a checkout on a **local drive** (for example `C:\src\bluewake` or `E:\src\bluewake`), never a network path.
- Start the build and every game run **from a PowerShell window on the desktop**, never over SSH or from a background
  shell: from a background shell Windows compiles on the slow cores and game windows get no real display.
- Never change Chris's real saves in `%APPDATA%\BlueWake`: read them only, and test in portable mode with copies.
  Logs, the game module, the disc, saves, save states and frames stay on this PC. Quote summary lines from logs; never
  attach them.
- Ask Chris only for what needs a person: looking, pressing buttons, or a path. One short instruction at a time,
  saying exactly what to look for. Read the logs and frames yourself.
- The release stays a draft. Don't publish it, don't comment on issues, don't push to `main`.

## Before you start

Check each line; if one fails, stop and ask Chris.

| Check | How | Passes when |
| --- | --- | --- |
| The commit | `git fetch origin`, then `git log origin/main --merges --grep "Freeze 0.14.0, build 16" -1 --format=%H` gives the freeze commit; `git checkout --detach COMMIT`, then `git status --short` | One commit is found, the tree is clean, and `version.json` says `0.14.0`, build `16` |
| The tools | `python --version`, `clang --version`, `cmake --version`, `ninja --version`, `gh auth status` | Python 3.10+, clang 22 or newer, CMake and Ninja on PATH, `gh` logged in |
| The disc | `C:\BlueWake-private\GZLE01.iso`, or the one 0.13.0's build used | One exists. Otherwise ask Chris for the path |
| The card | `C:\BlueWake-private\GZLE01.card` | It exists; it is the card 0.13.0's checks used |
| The 0.13.0 build and tour state | `build\windows-0.13.0\BlueWake\BlueWake.exe` (or the unpacked 0.13.0 release zip), and `C:\BlueWake-private\tour-0.11.0.bwstate` | Both exist; they are the baseline for steps 3 and 4 |
| Disk space | `Get-PSDrive C` (or the build drive) | At least 80 GB free |
| WSL and Docker | `wsl -l -v`; in Ubuntu `docker info` (without `sudo`) | As for 0.13.0 |
| The draft release | `gh release view v0.14.0 --json isDraft,assets` | It is a draft holding the three Mac/Apple files (`ios-unsigned.ipa`, `source.zip`, `padmint.json`). Don't create another one |

## The loop

**1. Build**, into a new folder. From a desktop PowerShell window in the checkout:

```
python scripts\windows\build.py DISC --out build\windows-0.14.0 --jobs 6
```

No extra options. Note the build time and clang version; that it fetched RecompCore `a91a816ad7`; that the mods step
built `moduleart` and Better Wind Waker's `hud` hook alongside the widescreen variants; that `BuilderProvenance.json`
has `"fp_checks": true`, `"direct_gate_training": true` and `"local_training": true`; and the SHA-256 of
`build\windows-0.14.0\BlueWake\gGZLE01_recomp.dll`.

**2. Prepare.** Put an empty `portable.txt` beside `build\windows-0.14.0\BlueWake\BlueWake.exe`. After each run,
summarize the newest file in `user\logs` with `python scripts\triage_session_log.py LOG`. Place quest log 1 of a
**copy** of the card at Outset:

```
python scripts\card_set_restart.py C:\BlueWake-private\GZLE01.card build\windows-0.14.0\BlueWake\user\GZLE01.card sea 44 0
```

**3. Speed and exactness, on its own.** From `C:\BlueWake-private\tour-0.11.0.bwstate`, four headless runs in this
order: `0.13.0`, `0.14.0`, `0.14.0`, `0.13.0`:

```
python scripts\bench_tour.py CARD APP --mode headless --setup-state C:\BlueWake-private\tour-0.11.0.bwstate
```

Compare with `python scripts\bench_tour.py compare A.json B.json`. Passes when every run loaded all five stops, the
two 0.14.0 runs' checkpoints match each other, guest memory (CPU cycles, MEM1, MEM2, aliases) matches 0.13.0's, and
0.14.0 is within 3% of 0.13.0 at every stop.

**4. Pictures and checks.** The rendered checks use `scripts\rendered_run.py` (`--help`; each run gets its own folder
and a copy of the card) and `scripts\frame_compare.py`; the agent reads the frames itself. Quit interactive runs with
F1 › Quit the game.

| # | Check | How | Passes when |
| --- | --- | --- | --- |
| a | Start, look and defaults unchanged | Outset run on Quest Log 1 with movement and camera input; compare default Outset captures against 0.13.0 | `[renderer] D3D12`, `[gx] draw fusion on`, `gate=on`, zero fatal lines, clean quit; default frames match 0.13.0 |
| b | Wind Waker desktop menu (#618) | Open F1 on Windows, step across Display, Controls, Gameplay, Mods and Config (including a narrow window and a pane button like **Wind Waker HD look settings**), capture and close | Stitched green panel, wooden tab bar, gold highlight starts on the first row, cream note slip shows row/pane descriptions, clean close and zero fatal lines |
| c | Mods › HUD and Dynamic HUD (#695, #675) | Rendered Outset runs with `--set BLUEWAKE_MODS=betterww`: hide each corner in turn (`BLUEWAKE_HUD_UPPER_LEFT/RIGHT/LOWER_LEFT/LOWER_RIGHT=1`), `Map only` (`BLUEWAKE_HUD_LOWER_LEFT=2`), and `BLUEWAKE_HUD_DYNAMIC=1` | Each corner hides cleanly without disturbing the others; `Map only` keeps the minimap without the D-pad cross; Dynamic HUD fades cleanly; zero fatal lines |
| d | Render resolution 5x/6x/8x (#680, #544) | Check F1 › Display offers 5x, 6x, 8x and persists `DOL_AURORA_RENDER_SCALE=5` across restart; rendered Outset capture at 5x (or note VRAM limit if Radeon 5700U cannot allocate 5x) | Menu offers 5x/6x/8x and persists cleanly; 5x capture exits 0 with no validation errors |
| e | Art fixes for low-linked modules (#584, #545) | Rendered warps with `BLUEWAKE_ART_FIXES=1` on vs off (e.g. Cyclops Reef cannon boat flag / Phantom Ganon 2 cape) | `moduleart` loads cleanly with `BLUEWAKE_ART_FIXES=1`; off matches 0.13.0; zero fatal lines |
| f | Full keyboard remapping (#686, #692, #683) | Open F1 › Controls › **Keyboard mapping**: verify movement, camera, D-pad, Jump and Sprint rows; test binding a conflicting key (Swap/Clear prompt), persistence in `settings.ini`, single-button clear on an invalid saved key, and **Reset keys** | Remaps persist cleanly, conflict Swap/Clear works, invalid saved key clears only its own button, Reset restores defaults |
| g | Texture pack menu load status (#696, #336) | Check F1 › Mods with an empty folder, a folder with non-matching files, and (if a pack is on the PC) a valid pack | Red on empty or 0 loaded (never green above red), green only when Aurora registered > 0 replacements, amber while pending next launch |
| h | F9 full performance panel on Windows APU (#697, #535) | Press F9 twice at Outset to open the full panel and read the session log | Session log has `[perf] panel card: ...`, full panel shows live CPU %, GPU %, `SHARED` (or `VRAM`) memory, and CPU/GPU model names instead of dashes |
| i | Quit stability with Smooth Motion (#685, `RecompCore#73`, #656) | Run 5 short Smooth Motion sessions, open/close F1, and quit via F1 › **Quit the game** | Clean exit 0 all 5 times, zero crash logs or shutdown hangs |
| j | RecompLauncher packaging & `RECOMPLAUNCHER_DATA` (#694, #671) | After step 5, unpack the release zip into an empty folder; check `recomplauncher.json` beside `BlueWake.exe` and `stage_select\names.tsv`; launch unpacked `BlueWake.exe` with `RECOMPLAUNCHER_DATA=<temp>` and `--disc <iso>` | ZIP holds `recomplauncher.json` (byte-identical to repo) and `stage_select\names.tsv`; settings, saves, states, logs and `cache\` stay inside `<temp>` |
| k | Controller save states & bomb/dialogue right-stick fix (#687, #691) — hands-on | If Chris is at the PC with a controller: hold Back+X (save), Back+Y (load), Back alone (menu); throw a bomb and exit dialogue while nudging right stick | Save/load works and Back opens menu; right stick still tilts instead of zooming. If no physical controller check is done, record as not checked by hand |
| l | Distance blur starts arrow/D-pad step (#651, from 0.13.0) — hands-on | If Chris is at the PC: F1 › Display › **Distance blur starts**, press arrow keys or D-pad | Moves 0.25x per press between 1.00x and 10.00x. Otherwise note as still open |

If Chris isn't at the PC, checks `a` through `j` run without him; `k` and `l` are hands-on and should be marked honestly
if skipped.

**5. Package.** Move or delete `user\` and `portable.txt` out of `build\windows-0.14.0\BlueWake`, then:

```
python scripts\windows\package_release.py 0.14.0 --app build\windows-0.14.0\BlueWake --out build\windows-0.14.0\release
```

(#699 automatically resolves `build\windows-0.14.0\app\_deps` for dependency licenses.) Note the member count and
SHA-256 of `BlueWake-v0.14.0-windows-x64.zip`. The source zip and `SHA256SUMS` it also writes stay on this PC; the Mac
makes the release's own.

**6. The Linux AppImage, in WSL**, from the same freeze commit and disc. Keep everything on WSL's own native disk
(avoid loopback mounts, which corrupted a generated chunk in 0.13.0):

```
git clone https://github.com/chrissotraidis/bluewake ~/bluewake-0.14.0 && cd ~/bluewake-0.14.0
git checkout --detach COMMIT && git status --short
python3 scripts/linux/build.py ~/bw-private/GZLE01.iso --out build/linux-0.14.0 --ci-container --appimage --jobs 6
```

Passes when it fetched RecompCore `a91a816ad7`, printed clang 22, the AppImage contains `recomplauncher.json`, and the
AppImage audit reports GLIBC no higher than 2.39 with no private game files. Then start the app folder headless from an
empty data folder; it reaches the title screen and quits by itself:

```
mkdir -p ~/bw-private/scratch-0.14
BLUEWAKE_DATA_DIR=~/bw-private/scratch-0.14 BLUEWAKE_DISC=~/bw-private/GZLE01.iso BLUEWAKE_RENDERER=headless BLUEWAKE_MAX_RETRACES=1500 build/linux-0.14.0/BlueWake/bluewake
```

Passes when the newest session log there has `[boot-milestone] title-ready`, `gate=on` and no fatal lines. Copy the
AppImage out as `/mnt/c/BlueWake-private/BlueWake-v0.14.0-linux-x86_64.AppImage` and note its SHA-256.

**7. Hand-off.**

1. Upload only the Windows zip and the AppImage to the existing draft:
   ```
   gh release upload v0.14.0 build\windows-0.14.0\release\BlueWake-v0.14.0-windows-x64.zip --clobber
   gh release upload v0.14.0 C:\BlueWake-private\BlueWake-v0.14.0-linux-x86_64.AppImage --clobber
   gh release view v0.14.0 --json isDraft,assets
   ```
   It must still be a draft.
2. On a branch `codex/windows-0.14.0-results` from `origin/main`, fill in the results table below and open a pull
   request "Windows 0.14.0 build results", with no logs or frames attached. Update the matching rows in
   [WINDOWS_TASKS.md](../WINDOWS_TASKS.md).
3. Tell Chris it's done, with the results table and the pull request link. Then stop.

## Stop and ask Chris

- Any check in "Before you start" fails.
- The build fails, stops with `WinError 5`, or prints `building the app without its optimization profile`.
- The speed check shows a stop that doesn't load, checkpoints that differ between the 0.14.0 runs, guest memory that
  differs from 0.13.0's, or 0.14.0 more than 3% slower at a stop.
- A check shows missing or broken drawing beyond the changes above; the game crashes; a save or a state doesn't load.
- The AppImage build fails, its audit fails or reports GLIBC above 2.39, `recomplauncher.json` is missing, or the
  headless start doesn't reach the title.

## Results

CHRIS-MINI, Windows 11, Ryzen 7 5700U with integrated Radeon graphics. The desktop candidate uses the build 16 freeze plus the keyboard repair from [#703](https://github.com/chrissotraidis/bluewake/pull/703). Earlier build 16 observations below are labeled separately. Both hands-on checks remain open.

| | |
| --- | --- |
| Commit built | `884b1d8dc137cf36ab14db37888144c980e230f2`, clean checkout, version 0.14.0 build 16. Its only source change from `e90ebaca` is the keyboard fix. The later Picto Box runtime change is outside this candidate. |
| Build time, jobs, clang, RecompCore, provenance, mod variants | 1h 39m 42s, six jobs, clang 22.1.3, RecompCore `a91a816ad7`. The receipt records FP checks, direct-gate training and local training. Better Wind Waker, moduleart and the widescreen variants built. The HUD options were exercised in play. |
| Module SHA-256 | `072b44496002ee017b4ae238ba806fa2840b7dc83d8a40cdc5cf4af1fd144fe4`, verified against the build receipt. |
| Speed: 0.13.0 and 0.14.0 per stop, checkpoints | All five stops loaded in all four runs. All 31 guest checkpoints matched across versions, including CPU cycles, MEM1, MEM2 and aliases. See the per-stop means below. |
| a. Start, look and defaults unchanged | D3D12, draw fusion and direct-call gate on. Movement and camera input at Outset. All five default captures were byte-identical to 0.13.0 build 15. Zero fatal lines. |
| b. Wind Waker desktop menu (#618) | F1 opened and closed on the candidate. On the original build 16, inspected all five tabs, the HD look pane, stitched panel, wooden tab bar, gold first-row highlight and cream note area in normal and narrow windows. |
| c. Mods › HUD and Dynamic HUD (#695) | Each individual setting changed pixels only in its corner. The lower-left setting uses 1 for Map only (D-pad cross removed) and 2 for Hidden (whole minimap removed). Dynamic HUD changed from visible to faded during the sampled run. No fatal lines. |
| d. Render resolution 5x/6x/8x (#680) | Fresh candidate rendered five 5x Outset captures, exited 0 and had zero fatal lines. Original build 16 menu showed 5x, 6x and 8x. The 5x setting survived restart and produced a 3200×2400 game image. |
| e. Art fixes (#584) | Phantom Ganon 2 warp reached KATA_RM room 26. With art fixes off, five captures matched 0.13.0 byte-for-byte. With art fixes on, moduleart loaded four chunks and the run exited 0 with zero fatal lines. |
| f. Full keyboard remapping (#686, #692) | Passed on the fresh candidate. An invalid saved binding cleared GameCube A. Swap exchanged the B/X bindings, Clear removed the conflicting binding, both changes persisted across sessions, and Reset restored defaults. Original build 16 had crashed on Swap. |
| g. Texture pack menu load status (#696) | On original build 16, the Mods tab showed red for an empty folder and for one nonmatching PNG, amber after choosing a new folder, and green after one synthetic replacement registered. The fresh candidate also started with the registered test pack. |
| h. F9 full performance panel on Windows APU (#697) | The unpacked candidate showed the full F9 panel with CPU/GPU labels, both model names and VRAM. DXGI reported 51% GPU busy and 618/3056 MB. On original build 16 the panel also showed live numeric CPU and GPU percentages. |
| i. Quit stability with Smooth Motion (#685) | Five fresh candidate sessions with Smooth Motion on. F1 opened and closed in each session. All five Quit the game actions exited 0 with zero fatal lines and no nonempty crash reports. |
| j. RecompLauncher packaging & `RECOMPLAUNCHER_DATA` (#694) | Launched the extracted ZIP using only RECOMPLAUNCHER_DATA for the data folder plus --disc. Shader caches, settings, card, state and logs were in the selected folder. F5 saved and F8 restored 161 fields, zero missing or mismatched. Clean menu quit. Direct launch tested, launcher UI untested. |
| k. Controller save states & bomb/dialogue right-stick fix (#687, #691) | Not checked with a physical controller. |
| l. Distance blur starts arrow/D-pad step (#651) | Hands-on arrow/D-pad check still open. |
| Zip SHA-256, uploaded to the v0.14.0 draft | `ddce4f40d325e15ea07db537a9b109006ef9447af31b052bd9965aa22f1f703c`. Uploaded to the existing draft. GitHub SHA-256 matches. All 40 members passed CRC and byte comparison against the stock packager output. Removed the common BlueWake/ wrapper so recomplauncher.json and BlueWake.exe are at the literal archive root. Manifest and stage names match the repository. |
| AppImage: build time, clang, audit line, headless start, SHA-256, uploaded | 2h 05m 47s on native WSL ext4, six jobs, clang 22.1.8, RecompCore `a91a816ad7`. Audit passed twice: 14 ELF files, maximum GLIBC_2.38, no private game files. The SquashFS root manifest matched the repository byte-for-byte. From an empty data folder, the app reached title-ready at retrace 328, with gate on, exit 0 and zero fatal lines. SHA-256 `579f94923b6d69a4a546f474f4bf9efe386121071b70997e6835d6fb5d1950c6` matches the uploaded draft asset. |

Mean game frames per second from the isolated 0.13.0 / 0.14.0 / 0.14.0 / 0.13.0 tour.

| Stop | 0.13.0 | 0.14.0 | Change |
| --- | ---: | ---: | ---: |
| Outset | 61.764 | 63.504 | +2.82% |
| Windfall | 66.261 | 67.425 | +1.76% |
| Dragon Roost Cavern | 84.869 | 86.611 | +2.05% |
| Forest Haven | 57.615 | 58.076 | +0.80% |
| sea by the Fortress | 66.681 | 67.432 | +1.13% |

The draft held five downloads after the desktop uploads. Its target and the three Apple/source files still corresponded to the original freeze. The Mac hand-off includes confirming the replacement freeze, aligning all five downloads and the target, the maintainer release gate, the PadMint checks and the final SHA256SUMS. The release remains a draft.
