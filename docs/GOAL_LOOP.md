# What we're doing

The dated plan, and the five-step loop every session follows. Owner: Chris. Updated December 13, 2026. The ranked
backlog is [PRIORITIES.md](PRIORITIES.md), the speed strategy and its runbook are [PERFORMANCE.md](PERFORMANCE.md),
and the standards everything is held to are in [DIRECTION.md](DIRECTION.md). The daily sections from October 11 to
15, with every measurement, are kept in [status/GOAL_LOOP_2026-10-15.md](status/GOAL_LOOP_2026-10-15.md).

**The aim for the next versions:** BlueWake runs faster and steadier, the bugs players reported are fixed, the Wind
Waker HD look and textures work the same way on every build, Linux becomes a download, and Android gets to the
iPhone app's standard.

## The loop

Every session, by a person or a bot, runs the same five steps:

1. **Read** today's section, then check `main`, open pull requests and new issue replies.
2. **Do** the first row that isn't done and isn't waiting on someone. Before writing anything new, check whether an
   open pull request, or Elliott's `windows-release`, already does it.
3. **Prove** it. Say what ran, on what device, from which commit. A build that compiles is not a game that plays.
4. **Record** it. Mark the row done here, add numbers to [PERFORMANCE.md](PERFORMANCE.md#results), and tell the
   reporters on their issues, in Chris's voice.
5. **Re-plan** when the evidence changes. Unfinished rows move to the next day. Every row has a "done when".

## Speed, in three horizons

The full reasoning is in [PERFORMANCE.md](PERFORMANCE.md#the-plan). In short:

| Horizon | When | What | Gate |
| --- | --- | --- | --- |
| 1. Lean what we have, and catch up with Elliott | 0.7.0 and the next two weeks | Lean block copies (the default since 0.7.0), draw fusion, his faster loads and natives rounds 4, 5 and 7, his upload changes, hidden symbols, Smooth Motion pacing | Faster on the benchmark, and the game plays the same |
| 2. Behavior, not cycles | 0.8 (weeks) | Lighter timing, natives that remove round trips, cached display lists | The benchmark, and plays the same |
| 3. Follow the decompilation | Months | Natives compiled from its source, drawing at the GX/J3D API level, matched scenes ported | Each piece checked against the recompilation |

## December 13 — 0.14.0, build 16 published

Chris confirmed `884b1d8dc137cf36ab14db37888144c980e230f2` as the replacement freeze. It adds only the
keyboard Swap fix (#703) to `e90ebaca` and keeps RecompCore `a91a816ad7`. Main includes the later Picto Box
change. The public tag points to the freeze commit.

The [desktop results](status/WINDOWS_BUILD_0.14.0.md) and [release record](status/RELEASE_0.14.0.md)
are merged (#704, #705). All five downloads match the public checksums. The pre-tag PadMint player check
passed in 2 h 49 min 11 s with Apple Python 3.9.6. Two Windows hands-on checks remain unverified, covering
controller shortcuts and right-stick behavior, and the Distance blur starts arrow/D-pad step.

Highlights since 0.13.0: the Wind
Waker-styled desktop settings menu (#618), Mods › HUD & Dynamic HUD (#695, #675), render resolution up to 8x (#680,
#544), opt-in art fixes for low-linked modules (#584, #545), full keyboard remapping with Swap/Clear (#686, #692,
#683), controller Back+X/Y save-state hotkeys (#687, #357), the bomb/dialogue right-stick zoom-latch fix (#691, #644),
texture pack load status across desktop/iOS/Android (#696, #336), F9 Windows GPU/APU & macOS IOKit performance counters
(#697, #535), the Smooth Motion quit-crash fix (#685, #656), RecompLauncher packaging & `RECOMPLAUNCHER_DATA` (#694,
#671), Linux SteamOS library shortcut (#626, #581), Android performance panel (#559) & HD texture importer (#347), and
builder/packager fixes (#681, #684, #698, #699). The [release record](status/RELEASE_0.14.0.md) lists every change and
check.

| Next, in order | Evidence and scope | Done when |
| --- | --- | --- |
| Public PadMint check | The public tag, six downloads and guides (#706) are verified. The audit on PadMint main missed the explicit HTML anchor for `#install` in the tagged README. | A fresh `scripts/player-check.sh` without a checkout passes from the public release |
| Release follow-up | [Release checklist](RELEASING.md#after-publishing), steps 11–12 | Ask reporters to confirm fixes and check new reports December 14 and around December 16 |
| Next release (0.15.0): #677, #648, #551 (#342 already merged post-freeze as `d9dd8220`) | #677 (Less input delay; Windows D3D12 verified Dec 11, needs author rebase); #648 (menu translations + `pt-br.txt`, needs rebase after #618); #551 (`GXSetDrawDone` overlap after `RecompCore#75`) | Rebased / decided, checked, then merged |

## December 1: 0.13.0 published

0.13.0 (build 15) is out, from `c4167ab`. The Windows zip and the AppImage from Chris's PC (#673) passed the release
gate on the Mac, and every file downloads without signing in and matches `SHA256SUMS`. README and the guides name
its downloads (#641). The [release record](status/RELEASE_0.13.0.md#after-publishing) has the checks after
publishing. The reporters of #621, #657, #620, #619, #336 and #535 were asked to confirm.

| Next, in order | Evidence and scope | Done when |
| --- | --- | --- |
| Reports since publishing | Every issue and comment since December 1, PadMint's issues and Discord (RELEASING.md line 11) | Read on December 2 and about December 4, each report recorded |
| Distance blur starts by keyboard and controller | Scripted arrow presses didn't move the slider on Windows build 15; a person with a keyboard or controller hasn't tried it | Tried by hand on Windows or a Mac: it moves 0.25x a press, or an issue is opened |
| #657, the stop leaving the pirate ship at Windfall | Very likely #621's trim on a build before #653; asked again on 0.13.0 | The reporter's run on 0.13.0 |
| Next release: #648, #626, #559, #584 | Each needs one check named on its pull request (a menu on a screen, the Deck run, a phone run, a rebase with hook id 8) | Checked, then merged |

## November 28: 0.13.0, build 15

0.13.0 (build 14) was never published. By the time its Windows and Linux files were ready, `main` had the fix for the
door freeze (#653, #621) and more contributor work, so Chris decided to keep the version and freeze it again as build
15. The second contents pull request (#666) brought #665, #662, #655, #658, #661, #649, #654 and #660, with RecompCore's
second batch (RecompCore#70: #67, #68, #69, all opt-in). The [release record](status/RELEASE_0.13.0.md) lists everything
in 0.13.0 and what wasn't checked by hand.

| Next, in order | Evidence and scope | Done when |
| --- | --- | --- |
| The Apple-side files and PadMint's player check | The release record, lines 3 to 5, on the Mac from the freeze commit | The draft holds build 15's IPA, source zip and `padmint.json`, and the player check has passed |
| The Windows zip and the Linux AppImage | [WINDOWS_BUILD_0.13.0.md](status/WINDOWS_BUILD_0.13.0.md), build 15, on Chris's PC | Both uploaded to the v0.13.0 draft and their results merged |
| Publication | The record's lines before tagging all have a status | Chris publishes; then #641 and the record's lines 8 to 12 |
| #657, the stop leaving the pirate ship at Windfall | Very likely #621's trim (`0x4281FFFE` is 65.0) on a build before #653; asked on the issue | The reporter's save state on a build with #653 |
| Next release: #648, #626, #559, #584 | Each needs one check named on its pull request (a menu on a screen, the Deck run, a phone run, a rebase with hook id 8) | Checked, then merged |

## November 22: 0.13.0 (build 14, not published)

Every open pull request and issue was read and reviewed on GitHub. Eighteen pull requests went into `main` together
(#636), with RecompCore's batch merged as RecompCore#66: the heat haze and the Picto Box in Dragon Roost Cavern, the
heart and the HD look's shading in Smooth Motion, Wind Waker HD's light (#533), the cheaper HD effects (#586), the
texture pack count (#627), the ultrawide presets (#623), no heart pulsing (#628), five save state slots (#632), the
boat's zoom and Sail on Z (#633, #634), and the Windows zip's stage select names (#616). A Mac build matched 0.12.0's
frames with the defaults and its 31 benchmark checkpoints, and stayed within 2.4% of its speed (the
[contents](https://github.com/chrissotraidis/bluewake/pull/636) have the numbers).

| Next, in order | Evidence and scope | Done when |
| --- | --- | --- |
| The Windows zip and the Linux AppImage | [WINDOWS_BUILD_0.13.0.md](status/WINDOWS_BUILD_0.13.0.md), on Chris's PC from the freeze commit | Both uploaded to the v0.13.0 draft and their results merged |
| Release gate and publication | The 0.13.0 release record (`status/RELEASE_0.13.0.md`, its own pull request): the Apple-side artifacts, PadMint's player check with the checkout | Every line before tagging has a status; Chris publishes |
| #629, speed up while a key is held | Changes requested: the right stick's click is the zoom, first person and a remappable button | Changed, then merged for 0.13.0 or the next release |
| #584, the art fixes for the modules linked low | Needs a rebase: hook id 6 is #589's, and #623's variants | Rebased and checked on a Mac, off by default |
| #621, a freeze leaving Dragon Roost Cavern's room 9 | A heap header overwritten 4 bytes past a `d_a_door10`; the reporter offered to test | The write's retrace and PC, from the reporter's heap watch |


## November 16: Linux CI signing-key download

The 0.12.0 release-record CI stopped twice before compiling source because the
LLVM signing-key download exited with a network error. The Linux build image now
uses curl with bounded retries and visible errors for that download, followed by
the existing pinned-fingerprint check. The Linux workflow validates the image
and host build; no tool versions or published release files change.

## November 16: 0.12.0 post-publication build check

The fresh PadMint player check against public 0.12.0 passed on the Mac with Apple
Python 3.9.6, local training and an empty PadMint folder (84.7 minutes). The earlier
disk-space stop is resolved. The [release record](status/RELEASE_0.12.0.md#after-publishing)
has the exact source and validation scope; physical-device gaps remain unchanged.

## October 29: PadMint's Python 3.9 build failure

[#499](https://github.com/chrissotraidis/bluewake/pull/499) fixes the default game-math and skin preparation
writes reported in [#496](https://github.com/chrissotraidis/bluewake/issues/496). BlueWake `830449af` passed
PadMint current-main `d6f0f59`'s full fresh-player iOS check with Apple's Python 3.9.6, including local training
through the player-control checkpoint, final compilation, signing and private package checks. The recorded
build time was 8,775.93 seconds; all PR checks passed. The [dated validation record](status/PADMINT_PYTHON39_2026-10-29.md)
separates the public app audit from the personal IPA's expected publication-gate failure. Private artifacts
remain local. Public 0.9.0 is unchanged; reporter confirmation and physical-device/gameplay/performance
acceptance remain outstanding. The October 24 plan below is retained as its dated record.

## Where things stand on October 24

**0.9.0 is scoped** in [status/RELEASE_0.9.0.md](status/RELEASE_0.9.0.md): the camera fix (#455), Smooth Motion without
the flicker (#371), the HD look's sun shadows (#398), the Dawn fix that lets Linux build at the player's CPU target
again (#446), and the Apple speed defaults (#431), on top of the one desktop menu and the HD importer already in
`main`. A test candidate holding all of them (`f55ffba5`) is built for the Mac and the iPad for Chris's review on
Sunday, October 25. Nothing is published until Chris decides after that review.

**Done since October 23:** the Deck game-thread plan (#421), the HD importer's key handling (#444) and the Outset draw
record (#454) are merged. Every open issue and pull request is assigned to Chris.

| Next, in order | Evidence and scope | Done when |
| --- | --- | --- |
| Sunday's review of the test candidate | [RELEASE_0.9.0.md](status/RELEASE_0.9.0.md#checks-before-publishing) lists each check, with the iPad and Mac results from October 24 | #455, #371, #398, #446 and #431 are played or looked at on the Mac and the iPad; then they merge in the record's order and the freeze pull request sets 0.9.0 |
| Keep one guest state in the tour | [#450](https://github.com/chrissotraidis/bluewake/pull/450) is reviewed and needs a rebase onto `main` (`PERFORMANCE.md`); [#459](https://github.com/chrissotraidis/bluewake/pull/459) then becomes one commit and fixes #458 | Both merged; a setup run that never reaches gameplay fails instead of being measured |
| Word the sea compass switch | [#456](https://github.com/chrissotraidis/bluewake/pull/456) works on and off at all four headings (Linux screenshots); its note has to say what players see | Reworded, with an HD reference if there is one; then it merges, off by default |
| Android's first run and its log | [#460](https://github.com/chrissotraidis/bluewake/pull/460) adds a first-run disc import and a log a crash leaves; reviewed | Split into the screen and the log, the disc image in the ready check, a visible message kept; then a phone run: a fresh install, a killed import and the Share Its Log offer |
| Restore native generation before asking for more hashes | [#451](https://github.com/chrissotraidis/bluewake/issues/451) reports unsupported `_ato` accesses and missing block leaders with the current preparations. Rounds 4, 5 and 7 remain opt-in. | Reproduce with recorded preparation flags and pinned tools, generate without bypassing the accounting/decline guards, then pass guest-state comparisons before a matched performance test. No game-derived output goes in GitHub. |
| Measure Android builds that players actually use | #445 is merged; old cached profiles are not re-certified by it. One Fold 7 Outset comparison is not a result for every phone. | A fresh `--retrain` comparison with device/SoC, host/module build, training choices, scene/settings and cold versus sustained warm measurements, app PGO (`--train-app`) kept separate from game-module training. |

**Other checks that need hardware or player input:** #347's Android HD-import phone/lifecycle pass, #316's iPad
menu tap test, #342 / RecompCore#39's cold Picto photo, and #444's Windows menu import and an iPhone or iPad import
with a `keys.txt`. Windows-specific follow-up stays in [WINDOWS_TASKS.md](WINDOWS_TASKS.md).

After the review, the release checks in [RELEASE_0.9.0.md](status/RELEASE_0.9.0.md) apply: the frozen version and
commit, the benchmark and stage sweep, platform play checks, the artifact audit and PadMint's player checks. Sunday
is a review, not an automatic publication date.


## Where things stood on October 17

Historical record, including notes added around the 0.8.0 release. Use the October 24 section above for current
actions; the old download and pending-release rows below are not today's instructions.

**The latest download is 0.8.0** (published October 18 from `f2611b1`): the Windows zip, the iPhone and iPad app for
PadMint, the recipe and the source. [Its release record](status/RELEASE_0.8.0.md) lists what it contains and every
check. The freeze is over: the menu stack (#384 to #388), #371 and #392 are next. The October 15 version of this section
is in [the October 15 snapshot](status/GOAL_LOOP_2026-10-15.md).

**Merged on October 17:** the Android port as an experimental own-disc build (LiquidAzir, #93, with the app-only
check in #372); Wayland presenting with mailbox (jslay88, #370); opt-in 4:3 Picto Box photos under widescreen
(pdale-boop, #338, with RecompCore#37); the in-app Wind Waker HD importer (#315); jslay88's benchmark tour (#360),
guest-only CPU comparison in the native tests (#359) and a source-compiled fmod, not hooked (#364); cforain's
runtime architecture docs (#337); the softer HD look (#321) and its sea fixes (#379, RecompCore#41); Direct3D 11 for
older Windows GPUs (#377); AppImage builds that pass their own ABI check (#374); the HD import script's sort order
(pdale-boop, #375); natives rounds 7, 5 and 4 behind their switches, off by default (jslay88 and Elliott Tate, #361,
#381 for #365 and #366); a Docker cache note and no secrets warning in the Linux container build (#382); and
[a record of what players asked on Discord](status/COMMUNITY_2026-10-17.md) (#378). The September records and the old ledgers moved to
[archive/status](archive/status).

| Platform | Download today | New in `main` | Still to do |
| --- | --- | --- | --- |
| Windows | 0.7.0 zip, built on Chris's PC | Behaviour timing on by default (#335); the Mac and Linux menu layout, controller navigation and hotkeys (#326, #329, #330, #332); the HD importer (#315); opt-in Picto Box crop (#338); Direct3D 11 for GPUs without Direct3D 12 (#377) | The checks in [WINDOWS_TASKS.md](WINDOWS_TASKS.md#1-in-main-for-the-next-windows-build), including an HD import, then the release build |
| Linux | None: build from source ([LINUX.md](LINUX.md)). 0.7.0's notes say an AppImage comes with 0.8.0 | The same menus, Restart now and safe mode; portable mode; the folder picker; behaviour timing; a resized window keeps drawing (#353); mailbox on Wayland (#370); the HD importer (#315); AppImage builds that pass their ABI check (#374) | An AppImage built from a contributor's own disc; Wayland on GNOME and the Deck's gamescope |
| Mac | None: build from source | The same menus and hotkeys; Mac builds with Mono or Homebrew SQLite installed (#367); the HD importer (#315) | The menu with a controller; #368's one desktop menu, played on the Mac; whether the prepared build becomes the default |
| iPhone, iPad | 0.7.0 app, with PadMint | Mods › Wind Waker HD textures (#314) and importing them through Files (#315); the D-pad in menus and gyro aim | A tap test of #316 on the iPad; an HD import on an iPhone or iPad |
| Android | None: build it yourself, experimental ([ANDROID.md](ANDROID.md)) | The port (#93): Outset at full speed on the Fold 7 | The HD import (#347); other phones; a Bluetooth controller with the D-pad option; #238 |

**The Wind Waker HD look** is in `main`, off by default, on every build; F2 switches it on the desktop
([WWHD_LOOK.md](WWHD_LOOK.md)). The softer default is in (#321), and the square cloud shadows and banding on the sea are fixed
(#379, RecompCore#41). pdale-boop's draft #371 (RecompCore#40) stops the
look and the clouds flickering with Smooth Motion above 60 FPS (#136).

**HD textures:** Mods › Wind Waker HD textures › Import from Wind Waker HD… makes a pack from your own HD dump or
WUD/WUX image on Windows, Mac, Linux, iPhone and iPad (#315). Full imports pass on the Mac and on Linux with
pdale-boop's own dump (3,546 textures); generated images pass on an Android emulator and the iOS simulator. Still
needed: a Windows import, an authentic WUD/WUX image, and an iPhone or iPad import.

**Speed:** behaviour timing is the Windows and Linux default (#335). The benchmark tour exists now (#360) and gets
its first run on a disc with the next candidate. Elliott's natives round 7 is in `main` behind `--native-entries` (#361,
jslay88), its replay generated at build time from the player's own translation; rounds 5 and 4 followed behind
`--native-gx` and `--native-set4` (#381). None is hooked until it is certified against a BlueWake module.

### Waiting on Chris

- **#342 / RecompCore#39** (the first Picto Box photo with cold shaders): after Windows and Linux play checks; #342
  also needs its conflicts with `main` resolved.
- **Apple defaults:** whether the prepared build and behaviour timing become the Mac and iOS default.
- **0.8.0:** publishing, once the checks in [RELEASE_0.8.0.md](status/RELEASE_0.8.0.md#checks-before-publishing) pass.

### Waiting on contributors

- **jslay88:** hashes from a BlueWake module, so the natives can be hooked one set at a time.
- **pdale-boop:** #368 in five pull requests (Chris builds each on the Mac); #371 rebased on `bluewake-next`;
  a Windows HD import.
- **LiquidAzir:** a Bluetooth controller with the D-pad option; other phones are welcome from anyone.
- **cforain, jkoehler11:** the AppImage from their own disc at the candidate.

### Next, in order

1. #347 (Android HD import): CI on `main` with #315, then its Android phone and lifecycle checks.
2. #368 in parts, each built and played on the Mac before it merges.
3. The 0.8.0 candidate ([RELEASE_0.8.0.md](status/RELEASE_0.8.0.md)): the Windows build on Chris's PC ([WINDOWS_BUILD_0.8.0.md](status/WINDOWS_BUILD_0.8.0.md)), a Linux AppImage
   from a contributor's own disc (after #374), the app-only IPA and PadMint's `player-check.sh`, the 468-place sweep
   and the benchmark tour against 0.7.0. While its release build runs on someone's PC, merge only docs into `main`.
4. Speed, horizon 2: the tour's first run; certifying and hooking the natives one set at a time; then profile
   what is left, one measured change per pull request.

## The plan from October 12 (Chris's decisions)

People compare BlueWake with the Wind Waker HD recomp (ZeldaWWHDRecomp), which ships ready-made builds for Windows,
Mac, Linux and Android without game code and builds the game on first start in about two minutes. Players want that
quality from BlueWake on every platform. Chris decided:

- **Speed on by default** (#277): lean memory and lean deadlines in the Windows and Linux builders, the lazy overlap
  watch in the app. Done.
- **A game-behaviour timing mode** (#290), measured for speed and for whether audio and cutscenes hold. Done: the
  Windows and Linux default since #335; Mac and iOS opt-in.
- **The HD look, rebuilt by us,** cheapest first, each an option with the same menu on every platform. Done in `main`
  (#284, #287, #306), off by default; softer shading in #321. Elliott Tate's October 3 video showed these effects;
  none of his code for them is in a public branch.
- **HD textures made in the app on every build:** #315, with Android in #347.
- **0.8.0 waits for the HD look,** with the Linux AppImage and the speed defaults.

## Later: Elliott's remaining speed work, then the decompilation

One pull request per row, measured on the benchmark (headless, unpaced, from save states), each result in
[PERFORMANCE.md](PERFORMANCE.md#results). The rows' history is in the
[October 15 snapshot](status/GOAL_LOOP_2026-10-15.md#after-070-catch-up-with-elliott-then-the-decompilation).

| Step | Notes |
| --- | --- |
| Natives rounds 4, 5 and 7, with Elliott's comparison tests | Round 7 in `main` behind `--native-entries` (#361): four leaves certified on a lean BlueWake module, the replay generated at build time. Rounds 5 and 4 in #365 and #366. #179: the tests compare guest state only (#359) |
| Elliott's upload and vertex changes (RecompCore `6f52a68` to `400728a`) | Merged by hand with patch 0157; dungeon maps, HD packs and lava colours checked before and after |
| A native compiled from the decompilation's source (`__ieee754_fmod`) | In `main`, not hooked (#364); the yes or no against round 7's replayed fmod comes with #361 |
| The host's per-call checks as one flag the module reads inline | After #242; measure on ARM |
| Draw fusion on the Mac | Forest Haven played on Linux and on the Mac first |
| Horizon 2, for 0.8 and after | Cycles charged per block, natives for the loops that cross chunks most, cached display lists, the graphics thread on four-core CPUs |

## On the first of every month

Add a row to PERFORMANCE.md's decompilation table from [decomp.dev](https://decomp.dev/zeldaret/tww). Profile the
benchmark, name the hot functions with the decompilation's `symbols.txt`, list the ones matched since last month,
and pick the next natives from them: replayed from the translation where exactness matters, compiled from source
where step 6 showed it pays. When the actor modules pass about 90% of code matched, revisit porting scenes from
source.
