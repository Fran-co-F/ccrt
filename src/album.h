// Galería de imágenes ALBUM (modo 7 de cc.exe, FUN_00404df0 + FUN_004048a0 + FUN_004049f0, sys.cpk #6).
#pragma once
#include "arc.h"
#include "saveload.h"
#include "title.h"
#include "ui.h"
#include <SDL3/SDL.h>

enum { ALB_PAGES = 16, ALB_MAX_SLOTS = 12, ALB_MAX_SUB = 8 };

typedef struct {
    int n;
    SDL_Texture *tex[ALB_MAX_SUB];
    int w[ALB_MAX_SUB], h[ALB_MAX_SUB], ox[ALB_MAX_SUB], oy[ALB_MAX_SUB];
} AlbCg;

typedef struct {
    SDL_Renderer *ren;
    Cpk *bg_cpk;
    Sheet sh;           // sys.cpk #6 (texturas 1..24)
    Sheet thumbs;       // sys.cpk #6[0] (171 miniaturas)
    int page;           // DAT_004db54c: página actual 0..15
    int page_focus;     // DAT_004db510: pestaña de página enfocada con teclado
    int col, row;       // DAT_004db5b4 (0..3), DAT_004db5b0 (0..2)
    int focus;          // DAT_004db514: 0 barra BGM, 1 grilla CG, 3 pestañas, 4 BACK
    int hover_hb;       // hitbox bajo el mouse (0..29), -1 ninguno
    int pressed_hb;     // hitbox apretada, -1 ninguna
    int bgm_idx;        // DAT_004db524: índice en tabla de música 0..26
    int state;          // DAT_004db5b8: 0 grilla, 5 saliendo, 200 zoom/crossfade in, 201 crossfade out, 210..213 visor, 220 cierre CG
    int t;              // DAT_004db5bc: contador de animación del estado actual
    int fade_in;        // 16..0 al entrar
    // Estado del visor de CG (FUN_00404df0 casos 100..220)
    int view_var;       // DAT_004db558: variación actual (0..7)
    int fit_mode;       // DAT_004db504: 0 escala 1:1 con paneo, 1 ajustar a 1280x720
    int scroll_type;    // DAT_004db540: 0 normal, 1 alto, 2 ancho, 3 ambos
    int cg_w, cg_h;     // DAT_004db548, DAT_004db544
    int pan_x, pan_y;   // DAT_004db554, DAT_004db550
    AlbCg cg[2];        // par de buffers para fundido cruzado entre variaciones (DAT_067cd668)
    int movie;          // estado 0x32: 1 + video pedido (entrada +6), lo reproduce main
    int movie_back;     // main lo pone en 1 al terminar el video: volver a la pista del álbum
} Album;

int album_open(Album *a, SDL_Renderer *ren, Cpk *bg_cpk, const uint8_t *sd);
void album_close(Album *a);
// Devuelve 1 cuando terminó de cerrarse y hay que volver al título.
int album_frame(Album *a, const UiInput *in, const uint8_t *sd, int key_space,
                int hold_up, int hold_down, int hold_left, int hold_right);
void album_draw(const Album *a, Sheet *sys0, const uint8_t *sd, const SlDrawCb *cb);
