# Windows build for BlueWake 0.13.0

Written for the agent on Chris's Windows PC to run on its own as a goal loop, as for 0.12.0
([WINDOWS_BUILD_0.12.0.md](WINDOWS_BUILD_0.12.0.md)). Chris only has to say:

> Pull the latest chrissotraidis/bluewake and follow docs/status/WINDOWS_BUILD_0.13.0.md as a goal loop until its
> hand-off is done.

**What Chris does:** keep the PC plugged in and awake while it builds (about 1.5 hours, then about 2 hours for the
Linux AppImage in WSL), and look at the screen for about 15 minutes when the agent asks (step 4). The test card from
0.12.0 is already on the PC (`C:\BlueWake-private\GZLE01.card`).

**Build 15 (November 28).** Build 14 was made and checked here on November 23 ([its results](#results-build-14-not-published))
but never published. 0.13.0 is now frozen again as build 15, with the fix for the door freeze and the rest of the
contributors' work below. Follow this file again from the start for build 15: a new build folder, every step, and
the [build 15 results](#results-build-15). The files uploaded in step 7 replace build 14's in the draft.

**What happens after:** the agent uploads the Windows zip and the Linux AppImage to the existing **draft** v0.13.0
release and opens a pull request with the results. Codex on the Mac checks both with the release gate, and Chris
publishes.

## What is new on Windows and Linux in 0.13.0

- **Smooth Motion** (#615, #625, #594; RecompCore #62, #64, #58): the heat haze in lava rooms stays with the scene when
  the camera turns; the last heart keeps its size between frames; with the HD look, no one-frame shading jumps when the
  camera speeds up or slows down. Display › Smooth Motion under sustained load gets **Step down (experimental)** for
  120 Hz and up (#595, RecompCore #59), off by default.
- **The Picto Box in rooms with heat haze** (#617, RecompCore #63): its window follows the camera in Dragon Roost
  Cavern's lava rooms instead of freezing. This is on for everyone, with or without Smooth Motion.
- **The HD look** (#533, RecompCore #51): with HD's sky and light on, HD's sunlight at gamma's 1/2.2 by default, cloud
  shadows off by default, Windfall's arch no longer dims the whole screen, and HD's light on characters. **Wind Waker
  HD's own light and shadows** is a new experimental switch in the HD look's settings, off by default; it needs a pack
  imported from an HD disc. The HD look itself stays off by default.
- **Config › Performance** (#586, RecompCore #54), all off: Faster cloud shadows, Faster ambient occlusion, Present
  without waiting for the display, Present without gamescope's frame layer (Linux).
- **Mods › HD textures** (#627, RecompCore #65): how many textures loaded at start; **Keep the game's shading tables**
  and **Save the textures the pack lacks**, both off.
- **Widescreen** (#623): two more presets, **21:9 · 2560x1080** (64:27) and **21:9 · 3440x1440** (43:18). The builder
  now makes four more mod variants, so the mods step takes longer.
- **Better Wind Waker › No heart pulsing** (#628), off.
- **Gameplay › Sailing › Sail on Z** (#634), off; the controller zoom works on the boat too (#633).
- **Save state slots** (#632): five slots in the menu's footer, beside F5 and F8.
- **The Windows zip carries the stage select's English names** (#616).

New in build 15:

- **Native cutscene framing** (Mods, off by default): no freeze or crash a few doors after a door into a new area
  (#653, #621).
- **Gameplay › Speed up while Tab is held** (#629), off, 1.5x to 5x.
- **Display › Distance blur starts** reads 1.00x to 10.00x in quarters (#651).
- **Config › Performance › Faster Light distance blur** and **Faster effects mask** (#655, #658; RecompCore #67, #68),
  and **Display › Edge smoothing**, FXAA or SMAA (#661; RecompCore #69). All off.
- **Swift Sail** (Better Wind Waker): the boat no longer sinks far enough into the swells for the sea to show through
  the deck (#662).
- The gamescope switch is on Linux only (#642), and the boat zoom leaves the game's camera data alone while it's off
  (#643).
- The Windows training DLL fits the loader's limit (#646), the fix build 14 needed here.

## Rules for the agent

- Read [AGENTS.md](../../AGENTS.md) first. Do only what this file says: no code edits, no refactors. If anything in
  "Stop and ask Chris" happens, stop, show the error with your best read of the cause, and wait.
- Use a checkout on a **local drive** (for example `C:\src\bluewake`), never a network path.
- Start the build and every game run **from a PowerShell window on the desktop**, never over SSH or from a background
  shell: from a background shell Windows compiles on the slow cores and game windows get no real display.
- Never change Chris's real saves in `%APPDATA%\BlueWake`: read them only, and test in portable mode with copies. Logs,
  the game module, the disc, saves, save states and frames stay on this PC. Quote summary lines from logs; never attach
  them.
- Ask Chris only for what needs a person: looking, pressing buttons, or a path. One short instruction at a time, saying
  exactly what to look for. Read the logs and frames yourself.
- The release stays a draft. Don't publish it, don't comment on issues, don't push to `main`.

## Before you start

Check each line; if one fails, stop and ask Chris.

| Check | How | Passes when |
| --- | --- | --- |
| The commit | `git fetch origin`, then `git log origin/main --merges --grep "Freeze 0.13.0, build 15" -1 --format=%H` gives the freeze commit; `git checkout --detach COMMIT`, then `git status --short` | One commit is found, the tree is clean, and `version.json` says 0.13.0, build 15 |
| The tools | `python --version`, `clang --version`, `cmake --version`, `ninja --version`, `gh auth status` | As for 0.12.0: Python 3.10+, clang 22 or newer, CMake and Ninja on PATH, `gh` logged in |
| The disc | `C:\BlueWake-private\GZLE01.iso`, or the one 0.12.0's build used | One exists. Otherwise ask Chris for the path |
| The card | `C:\BlueWake-private\GZLE01.card` | It exists; it is the card 0.12.0's checks used |
| The 0.12.0 build and tour state | `build\windows-0.12.0\BlueWake\BlueWake.exe` in the checkout (or the unpacked 0.12.0 release zip), and `C:\BlueWake-private\tour-0.11.0.bwstate` | Both exist; they are the baseline for steps 3 and 4 |
| Disk space | `Get-PSDrive C` | At least 80 GB free (four more mod variants than 0.12.0) |
| WSL and Docker | `wsl -l -v`; in Ubuntu `docker info` (without `sudo`) | As for 0.12.0 |
| The draft release | `gh release view v0.13.0 --json isDraft,assets` | It is a draft. Don't create another one |

## The loop

**1. Build**, into a new folder. From a desktop PowerShell window in the checkout:

```
python scripts\windows\build.py DISC --out build\windows-0.13.0 --jobs 6
```

No extra options. Note the build time and clang version; that it fetched RecompCore `d733290`; that the mods step made
`widescreen6427` and `widescreen4318` and their combos; that `BuilderProvenance.json` has `"fp_checks": true` and
`"direct_gate_training": true`; and the SHA-256 of `build\windows-0.13.0\BlueWake\gGZLE01_recomp.dll`.

**2. Prepare.** Put an empty `portable.txt` beside `build\windows-0.13.0\BlueWake\BlueWake.exe`. After each run Chris plays,
summarize the newest file in `user\logs` with `python scripts\triage_session_log.py LOG`. Place quest log 1 of a **copy** of
the card at Outset:

```
python scripts\card_set_restart.py C:\BlueWake-private\GZLE01.card build\windows-0.13.0\BlueWake\user\GZLE01.card sea 44 0
```

**3. Speed and exactness, on its own.** From the 0.11.0 tour state, four headless runs in this order: 0.12.0, 0.13.0,
0.13.0, 0.12.0:

```
python scripts\bench_tour.py CARD APP --mode headless --setup-state C:\BlueWake-private\tour-0.11.0.bwstate
```

Compare with `python scripts\bench_tour.py compare A.json B.json`. Passes when every run loaded all five stops, the two
0.13.0 runs' checkpoints match each other, guest memory (cycles, MEM1, MEM2, aliases) matches 0.12.0's, and 0.13.0 is
within 3% of 0.12.0 at every stop. Nothing on by default should change what the game computes. One change could cost a
little speed: #533 watches two more draw functions (`J3DDrawBuffer::drawHead` and `drawTail`) for everyone, so note any
stop that is slower and by how much.

**4. Pictures and checks.** The rendered checks use `scripts\rendered_run.py` (`--help`; each run gets its own folder and
a copy of the card) and `scripts\frame_compare.py`; the agent reads the frames itself. Quit each run Chris plays with
F1 › Quit the game.

| # | Check | How | Passes when |
| --- | --- | --- | --- |
| a | Start and look | Chris loads quest log 1 at Outset and walks and turns the camera for two minutes | `[renderer] D3D12`, `[gx] draw fusion on`, `gate=on`, no fatal lines; Chris saw nothing missing, flickering or wrongly coloured |
| b | Heat haze and the Picto Box (#615, #617) | Chris warps (F7) into a Dragon Roost Cavern room with heat haze, Smooth Motion at the display's rate, and swings the camera; then raises the Picto Box there and turns it, then takes a photo. Once more with Smooth Motion off | The haze moves with the scene; the Picto Box's window follows the stick and the photo shows what it showed, with Smooth Motion on and off |
| c | The heart (#625) | Rendered runs, 0.12.0 and 0.13.0, warped to Outset with `--smooth display` and `--dump 600:900` | In 0.13.0's in-between frames the last heart keeps its size through each beat; in 0.12.0's it is drawn big for a few once a beat |
| d | Ultrawide presets (#623) | Rendered runs warped to Outset, `--set BLUEWAKE_ASPECT=43:18` and `=64:27`, in a 16:9 window | Black bars above and below the picture, each about 12.8% of the window's height at 43:18 and 12.5% at 64:27 (the presets' own shapes in a 16:9 window); the HUD sits inside the picture; no crash. With a 21:9 monitor, Chris picks the preset for it and sees no bars |
| e | No heart pulsing (#628) | Rendered runs warped to Outset with `--set BLUEWAKE_MODS=betterww`, `BLUEWAKE_OPTIONS=no_heart_pulse` and without it, `--capture 900:7` | With it the last heart's glowing copy is never drawn in any frame; without it, it is |
| f | Save state slots (#632) | Chris opens F1, presses **Save state slots…**, saves slot 2, quits; starts again, loads slot 2, then tries Load on an empty slot; then F5 and F8 | Slot 2 shows its time after the restart and loads where it was saved; the empty slot says so; F5 and F8 work as before |
| g | The stage select's names (#616) | After step 5, unpack the zip into an empty folder | It holds `stage_select\names.tsv`, identical to `config\stage_select\names.tsv` |
| h | Speed up while Tab is held (#629) | Chris turns on F1 › Gameplay › **Speed up while Tab is held**, closes the menu at Outset and holds Tab for about ten seconds, then lets go | The game runs visibly faster while Tab is held and the log has a `[turbo]` line; after letting go it plays at normal speed with its sound |
| i | Distance blur starts (#651) | Chris opens F1 › Display and moves **Distance blur starts** with the arrow keys | It reads 1.00x to 10.00x and moves 0.25x a press |
| j | The new display and speed switches (#655, #658, #661) | Rendered runs warped to Outset with the HD look on (`--set BLUEWAKE_HD_LOOK=1`): once plain, once with `DOL_AURORA_GAME_DOF=1` and `DOL_AURORA_GAME_DOF_FAST=1`, once with `DOL_AURORA_EFFECT_MASK_FAST=1`, once with `DOL_AURORA_EDGE_SMOOTHING=3` (FXAA High), `--capture 900:3`; compare with `frame_compare.py` | Every run reaches Outset and exits 0 with no fatal or validation lines; each switch's frames differ from the plain run's only slightly (no black, missing or garbled picture) |
| k | The defaults, unchanged | The plain run in j against the same run on build 14's app if it is still on this PC (`build\windows-0.13.0`), else skip | The frames match, or the difference is named |

If Chris has had enough, a, b, f, h and i are the ones that need him; c, d, e, g, j and k the agent does alone.

**5. Package.** Delete `user\` and `portable.txt` from the build folder, then:

```
python scripts\windows\package_release.py 0.13.0 --app build\windows-0.13.0\BlueWake --out build\windows-0.13.0\release
```

Note the SHA-256 of `BlueWake-v0.13.0-windows-x64.zip`. The source zip and `SHA256SUMS` it also writes stay on this PC; the
Mac makes the release's own.

**6. The Linux AppImage, in WSL**, from the same commit and disc. Keep everything on WSL's own disk:

```
git clone https://github.com/chrissotraidis/bluewake ~/bluewake-0.13.0 && cd ~/bluewake-0.13.0
git checkout --detach COMMIT && git status --short
python3 scripts/linux/build.py ~/bw-private/GZLE01.iso --out build/linux-0.13.0 --ci-container --appimage --jobs 6
```

Passes when it fetched RecompCore `d733290`, printed clang 22, and the AppImage audit's line reports GLIBC no higher than
2.39. Then start the app folder headless from an empty data folder; it reaches the title screen and quits by itself:

```
mkdir -p ~/bw-private/scratch-0.13
BLUEWAKE_DATA_DIR=~/bw-private/scratch-0.13 BLUEWAKE_DISC=~/bw-private/GZLE01.iso BLUEWAKE_RENDERER=headless BLUEWAKE_MAX_RETRACES=1500 build/linux-0.13.0/BlueWake/bluewake
```

Passes when the newest session log there has `[boot-milestone] title-ready`, `gate=on` and no fatal lines. Copy the
AppImage out as `/mnt/c/BlueWake-private/BlueWake-v0.13.0-linux-x86_64.AppImage` and note its SHA-256.

**7. Hand-off.**

1. Upload only the Windows zip and the AppImage to the existing draft:
   ```
   gh release upload v0.13.0 build\windows-0.13.0\release\BlueWake-v0.13.0-windows-x64.zip --clobber
   gh release upload v0.13.0 C:\BlueWake-private\BlueWake-v0.13.0-linux-x86_64.AppImage --clobber
   gh release view v0.13.0 --json isDraft,assets
   ```
   It must still be a draft.
2. On a branch `codex/windows-0.13.0-build15-results` from `origin/main`, fill in the build 15 results table below and
   open a pull request "Windows 0.13.0 build 15 results", with no logs or frames attached. Mark the WINDOWS_TASKS.md
   rows each check covered.
3. Tell Chris it's done, with the results table and the pull request link. Then stop.

## Stop and ask Chris

- Any check in "Before you start" fails.
- The build fails, stops with `WinError 5`, or prints `building the app without its optimization profile`.
- The speed check shows a stop that doesn't load, checkpoints that differ between the 0.13.0 runs, guest memory that
  differs from 0.12.0's, or 0.13.0 more than 3% slower at a stop.
- A check shows missing or broken drawing beyond the changes above; the game crashes; a save or a state doesn't load.
- The AppImage build fails, its audit fails or reports GLIBC above 2.39, or the headless start doesn't reach the title.

## Results, build 15

Built on CHRIS-MINI, a Windows 11 PC with a Ryzen 7 5700U and AMD Radeon graphics. Linux ran under Ubuntu in WSL 2 with
the CI container. Windows used the local `E:` checkout and output. The Windows gameplay evidence comes from scripted
controller input, captures, and automated desktop input on a copied card. It does not include a play review by Chris.
The source card and tour state hashes matched before and after the checks.

| | |
| --- | --- |
| Commit built | `c4167ab72285ef3fd55e115066c58910510fe0e2` (0.13.0 build 15), both platforms, clean |
| Build time, jobs, clang, RecompCore, provenance, mod variants | Windows: 2h02m44s, six jobs, clang 22.1.3, RecompCore `d733290f1d47acc12a464c77de5e50099b680890`. The training DLL fit the loader limit at 1,021,490,176 bytes. Both opening and all five tour playbacks finished, and the final module used the resulting profile. The receipt has `fp_checks: true`, `direct_gate_training: true` and `local_training: true`. All mod variants built, including `widescreen6427`, `widescreen4318` and their Better Wind Waker combinations. |
| Module SHA-256 | `a8a1fe1103af35b572555c47c0658f7a5e0b33f99921ef50bfff559845751e88`, matching the build receipt |
| Speed: 0.12.0 and 0.13.0 per stop, checkpoints | Four headless runs in 0.12.0, build 15, build 15, 0.12.0 order from the 0.11.0 tour state. All five stops loaded in each run. All 31 checkpoints matched across the four runs, including CPU cycles, MEM1, MEM2 and aliases. The largest slowdown in the per-stop means was 2.49%. |
| a. Start and look | The 162-second scripted Outset run on Quest Log 1 used movement and camera input. D3D12, draw fusion and the direct gate were on. All 38 captures were nonblank. The run exited 0 with no fatal lines. |
| b. Heat haze and the Picto Box | The Dragon Roost Cavern room 2 camera sweep captured 31 images. All 140 real and 140 in-between frame dumps were pixel-identical to build 14. Both Picto Box playbacks showed changing aiming frames as the camera turned and a monochrome preview after taking the photo. Preview samples agreed with build 14 and with each other with Smooth Motion on (76 captures) and off (75). Each run exited 0 with no fatal lines. |
| c. The heart | At a 60 fps target, 13 of 300 comparable 0.12.0 in-between hearts were oversized. No oversized hearts appeared in 300 comparable build 15 frames. Each run produced 301 real and 301 in-between frames. |
| d. Ultrawide presets | In a 1024×576 client area, 43:18 gave bars of 73 and 74 pixels (~12.8%). 64:27 gave 72 and 72 pixels (12.5%). The HUD was inside the picture and both runs exited 0. No physical ultrawide display was available. |
| e. No heart pulsing | Of 29 matched capture pairs, 27 differed at the last heart and none differed anywhere else by more than 15 RGB levels. The disabled run removed the sampled glow. Both runs exited 0. |
| f. Save state slots | Desktop input saved slot 2 at Outset, quit and restarted. Slot 2 still showed its timestamp and loaded from the title with all 161 host fields restored. An empty slot showed Empty and pressing Load left the popup open without loading. F5 and F8 saved and restored a quick state with all 161 host fields, and slot 2's digest was unchanged. |
| g. The stage select's names | The unpacked Windows ZIP passed its CRC check on all 39 files. `stage_select/names.tsv` was byte-identical to the repository. The packaged app loaded the names during its Outset smoke run. |
| h. Speed up while Tab is held | Enabled the menu switch and sent a ten-second Tab hold. The log recorded both transitions at a requested 3.00x. Repeated on the unpacked ZIP using a Windows audio-session meter. The measured output dropped to zero while held and returned after release. The packaged run exited 0 through the menu. During the Gameplay scroll, an ImGui duplicate-ID warning appeared once and did not prevent changing the switch. |
| i. Distance blur starts | Verified the on-screen endpoints (1.00x and 10.00x), the adjacent 9.75x stop by mouse, and that 10.00x persisted as 95 and reopened at 10.00x. The arrow-key check did not pass in the automated test. Windows logged both key events, and the highlighted slider did not change. The Windows settings-table test passed all 37 round trips. A physical keyboard or controller check is still needed. |
| j. The new display and speed switches | The four D3D12 runs with the HD look reached Outset and exited 0 with no fatal or graphics-validation errors. Mean matched-frame differences on a 0–255 scale were at most 0.219 for Faster Light distance blur and 0.216 for FXAA High. Faster effects mask was pixel-identical in the sampled Outset views. Lava and Big Octo effects and the other edge smoothing levels were outside this pass. |
| k. The defaults, unchanged | Two of three matched HD-look captures were pixel-identical to build 14. At retrace 926 the mean difference was 0.588 on a 0–255 scale, concentrated around Link and moving scene elements. |
| Zip SHA-256, uploaded to the v0.13.0 draft | `04d187463d0117590a57c7fac0fce4deb9b32a76dbf7c48f74ec2c6bf77f7972`. Uploaded to the existing draft. GitHub SHA-256 matches the local ZIP. |
| AppImage: build time, clang, audit line, headless start, SHA-256, uploaded | 2h15m52s for the retry through the title check and staging, six jobs, clang 22.1.8, RecompCore `d733290`. The initial loopback workspace returned a zero-filled generated widescreen chunk. A fresh checkout on a native WSL virtual disk on `E:` built at the same freeze. ABI audit: 14 ELF files, maximum GLIBC_2.38 and no private game files. Clean-data headless start reached `title-ready` at retrace 328 with `gate=on` and exited 0. SHA-256 `674753d8a4a7c9cfd28b314436a33e4ad20474179fee195a5a08cca4678151b8`, matching the AppImage uploaded to the draft. |

Mean game frames per second from the four-run headless tour.

| Stop | 0.12.0 | 0.13.0 build 15 | Change |
| --- | ---: | ---: | ---: |
| Outset | 54.96375 | 56.85770 | +3.45% |
| Windfall | 60.30415 | 59.23095 | −1.78% |
| Dragon Roost Cavern | 72.87500 | 74.50750 | +2.24% |
| Forest Haven | 49.78550 | 49.95670 | +0.34% |
| Sea by the Fortress | 59.60605 | 58.12310 | −2.49% |

Moved the portable test data out of the app before packaging and used the versioned build's dependency licenses.
The copied card, save states, logs, captures, packager source ZIP and its checksum list stayed on the PC.
The maintainer's Mac release-content check and publication remain pending.

## Results, build 14 (not published)

Completed on CHRIS-MINI, a Windows 11 PC with a Ryzen 7 5700U and AMD Radeon graphics, with Ubuntu under WSL 2 for Linux. The
desktop candidate uses freeze `bb790d49` plus [#646](https://github.com/chrissotraidis/bluewake/pull/646), a Windows builder
change that affects the instrumented training DLL. The first build failed with Windows loader error 193: its x64
PE image was 2,182,811,648 bytes, above the 2 GiB limit. At `-O1` the training image was 1,055,281,152 bytes and both
opening playbacks and the five tour playbacks completed. The final Windows module used the resulting profile, its usual
optimization settings and all the mod variants. Windows host CI, Linux host/AppImage CI, audit, attribution and
sanitizer checks passed for the builder fix.

| | |
| --- | --- |
| Commit built | `314b7e8a8ecf29f15e52a64b20a7a096d7e5bf61` (0.13.0 build 14; freeze plus the Windows training fix), both platforms, clean |
| Build time, jobs, clang, RecompCore, provenance, mod variants | Windows: 1h42m19s for the retry, six jobs, clang 22.1.3, RecompCore `c0f5f918026efe3168bdde42f3af0a55a3325e5e`. The build kept all variants including `widescreen6427` and `widescreen4318` and both Better Wind Waker combinations. The build receipt has `fp_checks: true`, `direct_gate_training: true` and `local_training: true`. The app used its optimization profile. |
| Module SHA-256 | `20b12eeffd950a5aba7d3d86cdc4d4526957c1773af0aeeeb5642a12e482e079` (matches build receipt) |
| Speed: 0.12.0 and 0.13.0 per stop, checkpoints | Passed. Four runs in 0.12.0, 0.13.0, 0.13.0, 0.12.0 order from the 0.11.0 tour state. All five stops loaded in each run. All 31 checkpoints matched within and across versions, including CPU cycles, MEM1, MEM2 and aliases. All three slower stop means were within 3% (below). |
| a. Start and look | Scripted Quest Log 1 at Outset with more than two minutes of movement and camera input. D3D12, draw fusion and gate on; zero fatal lines and a clean menu quit. Chris accepted the scripted evidence for the handoff. |
| b. Heat haze and the Picto Box | Scripted Dragon Roost Cavern room 2 camera sweep. Reviewed real and in-between samples at a 60 fps target without an obvious lagging edge. With Smooth Motion on and off, 75 captures per run show the Picto Box follows turns and the monochrome photo preview matches the last aiming view. Both runs exited 0; Chris accepted the scripted evidence for the handoff. |
| c. The heart | Display-rate runs at 60 presented fps, with automatic Smooth Motion pausing disabled to collect the evidence. Each version produced 301 real and 301 in-between frames over game frames 600–900. 0.12.0's in-between heart exceeded the adjacent real frames roughly every 23 game frames. None of the 300 comparable 0.13.0 in-between frames exceeded their adjacent real frames. |
| d. Ultrawide presets | Both 16:9 client captures (1024×576) reached Outset and the HUD stayed inside the picture. 43:18 gave bars of 73 and 74 pixels (~12.8% each), and 64:27 gave 72 and 72 (12.5%). Both runs exited 0. An actual ultrawide display was unavailable. |
| e. No heart pulsing | 42 sampled frames per setting. The glow was visible in the Better Wind Waker control and absent in all samples with `no_heart_pulse`. Both runs exited 0. |
| f. Save state slots | Automated Windows menu input on a copied card. Slot 2 retained its timestamp after quitting and restarting and restored the same Outset scene from the title screen. An empty slot read Empty and its Load button was disabled. F5 and F8 passed independently, with all 161 host fields restored on both loads. |
| g. The stage select's names | Unpacked the Windows ZIP after checking all 39 members' CRCs. Its `stage_select/names.tsv` matches the repository byte for byte. The automated F7 session showed the English names. |
| Zip SHA-256, uploaded to the v0.13.0 draft | `dfc385d4e5f36ef904e5b52223082907661b8770f339184ead5a86a11b0cc12d`; uploaded to the existing draft, GitHub SHA-256 matches. |
| AppImage: build time, clang, audit line, headless start, SHA-256, uploaded | 2h18m06s including container preparation, six jobs, clang 22.1.8, RecompCore `c0f5f91`. Audit: 14 ELF files; maximum GLIBC_2.38; no private game files. The clean-data headless app reached `title-ready` at retrace 328, ran to retrace 1500 and exited 0, with `gate=on` and no fatal lines. SHA-256 `f8225afa0742a266e81218960e8841737ac861fddc0a99f4137d9948197e84ff`; uploaded to the existing draft, GitHub SHA-256 matches. |

Mean game frames per second from the four-run headless tour (higher is faster).

| Stop | 0.12.0 | 0.13.0 | Change |
| --- | ---: | ---: | ---: |
| Outset | 61.63125 | 62.76670 | +1.84% |
| Windfall | 66.40000 | 65.86590 | −0.80% |
| Dragon Roost Cavern | 85.63405 | 85.84130 | +0.24% |
| Forest Haven | 57.98650 | 57.30385 | −1.18% |
| Sea by the Fortress | 66.78125 | 66.75680 | −0.04% |

Used the versioned build's own dependency licenses for the Windows packager. Moved portable test data out of the app
folder before packaging. The original card and tour-state hashes matched before and after. Logs, frames, saves, the
packager's source ZIP and its checksum file stayed on this PC.

The existing v0.13.0 release is still a draft. Only the Windows ZIP and Linux AppImage were added. The draft
target and existing source ZIP still reference the original freeze. The desktop artifacts use the builder-only
fix in #646, so the source package and release target need to be reconciled before publication. The Mac
release-content gate remains open. Chris waived the hands-on Windows checks and accepted the scripted
evidence for this handoff. Linux graphical gameplay was outside the handoff's checks.
