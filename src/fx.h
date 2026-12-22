// Efectos del op 34: partículas (pool 0x4de608, FUN_0040b490) y efectos de pantalla que el emisor
// FUN_00439db0 manda por cuadro (tipos 2, 3, 10, 11 y 14).
#pragma once
#include <SDL3/SDL.h>
#include "ui.h"
#include "vm.h"

void fx_init(SDL_Renderer *r, Sheet *sys0);
void fx_free(void);
void fx_reset(void);          // vaciar el pool (cargar partida, partida nueva)
void fx_emit(Vm *vm);         // una vez por cuadro, antes de dibujar: FUN_00439db0 + alta de FUN_004276b0

/* Dibujo dentro de la escena, con el destino ya puesto en `screen` (1280x720) borrado a negro.
 * Los grupos (buckets) se recorren de menor a mayor; las capas van en 0x22 - z y lo del op 34 en
 * 0x23 - capa. Dentro de un mismo grupo: partículas, capas, efectos de pantalla (orden LIFO del original). */
void fx_scene_begin(void);
void fx_draw_upto(int bucket);
void fx_scene_end(void);
void fx_step(void);           // avanzar las partículas un cuadro (después de dibujar)
