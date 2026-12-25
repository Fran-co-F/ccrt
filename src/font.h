// Fuente original: data/font48.xtx, glifos de 48x48 con contorno, 4 por píxel (un nibble cada uno),
// en orden Shift-JIS a partir de 0x8140 (188 códigos por byte alto).
#pragma once
#include <stdint.h>

#define FONT_CELL 48

int font_load(const char *path);
// Mods: gaiji.txt («F040=á» por línea, de tools/ccscript.py) y una fuente TrueType/OpenType para dibujarlos.
// Sin fuente, los gaiji salen vacíos (como en cc.exe). Devuelve cuántos gaiji cargó.
int font_gaiji_load(const char *gaiji_txt, const char *ttf);
// Índice de un carácter Unicode (vía CP932), -1 si no hay.
int font_index(uint32_t cp);
int font_tiene(int index);   // ¿esa celda tiene algo dibujado?
// Glifo ya escalado como en el original (ver font.c). Devuelve el lado en píxeles (rgba = lado*lado*4).
int font_render(int index, float scale, uint8_t *rgba, int max);
// El mismo glifo dibujado k veces más grande (texto nítido, nitido.h): las mismas celdas, el mismo muestreo
// bilineal y el mismo shader, evaluados en los píxeles de la ventana. Con k = 1 es font_render.
int font_render_k(int index, float scale, float k, uint8_t *rgba, int max);
