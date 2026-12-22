// Reproductor de música (modo 8 de cc.exe, FUN_00411390 + FUN_00411320, sys.cpk #7).
#pragma once
#include "saveload.h"
#include "title.h"
#include "ui.h"

enum { MUSIC_TRACKS = 27, MUSIC_ROWS = 10, MUSIC_MAX_SCROLL = 17 };

typedef struct {
    Sheet sh;          // sys.cpk #7
    int scroll;        // DAT_067cf1e0: 0..17
    int sel;           // DAT_067cf1dc: fila seleccionada 0..9
    int playing;       // DAT_067cf1d4: 0 detenido, 1..27 pista en reproducción
    int play_mode;     // DAT_067cefcc: 0 todas, 1 repetir una, 2 aleatorio
    int hover_hb;      // hitbox bajo el mouse (0..14), -1 ninguno
    int pressed_hb;    // hitbox apretada con el mouse, -1 ninguna
    int dragging;      // arrastrando la barra de desplazamiento (hitbox 12)
    int fade_in;       // 16..0 al entrar
    int closing;       // 1 = fundiendo a negro para volver al título
    int fade_t;        // 0..128 (sube de a 2)
} Music;

int music_open(Music *m);
void music_close(Music *m);
// Devuelve 1 cuando terminó de cerrarse y hay que volver al título.
int music_frame(Music *m, const UiInput *in, const uint8_t *sd);
void music_draw(const Music *m, Sheet *sys0, const uint8_t *sd, const SlDrawCb *cb);
