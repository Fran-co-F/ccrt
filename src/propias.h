// Página de opciones de ccrt (no existe en el original): lo que se guarda en ccrt.ini, sin editarlo a mano. Se
// abre con F8 o con el botón «ccrt options» de OPTION (option.c). Aceptar guarda; cancelar deja todo como estaba.
#pragma once
#include <stdint.h>
#include <stdio.h>

#include "ui.h"
#include "title.h"

enum { PR_FILTRO, PR_NITIDO, PR_TAM, PR_TX, PR_CAPT, PR_PORTA, PR_MODS, PR_N };
enum { PRV_PAGINA, PRV_FILTROS, PRV_MODS };   // vistas: la página, la lista de filtros, la de mods
enum { PRZ_NADA, PRZ_FILA, PRZ_SEG, PRZ_BOTON, PRZ_BARRA };

typedef struct { int tipo, fila, seg; } PrZona;   // lo que hay bajo el puntero; en PRZ_BOTON, fila = cuál

typedef struct {
    Sheet sh;                   // sys.cpk #4: el fondo y los botones de OPTION
    int vista;
    int filas[PR_N], n_filas;   // qué PR_* es cada renglón de la página
    int val[PR_N], antes[PR_N]; // valores elegidos y los de cuando se abrió
    uint8_t *mod, *mod_antes;   // prendido o no, por mod
    int filtro_malo;            // 1 + filtro que no se pudo usar
    int sel, sel_pagina;        // renglón elegido; n = los botones de abajo
    int boton;                  // cuál de los botones de abajo
    float des, des_ini;         // desplazamiento de la lista, en píxeles; el de cuando se apretó
    PrZona hover, apretada;
    int apretado, arrastra;     // botón o dedo abajo; 1 arrastra la lista, 2 la barra
    float px, py, mx, my;       // dónde se apretó; el puntero en el cuadro anterior
    char aviso[3][80];          // cuadro al aceptar; se cierra con cualquier tecla
} Propias;

int propias_open(Propias *p);
void propias_close(Propias *p);
// Un cuadro: 1 = se cierra. filtro: F9 (1) o Mayús+F9 (-1); f8: cerrar sin guardar
int propias_frame(Propias *p, const UiInput *in, int filtro, int f8);
void propias_draw(Propias *p, Sheet *sys0);
// El botón de ccrt, con el aspecto de los de abajo de OPTION: 272x40
void propias_boton(Sheet *hoja4, const char *texto, float x, float y, int encima, int apretado);
// Pruebas: los renglones, sus controles, los valores y cada texto con su recuadro, como quedarían dibujados
void propias_volcar(Propias *p, Sheet *sys0, FILE *f);
