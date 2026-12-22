# ccrt

Reimplementación del motor de **CROSS†CHANNEL ～FINAL COMPLETE～** (WillPlus, 2014) en C, con SDL3 y
libavcodec. Corre nativo en Linux (Wayland o X11) usando los datos de una copia instalada del juego.
**No incluye ningún archivo del juego**: imágenes, texto, audio y video se leen de tu instalación al
ejecutar.

*English: a clean C/SDL3 reimplementation of the CROSS†CHANNEL FINAL COMPLETE engine. It needs your own
installed copy of the game and ships none of its files. Code, comments and docs are in Spanish.*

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

Dependencias: un compilador C, `make`, `pkg-config`, SDL3 y FFmpeg (libavformat, libavcodec,
libswresample, libavutil).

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

GPL-3.0: ver [LICENSE](LICENSE). No incluye ni otorga derechos sobre el juego ni sus datos.
