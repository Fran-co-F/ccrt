// Pantallas de inicio con los logos de desarrolladores antes del título (modo 0, FUN_00407260).
#pragma once
#include "title.h"
#include "ui.h"

typedef struct {
    Sheet sh;       // sys.cpk #2 (4 imágenes: casos 0x15..0x18 de FUN_00407260)
    int idx;        // logo actual (0..3)
    int phase;      // 0 = aclarar (efecto 3, 16 cuadros), 1 = espera (0xc0), 2 = fundido de salida
    int t;          // contador de fase (DAT_004db5c8 / DAT_004db5c4)
} Splash;

int splash_init(Splash *s);
void splash_free(Splash *s);
// Un cuadro de lógica; devuelve 1 cuando terminaron las 4 pantallas y pasa al título.
int splash_frame(Splash *s, const UiInput *in, int click);
void splash_draw(const Splash *s);
