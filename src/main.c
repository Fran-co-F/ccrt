// ccrt: reimplementación del motor de CROSS†CHANNEL FINAL COMPLETE (WillPlus, 2014).
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "escala.h"
#include "exe.h"
#include "font.h"
#include "fx.h"
#include "mods.h"
#include "pruebas.h"
#include "render.h"
#include "save.h"
#include "snd.h"
#include "texthooker.h"

// FUN_00443ce0:36-41: el título vuelve los volúmenes del guion a 100; se aplican a la VM en la próxima
// partida o carga que salga del título
static int title_volumes;

int open_title(Title *t)
{
    title_volumes = 1;
    snd_bgm_set_volume(100);
    for (int i = 0; i < SND_SE_CH; i++) snd_se_set_volume(i, 100);
    if (t->sh.n) sheet_free(&t->sh);
    if (title_init(t, sd_any(SAVE_NORMAL), sd_any(SAVE_QUICK))) return -1;
    uint8_t *sd = sd_data();
    t->cleared = sd_rd32(sd + SD_CLEARED) & 1;   // DAT_0697faf0 & 1
    // FUN_00443ce0:259: marcar BGM 0 (Crisscross) como escuchada al entrar al título
    uint32_t f2 = sd_rd32(sd + SD_FLAGS2);
    if (!(f2 & 1u)) { sd_wr32(sd + SD_FLAGS2, f2 | 1u); sd_flush(); }
    return 0;
}

// Cargar una ranura (modo 0xd con DAT_00514a98 = 10): reejecutar el guion sin sonido y arrancar la música
// y los bucles que quedaron (FUN_0043a750); después el estado 0x3c aclara desde negro.
int load_fade;
int load_raw_slot(Vm *vm, const uint8_t *raw, int idx_label)
{
    static uint8_t copy[SLOT_SIZE];
    memcpy(copy, raw, sizeof copy);
    if (title_volumes) { vm_sound_defaults(vm); title_volumes = 0; }
    snd_hold(1);
    fx_reset();
    int r = vm_replay(vm, copy);
    snd_hold(0);
    if (vm->wait == W_END) return -1;
    if (r) fprintf(stderr, "la carga de la ranura %d no coincide del todo con el original\n", idx_label);
    load_fade = 0x80;   // DAT_06981ae0
    return 0;
}

int load_slot(Vm *vm, int kind, int i)
{
    const uint8_t *s = sd_slot(kind, i);
    if (!s || !sd_used(kind, i)) return -1;
    return load_raw_slot(vm, s, i);
}

// Partida nueva desde el título (start_mode 0) o desde EXTRA STORY / DIARY (DAT_00514a90)
void app_new_game(App *a, int start_mode)
{
    if (title_volumes) { vm_sound_defaults(&a->vm); title_volumes = 0; }
    vm_reset(&a->vm);
    fx_reset();
    trans_reset(&a->trans);
    a->skip_mode = a->auto_mode = a->ctrl_latch = 0;
    a->vm.start_mode = start_mode;
    vm_start(&a->vm, 0, 0);
}

// Confirmación al salir (FUN_00415780, 0x415780.c) y secuencia del modo 0x10 (0x414710.c:65-86,
// 0x414a48 -> FUN_004204c0(1) caso 6, 0x4204c0.c:461): corta sonido/partículas/transiciones, pinta
// negro y guarda configuración, tiempo de juego, banderas leídas/vistas y control de integridad en
// savedata.bin (el original no guarda la partida en curso en ninguna ranura al cerrar).
void app_request_exit(App *a, int from_esc)
{
    if (!a->running) return;
    // 0x415810.c:58 (0x41590e): ESC suena 1 antes de PostMessageW(WM_CLOSE) (FUN_004157f0)
    if (from_esc) snd_sys_play(1);
    // Pruebas sin ventana (video offscreen o -f): no abrir diálogo para no trabar el cierre
    const char *vd = SDL_GetCurrentVideoDriver();
    int headless = (vd && !strcmp(vd, "offscreen")) || (a->pr && a->pr->max_frames > 0);
    if (!headless && a->sd && sd_rd32(a->sd + SD_EXIT_CONFIRM) != 0) {
        // FUN_00415780: MessageBoxW(DAT_067cf9e0, L"終了しますか？", L"確認", 1 [MB_OKCANCEL])
        static const SDL_MessageBoxButtonData btns[2] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Aceptar"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancelar"},
        };
        SDL_MessageBoxData mb = {
            SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT,
            a->win,
            "確認",
            "終了しますか？",
            2,
            btns,
            NULL,
        };
        int btn = 1;
        if (SDL_ShowMessageBox(&mb, &btn) && btn != 1) {
            SDL_FlushEvent(SDL_EVENT_QUIT);
            SDL_FlushEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
            return;
        }
    }
    // 0x414710.c:65-86 (DAT_06984c88 = 1 -> modo 0x10) y FUN_004204c0(1) caso 6 (0x4204c0.c:461-473)
    vm_rumble_stop(&a->vm);
    entrada_rumble(0, 0);
    snd_voice_play(-1);
    snd_se_stop_all();
    snd_bgm_play(-1);
    fx_reset();
    trans_reset(&a->trans);
    if (ren && frame_tex && !(a->pr && a->pr->nodraw)) {
        SDL_SetRenderTarget(ren, frame_tex);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        present();
    }
    if (a->sd) {
        sd_wr32(a->sd + SD_PLAYTIME, a->vm.playtime);
        sd_flush();
    }
    a->running = 0;
}

int main(int argc, char **argv)
{
    static App app;
    static Pruebas pr;
    App *a = &app;
    Pruebas *p = &pr;
    a->pr = p;
    int start_mode = 0, scene = 0, entry = 0, scene_set = 0, force_title = 0;
    const char *game = getenv("CCRT_GAME");
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc) { scene = atoi(argv[++i]); scene_set = 1; }
        else if (!strcmp(argv[i], "-t")) force_title = 1;                               // título aunque haya -a
        else if (!strcmp(argv[i], "-Q") && i + 1 < argc) p->qsave_at = atoi(argv[++i]);  // prueba: guardado rápido
        else if (!strcmp(argv[i], "-M") && i + 1 < argc) p->menu_at = atoi(argv[++i]);   // prueba: clic derecho
        else if (!strcmp(argv[i], "-T") && i + 1 < argc) p->tconf_at = atoi(argv[++i]);  // prueba: TITLE y Sí 30 después
        else if (!strcmp(argv[i], "-K") && i + 1 < argc) p->skip_at = atoi(argv[++i]);   // prueba: SKIP como la tecla Z
        else if (!strcmp(argv[i], "-L")) p->qload_start = 1;                              // prueba: cargar el último
        else if (!strcmp(argv[i], "-S") && i + 1 < argc) p->shot_at = atoi(argv[++i]);   // captura en ese cuadro
        else if (!strcmp(argv[i], "-e") && i + 1 < argc) entry = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-m") && i + 1 < argc) start_mode = atoi(argv[++i]);   // prueba: DAT_00514a90 (1..9 EXTRA STORY, 10..23 DIARY)
        else if (!strcmp(argv[i], "-v")) p->verbose = 1;
        else if (!strcmp(argv[i], "-a")) p->autoplay = 1;   // avanzar solo y elegir la primera opción
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) p->max_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-o") && i + 2 < argc) { p->shots = argv[++i]; p->max_shots = atoi(argv[++i]); }
        else game = argv[i];
    }
    if (!game) {
        fprintf(stderr, "uso: ccrt [-s escena (0 = arranque normal)] [-e entrada] [-v] <carpeta del juego>\n");
        return 1;
    }
    char path[1200], data[1100];
    snprintf(data, sizeof data, "%s/data", game);
    mods_init(game, data);
    mods_archivo(data, "sn.bin", path, sizeof path);
    a->data = data;
    a->scene = scene;
    a->entry = entry;

    Vm *vm = &a->vm;
    if (vm_load(vm, path)) return 1;
    pruebas_init(p, vm);
    vm->verbose = p->verbose;
    snprintf(path, sizeof path, "%s/bg.cpk", data);
    if (cpk_open(&bg_cpk, path)) { fprintf(stderr, "no pude abrir %s\n", path); return 1; }

    // Wayland primero; SDL_VIDEODRIVER en el entorno sigue teniendo prioridad
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
    SDL_SetHint(SDL_HINT_APP_ID, "ccrt");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    entrada_init();
    snd_init(data);
    pruebas_audio(p);
    a->win = SDL_CreateWindow("CROSS†CHANNEL (ccrt)", SW, SH, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (a->win) ren = escala_crear_renderer(a->win);
    if (!a->win || !ren) {
        fprintf(stderr, "%s\n", SDL_GetError());
        return 1;
    }
    // 1280x720 píxeles reales, como el original: con escala de pantalla (p. ej. 1.25 en Wayland) se achica
    // el tamaño lógico de la ventana para que no se agrande la imagen.
    float dens = SDL_GetWindowPixelDensity(a->win);
    if (dens > 1.01f) SDL_SetWindowSize(a->win, (int)lroundf(SW / dens), (int)lroundf(SH / dens));
    SDL_SetRenderLogicalPresentation(ren, SW, SH, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderVSync(ren, 1);
    escala_init(ren);
    texthooker_init();
    const char *env_win = getenv("CCRT_VENTANA");   // pruebas: tamaño inicial de la ventana, «2560x1440»
    int vw, vh;
    if (env_win && sscanf(env_win, "%dx%d", &vw, &vh) == 2) SDL_SetWindowSize(a->win, vw, vh);

    mods_archivo(data, "font48.xtx", path, sizeof path);
    if (font_load(path)) fprintf(stderr, "no pude cargar %s\n", path);
    snprintf(path, sizeof path, "%s/cc.exe", game);
    if (exe_open(path)) fprintf(stderr, "no pude leer %s (nombres de escenas y música)\n", path);
    ui_init(ren, data);
    sheet_load(&sys0, 0);
    fx_init(ren, &sys0);

    a->screen = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, SW, SH);
    frame_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, SW, SH);
    if (trans_init(&a->trans, ren, &bg_cpk)) { fprintf(stderr, "no pude inicializar transiciones\n"); return 1; }

    sd_init(game);
    a->sd = sd_data();
    uint8_t *sd = a->sd;
    vm->sd = sd;
    vm->playtime = sd_rd32(sd + SD_PLAYTIME);
    option_apply(vm);
    const char *env_open = getenv("CCRT_OPEN");   // pruebas sin ventana: splash / save / load / qload / option / help / backlog
    // Arranque normal (sin -s, -a, -L, -t ni CCRT_OPEN): logos de inicio (modo 0, FUN_00407260) -> título (modo 1)
    a->in_splash = (!scene_set && !p->autoplay && !p->qload_start && !force_title && !env_open) ||
                   (env_open && !strcmp(env_open, "splash"));
    a->in_title = force_title;
    if (a->in_splash && splash_init(&a->splash)) { a->in_splash = 0; a->in_title = 1; }
    if (a->in_title && open_title(&a->title)) a->in_title = 0;
    if (!a->in_splash && !a->in_title) { vm->start_mode = start_mode; vm_start(vm, scene, entry); }
    a->mx = a->my = -1;
    if (getenv("CCRT_MOUSE")) sscanf(getenv("CCRT_MOUSE"), "%f,%f", &a->mx, &a->my);   // pruebas sin ventana
    a->sysmenu = (SysMenu){0, -1, -1};
    a->sl_cb = (SlDrawCb){draw_sjis_line, draw_sjis_box, draw_slot_thumb};
    a->chend_fade = -1;
    a->tconf_sel = 1;
    a->auto_wait_t = -1;
    if (env_open) {
        if (!strcmp(env_open, "save")) { saveload_open(&a->sl, SL_MODE_SAVE, 0); a->in_sl = 1; }
        else if (!strcmp(env_open, "load")) { saveload_open(&a->sl, SL_MODE_LOAD, 0); a->in_sl = 1; }
        else if (!strcmp(env_open, "qload")) { saveload_open(&a->sl, SL_MODE_QLOAD, 0); a->in_sl = 1; }
        else if (!strcmp(env_open, "option") && !option_open(&a->opt, 0)) a->in_opt = 1;
        else if (!strcmp(env_open, "help") && !help_open(&a->help)) a->in_help = 1;
        else if (!strcmp(env_open, "extrastory") && !extrastory_open(&a->es, ES_EXTRA_STORY, 0)) a->in_es = 1;
        else if (!strcmp(env_open, "diary") && !extrastory_open(&a->es, ES_DIARY, 0)) a->in_es = 1;
        else if ((!strcmp(env_open, "album") || !strcmp(env_open, "album_cg")) && !album_open(&a->alb, ren, &bg_cpk, sd)) {
            a->in_alb = 1;
            if (!strcmp(env_open, "album_cg")) {
                UiInput ok_in = {0};
                ok_in.ok = 1;
                a->alb.fade_in = 0;
                album_frame(&a->alb, &ok_in, sd, 0, 0, 0, 0, 0);
            }
        }
        else if (!strcmp(env_open, "music") && !music_open(&a->mus)) a->in_mus = 1;
        else if ((!strcmp(env_open, "playlog") || !strcmp(env_open, "playlog1") || !strcmp(env_open, "playlog2")) &&
                 !playlog_open(&a->pl, vm, sd)) {
            if (!strcmp(env_open, "playlog1")) a->pl.tab = 1;
            else if (!strcmp(env_open, "playlog2")) a->pl.tab = 2;
            a->in_pl = 1;
        }
    }
    p->open_bl_at = (env_open && !strcmp(env_open, "backlog") && p->shot_at > 1) ? p->shot_at - 1 : 0;
    if (env_open && !strcmp(env_open, "auto")) { a->auto_mode = 1; a->banner_t = 0x78; }
    a->running = 1;
    a->hover = -1;
    // El original no limita los cuadros (va a la frecuencia del monitor: a 240 Hz todo cuadruplica la
    // velocidad); el juego está pensado para 60 cuadros de lógica por segundo, así que pautamos a 60.
    const char *vd = SDL_GetCurrentVideoDriver();
    a->pace = (!(vd && !strcmp(vd, "offscreen")) || getenv("CCRT_PACE")) && !getenv("CCRT_NOPACE");
    Uint64 next_tick = SDL_GetTicksNS();
    while (a->running) {
        if (a->pace) {
            Uint64 now = SDL_GetTicksNS();
            if (now < next_tick) SDL_DelayPrecise(next_tick - now);
            next_tick += 1000000000ull / 60;
            now = SDL_GetTicksNS();
            if (now > next_tick + 100000000ull) next_tick = now;   // nos atrasamos mucho: no correr para alcanzar
        }
        vm->playtime++;   // DAT_00514aa4: cuadros, en todos los modos (0x4150c4)
        Entrada in = {0};
        in.qsave = p->qsave_at && a->frame == p->qsave_at;
        in.qload = p->qload_start && a->frame == 1;
        in.open_sl_mode = -1;
        if (p->max_frames && ++a->frame > p->max_frames) break;
        if (p->open_bl_at && a->frame == p->open_bl_at) { in.open_bl = 1; p->open_bl_at = 0; p->autoplay = 0; }
        if (p->autoplay) pruebas_autoplay(p, a, &in);
        in.in_game = app_in_game(a);
        // cobertura: la partida terminó y volvió al título o a EXTRA (final o fin de capítulo): salir
        if (in.in_game) p->played = 1;
        else if ((p->cover_path || p->ruta) && p->played && (a->in_title || a->in_es)) {
            if (p->ruta) pruebas_ruta_registro(p, vm);
            a->running = 0;
        }
        entrada_leer(a, &in, in.in_game);
        if (!a->running) break;
        vm_rumble_step(vm);
        entrada_rumble(vm->rumble_lo, vm->rumble_hi);
        if (pantallas_cuadro(a, &in)) continue;
        juego_cuadro(a, &in);
    }
    sd_wr32(sd + SD_PLAYTIME, vm->playtime);
    sd_flush();
    pruebas_fin(p, vm);
    glyphs_clear_cache();
    pics_clear_cache();
    extrastory_close(&a->es);
    album_close(&a->alb);
    music_close(&a->mus);
    playlog_close(&a->pl);
    backlog_close(&a->bl);
    help_close(&a->help);
    splash_free(&a->splash);
    if (a->opt.sh.n) sheet_free(&a->opt.sh);
    if (a->title.sh.n) sheet_free(&a->title.sh);
    sheet_free(&sys0);
    fx_free();
    SDL_DestroyTexture(a->screen);
    trans_free(&a->trans);
    cpk_close(&bg_cpk);
    snd_quit();
    entrada_quit();
    SDL_Quit();
    return 0;
}
