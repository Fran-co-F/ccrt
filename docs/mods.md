# Mods

ccrt can replace any game file with a loose one, without touching the originals: images, voices, music,
sound effects, the script, the font and the videos.

## Where they go

Each mod is a folder inside a mods folder. ccrt looks in:

- `<game>/mods/` (next to `cc.exe`);
- `~/.local/share/ccrt/ccrt/mods/` on Linux (ccrt's save folder + `mods/`; on Windows,
  `%APPDATA%\ccrt\ccrt\mods\`).

Mods are applied in alphabetical order of their names: if two ship the same file, the last one wins
(so number them: `10-translation`, `20-voices`). On startup ccrt prints each mod it loaded and how many
files it has.

## Turning mods on and off

In the game, **F8** (or **ccrt options** in the OPTION screen) and then **Mods**: the list has every mod found, in the
order they are applied, each with its switch. The change counts from the next time ccrt starts. No folder is moved or
renamed: the ones that are off are written in `ccrt.ini`, separated by `/`:

```ini
mods_apagados=20-voices/30-old interface
```

A mod whose folder name starts with `-` is off too. The list shows it, but it can only be turned on by renaming it.

## What goes inside

The same layout as the game's `data/` folder. Case doesn't matter.

| In the mod | Replaces |
|---|---|
| `sn.bin` | the script |
| `font48.xtx` | the font |
| `font.ttf`, `respaldo.ttf` | nothing: they are the fonts of the [letters the game lacks](#characters-outside-shift-jis) |
| `movie/CCOP.wmv`, `movie/CCOP_B.wmv`, `movie/ED.wmv` | the videos (any format FFmpeg reads) |
| `bg/123.png` | file 123 of `bg.cpk` (backgrounds, characters, effects) |
| `sys/6.png` | file 6 of `sys.cpk` (interface) |
| `vo/11704.ogg` | voice 11704 of `vo.cpk` |
| `bgm/5.flac`, `se/40.wav` | music and sound effects |

For CPKs, the folder is the CPK name without `.cpk` and the file is the number, in decimal; the
extension doesn't matter (`bg/0123.png` and `bg/123` are the same). Voices, sound effects and music can also
have numbers the CPK doesn't have; images can't, because the engine turns any image above 3436 into image 0
(see [A picture, music, a sound and a voice](#4-a-picture-music-a-sound-and-a-voice)).

- **Images:** PNG (one image, no offset) or the game's format (xtx, or the multi-image container as it
  comes out of the CPK). Files with several images (characters with separate mouth and eyes) can only be
  replaced with the original container for now.
- **Sound:** HCA or any format FFmpeg reads (OGG, FLAC, WAV, MP3...). It is converted to 48 kHz stereo.
  Looping music restarts from the beginning of the file, like the originals.

## Finding a file's number

`CCRT_MODS_LOG=1 ./ccrt.sh` prints each file the game reads from a CPK (`cpk bg 549`), plus `(mod)` if
it came from a mod. To extract the originals, use any CRI CPK extractor.

To try a mod without moving it: `CCRT_MODS=/path/to/mods_folder ./ccrt.sh` uses only that folder.

## In the browser

Put the mods in `mods/` inside the game folder you pick (or serve, with `?juego=`): the browser build
reads them from there. There is no second mods folder in the browser.

## Editing the script

There are two tools, and both build the same `sn.bin`:

- **`tools/ccstory.py`** writes the scenes as a script to read and change: `Ana: "Hello."`, `bg 39`, `choice:`, `if visits == 1:`. It is the one for
  most changes, translations included: see [script.md](script.md).
- **`tools/ccscript.py`**, described here, writes one line per instruction of the engine. It is the one for studying the engine, or for
  seeing and controlling exactly what runs.

`tools/ccscript.py` (Python 3, no dependencies) turns `sn.bin` into editable text and back:

```sh
tools/ccscript.py desensamblar "/path/to/game/data/sn.bin" script/   # script/escenas/000.txt ... + lineas.txt
# edit the text files
tools/ccscript.py ensamblar script/ "/path/to/game/mods/10-translation/"   # writes sn.bin
tools/ccscript.py probar "/path/to/game/data/sn.bin"   # check: disassemble + assemble gives the original back
```

Each scene is one file. Text is UTF-8 in quotes; everything else is the script as it is, with labels
(`@1A2B:`) instead of addresses, so lines can be made longer or shorter and instructions can be added or
removed: assembling recomputes every jump, menu target and data table. If something is wrong, `ensamblar`
stops with the file and line (`escenas/050.txt:14: ...`) and writes nothing.

### A translation, step by step

1. `tools/ccscript.py desensamblar data/sn.bin script/` once, and keep `script/` under version control
   (git), so every change can be seen and undone.
2. Translate the quoted strings of the text instructions (below). Leave the rest of each line alone.
3. Put a `font.ttf` with the letters of the language in `mods/10-translation/` ([which strings use
   it](#characters-outside-shift-jis)), run `tools/ccscript.py ensamblar script/ mods/10-translation/` and start
   ccrt: it prints `mods: 10-translation (N archivos)`.
4. Start a new game (see [Line numbers and saves](#line-numbers-and-saves)).

To get to a scene quickly, keep a save just before it, use skip (`-K`) or start right at it (`-s`): see
[Trying a change quickly](#trying-a-change-quickly).

### What a line of dialogue looks like

A typical page of the main window is a block like this (the strings are elided, and the notes on the
right are only for this page: in a scene file a comment must be on its own line):

```
  4f 13, 1             ; show the name window
  47 13, "…"           ; the speaker's name
  45 65535, 0, "…"     ; the line itself: window, line number, text
  4a 65535             ; wait for a click
  6a 65535, 65535      ; copy the page to the history
  49 65535, 65535      ; clear the window
  4f 13, 0             ; hide the name window
```

The text instructions:

| Op | Operands | What it does |
|---|---|---|
| `45` | window, line, text | types the text character by character (the normal dialogue); a save point |
| `46` | window, line, text | like `45`; the game never uses it |
| `47` | window, [line,] text | shows the text all at once, centred (the speaker's name) |
| `85` | window, line, text | blank lines to push the text down (the game never puts words in it); not a save point |
| `48` | window | line break |
| `31` / `32` / `54` | variable, count, flags + one `-` line per choice | choice menus |

Windows: `65535` (also written `10`) is the main one, `13` the speaker's name, `70` and `71` two
special ones. The line number is only there for windows `65535` and `10`. Leave the voice and sound
instructions around the text where they are. Every other instruction is in [opcodes.md](opcodes.md), and
[Changing more than the text](#changing-more-than-the-text) has worked examples.

### Syntax

- One instruction per line: the opcode in hex, then the operands separated by commas.
- The opcode is always hex, without `0x`. Operands are decimal (`0x` for hex, negatives allowed: `-1` is the
  same as `65535`); `$NN` is a script variable (in hex); `@XXXX` a label; `bN` a byte; `hN` a raw 16-bit value.
- `@XXXX:` alone on a line defines a label; `.entradas` lists the scene's entry points; `.bytes` is data
  that is not code (animation tables and the like): leave it alone. `ff` is a one-byte filler.
- In a menu, each choice is `- condition, hN, hN, @jump or 0, "text"`; in a switch (`0e`), each case is
  `= value, @label`.
- Lines starting with `;` are comments (only whole lines: a `;` after an instruction is an error).
- In strings: `\"` and `\\` are a quote and a backslash, `\xHH` is a raw byte, `%N` is a line break.
- New labels can have any name that starts with `@` and has no spaces (`@my_branch:`).

### Line breaks and window size

There are two ways of laying out a text, and the tools pick one for each string:

- **Shift-JIS**, like the original's: every character has a fixed width and lines break **by character, not by word** (only
  Japanese punctuation is allowed to hang over the edge). 60 half-width characters per line, or 30 Japanese ones.
- **UTF-8** (any string with a letter outside Shift-JIS, and more: see [Characters outside Shift-JIS](#characters-outside-shift-jis)): each letter
  takes its own width and lines break **between words**, or between ideographs following the Japanese and Chinese punctuation rules. A
  word longer than the line is cut. There is no need for `%N` except where you want a new line.

With the default layout the main window holds **3 lines** per page. When a page in UTF-8 doesn't fit, its letters shrink, all by the same
amount, until it does; it still reads better as two pages. A longer text needs a new page: copy the whole block (from `45` to `49`), and see
[Line numbers and saves](#line-numbers-and-saves) for the number of the new `45`. A name wider than its plate shrinks too, and so does a
menu with a choice wider than its row. The script can move and resize windows (`4c`, `68`) and change the font size (`4b`), so some scenes
differ: try them.

Players can also enlarge the dialogue ([Text size](options.md#text-size)); it applies to mods with nothing to do on their side.

### Line numbers and saves

- Line numbers mark text as read (for "skip read text"). For a new line the easy choice is **65535**, which
  means "no number": it is never marked as read and skipping doesn't stop at it. It can also reuse its
  neighbour's number.
- A new line can have its own number too, if the scene's count in `lineas.txt` is raised (one row per scene,
  the first number is the count; numbers go from 0 to count - 1). But the read marks are one long list, scene
  after scene: raising a count moves the marks of **every later scene**, so with an old save file, lines
  that were never read look read and the other way round. Do it only for a mod that starts from a clean save
  file. The list has room for 60,000 lines and the game uses 53,812.
- A save doesn't store the scene; it stores **how many instructions had run** and which choices were taken,
  and loading runs the script again from the start of the game up to that count. So with an edited script:
  - if nothing that had already run by the time of the save changed, the save still loads right;
  - if something before it changed, even one instruction more or less, it lands in the wrong place, with the
    wrong variables, and keeps going. Measured: a save loaded after adding the seven-instruction page of
    example 1 to an earlier scene came back one page before the right one;
  - ccrt compares the position in the file with the one in the save, and prints `carga: contador ...` in the terminal when
    they differ. That also happens when the place is right but something before it changed size, so the message
    is a hint, not proof, and its absence isn't proof either.
- So after changing the script, start a new game. Replacing the text of an existing string doesn't change the
  count, so for a plain translation saves do load in the right place.

An assembled `sn.bin` uses the same format as the original, so `cc.exe` should run it too as long as all
its text is Shift-JIS (not tested yet).

## Changing more than the text

The script decides everything: pictures, music, choices, which scene comes next. This section adds things to it
step by step. All the examples below have been assembled and run in ccrt. What each instruction does in detail
is in [opcodes.md](opcodes.md).
The same things in `ccstory.py` are in [script.md](script.md#step-by-step), and take fewer lines.

Three rules save most of the trouble:

- **New lines of text use 65535 as line number**, unless you need "skip read text" to know about them (above).
- **New variables**: the game never touches the flags `$40`-`$59` (0 or 1) or the numbers `$E0`-`$FE`. Everything
  is 0 at the start of a new game and is kept from scene to scene.
- **Labels** only exist inside their scene. Give yours a prefix (`@my_`), so they don't clash with the ones
  the disassembler wrote.

### Trying a change quickly

```sh
tools/ccscript.py ensamblar script/ test/10-mine/        # test/ is a mods folder just for this
CCRT_MODS=test CCRT_SAVE_DIR=/tmp/try ./ccrt.sh -s 45    # start at scene 45, with separate saves
```

- `-s N` starts at a scene, `-e M` at one of its entries, `-K 1` skips from the first frame, `-v` prints each line of
  text, the choices and the instructions ccrt doesn't implement. All of them are in [options.md](options.md).
- With `-s` the scene starts from nothing: every variable is 0 and there is no picture, music or text window
  unless the scene sets them. In the game, it inherits what the previous one left.
- Don't save in a game started with `-s`: loading always runs the script from scene 0, so that save goes somewhere
  else. To test saving, start a new game.
- Without a window or sound, for a script or another machine: `SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy ./ccrt.sh
  -a -f 3000 -s 45` plays by itself for 3000 frames, taking the first option of each choice (another one with
  `CCRT_CHOICE_SEED=n`).

### 1. A new page of dialogue

In `escenas/045.txt`, find the first page with a speaker (the one with `45 65535, 12,`). After its `49 65535, 65535`, add:

```
  4f 13, 1
  47 13, "Narrator"
  45 65535, 65535, "This page is new.%NIt has two lines."
  4a 65535
  6a 65535, 65535
  49 65535, 65535
  4f 13, 0
```

For a page without a speaker leave out the `4f` and `47` lines.

### 2. A choice with two branches that meet again

```
  31 $E0, 0
    - 1, h65535, h65535, @my_open, "Open the door"
    - 1, h65535, h65535, @my_leave, "Walk away"
@my_open:
  10 $40, 1
  45 65535, 65535, "The door opens."
  4a 65535
  6a 65535, 65535
  49 65535, 65535
  01 @my_after
@my_leave:
  10 $40, 0
  45 65535, 65535, "You walk away."
  4a 65535
  6a 65535, 65535
  49 65535, 65535
@my_after:
```

- Each option has a condition (`1` is always shown; with a variable, such as `$41`, it is shown only when it isn't 0),
  two values to leave at `h65535`, where it jumps and its text. With `0` as the jump, the script goes on below the
  menu.
- `$E0` ends up with the number of the option, from 0, counting the hidden ones.
- `01 @my_after` skips the other branch. Without it, the first one runs into the second.
- Up to 12 visible options, of up to 255 bytes each. Of these, 10 fit on the screen.
- The first `h` is the number that marks an option as already chosen; `h65535` is "none".

### 3. Setting and checking a variable

Later on, even in another scene:

```
  0c $40, @my_closed
  45 65535, 65535, "The door is still open."
  4a 65535
  6a 65535, 65535
  49 65535, 65535
@my_closed:
  11 $E1, 1
  0a $E1, 3, @my_few
  10 $E1, 0
@my_few:
```

`0c` jumps if the variable is 0. `11` adds 1 to `$E1`, `0a` jumps while it is less than 3, and `10` sets it back to 0. The
other comparisons and operations are in [Flow](opcodes.md#flow) and [Variables](opcodes.md#variables). The first operand of an operation is where
the result goes, so it always has a `$`.

### 4. A picture, music, a sound and a voice

```
  ; background: keep the old screen, change layer 7 and cross-fade (16 frames)
  2d 6, 0
  1a 7, 3436
  1b
  1c
  1e 7, 128, 128, 128, 128
  2d 8, 3
  2e
  ; music: fade out for 1 second, then track 5, from silence to full in half a second
  75 65535, 60
  3c 60
  36 5, b55
  75 100, 30
  ; sound effect 40, once
  71 0, 40, 0
  5a
  ; voice 9000, and the line it reads
  44 10, 9000
  59
  45 65535, 65535, "A line with a voice."
  4a 65535
  6a 65535, 65535
  49 65535, 65535
```

- The numbers are the files of `bg.cpk`, `bgm.cpk`, `se.cpk` and `vo.cpk`
  ([Finding a file's number](#finding-a-files-number)), or your own files in the mod.
- **Your own picture** has to take the number of one the script doesn't use, because 3436 is the highest the engine accepts.
  3436 itself is free (a blank white image): `bg/3436.png`, 1280x720. 2,356 of the 3,437 are never shown by the script.
- **Your own music, sounds and voices** can have any new number: `vo/20000.ogg` and `44 10, 20000`.
- Layer 7 is the one the game uses for backgrounds in most scenes, and characters go in the layers in front. To
  hide a layer, `25 layer, 0`.
- `44` is always followed by `59`, `71` by `5a`, and `36` carries a `b55`. Keep them together: with -1 (65535) to stop a sound,
  the engine skips the byte that comes next.
- Volumes stay as they were left: after fading the music out, `75 100, n` is needed to hear the next track.

### 5. Going to another scene

- `02 46, 0` leaves this scene and goes on from entry 0 of scene 46. Nothing after it runs.
- `04 46, 0` calls it: when the other scene reaches its `05`, the script goes on right after the `04`. Up to 64 calls deep in ccrt.

The entries are the ones in the scene's `.entradas` line, counting from 0. Almost every scene has only entry 0.
The scene and the entry have to exist, or `ensamblar` says so.

### 6. A new scene

The file has scenes 0 to 351, so the next one is `escenas/352.txt`:

```
; my scene
.entradas @start
@start:
  ; keep the screen and hide what the previous scene left
  2d 6, 0
  25 0, 0
  25 1, 0
  25 2, 0
  25 3, 0
  25 4, 0
  25 5, 0
  25 6, 0
  ; a white background in layer 7, behind everything
  1a 7, 3435
  1b
  1c
  1d 7, 0, 0
  1e 7, 128, 128, 128, 128
  1f 7, 0, 0, 0, 256, 256
  20 7, 640, 360
  21 7, 256, 256
  22 7, 9
  23 7, 0, 0, 0
  72 7, 0
  25 7, 1
  ; the usual text window, visible, and the name window hidden
  4c 10, 0, 543
  6e 10, 0
  68 10, 100, 17, 1080, 114
  69 1
  4f 10, 1
  4f 13, 0
  ; cross-fade to all of that
  2d 8, 3
  2e
  45 65535, 65535, "A scene that wasn't there."
  4a 65535
  6a 65535, 65535
  49 65535, 65535
  05
```

It also needs its row in `lineas.txt`: `0 0 0 -1`, **before the last two rows** (those are not scenes). The first number is how
many line numbers the scene uses: 0 when all its lines are 65535.

Try it with `-s 352`; there, the final `05` has nowhere to return to and ccrt closes. To make it part of the game, call it from
an existing scene with `04 352, 0`. When it returns, its background and window are still there: a scene in the
middle of another has to be followed by whatever sets up the picture again.

New scenes go at the end. Inserting one in the middle would change the number of all the following ones, which the
rest of the script uses.

## Characters outside Shift-JIS

Write the script in UTF-8 with whatever letters the language needs. There is no limit to how many, and no codes to assign: Latin with any
accent, Greek, Cyrillic, Korean, simplified or traditional Chinese, symbols... Names, choices, the history, the text of a save and the
texthooker get them too.

**Which strings change.** A string made only of characters the game has stays in Shift-JIS and is drawn exactly as in the original. These
go in UTF-8 instead, with proportional letters:

- strings with any character outside Shift-JIS (`á ñ ¿ ł 한 们`...);
- strings with Greek or Cyrillic words (Shift-JIS has those alphabets, but in full-width cells);
- if the script has any of those, or the mod's folder has a `font.ttf`, also the strings with Latin letters or digits and no
  Japanese, so that the whole translation looks the same. **A translation into plain English** has nothing outside Shift-JIS: put a
  `font.ttf` in the output folder *before* building to get proportional letters and word wrapping.

**Fonts.** Each letter comes from the first of these that has it:

1. `font.ttf` (or `.otf`, `.ttc`) in the mod;
2. for ideographs, kana and other full-width characters, the game's own font;
3. `respaldo.ttf` (or `.otf`, `.ttc`) in the mod, for what the first one lacks;
4. the file in `fuente_respaldo=` of the player's `ccrt.ini`;
5. the system's fonts (Segoe UI, Noto, DejaVu, Malgun, YaHei...), opened only when a letter needs them: the first time can pause the
   game for a moment, about 0.4 s with many big fonts installed;
6. a box, if nobody has it.

So a mod works without a font on most systems, but it looks different on each one, and **the browser has no system fonts**: ship a
`font.ttf` whose license allows it. In simplified Chinese ship one too, or the characters Japanese shares come from the game's font and the
rest from another. Fonts are scaled to the height of the game's letters and get its outline, so a plain sans-serif such as Noto Sans works
well. Only outlines are used: color emoji have none and come from another font or not at all.

**Not shaped.** Combining marks go over or under their letter. Arabic, Hebrew, Devanagari and other Indic scripts, Thai and Khmer are
drawn letter by letter, **left to right**, without joining or reordering: nothing breaks and the texthooker gets the right text, but they
don't read correctly on the screen. Thai and Khmer have no spaces between words, so put them (or U+200B) where a line can break.

**In the file.** A string in UTF-8 goes between two `0xFF` bytes, which exist in neither encoding; the text before, after and between
pairs is Shift-JIS. Only ccrt knows them: a mod **for `cc.exe` too** can't have any string in UTF-8. `savedata.bin` doesn't change: saves keep how many instructions ran, not the letters.

**Older mods with `gaiji.txt`** keep working as they were: each line is `code=character` (`A1=á`, `F040=…`), and ccrt draws that code with
the mod's `font.ttf` in a fixed-width cell. The tools no longer write that file. To convert such a mod, disassemble its `sn.bin` with the
`gaiji.txt` next to it (the letters come out right) and build it again; the old `gaiji.txt` is deleted if no string uses its codes.

## Troubleshooting

- **The mod doesn't load:** check the startup output for `mods: ...`; names starting with `-` or `.` are
  skipped, and so are the mods [turned off](#turning-mods-on-and-off) in the options (`mods: ... apagado`). `CCRT_MODS_LOG=1` prints every file the game reads and whether it came from a mod.
- **A scene breaks after editing it:** `tools/ccscript.py probar` on the original confirms the tool is fine;
  then compare your `script/` with git against the fresh disassembly. The usual causes are a removed label
  that something still jumps to (the assembler says so), a block missing its `4a` (no click wait) or
  `49` (text piles up), or a `44`, `71` or `36` without the instruction that has to follow it.
- **`demasiadas instrucciones sin ceder` in the terminal:** a loop that never waits. Put a `3c 1` (wait one frame) inside.
- **Boxes instead of letters:** no font has them. Add a `font.ttf` or `respaldo.ttf` that does. In a mod with `gaiji.txt`, blanks mean
  that its `font.ttf` is missing.
- **Wide, evenly spaced letters cut in the middle of a word:** the string is still in Shift-JIS; put a `font.ttf` in the output folder and
  build again.
- **Loading a save goes to the wrong place:** a save from before the script change, or made in a game started with `-s`;
  start a new game.

## Sharing a mod

Ship only the files you changed, never the game's own. Keep in mind that a modded `sn.bin` is a full
copy of the game's script, translated or not; fan translations often ship a binary patch against the
original `sn.bin` (xdelta, bsdiff) instead, so players apply it to their own copy.
