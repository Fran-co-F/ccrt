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
removed: assembling recomputes every jump, menu target and data table. A line looks like:

```
  45 10, 12, "Text of line 12 of this scene, in window 10%N(%N is a line break)"
  31 $80, 0
    - $00, h0, h65535, @3528, "First choice"
```

- `45`/`46`/`47`/`85` are text (window, line number, text); `31`/`32`/`54` are menus, one `-` line per
  choice (condition, seen-id, reserved, jump or `0`, text). The opcode table with what each one does is
  in [OPCODES.md](../OPCODES.md).
- Numbers are decimal (`0x` for hex); `$NN` is a script variable; `@XXXX` a label; `hN` a raw 16-bit value;
  `.bytes` is data that is not code (animation tables and the like): leave it alone.
- Line numbers mark text as read (skip of read text): a new line can reuse its neighbour's number, or
  take a new one below the scene's count in `lineas.txt` (raise the count if needed).
- Saves store positions in the script, so saves made with a different `sn.bin` don't load correctly:
  start a new game after changing the script.

An assembled `sn.bin` uses the same format as the original, so `cc.exe` should run it too as long as all
its text is Shift-JIS (not tested yet).

## Characters outside Shift-JIS

The game's font only has Shift-JIS (Japanese, ASCII, Greek, Cyrillic). When the text has other characters
(`á é ñ ü ¿ ¡ ç ß`...), `ensamblar` gives each one a free code and writes `gaiji.txt` next to `sn.bin`:
narrow characters take the half-width katakana codes the script doesn't use (61 of them; they take half
a cell, like ASCII), the rest the user-defined codes (`F040`..., a full cell). ccrt draws them with a font
from the mod: put any TrueType/OpenType file in the mod as `font.ttf` (or `font.otf`). They are scaled and
outlined to match the game's font. Without it they are blank; the history, the texthooker and Yomitan
get the real characters either way.
