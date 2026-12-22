# Mods

ccrt can replace any game file with a loose one, without touching the originals: images, voices, music,
sound effects, the script, the font and the videos.

## Where they go

Each mod is a folder inside a mods folder. ccrt looks in:

- `<game>/mods/` (next to `cc.exe`);
- `~/.local/share/ccrt/ccrt/mods/` on Linux (ccrt's save folder + `mods/`; on Windows,
  `%APPDATA%\ccrt\ccrt\mods\`).

Mods are applied in alphabetical order of their names: if two ship the same file, the last one wins
(so number them: `10-translation`, `20-voices`). A mod whose name starts with `-` is disabled. On
startup ccrt prints each mod it loaded and how many files it has.

## What goes inside

The same layout as the game's `data/` folder. Case doesn't matter.

| In the mod | Replaces |
|---|---|
| `sn.bin` | the script |
| `font48.xtx` | the font |
| `movie/CCOP.wmv`, `movie/CCOP_B.wmv`, `movie/ED.wmv` | the videos (any format FFmpeg reads) |
| `bg/123.png` | file 123 of `bg.cpk` (backgrounds, characters, effects) |
| `sys/6.png` | file 6 of `sys.cpk` (interface) |
| `vo/11704.ogg` | voice 11704 of `vo.cpk` |
| `bgm/5.flac`, `se/40.wav` | music and sound effects |

For CPKs, the folder is the CPK name without `.cpk` and the file is the number, in decimal; the
extension doesn't matter (`bg/0123.png` and `bg/123` are the same). Numbers the CPK doesn't have can
be added too.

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

`tools/ccscript.py` (Python 3, no dependencies) turns `sn.bin` into editable text and back:

```sh
tools/ccscript.py desensamblar "/path/to/game/data/sn.bin" script/   # script/escenas/000.txt ... + lineas.txt
# edit the text files
tools/ccscript.py ensamblar script/ "/path/to/game/mods/10-translation/"   # writes sn.bin (+ gaiji.txt)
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
3. `tools/ccscript.py ensamblar script/ mods/10-translation/`, add a `font.ttf` to the same folder if the
   language needs characters outside Shift-JIS, and start ccrt: it prints `mods: 10-translation (N
   archivos)` and, with special characters, `gaiji: N caracteres`.
4. Start a new game (old saves point into the old script, see below).

To get to a scene quickly, keep a save just before it (in a slot made with the edited script) or use
skip (`-K`, see [options.md](options.md)).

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
| `46` | window, line, text | the same as `45` |
| `47` | window, [line,] text | shows the text all at once, centred (the speaker's name) |
| `85` | window, line, text | like `45`, but not a save point |
| `48` | window | line break |
| `31` / `32` / `54` | variable, count, flags + one `-` line per choice | choice menus |

Windows: `65535` (also written `10`) is the main one, `13` the speaker's name, `70` and `71` two
special ones. The line number is only there for windows `65535` and `10`. Leave the voice and sound
instructions around the text where they are. The other opcodes (images, sound, effects) are
described, as far as they are known, in [OPCODES.md](../OPCODES.md) and in the comments of `src/vm.c`.

### Syntax

- One instruction per line: the opcode in hex, then the operands separated by commas.
- Numbers are decimal (`0x` for hex, negatives allowed); `$NN` is a script variable (in hex); `@XXXX` a label;
  `bN` a byte; `hN` a raw 16-bit value.
- `@XXXX:` alone on a line defines a label; `.entradas` lists the scene's entry points; `.bytes` is data
  that is not code (animation tables and the like): leave it alone. `ff` is a one-byte filler.
- In a menu, each choice is `- condition, hN, hN, @jump or 0, "text"`; in a switch (`0e`), each case is
  `= value, @label`.
- Lines starting with `;` are comments (only whole lines: a `;` after an instruction is an error).
- In strings: `\"` and `\\` are a quote and a backslash, `\xHH` is a raw byte, `%N` is a line break.
- New labels can have any name that starts with `@` and has no spaces (`@my_branch:`).

### Line breaks and window size

The engine breaks lines **by character, not by word**: when the next character doesn't fit, it goes to
the next line, even in the middle of a word (only Japanese punctuation is allowed to hang over the edge).
Japanese doesn't care; for languages with spaces, put `%N` where the line should break.

With the default layout, the main window holds **60 half-width characters per line** (ASCII and the narrow
characters of the next section; 30 Japanese ones) and **3 lines** per page. The script can move and resize
windows (`4c`, `68`) and change the font size (`4b`), so some scenes differ: try them. A longer text
needs a new page: copy the whole block (from `45` to `49`) and give the new `45` its own line number.

### Line numbers and saves

- Line numbers mark text as read (for "skip read text"): a new line can reuse
  its neighbour's number, or take a new one below the scene's count in `lineas.txt` (raise the count if
  needed: `lineas.txt` has one row per scene, the first number is the count, leave the other three alone).
- Saves store positions in the script, so saves made with a different `sn.bin` don't load correctly:
  start a new game after changing the script.

An assembled `sn.bin` uses the same format as the original, so `cc.exe` should run it too as long as all
its text is Shift-JIS (not tested yet).

## Characters outside Shift-JIS

The game's font only has Shift-JIS (Japanese, ASCII, Greek, Cyrillic). When the text has other characters
(`á é ñ ü ¿ ¡ ç ß`...), `ensamblar` gives each one a free code and writes `gaiji.txt` next to `sn.bin`:

- narrow characters (Latin letters, punctuation) take the half-width katakana codes the script doesn't use
  (61 of them; half a cell, like ASCII);
- the rest take the user-defined codes (`F040`..., up to 1880, a full cell).

ccrt draws them with a font from the mod: put any TrueType/OpenType file in the mod as `font.ttf`,
`font.otf` or `font.ttc`. They are scaled, thickened and outlined to match the game's font (cap height,
x-height, stroke and outline measured on `font48.xtx`), so a plain sans-serif such as Noto Sans works well.
Without the font they are blank; the history, the texthooker and Yomitan get the real characters either
way.

`gaiji.txt` is plain text, one `code=character` per line (`A1=á`, `F040=…`). `ensamblar` writes it; it can
also be written by hand for a `sn.bin` made with other tools. If a language needs more than 61 narrow
characters, the rest go to full cells and look wider than ASCII.

## Troubleshooting

- **The mod doesn't load:** check the startup output for `mods: ...`; names starting with `-` or `.` are
  skipped. `CCRT_MODS_LOG=1` prints every file the game reads and whether it came from a mod.
- **A scene breaks after editing it:** `tools/ccscript.py probar` on the original confirms the tool is fine;
  then compare your `script/` with git against the fresh disassembly. The usual causes are a removed label
  that something still jumps to (the assembler says so) or a block missing its `4a` (no click wait) or
  `49` (text piles up).
- **Boxes or blanks instead of letters:** missing `font.ttf` in the same mod as `gaiji.txt`, or a font
  without those characters.
- **Loading a save goes to the wrong place:** saves from before the script change; start a new game.

## Sharing a mod

Ship only the files you changed, never the game's own. Keep in mind that a modded `sn.bin` is a full
copy of the game's script, translated or not; fan translations often ship a binary patch against the
original `sn.bin` (xdelta, bsdiff) instead, so players apply it to their own copy.
