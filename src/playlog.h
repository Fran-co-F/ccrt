// Pantalla PLAYING LOG (modo 5 de cc.exe, FUN_00407de0 + FUN_00407b10 + FUN_004079c0, sys.cpk #8).
#pragma once
#include "saveload.h"
#include "title.h"
#include "ui.h"
#include "vm.h"

enum { PL_ENDINGS = 10, PL_SCENES = 37, PL_ROWS = 10, PL_MAX_SCROLL = 27 };

typedef struct {
    Sheet sh;          // sys.cpk #8
    int tab;           // DAT_004db5e4: 0 resumen, 1 finales, 2 escenas
    int scroll;        // DAT_004de5e8: desplazamiento en pestaña 2 (0..27)
    int hover_hb;      // hitbox bajo el mouse (0..6), -1 ninguno
    int pressed_hb;    // hitbox apretada, -1 ninguna
    int dragging;      // arrastrando la barra de desplazamiento (hitbox 4)
    int fade_in;       // 16..0 al entrar
    int closing;       // 1 = fundiendo a negro
    int fade_t;        // 0..128 (sube de a 2)
    // Totales calculados al abrir (FUN_00407b10 / FUN_00407de0)
    int got[6], total[6];
} PlayLog;

int playlog_open(PlayLog *pl, const Vm *vm, const uint8_t *sd);
void playlog_close(PlayLog *pl);
// Devuelve 1 cuando terminó de cerrarse y hay que volver al título.
int playlog_frame(PlayLog *pl, const UiInput *in);
void playlog_draw(const PlayLog *pl, Sheet *sys0, const uint8_t *sd, const SlDrawCb *cb);
