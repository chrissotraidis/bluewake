# BlueWake priorities

The ranked backlog and its evidence. Owner: Chris. Updated December 11, 2026, with 0.14.0 frozen. The dated plan is
[GOAL_LOOP.md](GOAL_LOOP.md), the speed strategy and its results [PERFORMANCE.md](PERFORMANCE.md). The October 24
version of this list is in Git history and in [the October 15 record](status/PRIORITIES_2026-10-15.md).

## How it's ordered

Bugs that break play come first, then low or uneven speed, then narrower bugs, then new features. Keep *reported*,
*reproduced*, *fixed in main*, *shipped* and *reporter confirmed* apart. Close an issue only under the
[maintainer rules](../AGENTS.md#talking-to-people-on-github).

## The list

| Priority | What | Where it stands | Done when |
| --- | --- | --- | --- |
| 1 | **Freezes and crashes in play**: leaving the pirate ship at Windfall ([#657](https://github.com/chrissotraidis/bluewake/issues/657)), Jalhalla boss arena crash ([#670](https://github.com/chrissotraidis/bluewake/issues/670)) | #621 confirmed fixed and closed Dec 5 (#653); #656 quit crash fixed in 0.14.0 (#685, `RecompCore#73`). #657 likely #621's trim, asked on 0.13.0 Dec 1 (14-day window Dec 15). #670 awaiting session log (asked Nov 29). #318 and #76 closed Dec 3 | #657 confirmed on 0.13.0+ (or closed after Dec 15 under 14-day rule); #670 session log received |
| 2 | **Android crashes and phone checks**: after the Dolby screen ([#575](https://github.com/chrissotraidis/bluewake/issues/575)), screen recording ([#238](https://github.com/chrissotraidis/bluewake/issues/238)), low-end Mali-G51 ([#664](https://github.com/chrissotraidis/bluewake/issues/664)), HD texture import (#347) & perf panel (#559) on a physical phone | #622 and #476 closed Dec 3. #347 and #559 are in 0.14.0 (emulator-verified). #575 and #238 awaiting logs (pinged Nov 29). #664 lacks dual-source blending on Mali-G51 | Logs for #575 / #238; physical-phone runs of #347 and #559 |
| 3 | **Speed where the game thread is the limit**: Steam Deck ([#215](https://github.com/chrissotraidis/bluewake/issues/215)), slower PCs ([#427](https://github.com/chrissotraidis/bluewake/issues/427)), Android ([#560](https://github.com/chrissotraidis/bluewake/issues/560)) | 0.13.0 shipped #586, #655, #658, #661 (opt-in). `RecompCore#75` (GX FIFO stream position) is merged on `bluewake-next`; #551 (`GXSetDrawDone` overlap, +3.6% Android / +3–5.6% Linux desktop) awaits decision on its non-bit-identical opt-in bar. Android plan for a steady 30: [android.md](planning/2026-12-16-android_30fps/android.md) | Decision on #551 + RecompCore pin; profile game thread at busy Outset |
| 4 | **Input delay and camera/controls**: input delay ([#493](https://github.com/chrissotraidis/bluewake/issues/493) → [#677](https://github.com/chrissotraidis/bluewake/pull/677)), bomb/dialogue zoom latch ([#644](https://github.com/chrissotraidis/bluewake/issues/644)), full keyboard remapping ([#683](https://github.com/chrissotraidis/bluewake/issues/683)), mobile touch-look ([#624](https://github.com/chrissotraidis/bluewake/issues/624)), gyro aim ([#188](https://github.com/chrissotraidis/bluewake/issues/188)) | #644 fixed in 0.14.0 (#691); #683 fixed in 0.14.0 (#686, #692); #357 closed (#687). #677 verified on Steam Deck and Windows D3D12 (`17.18 ms -> 0.01 ms` median age) and waiting on author rebase | #677 rebased and merged for 0.15.0; #644 and #683 confirmed on 0.14.0 |
| 5 | **Rendering bugs**: Dragon Roost Cavern flicker on Windows ([#483](https://github.com/chrissotraidis/bluewake/issues/483)), missing textures ([#505](https://github.com/chrissotraidis/bluewake/issues/505)), cold-cache first Picto photo ([#342](https://github.com/chrissotraidis/bluewake/pull/342) / `RecompCore#39`) | #545 closed (#584 opt-in art fixes in 0.14.0). `RecompCore#46` (Smooth Motion per-object camera vote) merged on `bluewake-next`, not yet pinned. #483 and #505 waiting on reporters (pinged Nov 29) | #342 / `RecompCore#39` checked on Windows/Linux; #483 and #505 replies |
| 6 | **Menu & platform polish**: menu translations ([#647](https://github.com/chrissotraidis/bluewake/issues/647) → [#648](https://github.com/chrissotraidis/bluewake/pull/648)), cutscene framing ([#597](https://github.com/chrissotraidis/bluewake/issues/597)), RecompLauncher ([#671](https://github.com/chrissotraidis/bluewake/issues/671)), texture pack status ([#336](https://github.com/chrissotraidis/bluewake/issues/336)), perf panel ([#535](https://github.com/chrissotraidis/bluewake/issues/535)) | #671 (#694), #336 (#696), #535 (#559, #697) are all in 0.14.0. #648 needs rebase over #618's new desktop menu + `pt-br.txt` | #671, #336, #535 confirmed on 0.14.0; #648 rebased and reviewed for 0.15.0 |
| 7 | **Native sets** ([#179](https://github.com/chrissotraidis/bluewake/issues/179)) | #451 closed Dec 3; #693 migrated remaining native-entry test harnesses to `direct_calls_v2`. Rounds 4, 5 and 7 stay opt-in | Only with a measured gain on a slow machine |
| 8 | **Feature requests without a PR**: built-in randomizer (#689), donor-disc game languages (#652), updating from inside the app (#506), graphics backend choice (#484), PAL discs (#507), 60 FPS without Smooth Motion (#434), over-the-shoulder aiming (#259), keyboard prompts (#358), custom mods (#152) | | Ranked again when someone takes one |
| 9 | **Distribution**: Linux (#56), PadMint reports (#104) | AppImage ships since 0.10.0; SteamOS shortcut (#626) and RecompLauncher manifest (#694) in 0.14.0 | #56 closed once a Linux player confirms the AppImage |

## Waiting on reporters

- **Asked on 0.13.0 (Dec 1, 14-day window Dec 15):** #657, #620, #535, #336.
- **Fixed in 0.14.0 `main` (will ask to confirm once 0.14.0 publishes):** #683, #671, #644, #336, #535.
- **Older reports pinged Nov 29 / Dec 3:** #670, #575, #505, #483, #238, #188.

## Waiting on Chris

- Publishing 0.14.0 once the Mac/Apple artifacts, PadMint player check, Windows zip and Linux AppImage are ready ([RELEASE_0.14.0.md](status/RELEASE_0.14.0.md), [WINDOWS_BUILD_0.14.0.md](status/WINDOWS_BUILD_0.14.0.md)).
- Decision on #551 (`GXSetDrawDone` overlap exactness bar) and `RecompCore#39` / #342 for 0.15.0.

Not planned now: Japanese discs (#60; PAL is requested again in #507), Intel Macs (#48) and Switch (#62). CPUs without AVX2 keep their build
requirement (#77).
