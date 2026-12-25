# ccrt

A reimplementation of the **CROSS†CHANNEL ～FINAL COMPLETE～** engine (WillPlus, 2014) in C, with SDL3 and
libavcodec. It runs natively on Linux (Wayland or X11), on Windows and in the browser (Android builds; see
[docs/platforms.md](docs/platforms.md)) using the data from an installed copy of the game.
**It ships none of the game's files**: images, text, audio and video are read from your installation at
run time.

> **Made with AI.** The code, the reverse engineering and the validation tools were written with AI
> assistants (Claude, and Gemini for some parts), directed and tested by a person. That is why every
> behavior cites the function of the original it comes from and is validated against the real game: it
> can be reviewed without trusting whoever wrote it.

The code comments and commit messages are in Spanish; the documentation is in English.

## Status

Playable from start to finish. Validated against the original game running under Wine (see
[Validation](#validation)):

- Script interpreter (`sn.bin`): all 134 opcodes, with their load and skip variants.
- ADV/NVL text with furigana, voices, music, sound effects, videos (`.wmv`), transitions, particles,
  layers with 3D rotation and perspective.
- System menu, SAVE/LOAD/QUICK, OPTION, backlog, help, title, EXTRA (album, music, stories, diary), skip
  with Ctrl and with Z, auto mode, jumps to the next scene / next unread text.
- `savedata.bin` in the exact format of the original: saves work both ways.
- Gamepad (SDL3, with rumble) and the original's exit confirmation.

## Building

Dependencies: a C compiler, `make`, `pkg-config`, SDL3 (3.4 or newer for the shader filters) and FFmpeg
(libavformat, libavcodec, libswresample, libavutil). Optional: `shaderc` (libshaderc) for the bicubic and
Anime4K filters; without it only linear and nearest are available.

```sh
make
cp tools/local.sh.example tools/local.sh   # and set CCRT_GAME to the installed game's folder
./ccrt.sh
```

Or without `local.sh`: `./ccrt "/path/to/CROSS†CHANNEL～FINAL COMPLETE～"`. On Windows, download the release,
copy `ccrt.exe` and `SDL3.dll` into the game folder and run it; on Android, install `ccrt.apk` from the
release (see [docs/platforms.md](docs/platforms.md)). The options (`-c` to continue from
the newest save, `-V 0` to watch the OP, `-t` to go straight to the title, etc.) are in [docs/options.md](docs/options.md) and `ccrt -h`.

Saves go to `~/.local/share/ccrt/ccrt/savedata.bin`. The first time, the original game's saves are
copied if found; the original's file is never modified.

## Controls

The original's:

| Key | Action |
|---|---|
| Enter, Space, click | advance / choose |
| Ctrl (hold) | skip text while held |
| Z | skip mode · A: auto mode |
| right click, M | system menu |
| wheel up, B, PgUp | backlog (V replays the voice) |
| Q / W | quick save / quick load |
| S / L / O (or C) | SAVE / LOAD / OPTION |
| J / R | jump to the next scene / to the next unread text |
| H | help |
| F | fullscreen |
| Esc | quit (with confirmation) |

With a gamepad: the original's buttons and combinations (RB = Ctrl).

On a touch screen: a tap advances or chooses (on release), two fingers or Back open the system menu
(which has AUTO, SKIP, the jumps, the backlog and saving), and swiping up opens the backlog.

Added by ccrt: **F8** opens [ccrt's own options](docs/options.md#the-ccrt-options-page), also reachable from the OPTION
screen, and **F9** / **Shift+F9** change the scaling filter (see below).

## Extras the original doesn't have

Most of them can be changed in the game: **F8**, or **ccrt options** at the bottom of the OPTION screen
([docs/options.md](docs/options.md#the-ccrt-options-page)). They are stored separately in `~/.config/ccrt/ccrt.ini` (not
in `savedata.bin`), so they don't affect saves.

**Synced saves.** `partidas = /some/folder` in `ccrt.ini` moves the saves there (the current ones are
copied the first time), so a tool like Syncthing can keep them in sync between devices. On Android, after
allowing "access to all files" (ccrt asks once), the game can go in `ccrt/juego` and the saves go in
`ccrt/partidas` on the shared storage. If two devices save before syncing, Syncthing leaves the other one
as `savedata.sync-conflict-*.bin`; ccrt merges it at startup without losing anything: read text, seen
choices, CGs, endings and music from both, every quick and automatic save from both (the newest 100), the
newest save in each normal slot (the other one moves to the quick saves) and the longest play time. The
merged copy is kept in `fusionados/`. Add `*.tmp` and `fusionados` to Syncthing's ignore list.

**Continue.** `ccrt -c` loads the newest save (normal, quick or the automatic ones) straight away, without
the logos or the title. Handy for a launcher or a Steam shortcut; on Android it goes in `args.txt`, in the
browser `?args=-c` (see [docs/options.md](docs/options.md)).

**Scaling filter.** The game is drawn at 1280×720 and enlarged to the window. F9 chooses:

| Filter | What it does |
|---|---|
| `lineal` | linear, as before (default) |
| `cercano` | nearest: sharp pixels, no smoothing |
| `bicubico` | Catmull-Rom bicubic: sharper than linear |
| `Anime4K_Upscale_CNN_x2_S/M/L/VL` | [Anime4K](https://github.com/bloc97/Anime4K) (neural network for anime art, MIT); from S to VL, more quality and more GPU |

Anime4K only kicks in when the window is more than 1.2 times 720p. Shader filters use SDL's `gpu`
renderer (Vulkan); if it isn't available, ccrt uses the usual renderer and only offers linear and nearest.
Any fragment-type mpv shader (`//!HOOK MAIN`, no `//!COMPUTE`) can be added by dropping the `.glsl` in
`~/.config/ccrt/shaders/`.

**Sharp text and text size.** The picture goes through the scaling filter, but the letters are drawn separately at the
window's own resolution (on by default; no difference at 1280×720). The dialogue can also be enlarged to 115, 130 or
150 %; a page that wouldn't fit uses the largest size that does. See [docs/options.md](docs/options.md#sharp-text).

**Text for Yomitan.** ccrt sends each line, once it has finished appearing, to a local WebSocket server
(`ws://127.0.0.1:6677`, the usual texthooker port). Open [texthooker-ui](https://github.com/Renji-XD/texthooker-ui)
with Yomitan and it connects on its own. In `ccrt.ini`:

```ini
texthooker=6677     # port; 0 or -6677 turns it off
portapapeles=1      # also copy each line to the clipboard
```

**Mining with yomiocr and Anki.** `ws://127.0.0.1:6677/ccrt` is a JSON channel with each line, its
speaker and its voice id, which also hands out the voice as WAV and a game screenshot on request: the
exact sentence, audio and image for the card, without OCR. Mining from the history works too: ccrt
finds the line in its BACKLOG and keeps a screenshot of each of the last pages
(`capturas_historial=16` in `ccrt.ini`). See [docs/protocol.md](docs/protocol.md).

**Mods.** Loose files in `<game>/mods/<mod>/` (or `~/.local/share/ccrt/ccrt/mods/<mod>/`) replace the
game's own without touching them: `bg/123.png`, `vo/11704.ogg`, `sn.bin`, `movie/ED.wmv`... Images as PNG,
sound in any FFmpeg format. Each one can be turned off in ccrt's options. `CCRT_MODS_LOG=1` shows the number of each file in use. `tools/ccstory.py`
turns the whole script into scenes that read like a screenplay, and back: for translations, and for new pages, choices or
scenes ([docs/script.md](docs/script.md)). `tools/ccscript.py` does the same with one line per engine instruction. The text can be in any language: UTF-8, letters with their own width, and fonts from the mod or the system. Mods work in
the browser too. See [docs/mods.md](docs/mods.md) for examples and [docs/opcodes.md](docs/opcodes.md) for every
script instruction.

## Validation

The goal is to behave exactly like the original, not just to look like it. The tools in `tools/` measure
it:

- `tools/regresion.sh`: 25 fixed cases (screenshots, state and text) between two ccrt binaries.
- `tools/cobertura.sh`: plays chained playthroughs without a window and measures which script
  instructions were executed.
- `tools/comparar/`: runs the original without a window (gamescope + GE-Proton), reads its memory page by
  page and compares it with ccrt's state; it also compares screenshots and recorded audio. For example, a
  full playthrough with 99 choices matches in 100 % of the records.

## Contributing

Read [AGENTS.md](AGENTS.md) (it applies to people too): every behavior comes from the original's
code, cites the function or address in `cc.exe` it comes from, and is validated with the tools above.

## License

GPL-3.0: see [LICENSE](LICENSE). It doesn't include or grant any rights over the game or its data. The
Anime4K shaders in `shaders/` are by bloc97, MIT licensed ([shaders/LICENSE-Anime4K](shaders/LICENSE-Anime4K)).
