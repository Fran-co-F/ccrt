#pragma once
// Herramientas de prueba: avance automático (-a), cobertura del guion, registro de elecciones, volcado de
// estado para comparar con el original, capturas y acciones en cuadros fijos. Nada de esto cambia el juego
// si no se pide.
#include <stdint.h>
#include <stdio.h>

#include "app.h"

#define CLOG_MAX 8192

struct Pruebas {
    int autoplay;        // -a: avanzar solo y elegir la primera opción
    int verbose;
    int max_frames;      // -f
    const char *shots;   // -o carpeta n
    int max_shots, nshot;
    int shot_at;         // -S: captura en ese cuadro
    int qsave_at;        // -Q: guardado rápido en ese cuadro
    int qload_start;     // -L: cargar el último guardado rápido al arrancar
    int menu_at;         // -M: clic derecho
    int tconf_at;        // -T: TITLE y Sí 30 cuadros después
    int salto_at, salto_modo, salto_hecho;   // CCRT_SALTO=cuadro:modo: salto del menú de sistema (1 escena, 2 no leído)
    int skip_at;         // -K: SKIP como la tecla Z
    int open_bl_at;      // CCRT_OPEN=backlog con -S: abrir el backlog un cuadro antes de la captura
    int waited;          // cuadros esperando clic o elección

    int nodraw;               // CCRT_NODRAW: no dibujar la escena (solo la lógica)
    const char *cover_path;   // CCRT_COVER: instrucciones ejecutadas, sumadas a las del archivo
    int played;               // la cobertura termina al volver al título o a EXTRA después de jugar
    const char *choice_seed;  // CCRT_CHOICE_SEED: -a elige al azar con esa semilla
    unsigned choice_rng;
    const char *choice_log;   // CCRT_CHOICE_LOG: la opción visible menos elegida en corridas anteriores
    struct { uint32_t at; int opt, n; } clog[CLOG_MAX];
    int nclog;
    FILE *state_dump;         // CCRT_STATE_DUMP: vm_dump_state en cada página esperando clic o elección
    // CCRT_RUTA=prefijo: la partida entera con Ctrl apretado (salto de todo); vm_dump_state en cada
    // elección (prefijo.st) y la opción tomada (prefijo.txt: "pc opciones visibles elegida"). Termina al
    // volver al título o a EXTRA, con un último registro
    FILE *ruta, *ruta_txt;
    int ctrl;                 // Ctrl apretado (CCRT_RUTA)
    // CCRT_AUDIO=prefijo: la mezcla en prefijo.f32 y, en cada registro de CCRT_STATE_DUMP, la posición en
    // cuadros de audio en prefijo.t (comparar_sonido.py; con CCRT_PACE para que corra en tiempo real)
    FILE *audio_t;
    // CCRT_ENTRADAS=archivo: teclado, mouse, dedos y mando simulados, una orden por línea (docs en
    // tools/probar_opciones.py). Ningún dispositivo de verdad: los eventos entran por entrada_evento
    FILE *entradas;
    int espera;               // cuadros hasta la orden siguiente
    int held;                 // botón izquierdo o dedo abajo
    uint32_t mando;           // botones apretados del mando simulado (bits de pad_read_one)
};

void pruebas_init(Pruebas *p, Vm *vm);
void pruebas_audio(Pruebas *p);
// -a: decide el clic y la opción de este cuadro
void pruebas_autoplay(Pruebas *p, App *a, Entrada *in);
// CCRT_ENTRADAS: las órdenes de este cuadro, antes de entrada_leer
void pruebas_entradas(Pruebas *p, App *a);
// captura de una pantalla de sistema en el cuadro -S
void pruebas_captura(Pruebas *p, int frame, const char *prefijo);
// captura del juego: en el cuadro -S, o sin -S cada vez que se espera clic
void pruebas_captura_juego(Pruebas *p, App *a);
// CCRT_RUTA: un registro de estado
void pruebas_ruta_registro(Pruebas *p, Vm *vm);
// escribir el registro de elecciones y la cobertura
void pruebas_fin(Pruebas *p, Vm *vm);
