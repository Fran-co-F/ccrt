// Fuente original: data/font48.xtx, glifos de 48x48 con contorno, 4 por píxel (un nibble cada uno),
// en orden Shift-JIS a partir de 0x8140 (188 códigos por byte alto).
#pragma once
#include <stdint.h>

#define FONT_CELL 48

int font_load(const char *path);
// Índice de un carácter Unicode (vía CP932), -1 si no hay.
int font_index(uint32_t cp);
// Glifo ya escalado como en el original (ver font.c). Devuelve el lado en píxeles (rgba = lado*lado*4).
int font_render(int index, float scale, uint8_t *rgba, int max);
