# AGENTS.md — cómo trabajar en ccrt

**English:** [AGENTS.en.md](AGENTS.en.md)

Reglas para agentes y personas. ccrt reimplementa el motor de CROSS†CHANNEL ～FINAL COMPLETE～: C +
SDL3 + libavcodec, ejecuta los datos del juego original (`sn.bin`, `data/*.cpk`, `font48.xtx`) sin
`cc.exe`. Tiene que andar nativo en Wayland.

## Reglas

1. **No adivinar.** Todo comportamiento sale del decompilado o el desensamblado de `cc.exe`, o de una
   medición contra el original corriendo. Si algo es una aproximación, se marca `provisorio` en un
   comentario; si sale de una medición y no del código, `MEDIDO` con cómo se midió.
2. **Citar la fuente**: cada comportamiento lleva la función o dirección del original
   (`FUN_00430a30`, `0x430a30.c:869`, `0x4c82c8`, `DAT_06981b24`).
3. **Español** en comentarios, mensajes y commits, como el resto del código.
4. `make` sin warnings.
5. **Ningún archivo del juego en el repo** (imágenes, texto, audio, tablas copiadas): todo se lee de la
   instalación del usuario al ejecutar. Tampoco texto del guion en commits, issues ni pruebas.
6. Rutas de la máquina en `tools/local.sh` (ver `tools/local.sh.ejemplo`), nunca en archivos versionados.
7. Antes de dar algo por terminado: regresión, cobertura y comparación con el original (abajo), y en el
   informe los números de cada una.
8. **Extras que el original no tiene** (filtros, texthooker...): en módulos aparte, con su configuración
   en `ccrt.ini` (`src/conf.c`) y nunca en `savedata.bin`. Por defecto no cambian nada de lo que se
   compara con el original, y en las pruebas sin ventana (`offscreen`) quedan apagados.
9. Documentación en español y en inglés (`README.md`/`README.en.md`, `AGENTS.md`/`AGENTS.en.md`,
   `docs/protocolo.md`/`docs/protocol.en.md`): si se cambia una, se cambia la otra.

## Compilar y correr

```sh
make
./ccrt.sh            # con CCRT_GAME (o tools/local.sh): arranca en el título
./ccrt.sh -v         # además muestra el texto en la terminal
```

## Pruebas sin ventana

```sh
CCRT_NO_IMPORT=1 CCRT_SAVE_DIR=/tmp/algo SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy \
  ./ccrt -a -v -f 2000 -o /tmp/capturas 5 "$CCRT_GAME"
```

- `-a` juega solo, `-f N` corta en N cuadros (con `-f` no aparece la confirmación al salir), `-o dir n`
  guarda n capturas, `-s escena -e entrada` arranca en una escena, `-t` fuerza el título, `-M cuadro`
  abre el menú de sistema, `-K cuadro` activa el salto con Z, `-Q`/`-L` guardado y carga rápidos.
- `CCRT_SAVE_DIR` (carpeta de `savedata.bin`) y `CCRT_NO_IMPORT=1` en toda prueba: nunca tocar las
  partidas reales en `~/.local/share/ccrt/ccrt/`.
- Otras: `CCRT_NODRAW`, `CCRT_NOSOUND`, `CCRT_NOPACE`/`CCRT_PACE`, `CCRT_STATE_DUMP` (estado por página),
  `CCRT_AUDIO` (graba lo que suena), `CCRT_CHOICE_LOG` (elige la opción menos elegida), `CCRT_RUTA`
  (partida completa con salto, como `tools/comparar/og_ruta.py`), `CCRT_SALTO=cuadro:modo`,
  `CCRT_MOVIE_FRAMES`, `CCRT_FECHA` (fecha fija para que el estado sea reproducible).
- Extras: `CCRT_CONF` (otro `ccrt.ini`), `CCRT_FILTRO`, `CCRT_RENDERER`, `CCRT_SHADERS`,
  `CCRT_TEXTHOOKER=puerto`, `CCRT_MODS=carpeta` (solo esos mods; en pruebas, una carpeta vacía o la de
  prueba) y `CCRT_MODS_LOG=1`; para ver el resultado del filtro, `CCRT_VENTANA=2560x1440` con
  `CCRT_VENTANA_SHOT=archivo.bmp CCRT_VENTANA_CUADRO=n` dentro de `gamescope --backend headless`
  (con `SDL_VIDEODRIVER=x11` y sin `WAYLAND_DISPLAY`, para que no se abra en el escritorio).
- Corridas pesadas de a una.

## Validación

| Herramienta | Para qué |
|---|---|
| `tools/regresion.sh REF NUEVO SALIDA` | 25 casos fijos entre dos binarios (capturas, estado, texto). Para refactorizar: tiene que dar idéntico |
| `tools/cobertura.sh SALIDA [N]` | N partidas encadenadas; qué instrucciones del guion se ejecutaron (necesita `CC_TOOLS`) |
| `tools/comparar/comparar.sh SALIDA [páginas]` | estado del original contra ccrt, página por página, desde una partida nueva |
| `tools/comparar/og_ruta.py` | una partida completa en el original siguiendo las elecciones de una corrida de ccrt (`CCRT_RUTA`) |
| `tools/comparar/comparar_imagen.py`, `comparar_sonido.py` | capturas y audio grabado (`og_estado.py --capturas --audio`) |

El original corre sin ventana con `tools/comparar/og.py`: gamescope headless + GE-Proton en un prefijo
de Wine clonado (`CCRT_OG_DIR`), con el audio a un sink nulo propio (nunca a los parlantes). Lee la
memoria del proceso y manda entrada sintética. Usa su propio `savedata.bin`, nunca el del usuario.

Diferencias ya explicadas, que los comparadores ignoran: `$a9` (bucle con espera asíncrona del original)
y el fundido de un efecto de sonido que da 1 de diferencia por la misma causa.

## Estructura

| Archivo | Qué hace |
|---|---|
| `src/vm.c/.h` | intérprete de `sn.bin`: opcodes, capas, texto, elecciones, sonido del guion, punto de guardado, carga por reejecución, salto rápido |
| `src/juego.c` | un cuadro de juego: entrada, modos auto/salto, menú de sistema, fundidos de estado |
| `src/main.c` | bucle principal, título, carga y partida nueva |
| `src/render.c`, `src/fx.c`, `src/trans.c` | escena (transformación 3D de capas), partículas del op 34, transiciones |
| `src/save.c/.h` | `savedata.bin` con el formato exacto del original (offsets en `save.h`) |
| `src/title.c`, `sysmenu.c`, `saveload.c`, `option.c`, `backlog.c`, `help.c`, `album.c`, `music.c`, `extrastory.c` | pantallas |
| `src/entrada.c` | teclado, ratón y mando (máscaras como el original) |
| `src/snd.c`, `src/movie.c` | sonido (HCA vía libavcodec) y videos |
| `src/ui.c`, `font.c`, `img.c`, `arc.c`, `exe.c` | texturas de sistema, fuente, imágenes xtx, CPK/LZSS, tablas leídas de `cc.exe` |
| `src/pruebas.c` | todo lo que es solo para pruebas (capturas, volcados, rutas) |
| `src/escala.c`, `shaders/` | extra: filtro de escalado final (lineal, cercano, bicúbico, shaders de mpv como Anime4K) con el renderer `gpu` de SDL |
| `src/texthooker.c` | extra: cada línea a un WebSocket local (texto plano para Yomitan / texthooker-ui; JSON con voz y captura para yomiocr, ver `docs/protocolo.md`) y al portapapeles |
| `src/conf.c` | extra: `ccrt.ini` con las opciones que no están en el original |
| `src/mods.c` | extra: archivos sueltos que reemplazan a los del juego (`cpk_read`, `sn.bin`, fuente, videos; PNG en `img.c`, cualquier audio en `snd.c`), ver `docs/mods.md` |

## Datos clave del original

- 60 cuadros de lógica por segundo; el original no limita los cuadros de dibujo.
- Tres tablas de opcodes: juego `0x4c7bc0`, salto `0x4c7e08`, carga `0x4c8078`. En la carga y el salto
  muchas instrucciones usan la función de carga, que no cede el cuadro ni espera.
- `savedata.bin`: 0x2e074 bytes, 100 ranuras rápidas (+0x2144) y 100 normales (+0x180dc) de 900 bytes.
  Cargar = reejecutar el guion desde el principio hasta el contador de instrucciones de la ranura
  (`FUN_0042f6d0`). Los últimos 8 bytes son `0x0fff0000` y `~(tiempo_jugado * 0xb81d)`.
- La configuración de fábrica es la de la tabla de OPTION (`0x4c8798`, +0x20), medida en un savedata
  nuevo del original.
- D3D9: medio píxel de desplazamiento en todos los quads (`D3D_OFS`).

## Material de ingeniería inversa

No está en este repo (`CC_TOOLS`): decompilado (`work/decomp/functions/0xADDR.c`), desensamblado
(`work/cc.asm`), tablas de opcodes (`work/tabla0/1/2.txt`), guion descomprimido (`sn.dec`) y
desensamblador (`desensamblar.py`).
