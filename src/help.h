// Pantalla de ayuda (HELP): FUN_00413af0 (sys.cpk #5).
#pragma once
#include "title.h"
#include "ui.h"

typedef struct {
    Sheet sh;      // sys.cpk #5 (1 imagen)
    int focus;     // DAT_067cf294: 3 = BACK seleccionado, 4 = sin foco
    int hover;     // 1 = mouse sobre BACK (hitbox 0 de 0x4c9bcc)
    int pressed;   // 1 = mouse apretado sobre BACK
    int fade_in;   // cuadros del fundido cruzado de entrada (efecto 3, lo dibuja main.c): sin entrada
} Help;

int help_open(Help *h);
void help_close(Help *h);
// Un cuadro; devuelve 1 cuando hay que cerrar la pantalla.
int help_frame(Help *h, const UiInput *in, int key_h);
void help_draw(const Help *h, Sheet *sys0);
