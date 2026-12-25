// Pantalla de historial de texto (BACKLOG): estado 0x14 de FUN_00430a30, FUN_00422ef0, FUN_00422d60.
#pragma once
#include <stdint.h>
#include "saveload.h"
#include "title.h"
#include "ui.h"
#include "vm.h"

enum { BL_ACT_NONE = 0, BL_ACT_CLOSE, BL_ACT_JUMP };

#define BL_MAX_LINES 4096

typedef struct {
    int entry_idx;       // índice real en vm->log[0..VM_LOG-1]
    int is_first;        // 1 = primera línea visual de la entrada (dibuja ícono de voz)
    char sjis[768];      // línea Shift-JIS ya partida a 60 bytes (FUN_0040df50), o en UTF-8 (cadena.h) al mismo ancho
} BlLine;

typedef struct {
    BlLine *lines;       // líneas en orden de más nueva (0, abajo) a más vieja (nlines-1, arriba)
    int nlines;
    int scroll;          // DAT_0697c88c: primera línea visible desde abajo (0..max_scroll)
    int row;             // DAT_0697c888: fila resaltada (0 = abajo y=635, 9 = arriba y=293)
    int on_back;         // DAT_067d069c == 2: foco en botón BACK
    int dragging;        // arrastrando barra de desplazamiento
    int hover;           // hitbox de 0x4c93c8 bajo el mouse (-1 ninguno)
    int pressed;         // hitbox apretada con el mouse (-1 ninguna)
    int playing_entry;   // DAT_0681a87c: entrada cuya voz se está reproduciendo (-1 ninguna)
    int confirm;         // 1 = cuadro de confirmación Sí/No para saltar (DAT_0681a86c == 1)
    int confirm_sel;     // 1 = Sí, 2 = No
    int fading;          // 1 = fundiendo a negro antes de saltar (DAT_0681a86c == 10)
    int fade_t;          // 0..128 (+8 por cuadro)
    uint8_t jump_slot[VM_SLOT_SIZE];   // ranura destino al saltar
} Backlog;

void backlog_open(Backlog *bl, const Vm *vm);
void backlog_close(Backlog *bl);
// Un cuadro de lógica; devuelve BL_ACT_* (`key_b` = tecla B, `key_v` = tecla V para voz).
int backlog_frame(Backlog *bl, const UiInput *in, const Vm *vm, int key_b, int key_v);
void backlog_draw(const Backlog *bl, Sheet *sys0, const Vm *vm, const SlDrawCb *cb, int anim_clock);
