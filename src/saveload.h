// Pantallas de guardado y carga: SAVE (FUN_004204c0), LOAD (FUN_00421760), QUICK LOAD (FUN_0041fac0),
// dibujo común (FUN_0041bdd0) y cuadro de confirmación (FUN_0041b2b0 / FUN_0041f5b0).
#pragma once
#include <stdint.h>
#include "title.h"
#include "ui.h"
#include "vm.h"

enum { SL_MODE_SAVE = 0, SL_MODE_LOAD = 1, SL_MODE_QLOAD = 2 };
enum { SL_ACT_NONE = 0, SL_ACT_CLOSE, SL_ACT_SAVED, SL_ACT_LOAD };

typedef struct {
    int mode;         // SL_MODE_*
    int kind;         // SAVE_NORMAL o SAVE_QUICK
    int scroll;       // DAT_067cfcc4: primera ranura visible (0..85)
    int row;          // DAT_067cfcc8: fila elegida (0..14)
    int on_back;      // DAT_067cfbd8: foco en el botón BACK
    int disp;         // DAT_067cfbdc: 0 fecha, 1 escena, 2 texto del guion
    int dragging;     // arrastrando la barra de desplazamiento
    int confirm;      // 0 lista, 1 cuadro Sí/No (FUN_0041b2b0)
    int confirm_sel;  // 1 = Sí, 2 = No (DAT_067cfbb8)
    int confirm_msg;  // índice en 0x4cb710 (0x10 sobrescribir, 0x13 cargar)
    int fading;       // 1 = fundiendo a negro tras elegir partida a cargar
    int fade_t;       // DAT_067cfcd0 (0..128, +2 por cuadro)
    int chosen_slot;  // índice 0..99 elegido para cargar o guardar
    int hover;        // hitbox de 0x4c9610 bajo el mouse (-1 ninguno)
    int pressed;      // hitbox apretada con el mouse (-1 ninguna)
    int from_title;   // 1 = abierto desde el título (vuelve al título)
} SaveLoad;

// Callbacks de dibujo que aporta main.c (texto Shift-JIS y miniatura de capas de una ranura)
typedef struct {
    void (*text_line)(const char *sjis, float x, float y, float scale, float adv, const uint8_t rgba[4]);
    void (*text_box)(const char *sjis, float x, float y, float w, float h, float scale, float adv, float lh,
                     const uint8_t rgba[4]);
    void (*thumb)(const uint8_t *slot, int x, int y, int w, int h);
} SlDrawCb;

// Cuadro de confirmación reutilizable (FUN_0041f5b0): tex 83 en (0, 256), 1..3 líneas y Sí/No (sel 1/2, 0 sin botones)
void ui_dialog_draw(Sheet *sys0, const char *l1, const char *l2, const char *l3, int sel,
                    void (*text_line)(const char *sjis, float x, float y, float scale, float adv,
                                      const uint8_t rgba[4]));

void saveload_open(SaveLoad *sl, int mode, int from_title);
// Un cuadro de lógica; devuelve SL_ACT_*. En SL_ACT_SAVED ya escribió la ranura en savedata.bin.
int saveload_frame(SaveLoad *sl, const UiInput *in, const Vm *vm);
void saveload_draw(const SaveLoad *sl, Sheet *sys0, const Vm *vm, const SlDrawCb *cb);
