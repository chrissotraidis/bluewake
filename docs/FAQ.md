# BlueWake FAQ

More answers for players. The main questions are in the [README](../README.md#frequently-asked-questions).

<details>
<summary><strong>I used Wind Waker Recomp. What changes?</strong></summary>

Wind Waker Recomp has moved here. Elliott no longer maintains it or works on BlueWake. His work from
that project is part of BlueWake, with his authorship kept, and Chris maintains BlueWake.

- BlueWake's Windows build is built from BlueWake itself and replaces Wind Waker Recomp 0.4.0. Smooth
  Motion is off by default (press **F10** to turn it on), and 0.4.0's experimental 60 FPS game logic is
  gone.
- Saves carry over, because both use `%APPDATA%\BlueWake`. Back that folder up before switching.
- Bugs and requests go to [BlueWake's issues](https://github.com/chrissotraidis/bluewake/issues). Say which
  build you use and attach your session log.

How the move happened and what's left of it: [migration status](MIGRATION_STATUS.md).

</details>

<details>
<summary><strong>Why does the first build take so long?</strong></summary>

Besides translating the game, the builder tunes your app for speed. It runs the game briefly on your
Mac without a window, records which code runs most, then compiles your app with those counts. This
profile comes from the game itself, so it can't be published. You don't need to play or supply a save.
Skipping it with `--no-train` makes the build faster, but the game measured about 27.5 FPS instead of
30 at the Outset Island pier on an iPad Pro (M2). Rerunning the same command reuses finished work.

</details>

<details>
<summary><strong>Which mods are there?</strong></summary>

Open **⋯ › Mods** on iPhone and iPad, or **F1 › Mods** on Mac, Windows and Linux. Mods apply the next
time BlueWake starts and never change your saves.

- **Widescreen** 16:9, 16:10, 21:9 and two ultrawide presets (21:9 · 2560x1080 and 21:9 · 3440x1440),
  with the HUD placed to fit. On Mac, Windows and Linux it's **F1 › Mods › Widescreen**.
- **Wind Waker HD textures**, first in Mods on every build. Turn **HD textures** on, see how many textures
  it found, and choose or install a pack (see the next answer).
- **Better Wind Waker**: Swift Sail, instant text, faster animations and more, each set separately.
- **Gameplay extras** under **⋯ › Gameplay** or **F1 › Gameplay**: Jump & Sprint, Fast Transitions, Quick
  Doors, Sail on Z (Mac, Windows and Linux) and Speed up (hold Tab to run the game faster than realtime).

Code mods are built into your app, so a module built before an update does not gain newer Better Wind
Waker settings or 16:10 until you rebuild it. See [Mods](MODS.md).

</details>

<details>
<summary><strong>Where do I put Hypatia's texture pack?</strong></summary>

Extract the pack. Its **`GZL` folder holds the textures**. Keep its subfolders and filenames as they are.

- **Mac, Windows and Linux:** press **F1 › Mods › Choose texture pack folder…** and select `GZL`. On
  Windows you can also use **Open the texture folder** (`%APPDATA%\BlueWake\Load\Textures\GZLE01`)
  and copy `GZL` into it.
- **iPhone and iPad:** use **⋯ › Mods › Install Texture Pack…** and select `GZL` in Files.

Then turn on **HD textures** and restart BlueWake. The section shows how many textures it found. Leave
the pack's **Optional Textures** out unless you pick specific ones, since they compete with the main
textures. You don't need its **WideScreen Patch**, because BlueWake has widescreen built in. For a
smaller pack on iPhone and iPad, see [Mods](MODS.md#installing).

</details>

<details>
<summary><strong>Can I use my Dolphin saves?</strong></summary>

Yes, for USA (`GZLE01`) in-game saves. Dolphin save states are not supported. Export a `.gci` from
Dolphin's **Tools › Memory Card Manager**.

- **iPhone, iPad and Android:** copy the save to your device and open
  **⋯ › Game Data & Saves › Import Dolphin Save…**. Pick the quest log and the BlueWake slot to put it
  in. The app backs up your current card first. Dolphin `.raw` cards work too. **Export Dolphin Save…**,
  in the same menu, writes all three of your quest logs out as a `.gci` Dolphin can open, and only
  reads your card.
- **Windows, Mac and Linux:** open the menu (Esc), then **Config › Dolphin saves** (since 0.12.0).
  **Import Dolphin Save...** asks for the `.gci` or `.raw`, then which quest log to bring in and where
  to put it. Your current card is copied to `Backups` beside it first, and BlueWake restarts (the Mac
  app closes) so the save loads. **Export Dolphin Save...** writes your three quest logs out as a `.gci`
  and only reads your card. Both open in the folder you last used for a Dolphin save. Renaming a `.gci`
  to `.card` will not work. From a source checkout, the [save helper](../tests/dolphin_save_import_cli.c)
  does the same from the command line: `inject` puts a Dolphin save into your card and `export` writes
  your card out as a `.gci`.

</details>

<details>
<summary><strong>Do controllers work?</strong></summary>

Yes. On iPhone and iPad, any controller iOS supports works, with rumble, camera inversion and button
remapping under **⋯ › Controller**. Mac, Windows and Linux work with Xbox, PlayStation, Switch Pro and
other SDL controllers. Remap buttons under **Settings › Controls › Controller button mapping** (F1 or
Esc opens settings). The same tab changes what the mouse buttons and keyboard keys press. The settings
menu works with a controller too: the D-pad or left stick moves, the game's A chooses, its B closes, LB
and RB change tabs and the right stick scrolls.

If BlueWake doesn't see your controller at all (a generic Bluetooth pad, for example), download
`gamecontrollerdb.txt` from [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB), put it
in the folder with your saves (`%APPDATA%\BlueWake` on Windows, `~/Library/Application Support/BlueWake` on a
Mac, `~/.local/share/BlueWake` on Linux, or the `user` folder in portable mode on Windows and Linux) and start
BlueWake again.

</details>

<details>
<summary><strong>Is there a Linux or Android version?</strong></summary>

Linux, yes. The native x86-64 port was merged in [#107](https://github.com/chrissotraidis/bluewake/pull/107),
and since 0.10.0 each release has a ready-made AppImage. You can also build it from your own disc with
[the Linux guide](LINUX.md).

Android is experimental and you build it yourself. The Android port
([#93](https://github.com/chrissotraidis/bluewake/pull/93), by LiquidAzir) is in `main` since October 17, and
[the Android guide](ANDROID.md) builds an APK from your own disc on a Windows PC. It has been checked on
a Galaxy Z Fold 7, where Outset runs at full speed. There is no ready-made APK, because it would hold game
code. Follow [#75](https://github.com/chrissotraidis/bluewake/issues/75) for news.

</details>

<details>
<summary><strong>Does the Tingle Tuner work?</strong></summary>

No. The Tingle Tuner needs a Game Boy Advance linked to the GameCube, and BlueWake doesn't emulate one,
so its co-op features aren't available. Better Wind Waker's **Tingle Chests without the Tingle Tuner**
(on by default, under Mods) lets you open Tingle Chests with ordinary bombs and shows them on the maps.

</details>

<details>
<summary><strong>Windows says the download is a virus</strong></summary>

BlueWake isn't code-signed yet, so antivirus programs sometimes block a brand-new release they haven't
seen before. Download it only from the [Releases page](https://github.com/chrissotraidis/bluewake/releases/latest),
check the zip against the release's `SHA256SUMS`, and see
[If Windows says it's a virus](WINDOWS.md#if-windows-says-its-a-virus) for what to do next. Please
tell us the detection name it showed.

</details>

<details>
<summary><strong>BlueWake.exe does nothing when I open it</strong></summary>

First check your processor. The Windows build needs a CPU with AVX2 (Intel Haswell from 2013, AMD
Ryzen, or newer). Without it, BlueWake shows "BlueWake can't run on this processor" and closes. Check
your CPU in **Settings › System › About**.

If your CPU has AVX2:

1. Run `BlueWake.exe` from the complete unpacked folder, not from inside the ZIP.
2. Open `%APPDATA%\BlueWake\logs` and attach the newest `session-*.log` (and any `crash-*.log`) to
   an issue, with your CPU, GPU and Windows version. If no new log appears, say so.
3. If Windows names a missing DLL, unpack the complete download again. Don't collect DLLs from other sites.

Don't delete `%APPDATA%\BlueWake` to troubleshoot, because it holds your saves and settings.

</details>
