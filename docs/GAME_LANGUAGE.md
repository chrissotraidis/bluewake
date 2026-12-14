# The game's own language

BlueWake can tell the game which language to speak. The game reads one byte — the
console's saved `language` setting — before it draws anything, and that byte is
what picks the dialogue, the item names and the menus Wind Waker itself shows.

This page is about **the game's** language — Wind Waker's own text. The settings
menu's own text is a separate job (#647), and the two never share a switch.

## What a disc carries

The game's text is data on the disc, not code:

| Disc | Where the text is | Languages |
| --- | --- | --- |
| USA `GZLE01` rev 0 | `res/Msg/bmgres.arc` (+ `bmgresh.arc`), the font in `res/Msg/fontres.arc`, the menu and item text in `msgres.arc`/`menures.arc`/… | English |
| PAL `GZLP01` | `res/Msg/data0` … `data4`, one archive per language | English, German, French, Spanish, Italian |
| Japan `GZLJ01` | one archive, as the USA disc | Japanese |

So a USA disc has exactly one language to offer, and BlueWake builds from a USA
disc. Any other language has to come from the player's own PAL or Japanese disc
as a donor, served out of the data folder the way HD textures are — never
copied into this repository or a release.

## The first slice: what this build does

1. **The first run's import reads the disc's file table** and records what text
   it holds, in `<install>/disc-text.txt`:

   ```text
   languages = en
   font = res/Msg/fontres.arc
   archive.0 = res/Msg/bmgres.arc 640672
   ```

   Nothing is extracted: the record says what the disc *has*. A PAL disc records
   `languages = en,de,fr,es,it` and its five archives. The session log says the
   same in one line: `[disc] text: this disc has English (pal=0)`.

2. **Settings › Config › Game language** writes the console's `language` byte
   (the emulated IPL SRAM, offset `0x12`) before the game starts, re-sums the
   save chip's checksums, and keeps it for the next launch. A USA disc offers
   English, which is the number `0` the game already started with — the path
   end to end, so the next step is filling the list rather than trusting it.

## What is not here yet

- **A donor disc.** Picking German on a USA disc needs the PAL disc's archives
  and font copied into `<install>/lang/de/` and served in place of `res/Msg/*`.
- **The re-wrap pass** for languages whose lines run past the dialogue box
  (`bmg_patch.h` already walks the loaded bank for instant text; swapping a
  space for a newline keeps every string's length).
- **PAL code.** Serving another language's text does not need PAL code, and this
  work does not add any: #507 is a separate question.

Until a language has been played with for a good stretch of the game, including
its menus, it stays experimental.
