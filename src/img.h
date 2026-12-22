// Imágenes xtx (texturas de Xbox 360 en mosaico, cabecera big-endian).
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int w, h;
    int ox, oy;      // desplazamiento de la subimagen (boca/ojos) sobre la principal
    uint8_t *rgba;   // w*h*4, RGBA lineal
} Image;

// Un archivo de bg.cpk puede traer varias imágenes (contenedor con tabla de offsets).
// Devuelve cuántas decodificó en `out` (hasta `max`).
int img_decode_container(const uint8_t *d, size_t n, Image *out, int max);
int img_decode_xtx(const uint8_t *d, size_t n, Image *out);
void img_free(Image *im);
