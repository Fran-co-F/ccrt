// Transiciones de pantalla (ops 2d/2e, FUN_0040c9f0 y tabla PTR_LAB_004c9fe8):
//   0..4:   fundido cruzado (FUN_0040bb70) en 128, 64, 32, 16, 8 cuadros
//   5..7:   fragmentos que caen (FUN_0040b6c0) en 255, 128, 64 cuadros
//   8..40:  instantáneo (0x40c9e0)
//   41..60: barrido por máscara en capa 0 (FUN_0040bcd0 + PS 6 de sys.cpk #11) en 256, 128, 64, 32, 16 cuadros
#pragma once
#include <SDL3/SDL.h>
#include <stdint.h>
#include "arc.h"

#define TRANS_W 1280
#define TRANS_H 720
#define SHATTER_N (32 * 9)

typedef struct {
    float x0, y0;
    float vx, vy;
    int col, row, half;
} ShatterTri;

typedef struct {
    SDL_Renderer *ren;
    Cpk *bg_cpk;
    SDL_Texture *old;        // copia del cuadro anterior (DAT_067c520c)
    SDL_Texture *wipe_tex;   // textura dinámica para el barrido PS 6
    uint8_t *old_px;         // copia RGBA de `old` para componer el barrido PS 6
    uint8_t *mask;           // canal alfa de la máscara (capa 0, TRANS_W * TRANS_H)
    int mask_img;            // ID de bg.cpk cargado en `mask` (-1 = ninguno)
    int frozen;              // DAT_00500a20 == 1
    int wipe_ready;          // 1 = `old_px` y `mask` listos para la transición actual
    int shatter_ready;       // 1 = triángulos de FUN_0040b6c0 inicializados
    ShatterTri tris[SHATTER_N];
} Trans;

int trans_init(Trans *tr, SDL_Renderer *ren, Cpk *bg_cpk);
void trans_free(Trans *tr);
void trans_reset(Trans *tr);
// Captura `screen` en `old` (modos 2/3/4/6 de FUN_0040c9f0); `freeze` = 1 para modos 3/6/7, 0 para 2/4.
void trans_capture(Trans *tr, SDL_Texture *screen, int freeze);
// Dibuja el resultado final (capa 0x2e) sobre el destino actual (NULL).
void trans_render(Trans *tr, SDL_Texture *screen, int active, int effect, int t, int n, int mask_img);
