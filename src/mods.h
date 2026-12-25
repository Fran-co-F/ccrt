// Mods: archivos sueltos que reemplazan a los del juego sin tocar los originales.
//
// Cada mod es una carpeta dentro de una carpeta de mods:
//   - $CCRT_MODS si está definida (solo esa: para pruebas);
//   - si no, <juego>/mods/ y la carpeta de datos de ccrt + mods/ (en Linux ~/.local/share/ccrt/ccrt/mods/).
// Los mods se aplican en orden alfabético de su nombre: si dos traen el mismo archivo, gana el último.
// Un mod está apagado si su nombre empieza con «-» o si está en «mods_apagados» de ccrt.ini (nombres separados
// por «/»), que es lo que cambia la página de opciones de ccrt (propias.c).
//
// Dentro de un mod, la misma estructura que data/ del juego:
//   sn.bin, font48.xtx, movie/CCOP.wmv ...   reemplazan al archivo con ese nombre;
//   bg/123.png, vo/11704.ogg, sys/6 ...      reemplazan al archivo número 123 de bg.cpk, etc. (el nombre es
//                                            el número en decimal; la extensión no importa).
// Imágenes: el formato del juego (xtx o contenedor) o PNG (una sola imagen, sin desplazamiento).
// Sonido: HCA o cualquier formato que lea libavformat (OGG, WAV, FLAC, MP3...). Ver docs/mods.md.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Busca los mods. Llamar una vez, antes de abrir los archivos del juego.
void mods_init(const char *gamedir, const char *datadir);
// La ruta a usar para data/<rel>: la del mod si alguno lo trae, si no la original (en buf).
const char *mods_archivo(const char *datadir, const char *rel, char *buf, size_t cap);
// El archivo `id` de <cpk>.cpk ("bg", "vo"...) si un mod lo reemplaza (malloc), o NULL.
uint8_t *mods_cpk(const char *cpk, int id, size_t *len);

// Los mods encontrados al arrancar, prendidos o no, en orden alfabético (página de opciones de ccrt)
int mods_cuantos(void);
const char *mods_nombre(int i);      // UTF-8
int mods_num_archivos(int i);
int mods_por_nombre(int i);          // apagado con el «-» del nombre: solo se prende cambiándole el nombre
int mods_prendido(int i);            // según ccrt.ini ahora; lo que está en uso es lo de cuando arrancó
int mods_guardar(const uint8_t *prendido);   // uno por mod; cuenta al volver a abrir ccrt. -1 si no pudo
const char *mods_carpeta(int i);     // dónde se buscan: 0 y 1, NULL si no hay
