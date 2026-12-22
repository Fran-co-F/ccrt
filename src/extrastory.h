// Pantallas EXTRA STORY (modo 10, FUN_0040eeb0 / FUN_0040f380, sys.cpk #9)
// y DIARY (modo 11, FUN_0040f540 / FUN_0040fa20, sys.cpk #10).
#pragma once
#include "title.h"
#include "ui.h"

enum { ES_EXTRA_STORY = 0, ES_DIARY = 1 };
enum { ES_ACT_NONE = 0, ES_ACT_BACK, ES_ACT_PLAY };

typedef struct {
    Sheet sh;           // sys.cpk #9 (EXTRA STORY) o #10 (DIARY)
    int kind;           // ES_EXTRA_STORY o ES_DIARY
    int count;          // 9 capítulos (EXTRA STORY) o 14 (DIARY)
    int sel;            // DAT_00514a8c: capítulo seleccionado (0..count-1)
    int focus_back;     // DAT_00514a88: 1 si el foco está en el botón BACK
    int back_pressed;   // mouse apretado sobre BACK
    int state;          // DAT_00514a5c: 0 activo, 10 saliendo al título, 12 iniciando capítulo
    int fade_t;         // DAT_00514a58: 0..128 (sube de a 2)
    int fade_in;        // 16..0 al entrar (FUN_0040ba70 + efecto 8)
    int start_mode;     // DAT_00514a90 a pasar a la VM (1..9 o 10..23)
} ExtraStory;

int extrastory_open(ExtraStory *es, int kind, int initial_sel);
void extrastory_close(ExtraStory *es);
int extrastory_frame(ExtraStory *es, const UiInput *in);
void extrastory_draw(const ExtraStory *es, Sheet *sys0);
