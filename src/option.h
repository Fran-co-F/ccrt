// Pantalla de configuración OPTION (FUN_00412ca0, FUN_00412140, FUN_00412340, FUN_004126b0, FUN_00412c60).
#pragma once
#include <stdint.h>
#include "saveload.h"
#include "title.h"
#include "ui.h"
#include "vm.h"

enum { OPT_ACT_NONE = 0, OPT_ACT_CLOSE, OPT_ACT_CCRT };   // CCRT: el botón de la página de ccrt (propias.c)

typedef struct {
    Sheet sh;         // sys.cpk #4 (hoja de texturas de OPTION)
    int tab;          // DAT_067cf298: pestaña activa (0..2)
    int sel[3];       // DAT_067cf2a0..a8: ítem seleccionado en cada pestaña
    int focus;        // DAT_067cf294: 0 ítems, 1 pestañas, 2 botones de reinicio, 3 BACK
    int tab_sel;      // DAT_067cf290: pestaña enfocada (0..2) cuando focus == 1
    int reset_sel;    // DAT_067cf28c: 0 reiniciar pestaña, 1 reiniciar todo cuando focus == 2 (2: el botón de ccrt)
    int dragging;     // índice de barra deslizable arrastrada (-1 ninguna)
    int hover;        // hitbox de 0x4c97d8 bajo el mouse (-1 ninguna)
    int pressed;      // hitbox apretada (-1 ninguna)
    int confirm;      // 0 lista, 1 reiniciar pestaña (0x14), 2 reiniciar todo (0x15)
    int confirm_sel;  // 1 = Sí, 2 = No (ui_dialog_draw)
    int from_title;   // 1 = abierto desde el título
} Option;

// Aplicar configuración de audio y texto de savedata.bin al motor (FUN_00422db0)
void option_apply(Vm *vm);

// Extra: el botón «ccrt options» a la derecha de los de reiniciar. Sin esto (las pruebas) la pantalla es la del
// original, píxel a píxel.
void option_boton_ccrt(int si);

int option_open(Option *opt, int from_title);
void option_close(Option *opt);
// Un cuadro de lógica; devuelve OPT_ACT_CLOSE al salir (ya guarda savedata.bin)
int option_frame(Option *opt, const UiInput *in, Vm *vm);
void option_draw(Option *opt, Sheet *sys0, const SlDrawCb *cb);
