/* Las páginas que no se dibujan como en el original: las que tienen algún texto en UTF-8 de un mod (cadena.h) y
 * todas las del diálogo con la letra agrandada (letras.h). Se guardan los textos de la página y se vuelve a
 * componer entera cuando llega otro o cambia el tamaño.
 *
 * El tamaño es uno por página: al empezarla se lee el guion por adelantado hasta donde se borra, sin ejecutarlo,
 * y se toma el mayor (hasta el pedido) con el que entra completa en el marco de la ventana y sin tocar el cursor.
 * Un texto en UTF-8 que no entra ni a tamaño normal se achica. No es parte de la partida: al cargar se compone. */
#pragma once
#include "vm.h"

// Un texto (op 45, 47 u 85) o un salto (48, s = "") que se agrega a la ventana wi
void pagina_agregar(Vm *vm, int wi, int op, const char *s, int por_letra);
int pagina_propia(const Vm *vm, int wi);       // 1: la dibuja pagina_componer y no op_text
void pagina_componer(Vm *vm, int wi);
void pagina_vaciar(Vm *vm);                    // op 49
void pagina_revisar(Vm *vm);                   // una vez por cuadro: cambió el tamaño, o se terminó de cargar
