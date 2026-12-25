// Pantalla de título (modo 1 de cc.exe, FUN_00443ce0).
#pragma once
#include "ui.h"

typedef struct {
    int up, down, left, right;   // teclas direccionales de este cuadro
    int pgup, pgdn, tab;         // avanzar/retroceder página, cambiar vista
    int ok, cancel;              // confirmar / cancelar de este cuadro
    int click, rclick;           // botón izquierdo soltado / derecho apretado en este cuadro
    int held;                    // botón izquierdo apretado ahora
    int wheel;                   // rueda del mouse (>0 arriba, <0 abajo)
    float mx, my;                // posición del mouse (coordenadas de 1280x720), < 0 fuera
} UiInput;

enum {
    TITLE_NONE,
    TITLE_NEW_GAME,
    TITLE_LOAD,
    TITLE_QUICK_LOAD,
    TITLE_OPTION,
    TITLE_EXTRA_STORY,
    TITLE_DIARY,
    TITLE_ALBUM,
    TITLE_MUSIC,
    TITLE_PLAYLOG,
    TITLE_EXIT
};

typedef struct {
    Sheet sh;           // sys.cpk #3
    int state;          // DAT_06982bc0
    int t;              // DAT_06982ba8: alfa de los ítems / fundido (0..128)
    int next;           // DAT_06982ba4
    int sel[3];         // DAT_06982bac (principal), bb0 (CONTINUE), bb8 (EXTRA)
    int cleared;        // DAT_06982ba0: partida terminada (desbloquea EXTRA STORY / DIARY)
    int hover;          // ítem bajo el mouse (DAT_067ceee4 = 4), -1 ninguno
    int pressed;        // ítem apretado con el mouse (DAT_067ceee4 = 2/3): se dibuja dorado
    int fade_in;        // aclarar desde negro al entrar (FUN_00443ce0: efecto 3, 16 cuadros)
} Title;

int title_init(Title *t, int have_saves, int have_quick);
// Un cuadro de lógica; devuelve una acción TITLE_*.
int title_frame(Title *t, const UiInput *in);
void title_draw(Title *t);
// Esperando que se elija algo, sin fundidos (se puede abrir otra pantalla encima)
int title_quieto(const Title *t);
// Volver a la pantalla después de una pantalla secundaria (carga/opción) que no cargó nada
void title_back(Title *t);
// Volver al submenú EXTRA desde una pantalla extra (0 EXTRA STORY, 1 DIARY, 2 ALBUM, 3 MUSIC, 4 PLAYING LOG)
void title_back_extra(Title *t, int extra_sel);
