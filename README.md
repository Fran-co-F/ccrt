# ccrt

Reimplementación del motor de **CROSS†CHANNEL ～FINAL COMPLETE～** (WillPlus, 2014) en C, con SDL3 y
libavcodec. Corre nativo en Linux (Wayland o X11) usando los datos de una copia instalada del juego.
**No incluye ningún archivo del juego**: imágenes, texto, audio y video se leen de tu instalación al
ejecutar.

**English:** [README.en.md](README.en.md)

> **Hecho con IA.** El código, la ingeniería inversa y las herramientas de validación se escribieron con
> asistentes de IA (Claude, y Gemini en algunas partes), dirigidos y probados por una persona. Por eso
> cada comportamiento cita la función del original de donde sale y se valida contra el juego real: así se
> puede revisar sin confiar en quien lo escribió.

## Estado

Se puede jugar de principio a fin. Validado contra el juego original corriendo en Wine (ver
[Validación](#validación)):

- Intérprete del guion (`sn.bin`): los 134 opcodes, con sus variantes de carga y de salto.
- Texto ADV/NVL con furigana, voces, música, efectos, videos (`.wmv`), transiciones, partículas,
  capas con rotación 3D y perspectiva.
- Menú de sistema, SAVE/LOAD/QUICK, OPTION, backlog, ayuda, título, EXTRA (álbum, música, historias,
  diario), salto con Ctrl y con Z, modo automático, saltos a la escena siguiente / al siguiente no leído.
- `savedata.bin` con el formato exacto del original: las partidas sirven en los dos sentidos.
- Mando (SDL3, con vibración) y la confirmación al salir del original.

## Compilar

Dependencias: un compilador C, `make`, `pkg-config`, SDL3 (3.4 o más nueva para los filtros con
shaders) y FFmpeg (libavformat, libavcodec, libswresample, libavutil). Opcional: `shaderc` (libshaderc),
para los filtros bicúbico y Anime4K; sin ella solo hay lineal y cercano.

```sh
make
cp tools/local.sh.ejemplo tools/local.sh   # y poné en CCRT_GAME la carpeta del juego instalado
./ccrt.sh
```

O sin `local.sh`: `./ccrt "/ruta/a/CROSS†CHANNEL～FINAL COMPLETE～"`.

Las partidas van en `~/.local/share/ccrt/ccrt/savedata.bin`. La primera vez se copian las del juego
original, si las encuentra; el archivo del original nunca se modifica.

## Controles

Los del original:

| Tecla | Acción |
|---|---|
| Enter, Espacio, clic | avanzar / elegir |
| Ctrl (mantener) | saltar el texto mientras está apretado |
| Z | modo salto · A: modo automático |
| clic derecho, M | menú de sistema |
| rueda arriba, B, RePág | backlog (V repite la voz) |
| Q / W | guardado rápido / carga rápida |
| S / L / O (o C) | SAVE / LOAD / OPTION |
| J / R | saltar a la escena siguiente / al siguiente texto no leído |
| H | ayuda |
| F | pantalla completa |
| Esc | salir (con confirmación) |

Con mando: los botones y combinaciones del original (RB = Ctrl).

Agregadas por ccrt: **F9** / **Mayús+F9** cambian el filtro de escalado (ver abajo).

## Extras que el original no tiene

Se guardan aparte, en `~/.config/ccrt/ccrt.ini` (no en `savedata.bin`), así que no afectan las partidas.

**Filtro de escalado.** El juego se dibuja a 1280×720 y se agranda a la ventana. Con F9 se elige:

| Filtro | Qué hace |
|---|---|
| `lineal` | el de siempre (por defecto) |
| `cercano` | píxeles nítidos, sin suavizar |
| `bicubico` | Catmull-Rom: más definido que el lineal |
| `Anime4K_Upscale_CNN_x2_S/M/L/VL` | [Anime4K](https://github.com/bloc97/Anime4K) (red neuronal para arte de anime, MIT); de S a VL, más calidad y más GPU |

Anime4K solo actúa cuando la ventana es más de 1,2 veces 720p. Los filtros con shaders usan el renderer
`gpu` de SDL (Vulkan); si no está disponible, ccrt usa el de siempre y solo ofrece lineal y cercano. Se
puede agregar cualquier shader de mpv de tipo fragment (`//!HOOK MAIN`, sin `//!COMPUTE`) dejando el
`.glsl` en `~/.config/ccrt/shaders/`.

**Texto para Yomitan.** ccrt manda cada línea, al terminar de aparecer, a un servidor WebSocket local
(`ws://127.0.0.1:6677`, el puerto de los texthookers). Abrí [texthooker-ui](https://github.com/Renji-XD/texthooker-ui)
con Yomitan y se conecta solo. En `ccrt.ini`:

```ini
texthooker=6677     # puerto; 0 lo apaga
portapapeles=1      # además copia cada línea al portapapeles
```

**Para minar con yomiocr y Anki.** En `ws://127.0.0.1:6677/ccrt` hay un canal JSON con cada línea, su
hablante y su id de voz, y que además entrega la voz en WAV y una captura del juego a pedido: la oración
exacta, el audio y la imagen para la tarjeta, sin OCR. Ver [docs/protocolo.md](docs/protocolo.md).

**Mods.** Archivos sueltos en `<juego>/mods/<mod>/` (o `~/.local/share/ccrt/ccrt/mods/<mod>/`) reemplazan
a los del juego sin tocarlos: `bg/123.png`, `vo/11704.ogg`, `sn.bin`, `movie/ED.wmv`... Imágenes en PNG,
sonido en cualquier formato de FFmpeg. `CCRT_MODS_LOG=1` muestra qué número tiene cada archivo que se
usa. Ver [docs/mods.md](docs/mods.md).

## Validación

El objetivo es comportarse igual que el original, no parecerse. Las herramientas de `tools/` lo miden:

- `tools/regresion.sh`: 25 casos fijos (capturas, estado y texto) entre dos binarios de ccrt.
- `tools/cobertura.sh`: juega partidas encadenadas sin ventana y mide qué instrucciones del guion se
  ejecutaron.
- `tools/comparar/`: corre el original sin ventana (gamescope + GE-Proton), lee su memoria página por
  página y la compara con el estado de ccrt; también compara capturas y audio grabado. Por ejemplo, una
  partida completa con 99 elecciones coincide en el 100 % de los registros.

## Contribuir

Leé [AGENTS.md](AGENTS.md) (sirve igual para personas): todo comportamiento sale del código del original,
se cita la función o dirección de `cc.exe` de donde sale y se valida con las herramientas de arriba.

## Licencia

GPL-3.0: ver [LICENSE](LICENSE). No incluye ni otorga derechos sobre el juego ni sus datos. Los shaders
de Anime4K en `shaders/` son de bloc97, con licencia MIT ([shaders/LICENSE-Anime4K](shaders/LICENSE-Anime4K)).
