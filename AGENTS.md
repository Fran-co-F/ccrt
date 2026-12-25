# AGENTS.md — how to work on ccrt

Rules for agents and people. ccrt reimplements the CROSS†CHANNEL ～FINAL COMPLETE～ engine: C + SDL3 +
libavcodec, running the original game's data (`sn.bin`, `data/*.cpk`, `font48.xtx`) without `cc.exe`.
It must work natively on Wayland.

## Rules

1. **Don't guess.** Every behavior comes from the decompiled or disassembled `cc.exe`, or from a
   measurement against the running original. If something is an approximation, mark it `provisorio`
   (provisional) in a comment; if it comes from a measurement rather than the code, `MEDIDO` (measured)
   with how it was measured.
2. **Cite the source**: every behavior carries the function or address of the original it comes from
   (`FUN_00430a30`, `0x430a30.c:869`, `0x4c82c8`, `DAT_06981b24`).
3. **Spanish** in comments, log messages and commits, like the rest of the code; what the player sees
   (dialogs, notices, `ccrt -h`) and the documentation, in English.
4. `make` without warnings.
5. **No game files in the repo** (images, text, audio, copied tables): everything is read from the
   user's installation at run time. No script text in commits, issues or tests either.
6. Machine paths go in `tools/local.sh` (see `tools/local.sh.example`), never in tracked files.
7. Before calling something done: regression, coverage and comparison with the original (below), with
   the numbers of each in the report.
8. **Extras the original doesn't have** (filters, texthooker...): in separate modules, with their
   settings in `ccrt.ini` (`src/conf.c`) and never in `savedata.bin`. By default they change nothing that
   is compared with the original, and in windowless tests (`offscreen`) they stay off.
9. Documentation only in English (`README.md`, `AGENTS.md`, `docs/`), including user-facing text such as
   `ccrt -h` and the browser page. A change in behavior updates its documentation in the same commit.
10. **Portable**: no POSIX or Win32 outside `src/plat.c` and `src/red.c`; everything else through SDL
    (`docs/platforms.md`). `make` without warnings with MinGW too.

## Build and run

```sh
make
./ccrt.sh            # with CCRT_GAME (or tools/local.sh): starts at the title
./ccrt.sh -v         # also prints the text in the terminal
```

## Windowless tests

```sh
CCRT_NO_IMPORT=1 CCRT_SAVE_DIR=/tmp/something SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy \
  ./ccrt -a -v -f 2000 -o /tmp/screenshots 5 "$CCRT_GAME"
```

- `-a` plays by itself, `-f N` stops after N frames (with `-f` there is no exit confirmation), `-o dir n`
  saves n screenshots, `-s scene -e entry` starts at a scene, `-t` forces the title, `-M frame` opens the
  system menu, `-K frame` turns on Z skip, `-Q`/`-L` quick save and load.
- `CCRT_SAVE_DIR` (folder of `savedata.bin`) and `CCRT_NO_IMPORT=1` in every test: never touch the real
  saves in `~/.local/share/ccrt/ccrt/`.
- Every command-line option: [docs/options.md](docs/options.md) and `ccrt -h`.
- Others: `CCRT_NODRAW`, `CCRT_NOSOUND`, `CCRT_NOPACE`/`CCRT_PACE`, `CCRT_STATE_DUMP` (state per page),
  `CCRT_AUDIO` (records what plays), `CCRT_CHOICE_LOG` (picks the least chosen option), `CCRT_RUTA`
  (full playthrough with skip, like `tools/comparar/og_ruta.py`), `CCRT_SALTO=frame:mode`,
  `CCRT_MOVIE_FRAMES`, `CCRT_FECHA` (fixed date so the state is reproducible).
- Extras: `CCRT_CONF` (another `ccrt.ini`), `CCRT_FILTRO`, `CCRT_RENDERER`, `CCRT_SHADERS`,
  `CCRT_TEXTHOOKER=port`, `CCRT_MODS=folder` (only those mods; in tests, an empty folder or the test
  one), `CCRT_MODS_LOG=1`, `CCRT_SEMILLA=n` (random seed) and `CCRT_MANDO=1` (test runs with `-a`/`-f` don't
  open gamepads: the user's would inject input), `CCRT_FPS=1` (iterations per second and state), `CCRT_ENTRADAS=file`
  (simulated keyboard, mouse, touch and gamepad; the orders are in `tools/probar_opciones.py`), `CCRT_BOTON=1` (show the
  ccrt button in OPTION, hidden in tests so the screen stays the original's), `CCRT_FONDO_LISO=rrggbb` (plain color behind the
  ccrt page, to look at it without opening the game's art); to see the filter's output, `CCRT_VENTANA=2560x1440` with
  `CCRT_VENTANA_SHOT=file.bmp CCRT_VENTANA_CUADRO=n` inside `gamescope --backend headless` (with
  `SDL_VIDEODRIVER=x11` and no `WAYLAND_DISPLAY`, so it doesn't open on the desktop).
- Heavy runs one at a time.

## Validation

| Tool | Purpose |
|---|---|
| `tools/regresion.sh REF NEW OUTPUT` | 25 fixed cases between two binaries (screenshots, state, text). For refactoring: must be identical |
| `tools/revisar_opcodes.py [sn.bin]` | that `docs/opcodes.md`, `tools/ccscript.py` and `src/vm.c` agree on every opcode, and that no link in the documentation is broken. Run it after touching any of them |
| `tools/probar_ccscript.py` | the script assembler, without the game: round trip of every opcode and its errors. With the game, `tools/ccscript.py probar sn.bin` |
| `tools/probar_ccstory.py` | the scene language of `docs/script.md`, without the game: round trip of every command, errors, damaged input and the examples of the documentation. With the game, `tools/ccstory.py probar GAME` |
| `tools/probar_opciones.py BINARY GAME` | the ccrt options page (`src/propias.c`): every control with mouse, keyboard, touch and gamepad, `ccrt.ini`, cancelling, the game's state before and after, and that no text leaves its box. Also with an ASan build |
| `tools/prueba_tamano.py GAME [sn.bin]` | every page and menu of the script (or of a mod) in the four text sizes, without a window: no letter missing, outside the frame or on the cursor, one size per page. After `make` |
| `tools/cobertura.sh OUTPUT [N]` | N chained playthroughs; which script instructions were executed (needs `CC_TOOLS`) |
| `tools/comparar/comparar.sh OUTPUT [pages]` | the original's state against ccrt, page by page, from a new game |
| `tools/comparar/og_ruta.py` | a full playthrough in the original following the choices of a ccrt run (`CCRT_RUTA`) |
| `tools/comparar/comparar_imagen.py`, `comparar_sonido.py` | screenshots and recorded audio (`og_estado.py --capturas --audio`) |

The original runs without a window through `tools/comparar/og.py`: headless gamescope + GE-Proton in a
cloned Wine prefix (`CCRT_OG_DIR`), with its audio going to its own null sink (never to the speakers). It
reads the process memory and sends synthetic input. It uses its own `savedata.bin`, never the user's.

Already explained differences, which the comparators ignore: `$a9` (a loop with an asynchronous wait in
the original) and a sound effect fade that is off by 1 for the same reason.

## Layout

| File | What it does |
|---|---|
| `src/vm.c/.h` | `sn.bin` interpreter: opcodes, layers, text, choices, script sound, save point, load by re-execution, fast skip |
| `src/juego.c` | one game frame: input, auto/skip modes, system menu, state fades |
| `src/main.c` | main loop, title, load and new game |
| `src/render.c`, `src/fx.c`, `src/trans.c` | scene (3D layer transform), op 34 particles, transitions |
| `src/save.c/.h` | `savedata.bin` in the original's exact format (offsets in `save.h`) |
| `src/title.c`, `sysmenu.c`, `saveload.c`, `option.c`, `backlog.c`, `help.c`, `album.c`, `music.c`, `extrastory.c` | screens |
| `src/entrada.c` | keyboard, mouse and gamepad (masks like the original) |
| `src/snd.c`, `src/movie.c` | sound (HCA through libavcodec) and videos |
| `src/ui.c`, `font.c`, `img.c`, `arc.c`, `exe.c` | system textures, font, xtx images, CPK/LZSS, tables read from `cc.exe` |
| `src/pruebas.c` | everything that is only for tests (screenshots, dumps, routes) |
| `src/letras.c`, `src/nitido.c` | extra: the options of the letters (`letras.h`) and drawing them at the window's resolution, apart from the picture. **Anything that draws over text calls `nitido_imagen` first** (`sheet_quad`, `ui_rect_rgba` and the like already do), and frames start with `nitido_lienzo` |
| `src/cadena.c`, `src/fuentes.c`, `src/componer.c`, `src/pagina.c` | extra: mod text in UTF-8 and larger letters: walking a string (0xFF switches CP932/UTF-8), TrueType letters with fallback fonts, line breaking, and whole pages laid out again. The game's own strings at 100 % never go through the last two. |
| `src/escala.c`, `shaders/` | extra: final scaling filter (linear, nearest, bicubic, mpv shaders such as Anime4K) with SDL's `gpu` renderer |
| `src/texthooker.c` | extra: each line to a local WebSocket (plain text for Yomitan / texthooker-ui; JSON with voice and screenshot for yomiocr, see `docs/protocol.md`) and to the clipboard |
| `src/conf.c` | extra: `ccrt.ini` with the options the original doesn't have |
| `src/propias.c` | extra: the page that changes them in the game (F8, or the button in OPTION), see `docs/options.md`. `src/letras.c` applies sharp text and text size |
| `src/plat.c`, `src/red.c`, `src/cp932.c` | the only system-dependent code: folders and time, sockets (POSIX/Winsock/browser), Shift-JIS without iconv. See `docs/platforms.md` |
| `src/azar.c` | the MSVC CRT `rand()` (0x4899c5) for everything random; never libc `rand()`. Fixed seed with `-a`/`-f` or `CCRT_SEMILLA` |
| `src/mods.c` | extra: loose files that replace the game's own (`cpk_read`, `sn.bin`, font, videos; PNG in `img.c`, any audio in `snd.c`), see `docs/mods.md` |

## Key facts about the original

- 60 logic frames per second; the original doesn't limit drawn frames.
- Every opcode is in [docs/opcodes.md](docs/opcodes.md).
- Three opcode tables: game `0x4c7bc0`, skip `0x4c7e08`, load `0x4c8078`. When loading and skipping,
  many instructions use the load function, which neither yields the frame nor waits.
- `savedata.bin`: 0x2e074 bytes, 100 quick slots (+0x2144) and 100 normal slots (+0x180dc) of 900 bytes.
  Loading = re-running the script from the start up to the slot's instruction counter
  (`FUN_0042f6d0`). The last 8 bytes are `0x0fff0000` and `~(play_time * 0xb81d)`.
- The factory settings are those of the OPTION table (`0x4c8798`, +0x20), measured on a fresh savedata of
  the original.
- D3D9: half-pixel offset on every quad (`D3D_OFS`).

## Reverse engineering material

Not in this repo (`CC_TOOLS`): decompiled code (`work/decomp/functions/0xADDR.c`), disassembly
(`work/cc.asm`), opcode tables (`work/tabla0/1/2.txt`), decompressed script (`sn.dec`) and disassembler
(`desensamblar.py`).
