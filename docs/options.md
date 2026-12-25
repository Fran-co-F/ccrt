# Options

```
ccrt [options] [game folder]
```

The game folder is the one holding `cc.exe` and `data/`. When it isn't given, the `CCRT_GAME` variable is
used (`ccrt.sh` takes it from `tools/local.sh`); on Android, `files/juego`. `ccrt -h` prints this list.

## The ccrt options page

What ccrt adds to the original can be changed inside the game, without editing `ccrt.ini`. Open the page with **F8**
(in the game when OPTION also opens, on the title, on the system menu or on OPTION) or with the **ccrt options** button
at the bottom of the OPTION screen, which is also the way in with a gamepad or a touch screen. Closing it goes back to
the same place.

| Row | Key in `ccrt.ini` | Values | When it applies |
|---|---|---|---|
| Image filter | `filtro` | the filters of this computer ([list](../README.md#extras-the-original-doesnt-have)) | when chosen |
| Sharp text | `texto_nitido` | `1` (default), `0` | when chosen |
| Text size | `tam_texto` | `100` (default), `115`, `130`, `150` (percent) | when chosen |
| Texthooker | `texthooker` | the port (default `6677`); with a `-` in front, off | on OK |
| Page pictures | `capturas_historial` | `0`, `8`, `16` (default), `32`, `64` | on OK |
| Clipboard | `portapapeles` | `1`, `0` (default) | on OK |
| Mods | `mods_apagados` | the mods that are off, separated by `/` ([mods.md](mods.md#turning-mods-on-and-off)) | the next time ccrt starts |

- **OK** saves and closes. **CANCEL**, Esc, Backspace, right click, B on the gamepad, two fingers, Back on Android and F8
  put everything back as it was.
- Keyboard and gamepad: up and down choose the row, left and right the value, Enter or A changes it or opens its list.
  F9 changes the filter, and here it is only saved with OK.
- Lists longer than the panel scroll with the wheel, by dragging them or their bar, and with Page Up and Page Down (LB
  and RB).
- Turning the texthooker off keeps its port in the file (`texthooker=-7000`). Changing only the pictures or the clipboard
  doesn't disconnect anybody. If the port is taken, the page says so.
- Only the lines that changed are written: comments, other keys and the order of `ccrt.ini` stay. Other values typed by
  hand (`tam_texto=120`, `capturas_historial=20`) are kept until another one is chosen.
- In the browser there is no Texthooker or Page pictures row, because a page can't open a server
  ([platforms.md](platforms.md#building-for-the-browser)).

These are only in the file: `juego` (game folder), `partidas` (save folder) and, on Android, `archivos_compartidos`.

## For playing or manual testing

| Option | What it does |
|---|---|
| `-V n` | plays a movie right at startup, then shows the title: `0` the OP, `1` OP B, `2` the ED |
| `-c`, `--continue` | continues: loads the newest save (normal, quick or automatic) without going through the logos or the title. Without saves, it starts normally |
| `-t` | starts straight at the title, without the logos |
| `-s n` | starts at script scene `n` (`-e m`: from its entry `m`). **Shows that scene's story** |
| `-m n` | starts as EXTRA STORY (`1`..`9`) or DIARY (`10`..`23`) |
| `-h` | the help |

## For tests

Numbers count frames (60 per second). With `-a` or `-f` gamepads aren't opened (to open them anyway,
`CCRT_MANDO=1`) and the random seed is fixed.

| Option | What it does |
|---|---|
| `-a` | advances on its own and always picks the first choice |
| `-f n` | quits at frame `n`, without the exit dialog |
| `-o dir n` | saves up to `n` screenshots in `dir`: one per page, or only the `-S` one |
| `-S n` | screenshot at frame `n` |
| `-K n` | SKIP (like the Z key) from frame `n` |
| `-Q n` | quick save at frame `n` |
| `-L` | loads the quick save at startup |
| `-M n` | right click (system menu) at frame `n` |
| `-T n` | TITLE at frame `n` and "Yes" 30 frames later |
| `-v` | prints every text line, the choices and unimplemented instructions. **Shows the story** |

## Passing options on each platform

- **Linux and macOS**: `./ccrt -V 0 "/path/to/game"`, or `./ccrt.sh -V 0` with `tools/local.sh`.
- **Windows**: `ccrt.exe -V 0 "C:\...\CROSS†CHANNEL～FINAL COMPLETE～"`, or in a shortcut's "Target" field.
  With `ccrt.exe` copied into the game folder no path is needed, and when it starts without options (a
  double click) it reads them from `args.txt` next to it. Same on Linux and macOS.
- **Android**: there's no command line. When ccrt starts without options it reads `files/args.txt` (next
  to `juego/`), separated by spaces:
  ```sh
  adb shell 'echo "-V 0" > /sdcard/Android/data/io.github.fran_co_f.ccrt/files/args.txt'
  adb shell rm /sdcard/Android/data/io.github.fran_co_f.ccrt/files/args.txt   # normal start
  ```
- **Browser**: `index.html?args=-V%200` (spaces as `%20`). With `&depurar` the console shows iterations
  per second and the state.

## Environment variables

Normal use:

| Variable | What it does |
|---|---|
| `CCRT_GAME` | the game folder, when it isn't passed as an argument |
| `CCRT_CONF` | another `ccrt.ini` |
| `CCRT_SAVE_DIR` | another folder for `savedata.bin` and the saves (over `partidas` in `ccrt.ini`) |
| `CCRT_NO_IMPORT=1` | don't import the original's saves |
| `CCRT_MODS=folder` | use only the mods in that folder; `CCRT_MODS_LOG=1` tells which file comes from a mod |
| `CCRT_FILTRO`, `CCRT_RENDERER`, `CCRT_SHADERS` | scaling filter, SDL renderer and an extra mpv shader folder |
| `CCRT_TEXTHOOKER=port` | another texthooker port (default 6677) |
| `CCRT_MANDO=1` | open gamepads in tests too |
| `CCRT_FPS=1` | print once per second the iterations, the state, the slowest movie iteration, the busy time and the largest gap between iterations (what shows as a hitch) |

Tests (details in [AGENTS.md](../AGENTS.md)): `CCRT_NODRAW`, `CCRT_NOSOUND`, `CCRT_NOPACE`/`CCRT_PACE`,
`CCRT_SEMILLA`, `CCRT_FECHA`, `CCRT_STATE_DUMP`, `CCRT_AUDIO`, `CCRT_CHOICE_LOG`, `CCRT_CHOICE_SEED`,
`CCRT_RUTA`, `CCRT_SALTO`, `CCRT_GUIA`, `CCRT_COVER`, `CCRT_OPEN`, `CCRT_MOUSE`, `CCRT_HUE`,
`CCRT_MOVIE_FRAMES`, `CCRT_MOVIE_SHOT`, `CCRT_SAVE_BEFORE_MOVIE`, `CCRT_DEBUG_AUDIO`, `CCRT_VENTANA`,
`CCRT_VENTANA_SHOT`, `CCRT_VENTANA_CUADRO`, `CCRT_ENTRADAS`, `CCRT_BOTON`, `CCRT_FONDO_LISO`.
