# ccrt text protocol (for yomiocr, Yomitan and Anki)

ccrt opens a WebSocket server on `127.0.0.1:6677` (port configurable with `texthooker=` in
`~/.config/ccrt/ccrt.ini`; `0` or a port with a `-` in front turns it off, as the options page does). It only listens on this machine. It has two channels,
depending on the path the client connects to.

## `ws://127.0.0.1:6677/` — plain text

Each line, once it has finished appearing on screen, as a UTF-8 text message without line breaks. This
is what texthooker-ui and other texthookers expect, so it works directly with Yomitan.

## `ws://127.0.0.1:6677/ccrt` — JSON

Every message is a JSON object with a `tipo` (type) field.

### What ccrt sends

On connection, followed by the last line if there is one:

```json
{"tipo":"hola","protocolo":2,"juego":"CROSS CHANNEL"}
```

Each new line:

```json
{"tipo":"linea","n":3,"texto":"…","hablante":"…","voz":11704,"escena":3}
```

- `n`: line counter since ccrt started.
- `texto` (text): the line in UTF-8, without line breaks. If a page continues after a click, only the
  new part is sent.
- `hablante` (speaker): the name shown in the name window; `""` if there is none.
- `voz` (voice): clip id in `vo.cpk`; `-1` if the line has no voice.
- `escena` (scene): script scene number.

No lines are sent while skipping text (Ctrl, Z) or while loading a save.

### Client requests

A text message with a JSON object. If it has a `ref` (number), the reply repeats it so they can be
matched.

| Request | Reply |
|---|---|
| `{"pedir":"captura"}` (screenshot) | `{"tipo":"captura","ruta":"…/captura-0.png","ancho":1280,"alto":720}`: the current screen, at 1280×720 and without the scaling filter |
| `{"pedir":"voz","id":11704}` (voice) | `{"tipo":"voz","id":11704,"ruta":"…/voz-11704.wav"}`: the voice as 16-bit 48 kHz mono WAV |
| `{"pedir":"linea"}` (line) | the last `linea` event |
| `{"pedir":"buscar","antes":"…","texto":"…","despues":"…","archivos":1}` | the page (on screen or in the history) that contains `texto`, see below |

On failure: `{"tipo":"error","pedido":"captura"}` (or `voz`, `linea`, `desconocido`).

### Search (mining from the history)

`texto` is the word; `antes` and `despues` are what the OCR read around it (may be empty). ccrt looks
for `texto` in the page on screen and in the 1024 entries of its history (the same as the BACKLOG,
including those skipped through) and picks the one that matches the most context, byte by byte on each
side; on a tie, the newest. With `"archivos":1` it also writes its voice and screenshot:

```json
{"tipo":"encontrada","texto":"…","voz":11704,"atras":3,"coincide":24,
 "ruta_voz":"…/voz-11704.wav","ruta_captura":"…/captura-2.png"}
```

- `atras`: 0 = the page on screen, 1 = the previous one...
- `coincide`: context bytes that match (more = more certain it's that one).
- `ruta_captura`: the screen as it was when that page finished appearing. ccrt keeps the last
  `capturas_historial` pages in memory (`ccrt.ini`, 16 by default, ~2.7 MB each; 0 turns it off); if
  it's older, `""`. For the page on screen with no stored screenshot, the current screen.
- If `texto` isn't in any of them: `{"tipo":"error","pedido":"buscar"}`.

Everything travels as JSON text; voice and image go as files, only the path is sent.

Files are written to `$XDG_RUNTIME_DIR/ccrt/` (or `/tmp/ccrt-<uid>/`). Screenshots rotate among 8 names,
so copy them or upload them to Anki right away (AnkiConnect `storeMediaFile` accepts the path).

## How a miner (yomiocr) would use it

1. Connect to `/ccrt` and keep the last `linea` event.
2. When creating the note: the sentence is `texto` (exact, no OCR); if `voz >= 0`, request the voice and
   put it in the audio field (`[sound:voz-11704.wav]`); request a screenshot for the image field.
3. Word lookup can stay OCR-based on the window, or run on `texto` directly.
