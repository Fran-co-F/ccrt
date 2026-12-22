// Menú de sistema (clic derecho en el juego): estado 0x1e de FUN_00430a30.
#pragma once
#include "title.h"
#include "ui.h"

enum {
    SM_NONE = -1,
    SM_AUTO, SM_SKIP, SM_SCENE_JUMP, SM_READ_JUMP, SM_BACKLOG, SM_SAVE, SM_LOAD,
    SM_QUICK_SAVE, SM_QUICK_LOAD, SM_OPTION, SM_HELP, SM_TITLE,
    SM_BACK,
};

typedef struct {
    int sel;     // DAT_06981bf4 (se conserva entre aperturas)
    int hover;   // ítem bajo el mouse, -1 ninguno, 12 = BACK
    int pressed; // apretado con el mouse (dorado)
} SysMenu;

// Un cuadro; devuelve SM_* (SM_NONE = sigue abierto). disabled: máscara de ítems deshabilitados (1 << SM_*)
int sysmenu_frame(SysMenu *m, const UiInput *in, int disabled);
// text(sjis, x, y): dibuja una línea con la fuente del juego (FUN_0040e6f0)
void sysmenu_draw(SysMenu *m, Sheet *sys0, int scene_title, int bgm,
                  void (*text)(const char *sjis, float x, float y));
