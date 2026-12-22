# Mods

**English:** [mods.en.md](mods.en.md)

ccrt puede reemplazar cualquier archivo del juego por uno suelto, sin tocar los originales: imágenes,
voces, música, efectos, el guion, la fuente y los videos.

## Dónde van

Cada mod es una carpeta dentro de una carpeta de mods. ccrt busca en:

- `<juego>/mods/` (al lado de `cc.exe`);
- `~/.local/share/ccrt/ccrt/mods/` en Linux (la carpeta de las partidas de ccrt + `mods/`; en Windows,
  `%APPDATA%\ccrt\ccrt\mods\`).

Los mods se aplican en orden alfabético de su nombre: si dos traen el mismo archivo, gana el último
(por eso conviene numerarlos: `10-traduccion`, `20-voces`). Un mod cuyo nombre empieza con `-` está
apagado. Al arrancar, ccrt escribe en la terminal cada mod que cargó y cuántos archivos trae.

## Qué hay adentro

La misma estructura que la carpeta `data/` del juego. Mayúsculas y minúsculas dan lo mismo.

| En el mod | Reemplaza |
|---|---|
| `sn.bin` | el guion |
| `font48.xtx` | la fuente |
| `movie/CCOP.wmv`, `movie/CCOP_B.wmv`, `movie/ED.wmv` | los videos (cualquier formato que lea FFmpeg) |
| `bg/123.png` | el archivo 123 de `bg.cpk` (fondos, personajes, efectos) |
| `sys/6.png` | el archivo 6 de `sys.cpk` (interfaz) |
| `vo/11704.ogg` | la voz 11704 de `vo.cpk` |
| `bgm/5.flac`, `se/40.wav` | música y efectos |

Para los CPK, la carpeta es el nombre del CPK sin `.cpk` y el archivo es el número, en decimal; la
extensión no importa (`bg/0123.png` y `bg/123` son lo mismo). También se pueden agregar números que el
CPK no tiene.

- **Imágenes:** PNG (una imagen, sin desplazamiento) o el formato del juego (xtx o el contenedor de
  varias imágenes, tal cual sale del CPK). Los archivos con varias imágenes (personajes con boca y ojos
  aparte) por ahora solo se pueden reemplazar con el contenedor original.
- **Sonido:** HCA o cualquier formato que lea FFmpeg (OGG, FLAC, WAV, MP3...). Se convierte a estéreo
  48 kHz. La música en bucle vuelve al principio del archivo, como las originales.

## Cómo saber qué número tiene algo

`CCRT_MODS_LOG=1 ./ccrt.sh` escribe en la terminal cada archivo que el juego lee de un CPK
(`cpk bg 549`), y `(mod)` si salió de un mod. Para extraer los originales:
cualquier extractor de CPK de CRI.

Para probar un mod sin moverlo: `CCRT_MODS=/ruta/a/carpeta_de_mods ./ccrt.sh` usa solo esa carpeta.

## Lo que falta

- Texto en UTF-8 y un ensamblador del guion, para traducir sin armar un `sn.bin` a mano.
- Instrucciones nuevas en los huecos libres de la tabla de opcodes.
