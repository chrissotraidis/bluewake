# Mods

BlueWake has a **Mods** section in the in-game ⋯ menu on iPhone and iPad, and a **Mods** tab in the F1 menu
on Mac, Linux and Windows. **Wind Waker HD textures** comes first in it on every build. Each mod takes
effect the next time BlueWake starts, and none of them changes your saves.

| Mod | What it does | What you need |
| --- | --- | --- |
| Widescreen 16:9 | The community 16:9 code (Dolphin's GZLE01 Gecko code): a wider field of view with the HUD placed for 16:9, letterboxed on a 4:3 iPad | Nothing; it is built in |
| Widescreen 16:10 | The same code with its aspect-dependent values recomputed for 16:10 (Mac displays, most iPads' shape is closer to it); one widescreen mod at a time | Nothing; it is built in |
| Widescreen 21:9 | The same code recomputed for 21:9 ultrawide desktop displays (Windows, Linux, Mac). It is 21/9 = 2.3333, which no panel is: on a 2560x1080 or 3440x1440 monitor it leaves a thin black bar beside the picture | Nothing; it is built in |
| Widescreen 21:9 · 2560x1080 | The same code recomputed for the 2.3704 shape most 2560x1080 ultrawides are, so the picture reaches the edges (Windows, Linux, Mac) | Nothing; it is built in |
| Widescreen 21:9 · 3440x1440 | The same code recomputed for the 2.3889 shape 3440x1440 ultrawides are (Windows, Linux, Mac) | Nothing; it is built in |
| Native cutscene framing | In widescreen, cutscenes fill the screen instead of a strip between black bars, as Wind Waker HD shows them, and the opening legend keeps its shape instead of being stretched (Windows, Linux, Mac) | Nothing; it is built in |
| HD Textures | Replaces the game's textures with a Dolphin-format pack, such as [Hypatia's HD pack](https://forums.dolphin-emu.org/Thread-hypatia-s-tloz-the-wind-waker-hd-pack-v2-0001a) or [the textures from your own Wind Waker HD disc](WWHD_TEXTURES.md) | The pack's `tex1_…` images: on iPhone and iPad in `Documents/BlueWake/Load/Textures/GZLE01` (Install Texture Pack… copies them there); on the desktop, any folder picked with Choose texture pack folder… |
| Better Wind Waker | [Better Wind Waker](https://github.com/WideBoner/betterww)'s quality-of-life changes from Wind Waker HD, each its own setting: Swift or Brisk Sail, instant text, faster rolling, grappling, block pushing, climbing and crawling, Tingle Chests without the Tuner, an unrestricted boat, no song replays, turning while swinging, a faster Ballad of Gales, skipping the opening movie, an inverted camera, a revealed sea chart. With them, BlueWake's own switches: the sea compass (on, the red end points the way you're sailing, on a north-up dial, as in Wind Waker HD); no heart pulsing, where the HUD's heart no longer beats and its low-health beat with it; its shorter Triforce quest: five chests that held Triforce Charts give their shards, as in Wind Waker HD; its 500 Rupee wallet from the start, as in Wind Waker HD; and its Hero Mode: double damage and no Recovery Hearts, as in Wind Waker HD. With it on, the [HUD](#hud) settings: hide each corner of the HUD, or fade it until it's needed | Nothing; it is built in |

On the iPad, `Documents/BlueWake` is **On My iPad › BlueWake › BlueWake** in the Files app.

## Installing

**Widescreen:** on iPhone and iPad, turn on *Widescreen 16:9* or *Widescreen 16:10* (turning one on turns
the other off); on Mac, Windows and Linux, pick 16:10, 16:9, 21:9 or one of the two 2560x1080 / 3440x1440
presets in **F1 › Mods › Widescreen**. Then
restart BlueWake. The 16:10 code is generated from the 16:9 one by `scripts/mods/widescreen_aspect.py`:
each value it changes (the camera aspect, which also widens the game's view culling, the 2D bounds, HUD
and map positions, a few instruction immediates) is interpolated between the game's 4:3 value and the
16:9 value, and the three HUD constants it loads from the game's pool take the nearest pool value. The 21:9
code is generated the same way, with the 16:9 change carried on 2.25 times as far (its pool constants land
within half a pixel); the HUD elements the 16:9 code leaves in place stay where the 4:3 game puts them, so
at 21:9 they sit further in from the edges. The 2560x1080 (`64:27`) and 3440x1440 (`43:18`) presets are
generated the same way at t = 2.3333 and 2.375, and take the nearest pool constant to each value their wider
HUD wants. On the desktop hosts, `BLUEWAKE_ASPECT=16:10`, `16:9`, `21:9`, `64:27` or `43:18` (the menu's
aspect setting, or `--aspect`) selects the mod and the frame buffer shape together.
At 21:9 the picture is no taller than 4:3's, so the follow camera starts one wheel notch further back
(`BLUEWAKE_CAMERA_DISTANCE`, 1.12 there and 1 otherwise; the wheel still moves it from there). At the default 3× render resolution 16:9
renders 2560×1440 and 16:10 2304×1440 (the 4:3 picture's height, widened), so the game's letterbox bars line up with the scene;
if an older device struggles, 2× renders 1707×960.

**Native cutscene framing:** on Mac, Windows and Linux, turn it on in **F1 › Mods**; it takes effect at once.
The game's cutscene bars are a scissor in `camera_draw`: `mTrimHeight` lines at the top and bottom of the
480-line picture, eased in a quarter of the way each frame. With the switch on, `camera_draw` sees no trim and
the camera's vertical view narrows to the band the bars would have left, so the picture zooms in where the bars
would come in. At 16:9 that is what 4:3 showed between the bars; wider screens show a little more at the sides,
never less than 4:3's width. It only works in widescreen: at 4:3 cutscenes keep their bars, and so does the
telescope at any width. The game's values go back before the camera's next update, and before a save state is
written. In widescreen it also unstretches the opening legend: Dolphin's 16:9 code has the legend's screen draw
with no 2D port (`li r4,0` at `0x80234528`), so it fills the window stretched, text and all; with the switch on,
that draw gets the game's widened port, and the 4:3 panels sit between black sides.
`BLUEWAKE_NATIVE_CUTSCENE_FRAMING=1` sets it; `BLUEWAKE_LETTERBOX_TRACE=1` and `BLUEWAKE_LEGEND_TRACE=1` log what
each part does.

**HD textures:** download a Dolphin-format pack for GZLE01. On the iPad, Hypatia's *Android-Lite* build
(3× resolution, about 530 MB of PNG files) fits comfortably; the full-size PC builds need several GB of
memory. Copy the folder of `tex1_…` images (in Hypatia's pack, the `GZL` folder) into
`Load/Textures/GZLE01`, turn on *HD Textures* and restart. Subfolders are searched, `_mipN`
sidecar mipmaps are used, and PNG and DDS files both work. Once started with a pack on, the menu shows how many
textures the renderer actually loaded alongside the on-disk count (including on iPhone, iPad and Android). On the
desktop, **Choose texture pack folder…** uses a pack where it is, with nothing copied: the status line is green when
the renderer loaded replacements from the active folder, amber while a newly chosen folder waits for the next launch,
red when the folder is empty or 0 textures loaded (with why), and grey when off.

Two switches under it, on Mac, Linux and Windows, both off until turned on and both for the next launch:

- **Keep the game's shading tables** leaves out a pack's files for the 37 textures the game shades with rather than
  draws (its toon tables: light and shadow thresholds, metal and ice ramps; `runtime/host/src/texture_pack_tables.h`).
  Hypatia's pack replaces 15 of them, 12 as faithful enlargements; three differ: its shadow threshold table shrinks
  the shadow in Link's hair and makes its edge jagged, a rock's ramp is solid where the game's fades, and the
  Chuchu's ramp is lighter. With the switch on, the game's own tables stay and the rest of the pack is unchanged. `BLUEWAKE_TEXTURE_PACK_KEEP_TABLES=1`; Aurora's `DOL_AURORA_TEXTURE_PACK_SKIP` takes
  any list of `tex1_…` names.
- **Save the textures the pack lacks** is for pack makers: each texture the game draws that the pack has no file for
  is named once in the log (`texture_replacement: missing runtime key … file=tex1_….dds`) and saved as an editable
  `.dds` in `texture_dumps`, in BlueWake's data folder, ready to paint or upscale and put in the pack under that name.
  `BLUEWAKE_TEXTURE_DUMPS=1`; `DOL_AURORA_TEXTURE_REPORT_MISSING=1` alone logs the names without saving files.

You can also [import compatible textures from your own Wii U Wind Waker HD
disc](WWHD_TEXTURES.md). The local importer creates a Dolphin-format pack;
add it the same way, in **Mods › Wind Waker HD textures**.

**Better Wind Waker:** turn on *Better Wind Waker*, pick its settings in **⋯ › Mods › Better Wind Waker
Settings** and restart. Each of Better Wind Waker's settings is a switch of its own, on or off by Better
Wind Waker's defaults until you change it: instant text (and holding B to advance), Swift Sail (or Brisk
Sail, which brakes harder), faster rolling, grappling, block pushing and climbing, Tingle Chests without
the Tingle Tuner, turning while swinging, no song replays and a faster Ballad of Gales start on;
an unrestricted boat, skipping the opening movie, an inverted camera, revealing the sea chart,
correcting the sea compass, the shorter Triforce quest and
the 500 Rupee wallet and Hero Mode start off. The sea compass switch is BlueWake's own, not Better Wind
Waker's. On, the red end points the way you're sailing, on a north-up dial, as in Wind Waker HD. Off,
it points north. The switch nops the negation at `0x801FD37C`. No patched disc is needed. The
shorter Triforce quest is BlueWake's own too, off until chosen: as in Wind Waker HD, the chests that held
Triforce Charts 2, 4, 6, 7 and 8 (the Cabana, the Ghost Ship, Savage Labyrinth floor 30, the Stone
Watcher and Overlook caves) give the Triforce Shard that chart leads to, so only Charts 1, 3 and 5 still
need Tingle and a salvage. A native hook in `daTbox_c::actionOpenWait` swaps the chest's item just
before the game shows it, so the shard's own get-item demo plays. Swift
Sail's new sail texture and icons are Wind Waker HD's art and are not included (an HD texture pack can supply them); its name stays "Sail". On the Mac host,
`BLUEWAKE_MODS=betterww` turns the settings on and `BLUEWAKE_OPTIONS=name,-name,...` changes them
(`none` first turns them all off); `scripts/mac/run_host.sh` takes `BWW=1` and `OPTIONS=`.

**A 500 Rupee wallet from the start** (a Better Wind Waker switch of BlueWake's own, off until chosen): as
in Wind Waker HD, the first wallet holds 500 Rupees instead of 200, so Tingle's 398 Rupee charts no longer
need an upgrade; the upgrades still hold 1000 and 5000. It changes the wallet's size where the counter caps
the Rupees (`0x801FC360`) and where Beedle works out how many fit when he buys Spoils.

**Hero Mode** (a Better Wind Waker switch of BlueWake's own, off until chosen): as in Wind Waker HD, Link
takes double damage and no Recovery Hearts appear, from grass, pots, enemies or anywhere else; fairies,
potions, soup, Heart Pieces and Heart Containers still heal. One native hook doubles what
`daPy_lk_c::setDamagePoint` takes away (enemies, traps, fire and lava all go through it); another keeps
`daItem_c::_daItem_create` from making a Recovery Heart, the way the game skips an item already picked up.

## Forest Water Challenge assistance

On Mac, Windows and Linux, **F1 › Gameplay › Forest Water Challenge** has two independent
options, both off by default and separate from Better Wind Waker:

- **Keep watered trees when time runs out:** Forest Water still expires and
  becomes ordinary water, but watered trees retain their progress. Collect more
  Forest Water to finish the remaining trees; progress uses the normal save data.
- **30-minute Forest Water timer:** newly collected Forest Water lasts 30 minutes
  instead of 20. This does not reset or extend an already running timer.

The switches apply immediately, without restarting. They are saved as
`BLUEWAKE_FOREST_WATER_KEEP_TREES=1` and `BLUEWAKE_FOREST_WATER_30_MINUTES=1`.
With both off, the original challenge rules apply. The host adjusts the game's
fresh-water timer reset, expired-water progress clear and watered-tree wilt check;
the original timer and bottle expiration logic still execute.

## Better Wind Waker's settings as game options

Better Wind Waker patches the disc: assembly patches to the executable and modules, added code, changed
values and changed message data. BlueWake does the same things at runtime, from
`mods/betterww/options.txt`:

- **Option sites.** The instructions a setting changes (a `nop`, a branch made unconditional, a
  different constant) are listed with the setting's switch. DolRecomp's `--option-sites` translates each
  site both ways and picks one by `dolrecomp_option_flags[switch]` at run time, so the game is translated
  once for every combination of settings. Only the chunks that hold a site differ from the base
  translation (13 of main.dol's 206 chunks with the current list); they are the `betterww` mod's
  variants (3 more combine with a widescreen mod).
- **Native code.** What Better Wind Waker's added assembly did is C in `runtime/host/src/game_options.c`,
  called from hook sites: turning with the stick while swinging on a rope, negating the camera's
  C-stick axis, turning the wind to blow from behind King of Red Lions (through the game's own
  `dKyw_tact_wind_set`, entered from the hook), Swift Sail's braking, and its steadier boat (at twice the
  speed the boat's spring onto the swells overshot and sank him up to 60 units, the sea showing through
  the deck; `sail_steady.h` keeps him within 12 of the water).
- **Values.** The constants a setting changes (rolling speed, block pushing frames, the boat's speed) are
  written at boot while it is on; a module's go to its data at the linked address, where it stays for the
  session.
- **Message data.** For instant text the host patches the loaded messages as Better Wind Waker patches the
  disc's: every message draws its whole box at once and its timed waits wait no time.

Better Wind Waker's other changes are left out: its randomizer fixes, the custom player model and colours,
random enemy colours and the title and memory-card art.

## Art fixes

**F1 › Config › Fixes › Art fixes for flags, banners and capes (testing)** (`BLUEWAKE_ART_FIXES=1`), off by
default until each platform has been checked, and read when BlueWake starts. It draws the reefs', Forsaken
Fortress's and the cannon boats' flags, the floating barrels' banners, Darknut's and Phantom Ganon's capes and
the goal flag with their own art instead of noise (#545).

Those four modules (`d_a_majuu_flag`, `d_a_obj_buoyflag`, `d_a_mant`, `d_a_goal_flag`) hand GX a pointer to art
in their own data. GX keeps only the address's low bits, and these modules are linked below 0xC1800000, so the
cut address is real game memory and the art is read from whatever the heap holds there. (Modules linked higher
need nothing: their cut address lands past the retail 24 MiB, where the host looks it up as a module's.)

The fix is built like Better Wind Waker's options, in the mods step, so the base translation and its verified
digest don't change. `mods/moduleart/options.txt` puts a hook before each of the four modules' 26 calls to
`GXInitTexObj`, `GXInitTexObjCI`, `GXInitTlutObj` and `GXSetArray`; the RELs are translated with those hooks,
and the four chunks that hold them are the `moduleart` mod's variants, applied when the switch is on. The hook
(`game_options.c`) moves the art's pointer, when it is one of the four modules' own data, to a window the host
keeps for GX over the same bytes, one 64 KiB page a module from 0xC1F90000 (`host_art_fix_windows` in
`main.c`). The window is in the host's registry only: the game never sees it, and save states don't hold it. Its
cut address is past the retail 24 MiB too, where `host_graphics_guest_resolve` reads it as a module's. The
option is an `always` one: it has no switch of its own and isn't listed with Better Wind Waker's. A build
without mods has no `moduleart` chunks, and the switch does nothing there.

## HUD

BlueWake's own (#675), under **Mods › HUD**, with Better Wind Waker on (its site list carries the HUD's
hook). Every row at its default is the game's own HUD; changes take effect at once.

| Row | Choices |
|---|---|
| Upper left: hearts and magic | Shown, Hidden |
| Upper right: the buttons (R, B, A, X, Y, Z, their counts and arrows, and the camera icons under them) | Shown, Hidden |
| Lower left: the minimap (with the D-pad cross and its labels, the wind arrow, the sea compass and clock) | Shown, **Map only** (the minimap without the D-pad cross and its labels), Hidden |
| Lower right: rupees and keys | Shown, Hidden |
| Dynamic HUD | On or off |

With **Dynamic HUD** on, the corners left shown fade out when nothing needs them and come back when
something does: the hearts and magic when they change (damage, healing, a heart container, magic used,
Medli's or Makar's flight); the buttons when X, Y or Z is pressed; a camera icon under them (free camera, looking around) on its own
when it comes on or changes, and with the buttons; both upper corners in a fight or when
locked on; the rupees and keys together when they are counted up or down, got or spent; the D-pad cross
when the D-pad is pressed or the cross changes its layout. A corner fades in as the game fades its own
(five frames), stays about three seconds after the last reason and fades out over about half a second.
The three seconds count only while the game itself shows that corner, so after a fall and respawn, or a
cutscene, the corner still gets its full three seconds once the game's HUD is back. Corners on screen
together fade out together: a reason for one keeps every corner already showing up for as long.
The minimap itself never fades. Paused, the game's HUD is left as it is.

"In a fight" is the battle music's own test: each frame `dAttention_c::runSoundProc` finds the nearest
enemy inside its battle range (`mEnemyDistance`, 10000 when there is none), which also covers most bosses.

How: one native hook (`hook_hud`, id 9) at `dMeter_gaugeAlpha`, the meter's last step each game frame.
Every HUD pane's alpha for the frame is decided by then, as a byte in its `fopMsgM_pane_class`; the hook
scales the panes of each corner, the hearts' and magic's alpha that the function is about to apply, the
minimap's own (`dMap_c::mAlpha`) and its camera icons', and the HUD's particles (the rupees' sparkle, the
item buttons' arrow and Forest Water glows) through each emitter's global alpha. It only ever lowers what the game shows, so cutscenes, menus and
item gets keep their own dims. The hook's switch is a `hud` option in `mods/betterww/options.txt` that is
on with the mod and left out of Better Wind Waker's list.

## How code mods work in a static recompilation

BlueWake runs the game from native code translated ahead of time, so a mod that rewrites game code in
memory (a Gecko code, or a patcher's assembly changes) has no effect at runtime: the instructions it
writes are never executed. Code mods are therefore built into the app:

1. The mod is applied to the game's executable on the Mac (`scripts/mods/gecko_apply.py` for a Gecko
   code), or for game options the translator is given the option sites (above).
2. The patched (or option-sited) `main.dol` and RELs are translated by the same DolRecomp as the base
   game and merged by `scripts/generate_composite.py` into a composite source tree of their own.
3. `scripts/mods/build_mod_variants.py` compares that tree with the base tree. Every translated chunk
   that differs is added to the base composite under a new name (`chunks_mod_<name>/`), code ranges
   only the mod has become extra chunks, and the bytes the mod
   changes in the executable's data and in the relocated REL data become writes. A Gecko code's data
   writes are re-applied at every retrace, as Dolphin does. When two mods change the same chunk, a
   translation of the game patched by both supplies the variant used when both are enabled.
4. At boot the host enables the mods named in `BLUEWAKE_MODS` (the menu sets it):
   `bluewake_composite_apply_mods` points the chunk table at the variants before the first dispatch,
   and the writes go into guest RAM. Chunks never call each other directly, so a variant replaces its
   chunk cleanly, and the base game is untouched when a mod is off.

The chunks include `generated.h`, which is unchanged, and only `module_export.c` sees the dispatcher
with the writable chunk table, so adding mods compiles the new variant chunks only (53 today), not the
748 base chunks.

HD textures need no build step. Aurora's Dolphin-compatible texture replacement (the
`tex1_WxH[_m]_<XXH64>[_<palette XXH64>]_<format>` names, with palettes hashed over the entries the
texture uses) is connected to GXRuntime's texture decode: the first time a texture's bytes are seen,
the pack is consulted before decoding, and the replacement is cached under the same key as a decoded
texture would be. Replacements are decoded on a background thread the first time they are used (the original texture
is drawn meanwhile), so a new area shows its HD textures a moment later instead of stalling a frame.

## Measured on the iPad Pro (M2)

These results use the developer's optimized build. They do not establish performance parity for a
fresh player build; see [the current performance comparison](BUILDER.md#optimization-profiles).

- Widescreen and the HD pack together, on the pier after loading slot 1: 30 FPS at 100% speed, no late
  frames over more than a minute, main thread about 82% busy (the same as without mods). 5,739 of
  the pack's textures registered; the first file-select frame with new textures took 83 ms.
- All three on the iPad: loading slot 1 and walking the village at 29.9-30 FPS; the pause-menu save
  writes the card, and the saved card reloads with all three mods and with none (30 FPS both). The
  menu tree, checked with `BLUEWAKE_MENU_DUMP=1`, lists the Mods section and the installed pack.
- Better Wind Waker (the patched disc, before the settings became game options): its added code section
  ran (guest program-counter samples), and the Swift Sail was used at sea on the iPad on 2026-09-28.

## Building

The Builder (`scripts/builder/build.sh`, or `scripts/ios/build_device.sh`) adds the mods itself, as its step 6;
`--no-mods` leaves them out. It needs only python3. The step runs

```sh
scripts/mods/build_mods.sh BUILD_DIR
```

which applies the widescreen codes, translates the widescreen executables, the game with Better Wind
Waker's option sites (its executable and modules) and each widescreen executable with them, with the
build's own DolRecomp, generates a composite tree for each, and adds the variants, the option table and
the options' values to the build's composite source before the compile. Nothing needs copying to the
device.
