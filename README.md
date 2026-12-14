# BlueWake

<p align="center">
  <img src="apple/ios/resources/AppIcon83.5@2x.png" width="128" height="128" alt="BlueWake app icon">
</p>

<p align="center">
  <img alt="iPhone, iPad, Mac, Windows, Linux and Android" src="https://img.shields.io/badge/platform-iPhone%20%7C%20iPad%20%7C%20Mac%20%7C%20Windows%20%7C%20Linux%20%7C%20Android-0A84FF">
  <img alt="iOS and iPadOS 17+" src="https://img.shields.io/badge/iOS%20%2F%20iPadOS-17%2B-0A84FF?logo=apple">
  <img alt="Aurora renderer on Dawn" src="https://img.shields.io/badge/renderer-Aurora%20on%20Dawn-5E5CE6">
  <img alt="Statically recompiled game code" src="https://img.shields.io/badge/game%20code-static%20recompilation-FF9F0A">
  <img alt="Experimental" src="https://img.shields.io/badge/status-experimental-FFD60A">
  <img alt="Game data not included" src="https://img.shields.io/badge/game%20data-not%20included-FF453A">
  <a href="https://github.com/chrissotraidis/padmint"><img alt="Build BlueWake with PadMint" src="https://img.shields.io/badge/PadMint-build%20your%20own-3EB489"></a>
  <a href="https://discord.gg/xwHfUD2bxW"><img alt="Join the community on Discord" src="https://img.shields.io/badge/Discord-Join%20the%20community-5865F2?logo=discord&amp;logoColor=white"></a>
</p>

**The Legend of Zelda: The Wind Waker on iPhone, iPad, Mac, Windows, Linux and Android, running a static recompilation of the GameCube original.**
BlueWake adds touch controls with a layout editor, controller and keyboard
support with remapping, render resolution up to 8×, mods such as widescreen, HD
texture packs and Better Wind Waker, and the experimental Smooth Motion.

BlueWake translates the game's PowerPC code ahead of time with
[DolRecomp](https://github.com/chrissotraidis/DolRecomp) and runs it on
[RecompCore](https://github.com/chrissotraidis/RecompCore), a runtime derived
from [Dolphin](https://dolphin-emu.org/) with the Aurora renderer and Dawn, both
forked for BlueWake. It continues [Wind Waker Recomp](https://github.com/elliotttate/Wind-Waker-Recomp)
by [Elliott (@elliotttate)](https://github.com/elliotttate), whose Windows port
and rendering, camera, gameplay and performance work are part of BlueWake. The
touch controls are adapted from [SunPad](https://github.com/chrissotraidis/sunpad),
and the [Wind Waker decompilation](https://github.com/zeldaret/tww) is used for
research. Chris maintains BlueWake with many contributors. See
[full credits](docs/CREDITS.md).

> [!IMPORTANT]
> **Bring your own disc.** BlueWake needs your own legally obtained copy of *The Wind Waker* for
> GameCube, USA version (`GZLE01`, revision 0). This repository contains no disc image, game assets
> or saves.

<a id="getting-started"></a>
<a id="install"></a>
## Get BlueWake

| You play on | What to do |
| --- | --- |
| **Windows** 10 or 11 | [Download the ready-made build](#windows) and choose your disc image |
| **Linux** (x86-64) and Steam Deck | [Download the AppImage](#linux) and choose your disc image |
| **iPhone or iPad** | [Build your own app](#iphone-and-ipad) on an Apple Silicon Mac or, experimentally, a Windows PC, then install it |
| **Mac** (Apple silicon) | [Build your own app](#mac) from this repository |
| **Apple TV** | Follow the [tvOS build guide](docs/TVOS_BUILD.md) (experimental) |
| **Android** (arm64) | [Build your own APK](docs/ANDROID.md) on a Windows PC or a Mac (experimental) |

On Mac, iPhone, iPad, Apple TV and Android, the app you build contains code translated from your disc.
**It is yours alone. Never share or upload it.**

**Coming from Wind Waker Recomp?** It has moved here, and its Windows saves carry over. See the
[full FAQ](docs/FAQ.md) for what changes.

### Windows

1. Download [`BlueWake-v0.14.0-windows-x64.zip`](https://github.com/chrissotraidis/bluewake/releases/download/v0.14.0/BlueWake-v0.14.0-windows-x64.zip)
   from the [latest release](https://github.com/chrissotraidis/bluewake/releases/latest). It is ready to play,
   with no PadMint or Mac needed.
2. Unpack the whole ZIP and run `BlueWake.exe`.
3. On first launch, choose your disc image (`.iso` or `.gcm`). Convert a Dolphin `.rvz` to ISO in
   Dolphin first: right-click the game and choose **Convert File**.

You need a CPU with AVX2 (Intel Haswell from 2013, AMD Ryzen, or newer) and a Direct3D 12 GPU. Since
0.8.0 an older GPU gets Direct3D 11 instead of a black screen, which has not been checked on such a PC
yet. To build it yourself from your disc, see [BlueWake on Windows](docs/WINDOWS.md).

### Linux

1. Download [`BlueWake-v0.14.0-linux-x86_64.AppImage`](https://github.com/chrissotraidis/bluewake/releases/download/v0.14.0/BlueWake-v0.14.0-linux-x86_64.AppImage)
   from the [latest release](https://github.com/chrissotraidis/bluewake/releases/latest). It is ready to play,
   and built to run on SteamOS too.
2. Make it executable (`chmod +x`, or Properties › Permissions in the Deck's desktop mode) and run it.
3. On first launch, **BlueWake Setup** asks for your disc image (`.iso` or `.gcm`). `--setup` opens it again later.

You need an x86-64 CPU with AVX2, a Vulkan driver and glibc 2.38 or newer, which SteamOS and current
distributions have. To build it yourself from your disc, see [BlueWake on Linux](docs/LINUX.md).

### iPhone and iPad

You need a Mac with Apple silicon, Xcode with its iOS platform and at least 25 GB of free space, your
`GZLE01` revision 0 disc image, an A13 or newer iPhone or iPad on iOS/iPadOS 17 or later with Developer
Mode on, and an Apple ID for signing. A free Apple ID works, but its apps expire after seven days.

1. **Build your app** with [PadMint](https://github.com/chrissotraidis/padmint): open it, choose BlueWake
   and pick your disc. It takes the app from the [latest release](https://github.com/chrissotraidis/bluewake/releases/latest)
   and adds the game made from your disc. Expect a first build of well over an hour. PadMint can also
   build it on a Windows PC, experimentally ([On a Windows PC](docs/BUILD_YOUR_OWN.md#on-a-windows-pc-experimental)).
   To build from the latest source instead, run this from a checkout of this repository:

   ~~~bash
   scripts/builder/build.sh "/path/to/The Legend Of Zelda The Wind Waker.iso" --ipa build/BlueWake.ipa
   ~~~

   Add `--source-only` first to check your tools and disc in a few minutes.
2. **Install the IPA** with Sideloadly, AltStore, SideStore or Xcode. On Windows, use Sideloadly.
3. **Copy the same disc image to your device.** In Finder on a Mac, or the Apple Devices app on
   Windows, select the device, open **Files** and drag it onto **BlueWake**. The app imports it on
   first launch.

PadMint's GitHub Cloud Build can't make BlueWake, because the build turns code from your own disc into
the app and has to run on your own computer. Without a Mac, you can play the [Windows](#windows) or
[Linux](#linux) version. Step by step, with updating and troubleshooting:
[Build your own BlueWake](docs/BUILD_YOUR_OWN.md). If you used PadMint, please tell us how it went in
[#104](https://github.com/chrissotraidis/bluewake/issues/104), whether it worked or not.

### Mac

~~~bash
scripts/builder/build.sh "/path/to/your/GZLE01.iso" --platform macos --out build/macos
~~~

This writes `build/macos/packaged/BlueWake.app`, which you can move anywhere. Saves are kept in
`~/Library/Application Support/BlueWake`, so replacing the app keeps them. Details:
[Mac personal app](docs/BUILD_YOUR_OWN.md#mac-personal-app).

## Current status

[BlueWake 0.14.0](https://github.com/chrissotraidis/bluewake/releases/tag/v0.14.0) adds a new desktop
settings menu. Press **F1** to remap keys under **Controls** or choose a render resolution under **Display**.
With Better Wind Waker enabled, open **Mods › HUD** to hide individual corners or turn on **Dynamic HUD**.

- **Tested:** the opening and prologue, Outset Island, sailing the Great Sea, Windfall, a late-game
  Hyrule save, menus, and saving and reloading with the game's own memory card. Later dungeons and
  boss fights are largely untested, so please [report](#report-a-problem) what you find there.
- **Works:** touch controls with a layout editor, controllers and keyboards with button remapping, an
  FPS display, render resolution up to 8×, 16× anisotropic filtering, aspect ratio, save backup and
  restore, Report a Problem, and the mods in the FAQ below.
- **On its way:** the settings menu itself in [another language](docs/LANGUAGES.md), from a text file a
  translator writes, with no build needed

| Device | Developer build |
| --- | --- |
| iPad Pro 12.9" (M2) | Steady 30 FPS at full speed, with brief dips at area loads |
| iPhone 14 (A15) | 30 FPS in most play, about 25 to 27 FPS in the busiest scenes. Touch controls sit in the black bars beside the picture |
| Older devices | A13 or newer is required. Slower chips have not been measured |

30 FPS is the game's own frame rate. These numbers come from the developer build, and frame-rate tests
of player-built apps on iPad are still to come. The Mac, Windows, Linux, Android and Apple TV versions
remain experimental.

**Known issues:** changing areas can briefly stall, some objects can take a moment to appear the first
time you visit an untested area, and busy scenes on iPhone drop below 30 FPS. What's being worked on is
in [the plan](docs/GOAL_LOOP.md) and [the priorities](docs/PRIORITIES.md). What each Windows build was
checked for is in [Windows tasks](docs/WINDOWS_TASKS.md).

## Frequently asked questions

<details>
<summary><strong>Can I download it?</strong></summary>

On Windows and Linux, yes. The [Releases page](https://github.com/chrissotraidis/bluewake/releases/latest) has a
ready-made Windows build and a Linux AppImage, both needing your own disc image. On Mac, iPhone and iPad,
you build your own app from your disc (see [Get BlueWake](#get-bluewake)). If an app-only download says
"Translated game code: Missing", add your game with PadMint.

</details>

<details>
<summary><strong>Why does it need my disc, and which version works?</strong></summary>

The game's code is translated from your disc during the build, and the game's graphics, sound and
world data are read from your disc while you play. Neither is included here.

Only the GameCube USA release, `GZLE01` revision 0, works. The build checks the disc and refuses others.
The Wii U *Wind Waker HD* is a different game and can't be used as the disc, but you can
[import its textures from your own HD disc](docs/WWHD_TEXTURES.md) into a texture pack.

</details>

<details>
<summary><strong>Is this an emulator?</strong></summary>

Not in the usual sense. BlueWake translates the game's PowerPC code (the main program and all 415 of
its modules) into native code ahead of time, on your computer. Nothing is compiled while you play, so
it needs no JIT. A few rare instructions fall back to an interpreter. The hardware around the CPU
(graphics, audio, memory card, timing) comes from a runtime derived from [Dolphin](https://dolphin-emu.org/).

</details>

<details>
<summary><strong>Why 30 FPS, and how does Smooth Motion work?</strong></summary>

30 FPS is the game's own frame rate on the GameCube. Running the game faster would also make gameplay
faster. Smooth Motion matches objects between two game frames, works out where they are in between, and
renders extra views of the scene. **Game logic stays at 30 updates per second.** It uses no AI image
generation or DLSS, and it doesn't blend two finished screenshots.

On iPhone and iPad, **⋯ › Display › Smooth Motion (Experimental)** offers 60 FPS and, on ProMotion
screens, 120 FPS. On desktop you can also match your display, up to 240 FPS. It is off by default. Turn
it off if you see glitches or slowdowns.

</details>

<details>
<summary><strong>Which mods are there?</strong></summary>

Widescreen (16:9, 16:10, 21:9 and two ultrawide presets), Wind Waker HD texture packs, Better Wind Waker,
and gameplay extras such as Jump & Sprint and Speed up. Open **⋯ › Mods** on iPhone and iPad, or
**F1 › Mods** on Mac, Windows and Linux. Mods apply the next time BlueWake starts and never change your
saves. See [Mods](docs/MODS.md) and the [full FAQ](docs/FAQ.md).

</details>

<details>
<summary><strong>Where are my saves, and will updates keep them?</strong></summary>

Saves are in **GZLE01.card**: in Files under **On My iPhone/iPad › BlueWake › BlueWake**,
**`%APPDATA%\BlueWake`** on Windows, **`~/.local/share/BlueWake`** on Linux, or
**`~/Library/Application Support/BlueWake`** on a Mac. Windows and Linux also have a portable mode
([Windows](docs/WINDOWS.md#your-saves-and-logs), [Linux](docs/LINUX.md)).

On iPhone and iPad, **⋯ › Game Data & Saves › Back Up Saves…** exports a copy, and **Restore Saves…**
brings one back. Updates keep your saves as long as you install over the existing app. **Deleting
BlueWake deletes its saves**, so back them up first and never delete the app to update it.

</details>

<details>
<summary><strong>Was AI used to make it?</strong></summary>

Yes. BlueWake uses substantial AI assistance for code, tests, documentation, debugging and maintenance.
There is no audited percentage of AI-generated code. [The plan](docs/GOAL_LOOP.md),
[the priorities](docs/PRIORITIES.md) and each release's record say what was actually checked, and on what.
Commits and the contributor list name the people working on BlueWake, whatever tools they use. This
describes BlueWake's workflow, and leaves the authorship of Wind Waker, Wind Waker Recomp and BlueWake's
other upstream projects with their authors.

</details>

<details>
<summary><strong>Where are the other answers?</strong></summary>

The [full FAQ](docs/FAQ.md) covers moving from Wind Waker Recomp, why the first build takes long, each
mod, HD texture packs, Dolphin saves, controllers, the Linux and Android versions, the Tingle Tuner, and
what to do when Windows flags the download or `BlueWake.exe` doesn't open.

- [Build your own BlueWake](docs/BUILD_YOUR_OWN.md): the player's guide for iPhone, iPad and Mac
- [BlueWake on Windows](docs/WINDOWS.md): playing and building on Windows
- [BlueWake on Linux](docs/LINUX.md): building and playing on Linux and the Steam Deck
- [Apple TV build](docs/TVOS_BUILD.md) and [device build options](docs/DEVICE_BUILD.md)
- [Mods](docs/MODS.md), [Wind Waker HD textures](docs/WWHD_TEXTURES.md) and the
  [developers' stage select](docs/STAGE_SELECT.md)
- [The menu in another language](docs/LANGUAGES.md): a text file a translator writes, no build needed
- [The Builder](docs/BUILDER.md): how the build works, and reusing it for other ports
- What's being worked on: [the plan](docs/GOAL_LOOP.md) and [the priorities](docs/PRIORITIES.md); how Wind Waker
  Recomp became BlueWake: [migration status](docs/MIGRATION_STATUS.md)
- [History](docs/archive/HISTORY.md), [porting history](docs/archive/PORTING_HISTORY.md) and
  [legal and provenance](docs/research/LEGAL_AND_PROVENANCE.md)

</details>

<a id="getting-help"></a>
## Report a problem

On iPhone and iPad, **⋯ › Help & Feedback › Report a Problem on GitHub** opens a prefilled issue. Say
which device, where in the game it happened and what you saw, and attach the session logs with **Share
Session Log** in the same menu. It shares this session's log and the one before, so after a crash, reopen
BlueWake and share. On Windows, the logs are in `%APPDATA%\BlueWake\logs`. You can also
[open an issue](https://github.com/chrissotraidis/bluewake/issues) directly.

Never attach a disc image, game files, an IPA or other build, saves, optimization profiles, or signing
and provisioning files.

## Build and contribute

The builder, `scripts/builder/build.sh`, checks your disc, translates the game and builds the app from a
checkout. Every change goes through a pull request into `main`, and [AGENTS.md](AGENTS.md) holds the rules
for everyone working here, including attribution. Run `scripts/audit_repo.sh` and the checks that fit
your change.

[Build your own BlueWake](docs/BUILD_YOUR_OWN.md) · [The Builder](docs/BUILDER.md) ·
[Architecture](docs/architecture/Overview.md) · [Build process](docs/architecture/Build.md) ·
[Windows](docs/WINDOWS.md) · [Linux](docs/LINUX.md) · [Android](docs/ANDROID.md) ·
[Apple TV](docs/TVOS_BUILD.md) · [Device build options](docs/DEVICE_BUILD.md) ·
[Stage select](docs/STAGE_SELECT.md) · [Releasing](docs/RELEASING.md) ·
[History](docs/archive/HISTORY.md) · [Porting history](docs/archive/PORTING_HISTORY.md) ·
[Legal and provenance](docs/research/LEGAL_AND_PROVENANCE.md)

## Community and support

[Join the Discord](https://discord.gg/xwHfUD2bxW) for help and news. It is one community for BlueWake and
its sibling projects, such as KartPad, MeleePad and SunPad. Ask about setup, building with PadMint and
installing, share how it runs on your device, and hear about new releases first.

Found a bug? [Open an issue](https://github.com/chrissotraidis/bluewake/issues) with your device, its OS
version and the steps that led to it.

## License

BlueWake is licensed under the [GNU GPL, version 3 or later](LICENSE), the license its Dolphin-derived
runtime and [SunPad](https://github.com/chrissotraidis/sunpad)-derived touch controls allow together.
See [RIGHTS_AND_LICENSES.md](RIGHTS_AND_LICENSES.md) for details and for game content.

BlueWake is an independent fan project, not affiliated with or endorsed by Nintendo. *The Legend of
Zelda*, *The Wind Waker* and GameCube are trademarks of Nintendo. You need your own legally obtained
disc and are responsible for following the laws that apply to it.

## Legal

BlueWake is an unofficial, fan-made project. It is not affiliated with, endorsed
by, or sponsored by Nintendo. The Legend of Zelda: The Wind Waker and related
names and marks are trademarks of Nintendo (and their respective owners). The
source code in this repository contains no game data, disc images, or extracted
assets. To use it, you need your own legally obtained copy of the game. On Mac,
iPhone, iPad, Apple TV, Linux and Android, you build it yourself on your own
machine. Please don't share game files or builds made from them.
