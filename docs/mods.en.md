# Mods

**Español:** [mods.md](mods.md)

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

## Still missing

- UTF-8 text and a script assembler, to translate without building an `sn.bin` by hand.
- New instructions in the free slots of the opcode table.
