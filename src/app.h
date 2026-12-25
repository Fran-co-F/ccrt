#pragma once
// Estado de la aplicación: el guion, las pantallas de sistema y los modos de juego. Un cuadro de main()
// lee la entrada (entrada.c), atiende la pantalla de sistema abierta (pantallas.c) o, si no hay ninguna,
// el juego (juego.c).
#include <SDL3/SDL.h>

#include "album.h"
#include "backlog.h"
#include "extrastory.h"
#include "help.h"
#include "movie.h"
#include "music.h"
#include "option.h"
#include "playlog.h"
#include "propias.h"
#include "saveload.h"
#include "splash.h"
#include "sysmenu.h"
#include "title.h"
#include "trans.h"
#include "ui.h"
#include "vm.h"

typedef struct Pruebas Pruebas;

// Entrada de un cuadro
typedef struct {
    UiInput ui;
    int in_game;                                        // sin pantalla de sistema al empezar el cuadro
    int click, key_h, key_b, key_v, key_a, key_z, key_space;
    int qsave, qload;                                   // guardado rápido / cargar el último guardado rápido
    int open_sl_mode, open_opt, open_help, open_bl;     // pantallas pedidas desde el juego
    int open_prop, filtro_dir;                          // extras: F8 (página de ccrt) y, con ella abierta, F9
    int jump_req;                                       // 1 escena siguiente (J / ítem 2), 2 no leído (R / ítem 3)
    int ctrl_held, ctrl_edge;                           // bit 0x200 en 0x67cf5e0 / 0x67cf5e4 (Ctrl o RB del mando)
    int hold_up, hold_down, hold_left, hold_right;      // direcciones mantenidas del mando (desplazar CG en ALBUM)
} Entrada;

typedef struct {
    SDL_Window *win;
    const char *data;    // carpeta data del juego
    int pace;            // 60 cuadros por segundo (no con el video offscreen de las pruebas)
    int scene, entry;    // dónde arranca el guion si no hay título
    uint8_t *sd;         // savedata.bin
    Pruebas *pr;

    Vm vm;
    Trans trans;
    SDL_Texture *screen; // la escena (capas <= 0x2c) antes de la transición
    float mx, my;        // mouse, -1 fuera de la ventana
    int hover;           // opción de la elección bajo el mouse o elegida con el teclado
    int running;
    int frame;           // cuadros contados (solo con -f; las pruebas lo usan)
    // Video en curso (FUN_00403880 bloquea; acá avanza un cuadro por vuelta, main.c): de dónde salió
    // (0 guion, 1 ALBUM) y, del guion, la entrada del cuadro que lo empezó para terminarlo después
    Movie *video;
    int video_origen;
    Entrada video_in;

    // Pantallas de sistema. El título queda abierto debajo de guardar / cargar / OPTION abiertos desde él.
    Splash splash;
    Title title;
    SysMenu sysmenu;
    SaveLoad sl;
    Option opt;
    Help help;
    Backlog bl;
    ExtraStory es;
    Album alb;
    Music mus;
    PlayLog pl;
    Propias prop;        // opciones de ccrt: queda abierta encima del título, de OPTION o del juego
    int soltar;          // al cerrarla con el botón o el dedo abajo: no lo ve la pantalla de atrás
    SlDrawCb sl_cb;
    int in_splash, in_title, in_menu, in_sl, in_opt, in_help, in_bl, in_es, in_alb, in_mus, in_pl, in_prop;

    // Estado del juego (FUN_00430a30)
    int chend_fade;      // op 39 subcomando 26: DAT_06981ae0 del estado 0x39 (-1 = nada)
    int tconf;           // ítem TITLE del menú de sistema: 1 = cuadro Sí/No (0x96), 2 = fundido a negro (0x38)
    int tconf_sel;       // DAT_06981ae4 (0 Sí, 1 No)
    int tconf_fade;
    int ctrl_latch;      // DAT_0681a860: flanco de Ctrl/RB en estado 0x1f6 (W_TEXT) para arrancar en W_CLICK
    int qnote;           // DAT_06981ae8: aviso Q-SAVE
    int skip_mode;       // DAT_06981b24: 0 apagado, 1 SKIP (Z/menú), 10 salto con Ctrl/RB
    int auto_mode, banner_t, auto_wait_t;
    int jump_mode;       // _DAT_067d05e4: 1 escena siguiente, 2 siguiente no leído (estado 0x46)
    int jump_fade;       // DAT_06981ae0 en estado 0x46 (+8 por cuadro hasta > 0x87)
} App;


// Ninguna pantalla de sistema abierta
static inline int app_in_game(const App *a)
{
    return !a->in_splash && !a->in_title && !a->in_menu && !a->in_sl && !a->in_opt && !a->in_help && !a->in_bl &&
           !a->in_es && !a->in_alb && !a->in_mus && !a->in_pl && !a->in_prop && !a->tconf && !a->jump_mode;
}

// main.c
int open_title(Title *t);
int load_slot(Vm *vm, int kind, int i);
int load_raw_slot(Vm *vm, const uint8_t *raw, int idx_label);
extern int load_fade;   // estado 0x3c: aclarar desde negro después de cargar
void app_new_game(App *a, int start_mode);
void app_request_exit(App *a, int from_esc);   // FUN_00415780 + modo 0x10 (0x414a48)

// entrada.c
void entrada_init(void);
void entrada_evento(const SDL_Event *e);
int entrada_contados(void);   // eventos desde la última llamada
int entrada_sacar(SDL_Event *e);
void entrada_descartar(Uint32 tipo);
void entrada_quit(void);
void entrada_leer(App *a, Entrada *in, int in_game);
void entrada_rumble(uint8_t lo, uint8_t hi);

// pantallas.c: 1 si una pantalla de sistema usó el cuadro
int pantallas_cuadro(App *a, Entrada *in);
// dibujo común de las pantallas de sistema: limpiar, dibujar, captura de prueba y presentar
void pantalla_mostrar(App *a, void (*dibujar)(App *a), const char *prefijo);
// abrir la página de opciones de ccrt encima de lo que haya; 0 si no se pudo
int pantalla_propias(App *a);

// juego.c
void juego_cuadro(App *a, Entrada *in);
void juego_cuadro_resto(App *a, Entrada *in);   // lo que sigue al video del guion (op 39 sub 2)
void juego_texthooker(App *a);   // extra: la página y el historial para el texthooker («buscar»)
