// Lectura de eventos de un cuadro: teclado, mouse, ventana y mando (SDL3 gamepad).
// La lectura del mando replica los bits activo-bajo de FUN_004140f0 / FUN_00414440 (0x67cf5e0..5ec)
// y la vibración de FUN_00413ed0 / 0x4144e3 (motores 0x67cf900 / 0x67cf901).
#include "app.h"
#include "escala.h"
#include "pruebas.h"
#include "render.h"
#include "save.h"
#include "snd.h"

#define MAX_PADS 4

static SDL_Gamepad *pads[MAX_PADS];
static int pad_active = -1;            // DAT_067cf3e8: último mando usado (-1 = todos)
static uint32_t pad_prev = 0xffffffffu;
static uint32_t pad_rep_cnt[32];       // contadores de repetición por bit (FUN_004140f0:107-118)
static int kbd_ctrl_prev;              // bit 0x200 de DAT_067cf53c (FUN_00414300:55-63)
static uint8_t rumble_last_lo, rumble_last_hi;

static void pad_open(SDL_JoystickID id)
{
    for (int i = 0; i < MAX_PADS; i++)
        if (pads[i] && SDL_GetGamepadID(pads[i]) == id) return;
    for (int i = 0; i < MAX_PADS; i++) {
        if (!pads[i]) {
            pads[i] = SDL_OpenGamepad(id);
            return;
        }
    }
}

static void pad_close_id(SDL_JoystickID id)
{
    for (int i = 0; i < MAX_PADS; i++) {
        if (pads[i] && SDL_GetGamepadID(pads[i]) == id) {
            SDL_CloseGamepad(pads[i]);
            pads[i] = NULL;
            if (pad_active == i) pad_active = -1;
            return;
        }
    }
}

// Eventos que SDL entrega a SDL_AppEvent (main.c): se guardan acá y los lee el cuadro (entrada_leer, el
// video), en el mismo orden en que los daba SDL_PollEvent.
#define COLA 256
static SDL_Event cola[COLA];
static int cola_ini, cola_n;

static int contados;   // para CCRT_FPS (main.c)
int entrada_contados(void) { int n = contados; contados = 0; return n; }

void entrada_evento(const SDL_Event *e)
{
    contados++;
    if (cola_n == COLA) { cola_ini = (cola_ini + 1) % COLA; cola_n--; }   // llena: se pierde el más viejo
    cola[(cola_ini + cola_n++) % COLA] = *e;
}

int entrada_sacar(SDL_Event *e)
{
    if (!cola_n) return 0;
    *e = cola[cola_ini];
    cola_ini = (cola_ini + 1) % COLA;
    cola_n--;
    return 1;
}

void entrada_descartar(Uint32 tipo)
{
    int n = cola_n, j = 0;
    for (int i = 0; i < n; i++) {
        SDL_Event e = cola[(cola_ini + i) % COLA];
        if (e.type != tipo) cola[(cola_ini + j++) % COLA] = e;
    }
    cola_n = j;
}

void entrada_init(void)
{
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    if (ids) {
        for (int i = 0; i < n && i < MAX_PADS; i++) pad_open(ids[i]);
        SDL_free(ids);
    }
    pad_prev = 0xffffffffu;
    for (int i = 0; i < 32; i++) pad_rep_cnt[i] = 0;
    kbd_ctrl_prev = 0;
    rumble_last_lo = rumble_last_hi = 0;
}

void entrada_quit(void)
{
    for (int i = 0; i < MAX_PADS; i++) {
        if (pads[i]) {
            SDL_RumbleGamepad(pads[i], 0, 0, 0);
            SDL_CloseGamepad(pads[i]);
            pads[i] = NULL;
        }
    }
    pad_active = -1;
}

// 0x414440.c:44 (0x4144e3): XInputSetState -> motor izquierdo (baja frec) = (DAT_067cf901 * 0xffff) / 0xff,
// motor derecho (alta frec) = DAT_067cf900 * 0xff.
void entrada_rumble(uint8_t lo, uint8_t hi)
{
    if (!lo && !hi && !rumble_last_lo && !rumble_last_hi) return;
    Uint16 low = (Uint16)(((uint32_t)lo * 0xffffu) / 0xffu);
    Uint16 high = (Uint16)((uint32_t)hi * 0xffu);
    Uint32 dur = (low || high) ? 50u : 0u;
    if (pad_active >= 0 && pad_active < MAX_PADS && pads[pad_active]) {
        SDL_RumbleGamepad(pads[pad_active], low, high, dur);
    } else {
        for (int i = 0; i < MAX_PADS; i++)
            if (pads[i]) SDL_RumbleGamepad(pads[i], low, high, dur);
    }
    rumble_last_lo = lo;
    rumble_last_hi = hi;
}

// FUN_004140f0 (0x4140f0.c): lee un mando y devuelve su máscara de 32 bits activo-bajo (0 = apretado)
static uint32_t pad_read_one(SDL_Gamepad *gp)
{
    uint32_t m = 0xffffffffu;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_UP)) m &= ~0x0001u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) m &= ~0x0002u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) m &= ~0x0004u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) m &= ~0x0008u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_START)) m &= ~0x0010u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_BACK)) m &= ~0x0020u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_LEFT_STICK)) m &= ~0x0040u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_RIGHT_STICK)) m &= ~0x0080u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) m &= ~0x0100u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) m &= ~0x0200u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_SOUTH)) m &= ~0x1000u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_EAST)) m &= ~0x2000u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_WEST)) m &= ~0x4000u;
    if (SDL_GetGamepadButton(gp, SDL_GAMEPAD_BUTTON_NORTH)) m &= ~0x8000u;

    // Gatillos (0x4140f0.c:64-69): umbral 0x1e/0xff (~3855 en rango 0..32767 de SDL3)
    if (SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 3855) m &= ~0x01000000u;
    if (SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 3855) m &= ~0x02000000u;

    // Sticks (0x4140f0.c:50-95): zona muerta 7848 / 8688, umbral digital +-20000.
    // En XInput Y+ es arriba; en SDL3 Y+ es abajo (por eso se invierte el signo de Y).
    int lx = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTX);
    int ly = -SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTY);
    if (lx > -7848 && lx < 7848 && ly > -7848 && ly < 7848) lx = ly = 0;
    if (lx < -20000) m &= ~0x00800000u;
    if (lx > 20000) m &= ~0x00200000u;
    if (ly < -20000) m &= ~0x00400000u;
    if (ly > 20000) m &= ~0x00100000u;

    int rx = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHTX);
    int ry = -SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHTY);
    if (rx > -8688 && rx < 8688 && ry > -8688 && ry < 8688) rx = ry = 0;
    if (rx < -20000) m &= ~0x80000000u;
    if (rx > 20000) m &= ~0x20000000u;
    if (ry < -20000) m &= ~0x40000000u;
    if (ry > 20000) m &= ~0x10000000u;
    return m;
}

static void pad_leer(App *a, Entrada *in, int in_game)
{
    uint32_t held = 0xffffffffu;
    int any_pad = 0;
    for (int i = 0; i < MAX_PADS; i++) {
        if (!pads[i]) continue;
        any_pad = 1;
        uint32_t m = pad_read_one(pads[i]);
        // FUN_00414590: recordar el último mando con botón apretado para dirigir la vibración
        if ((m & 0xf010u) != 0xf010u) pad_active = i;
        held &= m;
    }
    if (a->pr->entradas) { any_pad = 1; held &= ~a->pr->mando; }   // CCRT_ENTRADAS: mando simulado
    if (!any_pad) {
        pad_prev = 0xffffffffu;
        return;
    }
    // FUN_004140f0 (0x4140f0.c:99-118): flanco (0x67cf5e4) y repetición (0x67cf5ec) activo-bajo
    uint32_t edge = ~pad_prev | held;
    uint32_t rep = edge;
    for (int b = 0; b < 32; b++) {
        if (((held >> b) & 1u) == 0) {
            uint32_t c = ++pad_rep_cnt[b];
            if ((c > 0x3bu && (c & 1u) == 0) || (c > 0x13u && (c & 3u) == 0)) rep &= ~(1u << b);
        } else {
            pad_rep_cnt[b] = 0;
        }
    }
    pad_prev = held;

    UiInput *ui = &in->ui;
    Vm *vm = &a->vm;
    int up = !(rep & 0x0001u) || !(rep & 0x00100000u);
    int down = !(rep & 0x0002u) || !(rep & 0x00400000u);
    int left = !(rep & 0x0004u) || !(rep & 0x00800000u);
    int right = !(rep & 0x0008u) || !(rep & 0x00200000u);

    in->hold_up = !(held & 0x0001u) || !(held & 0x00100000u);
    in->hold_down = !(held & 0x0002u) || !(held & 0x00400000u);
    in->hold_left = !(held & 0x0004u) || !(held & 0x00800000u);
    in->hold_right = !(held & 0x0008u) || !(held & 0x00200000u);

    if (!in_game) {
        // Menús y pantallas de sistema (0x401000, 0x404df0, 0x407de0, 0x412ca0, 0x41fac0, 0x4204c0, 0x430a30)
        if (up) ui->up = 1;
        if (down) ui->down = 1;
        if (left) ui->left = 1;
        if (right) ui->right = 1;
        if (!(edge & 0x1000u)) { ui->ok = 1; in->click = 1; }   // A: confirmar
        if (!(edge & 0x2000u)) ui->cancel = 1;                  // B: cancelar / volver
        if (!(edge & 0x0100u)) ui->pgup = 1;                    // LB: página / pestaña anterior
        if (!(edge & 0x0200u)) ui->pgdn = 1;                    // RB: página / pestaña siguiente
        if (a->in_splash && !(edge & 0x0010u)) in->click = 1;   // START en logos (0x407260.c:235)
        if (a->in_menu && !(edge & 0x4000u)) ui->cancel = 1;    // X cierra menú de sistema (0x430a30.c:2283)
        if (a->in_sl && !(edge & 0x4000u)) ui->tab = 1;         // X cambia vista en Save/Load (0x41fac0.c:227)
        if (a->in_bl) {
            if (!(edge & 0x8000u)) in->key_v = 1;               // Y repite voz en backlog (0x430a30.c:3550)
            if (!(edge & 0x4000u)) ui->ok = 1;                  // X salta en backlog (0x430a30.c:3579)
        }
        if (a->in_alb) {
            if (!(edge & 0x01000000u)) ui->pgup = 1;            // LT (0x404df0.c:240,482)
            if (!(edge & 0x02000000u)) ui->pgdn = 1;            // RT (0x404df0.c:245,490)
            if (a->alb.state == 0xd2 && !(edge & 0x8000u)) in->key_space = 1;   // Y zoom CG (0x404df0.c:900)
        }
        return;
    }

    // Juego (FUN_00430a30: 0x430a30.c:735-1005 y 1275-1580)
    // 0x430a30.c:302: RB mantenido (bit 0x200 de DAT_067cf5e0) mantiene DAT_06981b24 == 10
    if (!(held & 0x0200u)) in->ctrl_held = 1;

    // Con LB (0x0100) mantenido y (DAT_0681a6d0 & 4) == 0: atajos rápidos
    if (!(held & 0x0100u) && (vm->sysflags & 4) == 0) {
        if (vm->wait == W_CLICK || vm->wait == W_CHOICE) {
            if (!(edge & 0x8000u)) in->qsave = 1;                          // LB+Y: Q-SAVE (0x430a30.c:830)
            else if (!(edge & 0x4000u)) in->open_sl_mode = SL_MODE_QLOAD;  // LB+X: Q-LOAD (0x430a30.c:740)
            else if (!(edge & 0x2000u)) in->open_sl_mode = SL_MODE_LOAD;   // LB+B: LOAD (0x430a30.c:755)
            else if (!(edge & 0x1000u)) in->open_sl_mode = SL_MODE_SAVE;   // LB+A: SAVE (0x430a30.c:770)
            else if (vm->wait == W_CLICK) {
                if (!(edge & 0x0002u)) in->jump_req = 1;                   // LB+Abajo: escena siguiente (0x430a30.c:786)
                else if (!(edge & 0x0008u)) in->jump_req = 2;              // LB+Derecha: siguiente no leído (0x430a30.c:816)
                else if (!(edge & 0x0001u)) in->key_z = 1;                 // LB+Arriba: SKIP (0x430a30.c:795)
                else if (!(edge & 0x0004u)) in->key_a = 1;                 // LB+Izquierda: AUTO (0x430a30.c:805)
            }
        }
        return;
    }

    if (!(edge & 0x0200u)) in->ctrl_edge = 1;       // RB flanco: salto con Ctrl (0x430a30.c:869, bit 0x200 en 0x67cf5e4)
    if (!(edge & 0x0010u)) in->key_z = 1;           // START: SKIP (0x430a30.c:878)
    if (!(edge & 0x0020u)) in->key_a = 1;           // BACK: AUTO (0x430a30.c:892)
    if (!(edge & 0x1000u)) in->click = ui->ok = 1;  // A: avanzar / elegir (0x430a30.c:901,1395)
    if (!(edge & 0x2000u)) ui->cancel = 1;          // B: cancelar AUTO/SKIP (0x430a30.c:345,983)
    if (vm->wait == W_CLICK || vm->wait == W_CHOICE) {
        if (!(edge & 0x4000u)) ui->rclick = 1;      // X: menú de sistema (0x430a30.c:907,1478)
        if (!(edge & 0x8000u)) in->open_bl = 1;     // Y: backlog (0x430a30.c:955,1524)
    }
    if (vm->wait == W_CHOICE && vm->choice.nopt > 0) {
        if (up) {
            a->hover = a->hover <= 0 ? vm->choice.nopt - 1 : a->hover - 1;
            snd_sys_play(4);
        } else if (down) {
            a->hover = (a->hover + 1) % vm->choice.nopt;
            snd_sys_play(4);
        }
    }
}

// Mouse: posición, opción bajo el puntero y clics (el original: WM_MOUSEMOVE / WM_LBUTTONDOWN)
static void raton(App *a, Entrada *in, UiInput *ui, SDL_Event *e, int in_game)
{
    Vm *vm = &a->vm;
    SDL_ConvertEventToRenderCoordinates(ren, e);
    a->mx = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.x : e->button.x;
    a->my = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.y : e->button.y;
    if (in_game && vm->wait == W_CHOICE) {
        int nh = choice_hit(vm->choice.nopt, a->mx, a->my);
        if (nh >= 0 && nh != a->hover) snd_sys_play(4);
        a->hover = nh;
    }
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT) in->click = 1;
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_RIGHT) ui->rclick = 1;
}

// Pantalla táctil (extra, el original no la tiene). SDL convierte el primer dedo en mouse
// (SDL_TOUCH_MOUSEID), pero el juego avanza al apretar: un gesto ya habría pasado una línea. Así que el
// apretar de un toque espera a saber qué es:
//   - se suelta enseguida y sin moverse: el clic, al soltar;
//   - un segundo dedo: el menú de sistema (como el clic derecho; Atrás también lo abre);
//   - se desliza hacia arriba: el historial (como la rueda);
//   - se arrastra o se mantiene más de 250 ms: el apretar se entrega ya (deslizadores de OPTION).
static struct {
    int pendiente, anulado, dedos;   // anulado: el toque fue un gesto; se ignora hasta levantar los dedos
    SDL_Event apretar;
    Uint64 t0;
    float x0, y0;                    // en píxeles de la ventana
} toque;

static void toque_entregar(App *a, Entrada *in, UiInput *ui, int in_game)
{
    if (!toque.pendiente) return;
    toque.pendiente = 0;
    raton(a, in, ui, &toque.apretar, in_game);
}

// Devuelve 1 si el evento era de un toque y ya se atendió
static int toque_evento(App *a, Entrada *in, UiInput *ui, SDL_Event *e, int in_game)
{
    switch (e->type) {
    case SDL_EVENT_FINGER_DOWN:
        if (++toque.dedos == 2 && !toque.anulado) {
            toque.pendiente = 0;
            toque.anulado = 1;
            ui->rclick = 1;   // como Atrás (SDLK_AC_BACK)
        }
        return 1;
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        if (toque.dedos > 0 && --toque.dedos == 0) toque.anulado = 0;
        return 1;
    case SDL_EVENT_FINGER_MOTION:
        return 1;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e->button.which != SDL_TOUCH_MOUSEID || e->button.button != SDL_BUTTON_LEFT) return 0;
        if (a->in_prop && !toque.anulado) return 0;   // ahí todo cuenta al soltar: arrastrar mueve la lista enseguida
        if (!toque.anulado) {
            toque.pendiente = 1;
            toque.apretar = *e;
            toque.t0 = SDL_GetTicks();
            toque.x0 = e->button.x;
            toque.y0 = e->button.y;
        }
        return 1;
    case SDL_EVENT_MOUSE_MOTION: {
        if (e->motion.which != SDL_TOUCH_MOUSEID) return 0;
        if (toque.anulado) return 1;
        if (!toque.pendiente) return 0;   // arrastre ya entregado: sigue como mouse
        int h = 0;
        SDL_GetWindowSize(a->win, NULL, &h);
        float dx = e->motion.x - toque.x0, dy = e->motion.y - toque.y0;
        if (dy < -0.12f * (float)h && SDL_fabsf(dx) < -dy) {   // hacia arriba, más vertical que horizontal
            toque.pendiente = 0;
            toque.anulado = 1;
            ui->wheel += 1;
            return 1;
        }
        // arrastre: lejos y no hacia arriba (eso puede ser todavía el deslizamiento)
        int arriba = dy < 0 && SDL_fabsf(dx) < -dy;
        if (!arriba && dx * dx + dy * dy > 0.04f * 0.04f * (float)h * (float)h) toque_entregar(a, in, ui, in_game);
        return 0;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e->button.which != SDL_TOUCH_MOUSEID) return 0;
        if (toque.anulado) return 1;
        toque_entregar(a, in, ui, in_game);
        return 0;
    }
    return 0;
}

// Modo de pantalla de OPTION (DAT_06984ca0). El original lo compara en cada cuadro con el estado real
// (0x414710.c:270) y si no coincide cambia la ventana (FUN_00415610, que también lo actualiza cuando se
// alterna de otra forma). Acá: si la opción cambió (menú, o la partida al arrancar), se pide el cambio a
// SDL; si la ventana cambió por otro lado (F, el compositor), la opción la sigue. En Android la ventana
// siempre es completa y en el navegador la pantalla completa necesita un gesto: ahí no se toca.
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
static int pantalla_pedida = -1;

static void pantalla_sync(App *a)
{
    if (!a->sd || !a->win) return;
    int quiere = sd_rd32(a->sd + SD_SCREEN) == 1;
    if (quiere != pantalla_pedida) {
        pantalla_pedida = quiere;
        if (quiere != ((SDL_GetWindowFlags(a->win) & SDL_WINDOW_FULLSCREEN) != 0))
            SDL_SetWindowFullscreen(a->win, quiere);
    }
}

static void pantalla_cambio(App *a, int completa)
{
    pantalla_pedida = completa;
    if (a->sd && (int)sd_rd32(a->sd + SD_SCREEN) != completa) {
        sd_wr32(a->sd + SD_SCREEN, (uint32_t)completa);
        a->vm.sd_dirty = 1;
    }
}
#endif

void entrada_leer(App *a, Entrada *in, int in_game)
{
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    pantalla_sync(a);
#endif
    pruebas_entradas(a->pr, a);
    Vm *vm = &a->vm;
    UiInput *ui = &in->ui;
    int close_req = 0, close_esc = 0;
    SDL_Event e;
    while (entrada_sacar(&e)) {
        if (toque_evento(a, in, ui, &e, in_game)) continue;
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:   // 0x415810.c:50 (WM_CLOSE -> FUN_00415780)
            close_req = 1;
            break;
        case SDL_EVENT_GAMEPAD_ADDED: pad_open(e.gdevice.which); break;
        case SDL_EVENT_GAMEPAD_REMOVED: pad_close_id(e.gdevice.which); break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.key == SDLK_UP) ui->up = 1;
            if (e.key.key == SDLK_DOWN) ui->down = 1;
            if (e.key.key == SDLK_LEFT) ui->left = 1;
            if (e.key.key == SDLK_RIGHT) ui->right = 1;
            if (e.key.key == SDLK_PAGEUP) ui->pgup = 1;
            if (e.key.key == SDLK_PAGEDOWN) ui->pgdn = 1;
            if (e.key.repeat) break;
            if (e.key.key == SDLK_BACKSPACE) ui->cancel = 1;
            if (e.key.key == SDLK_TAB) ui->tab = 1;
            if (e.key.key == SDLK_H) in->key_h = 1;
            if (e.key.key == SDLK_B) in->key_b = 1;
            if (e.key.key == SDLK_V) in->key_v = 1;
            if (e.key.key == SDLK_A) in->key_a = 1;
            if (e.key.key == SDLK_Z) in->key_z = 1;
            // Atajos del original en juego (FUN_00430a30): Q/W/S/L/O/C/H/B/A/Z
            if (in_game && (vm->wait == W_CLICK || vm->wait == W_CHOICE)) {
                if (e.key.key == SDLK_Q) in->qsave = 1;
                else if (e.key.key == SDLK_W) in->open_sl_mode = SL_MODE_QLOAD;
                else if (e.key.key == SDLK_S) in->open_sl_mode = SL_MODE_SAVE;
                else if (e.key.key == SDLK_L) in->open_sl_mode = SL_MODE_LOAD;
                else if (e.key.key == SDLK_C || e.key.key == SDLK_O) in->open_opt = 1;
                else if (e.key.key == SDLK_H) in->open_help = 1;
                else if (e.key.key == SDLK_B || e.key.key == SDLK_PAGEUP) in->open_bl = 1;
                else if (e.key.key == SDLK_M) ui->rclick = 1;
                // 0x430a30.c:672/688 (0x4312ca 'J' = escena siguiente, 0x4312f6 'R' = siguiente no leído)
                else if (vm->wait == W_CLICK && e.key.key == SDLK_J) in->jump_req = 1;
                else if (vm->wait == W_CLICK && e.key.key == SDLK_R) in->jump_req = 2;
            }
            // F9 / Mayús+F9: filtro de escalado siguiente / anterior (opción de ccrt, no está en el original)
            if (e.key.key == SDLK_F9) {
                int dir = (e.key.mod & SDL_KMOD_SHIFT) ? -1 : 1;
                if (a->in_prop) in->filtro_dir = dir;   // ahí es un renglón más: se guarda al aceptar
                else escala_ciclar(dir);
            }
            // F8: página de opciones de ccrt (propias.c); en el juego, cuando también anda OPTION
            if (e.key.key == SDLK_F8 && (!in_game || vm->wait == W_CLICK || vm->wait == W_CHOICE)) in->open_prop = 1;
            if (e.key.key == SDLK_F) {
                bool fs = (SDL_GetWindowFlags(a->win) & SDL_WINDOW_FULLSCREEN) != 0;
                SDL_SetWindowFullscreen(a->win, !fs);
            }
            if (e.key.key == SDLK_ESCAPE && a->in_prop) ui->cancel = 1;
            else if (e.key.key == SDLK_ESCAPE) { close_req = 1; close_esc = 1; }   // 0x415810.c:56 (FUN_004157f0)
            // Atrás de Android (no está en el original): como el clic derecho, que un teléfono no tiene
            else if (e.key.key == SDLK_AC_BACK) ui->rclick = 1;
            else if (e.key.key == SDLK_SPACE) {
                in->key_space = 1;
                if (!(a->in_alb && a->alb.state == 0xd2)) in->click = ui->ok = 1;
            }
            else if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) in->click = ui->ok = 1;
            else if (in_game && vm->wait == W_CHOICE && e.key.key == SDLK_UP) {
                a->hover = a->hover <= 0 ? vm->choice.nopt - 1 : a->hover - 1;
                snd_sys_play(4);
            } else if (in_game && vm->wait == W_CHOICE && e.key.key == SDLK_DOWN) {
                a->hover = (a->hover + 1) % vm->choice.nopt;
                snd_sys_play(4);
            }
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: a->mx = a->my = -1; break;
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN: pantalla_cambio(a, 1); break;
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: pantalla_cambio(a, 0); break;
#endif
        case SDL_EVENT_MOUSE_WHEEL:
            if (e.wheel.y > 0) ui->wheel += 1;
            else if (e.wheel.y < 0) ui->wheel -= 1;
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:   // los menús confirman al soltar (DAT_067ceee4 = 1)
            if (e.button.button == SDL_BUTTON_LEFT) ui->click = 1;
            break;
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            raton(a, in, ui, &e, in_game);
            break;
        }
    }
    if (toque.pendiente && SDL_GetTicks() - toque.t0 > 250) toque_entregar(a, in, ui, in_game);   // mantener
    ui->mx = a->mx;
    ui->my = a->my;
    ui->held = (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) != 0 || a->pr->held;
    if (close_req) {
        app_request_exit(a, close_esc);
        if (!a->running) return;
    }
    // FUN_00414300 (0x414300.c:55-63) + FUN_00414440 (0x414440.c:50-51): Ctrl mantenido (0x67cf5e0)
    // y flanco de apretar (0x67cf5e4), bit 0x200 (VK_CONTROL = 0x11 en DAT_067cf449). Se actualiza
    // todos los cuadros para que mantenerlo al salir de un menú no dispare flanco al volver al juego.
    const bool *keys = SDL_GetKeyboardState(NULL);
    int kbd_ctrl = keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL];
    if (in_game) {
        if (kbd_ctrl) in->ctrl_held = 1;
        if (kbd_ctrl && !kbd_ctrl_prev) in->ctrl_edge = 1;
    }
    kbd_ctrl_prev = kbd_ctrl;
    pad_leer(a, in, in_game);
}
