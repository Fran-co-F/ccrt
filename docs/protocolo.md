# Protocolo de texto de ccrt (para yomiocr, Yomitan y Anki)

**English:** [protocol.en.md](protocol.en.md)

ccrt abre un servidor WebSocket en `127.0.0.1:6677` (puerto configurable con `texthooker=` en
`~/.config/ccrt/ccrt.ini`; `0` lo apaga). Solo escucha en esta máquina. Tiene dos canales, según la ruta
con la que se conecta el cliente.

## `ws://127.0.0.1:6677/` — texto plano

Cada línea, cuando termina de aparecer en pantalla, como un mensaje de texto UTF-8 sin saltos de línea.
Es lo que esperan texthooker-ui y los demás texthookers, así que sirve directo con Yomitan.

## `ws://127.0.0.1:6677/ccrt` — JSON

Todos los mensajes son objetos JSON con un campo `tipo`.

### Lo que manda ccrt

Al conectarse, y después la última línea si ya hay una:

```json
{"tipo":"hola","protocolo":1,"juego":"CROSS CHANNEL"}
```

Cada línea nueva:

```json
{"tipo":"linea","n":3,"texto":"…","hablante":"…","voz":11704,"escena":3}
```

- `n`: contador de líneas desde que arrancó ccrt.
- `texto`: la línea en UTF-8, sin saltos de línea. Si una página sigue después de un clic, se manda solo
  la parte nueva.
- `hablante`: el nombre que muestra la ventana de nombre; `""` si no hay.
- `voz`: id del clip en `vo.cpk`; `-1` si la línea no tiene voz.
- `escena`: número de escena del guion.

No se mandan líneas mientras se salta texto (Ctrl, Z) ni al cargar una partida.

### Pedidos del cliente

Un mensaje de texto con un objeto JSON. Si trae `ref` (número), la respuesta lo repite, para
emparejarlas.

| Pedido | Respuesta |
|---|---|
| `{"pedir":"captura"}` | `{"tipo":"captura","ruta":"…/captura-0.png","ancho":1280,"alto":720}`: la pantalla actual, a 1280×720 y sin filtro de escalado |
| `{"pedir":"voz","id":11704}` | `{"tipo":"voz","id":11704,"ruta":"…/voz-11704.wav"}`: la voz en WAV mono de 16 bits y 48 kHz |
| `{"pedir":"linea"}` | el último evento `linea` |

Si algo falla: `{"tipo":"error","pedido":"captura"}` (o `voz`, `linea`, `desconocido`).

Los archivos se escriben en `$XDG_RUNTIME_DIR/ccrt/` (o `/tmp/ccrt-<uid>/`). Las capturas rotan entre 8
nombres, así que conviene copiarlas o subirlas a Anki enseguida (AnkiConnect `storeMediaFile` acepta la
ruta).

## Cómo lo usaría un minero (yomiocr)

1. Conectarse a `/ccrt` y guardar el último evento `linea`.
2. Al crear la nota: la oración es `texto` (exacta, sin OCR); si `voz >= 0`, pedir la voz y ponerla en
   el campo de audio (`[sound:voz-11704.wav]`); pedir una captura para el campo de imagen.
3. La búsqueda de palabras puede seguir siendo por OCR sobre la ventana, o sobre `texto` directamente.
