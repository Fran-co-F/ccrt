// ccrt: reimplementación del motor de CROSS†CHANNEL FINAL COMPLETE (WillPlus, 2014).
#include <SDL3/SDL.h>
// Bucle por callbacks de SDL (SDL_AppInit / SDL_AppIterate / SDL_AppEvent / SDL_AppQuit): lo necesitan el
// navegador y Android; en Windows además da WinMain y argv en UTF-8.
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL_main.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "azar.h"
#include "app.h"
#include "conf.h"
#include "escala.h"
#include "exe.h"
#include "font.h"
#include "fuentes.h"
#include "fx.h"
#include "letras.h"
#include "mods.h"
#include "nitido.h"
#include "plat.h"
#include "propias.h"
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

// -h: la lista completa, con lo que va en cada número, está en docs/options.md (solo en inglés)
static const char AYUDA[] =
    "usage: ccrt [options] [game folder]\n"
    "The folder is the one holding cc.exe and data/; without it, CCRT_GAME (on Android, files/juego).\n"
    "\n"
    "  -V n        play a movie at startup, then the title: 0 OP, 1 OP B, 2 ED\n"
    "  -c          continue: load the newest save (normal or quick); without saves, normal start\n"
    "  -t          start at the title (no logos)\n"
    "  -s n        start at scene n (-e m: from entry m); shows that scene's story\n"
    "  -m n        start as EXTRA STORY (1..9) or DIARY (10..23)\n"
    "  -h          this help\n"
    "\n"
    "Tests (numbers count frames, 60 per second):\n"
    "  -a          advance on its own and pick the first choice (no gamepads)\n"
    "  -f n        quit at frame n (no exit dialog, no gamepads)\n"
    "  -o dir n    up to n screenshots in dir (one per page, or the -S one)\n"
    "  -S n        screenshot at frame n\n"
    "  -K n        SKIP (Z key) from frame n\n"
    "  -Q n        quick save at frame n\n"
    "  -L          load the quick save at startup\n"
    "  -M n        right click (menu) at frame n\n"
    "  -T n        TITLE at frame n and Yes 30 frames later\n"
    "  -v          print every text line, choice and unimplemented instruction (shows the story)\n"
    "\n"
    "Environment variables and per-platform notes: docs/options.md\n";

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
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "OK"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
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
            entrada_descartar(SDL_EVENT_QUIT);
            entrada_descartar(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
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
        nitido_lienzo(frame_tex);
        present();
    }
    if (a->sd) {
        sd_wr32(a->sd + SD_PLAYTIME, a->vm.playtime);
        sd_flush();
    }
    a->running = 0;
}

static int hay_juego(const char *g)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/data/sn.bin", g);
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

#ifndef __EMSCRIPTEN__
// Sin el juego: elegir la carpeta (en Android, un archivo de adentro: SDL solo abre archivos ahí) y
// recordarla en ccrt.ini (juego =). Vuelve NULL si se cancela.
static SDL_AtomicInt dlg_listo;
static char dlg_ruta[1100];

static void SDLCALL dlg_respuesta(void *u, const char *const *lista, int filtro)
{
    snprintf(dlg_ruta, sizeof dlg_ruta, "%s", lista && lista[0] ? lista[0] : "");
    SDL_SetAtomicInt(&dlg_listo, 1);
}


static const char *elegir_juego(const char *antes)
{
    static char elegido[1100];
    static const SDL_MessageBoxButtonData btns[2] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose..."},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"},
    };
    // el diálogo de Linux (portal) responde por D-Bus, que SDL atiende al bombear eventos de video
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return NULL;
    for (;;) {
        char m[1500];
        snprintf(m, sizeof m, "Game not found in:\n%s\n\n"
#ifdef __ANDROID__
                 "Choose cc.exe (or any file) inside the folder where you copied CROSS†CHANNEL FINAL COMPLETE, "
                 "in the internal storage (for example ccrt/juego)."
#else
                 "Choose the CROSS†CHANNEL FINAL COMPLETE folder (the one holding cc.exe and data/)."
#endif
                 , antes ? antes : "(none)");
        SDL_MessageBoxData mb = {SDL_MESSAGEBOX_ERROR | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT, NULL, "ccrt", m, 2, btns, NULL};
        int btn = 0;
        if (!SDL_ShowMessageBox(&mb, &btn) || btn != 1) return NULL;
        SDL_SetAtomicInt(&dlg_listo, 0);
#ifdef __ANDROID__
        SDL_ShowOpenFileDialog(dlg_respuesta, NULL, NULL, NULL, 0, NULL, 0);
#else
        SDL_ShowOpenFolderDialog(dlg_respuesta, NULL, NULL, NULL, 0);
#endif
        while (!SDL_GetAtomicInt(&dlg_listo)) {
            SDL_PumpEvents();
            SDL_Delay(20);
        }
        if (!dlg_ruta[0]) return NULL;   // cancelado
        plat_juego_de_dialogo(dlg_ruta, elegido, sizeof elegido);
        fprintf(stderr, "juego elegido: %s -> %s\n", dlg_ruta, elegido);
        if (hay_juego(elegido)) return elegido;
        antes = elegido;
    }
}
#endif

// Estado de la aplicación entre callbacks
static App app;
static Pruebas pr;
static char data[1100];
static int iniciado;
static int pautar_aca;   // navegador: SDL_AppIterate llega con cada cuadro de pantalla y se saltean los de más

SDL_AppResult SDL_AppInit(void **estado, int argc, char **argv)
{
    App *a = &app;
    Pruebas *p = &pr;
    a->pr = p;
    int start_mode = 0, scene = 0, entry = 0, scene_set = 0, force_title = 0, video_ini = -1, continuar = 0;
    // Wayland primero (en Linux y BSD; el resto tiene un solo driver); SDL_VIDEODRIVER en el entorno manda
#if defined(SDL_PLATFORM_LINUX) || defined(SDL_PLATFORM_FREEBSD) || defined(SDL_PLATFORM_OPENBSD) || defined(SDL_PLATFORM_NETBSD)
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
#endif
    conf_load();   // ccrt.ini: lo usan las partidas (partidas =) y Android (archivos_compartidos =)
    plat_pedir_archivos();   // Android: la carpeta compartida ccrt/, una sola vez
    // Sin argumentos (Android, o un acceso directo): los de args.txt, si hay (plat_args)
    static char *extra[32];
    if (argc <= 1) {
        int n = plat_args(extra + 1, 31);
        if (n > 0) { extra[0] = argv[0]; argv = extra; argc = n + 1; }
    }
    const char *game = getenv("CCRT_GAME");
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help") || !strcmp(argv[i], "--ayuda")) {
            printf("%s", AYUDA);
            return SDL_APP_SUCCESS;
        }
        if (!strcmp(argv[i], "-s") && i + 1 < argc) { scene = atoi(argv[++i]); scene_set = 1; }
        else if (!strcmp(argv[i], "-c") || !strcmp(argv[i], "--continue")) continuar = 1;   // extra: la partida más nueva
        else if (!strcmp(argv[i], "-t")) force_title = 1;                               // título aunque haya -a
        else if (!strcmp(argv[i], "-V") && i + 1 < argc) { video_ini = atoi(argv[++i]); force_title = 1; }   // video 0 OP, 1 OP B, 2 ED; después el título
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
    static char recordado[1100];   // copia: conf_get no vale después de otro conf_load (escala_init)
    snprintf(recordado, sizeof recordado, "%s", conf_get("juego", ""));
    if (!game && *recordado && hay_juego(recordado)) game = recordado;   // elegida antes (elegir_juego)
    if (!game) game = plat_dir_juego();
    // Sin consola (Android, doble clic): si no está, elegir la carpeta. No en las pruebas ni en el navegador,
    // que elige la carpeta en la página.
#ifndef __EMSCRIPTEN__
    if ((!game || !hay_juego(game)) && !p->autoplay && p->max_frames <= 0) {
        const char *g = elegir_juego(game);
        if (g) {
            conf_set("juego", g);
            game = g;
        }
    }
#endif
    if (!game) {
        fprintf(stderr, "%s", AYUDA);
        return SDL_APP_FAILURE;
    }
    char path[1200];
    snprintf(data, sizeof data, "%.1000s/data", game);
    mods_init(game, data);
    mods_archivo(data, "sn.bin", path, sizeof path);
    a->data = data;
    a->scene = scene;
    a->entry = entry;

    Vm *vm = &a->vm;
    if (vm_load(vm, path)) {
        // sin consola y sin elegir otra (se canceló el diálogo): decirlo en pantalla
        if (!p->autoplay && p->max_frames <= 0) {
            char m[1400];
            snprintf(m, sizeof m, "Game not found in:\n%s\n\nCopy the CROSS†CHANNEL FINAL COMPLETE folder there "
                     "(the one holding cc.exe and data/).", game);
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ccrt", m, NULL);
        }
        return SDL_APP_FAILURE;
    }
    pruebas_init(p, vm);
    vm->verbose = p->verbose;
    snprintf(path, sizeof path, "%s/bg.cpk", data);
    if (cpk_open(&bg_cpk, path)) { fprintf(stderr, "no pude abrir %s\n", path); return SDL_APP_FAILURE; }

    SDL_SetHint(SDL_HINT_APP_ID, "ccrt");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");   // Atrás llega como SDLK_AC_BACK (entrada.c)
    // 0x446378..0x446385: srand(GetTickCount()). Las pruebas (-a, -f) y CCRT_SEMILLA usan una fija
    const char *semilla = getenv("CCRT_SEMILLA");
    if (semilla) azar_semilla((uint32_t)strtoul(semilla, NULL, 0));
    else if (!p->autoplay && p->max_frames <= 0) azar_semilla((uint32_t)SDL_GetTicks());
    // Las pruebas (-a, -f) no leen los mandos conectados: un mando real metería entradas al azar
    int mandos = (!p->autoplay && p->max_frames <= 0) || getenv("CCRT_MANDO");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | (mandos ? SDL_INIT_GAMEPAD : 0))) { fprintf(stderr, "%s\n", SDL_GetError()); return SDL_APP_FAILURE; }
    entrada_init();
    snd_init(data);
    pruebas_audio(p);
    SDL_WindowFlags wf = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifdef __ANDROID__
    wf |= SDL_WINDOW_FULLSCREEN;   // modo inmersivo: SDLActivity oculta la barra de estado y la de gestos
#endif
    a->win = SDL_CreateWindow("CROSS†CHANNEL (ccrt)", SW, SH, wf);
    if (a->win) ren = escala_crear_renderer(a->win);
    if (!a->win || !ren) {
        fprintf(stderr, "%s\n", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    // 1280x720 píxeles reales, como el original: con escala de pantalla (p. ej. 1.25 en Wayland) se achica
    // el tamaño lógico de la ventana para que no se agrande la imagen.
    float dens = SDL_GetWindowPixelDensity(a->win);
    if (dens > 1.01f) SDL_SetWindowSize(a->win, (int)lroundf(SW / dens), (int)lroundf(SH / dens));
    SDL_SetRenderLogicalPresentation(ren, SW, SH, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderVSync(ren, 1);
    escala_init(ren);
    letras_init();
    nitido_init(ren);
    texthooker_init();
    juego_texthooker(a);   // minar desde el historial
    const char *env_win = getenv("CCRT_VENTANA");   // pruebas: tamaño inicial de la ventana, «2560x1440»
    int vw, vh;
    if (env_win && sscanf(env_win, "%dx%d", &vw, &vh) == 2) SDL_SetWindowSize(a->win, vw, vh);

    mods_archivo(data, "font48.xtx", path, sizeof path);
    if (font_load(path)) fprintf(stderr, "no pude cargar %s\n", path);
    {   // mods: las fuentes de sus textos en UTF-8 (fuentes.h) y los caracteres de un gaiji.txt de antes
        char gj[1200], tt[1200];
        mods_archivo(data, "gaiji.txt", gj, sizeof gj);
        const char *fuente = NULL;
        static const char *const nombres[] = {"font.ttf", "font.otf", "font.ttc"};
        for (int i = 0; i < 3 && !fuente; i++) {
            mods_archivo(data, nombres[i], tt, sizeof tt);
            if (plat_existe(tt)) fuente = tt;
        }
        if (fuente) fuentes_mod(fuente);
        static const char *const respaldo[] = {"respaldo.ttf", "respaldo.otf", "respaldo.ttc"};
        for (int i = 0; i < 3; i++) {
            char rr[1200];
            mods_archivo(data, respaldo[i], rr, sizeof rr);
            fuentes_respaldo(rr);
        }
        const char *propia = conf_get("fuente_respaldo", "");
        if (*propia && !fuentes_respaldo(propia)) fprintf(stderr, "no pude abrir fuente_respaldo: %s\n", propia);
        int ng = font_gaiji_load(gj, fuente);
        if (ng) fprintf(stderr, "gaiji: %d caracteres%s\n", ng, fuente ? "" : " (sin font.ttf: no se dibujan)");
    }
    snprintf(path, sizeof path, "%s/cc.exe", game);
    if (exe_open(path)) fprintf(stderr, "no pude leer %s (nombres de escenas y música)\n", path);
    ui_init(ren, data);
    sheet_load(&sys0, 0);
    fx_init(ren, &sys0);

    a->screen = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, SW, SH);
    frame_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, SW, SH);
    if (trans_init(&a->trans, ren, &bg_cpk)) { fprintf(stderr, "no pude inicializar transiciones\n"); return SDL_APP_FAILURE; }

    sd_init(game);
    a->sd = sd_data();
    uint8_t *sd = a->sd;
    vm->sd = sd;
    vm->playtime = sd_rd32(sd + SD_PLAYTIME);
    option_apply(vm);
    const char *env_open = getenv("CCRT_OPEN");   // pruebas sin ventana: splash / save / load / qload / option / ccrt / help / backlog
    // Arranque normal (sin -s, -a, -L, -t ni CCRT_OPEN): logos de inicio (modo 0, FUN_00407260) -> título (modo 1)
    a->in_splash = (!scene_set && !p->autoplay && !p->qload_start && !force_title && !env_open && !continuar) ||
                   (env_open && !strcmp(env_open, "splash"));
    a->in_title = force_title;
    if (a->in_splash && splash_init(&a->splash)) { a->in_splash = 0; a->in_title = 1; }
    if (a->in_title && open_title(&a->title)) a->in_title = 0;
    // -c: cargar la partida más nueva como LOAD desde el título (pantallas.c, SL_ACT_LOAD); sin partidas,
    // arranque normal
    int ki = SAVE_NORMAL, si = continuar ? sd_newest_any(&ki) : -1;
    if (continuar && si >= 0 && !load_slot(vm, ki, si)) {
        fprintf(stderr, "continuar: ranura %s %d\n", ki == SAVE_QUICK ? "rápida" : "normal", si + 1);
    } else if (continuar && !splash_init(&a->splash)) {
        fprintf(stderr, "continuar: no hay partidas guardadas\n");
        a->in_splash = 1;
    } else if (!a->in_splash && !a->in_title) {
        vm->start_mode = start_mode;
        vm_start(vm, scene, entry);
    }
    {   // el botón de ccrt en OPTION: en las pruebas no, para comparar con el original (CCRT_BOTON=1 lo pide)
        const char *b = getenv("CCRT_BOTON"), *vd = SDL_GetCurrentVideoDriver();
        option_boton_ccrt(b ? atoi(b) : !(vd && !strcmp(vd, "offscreen")) && !p->autoplay && p->max_frames <= 0);
    }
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
        else if (!strcmp(env_open, "ccrt") && !propias_open(&a->prop)) a->in_prop = 1;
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
    // SDL llama a SDL_AppIterate 60 veces por segundo (sin pautar: lo más rápido que pueda). En el navegador
    // SDL lo haría con setTimeout, que da unas 50: ahí va con requestAnimationFrame y se pauta en SDL_AppIterate.
#ifdef SDL_PLATFORM_EMSCRIPTEN
    pautar_aca = a->pace;
    SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, "0");
#else
    SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, a->pace ? "60" : "0");
#endif
    if (video_ini >= 0) {   // -V: el video ya, con el título abierto debajo (para probar los videos)
        SDL_SetRenderTarget(ren, frame_tex);
        const char *mf = getenv("CCRT_MOVIE_FRAMES"), *ms = getenv("CCRT_MOVIE_SHOT");
        a->video = movie_abrir(ren, data, video_ini, 1, present, !a->pace, mf ? atoi(mf) : 0, ms);
        a->video_origen = 2;
    }
    iniciado = 1;
    return SDL_APP_CONTINUE;
}

// Un video en curso ocupa la vuelta entera, como el bucle bloqueante de FUN_00403880: no cuenta cuadros
// ni tiempo jugado. Al terminar sigue lo que venía después en el original.
static void app_video(App *a)
{
    int r = movie_cuadro(a->video);
    if (r == MOVIE_SIGUE) return;
    a->video = NULL;
    if (r == MOVIE_QUIT) app_request_exit(a, 0);
    if (a->video_origen == 1) { a->alb.movie_back = 1; return; }
    if (a->video_origen == 2) return;   // -V: sigue el título
    trans_reset(&a->trans);
    juego_cuadro_resto(a, &a->video_in);
}

// Un cuadro de lógica (antes, una vuelta del while de main)
SDL_AppResult SDL_AppIterate(void *estado)
{
    App *a = &app;
    Pruebas *p = a->pr;
    Vm *vm = &a->vm;
#ifdef SDL_PLATFORM_EMSCRIPTEN
    // El canvas toma el tamaño que le da la página (CSS). SDL solo lo sigue si al crear la ventana vio un
    // tamaño puesto por CSS; con la pantalla escalada (devicePixelRatio != 1) no lo ve y lo deja fijo en
    // 1280x720 / dpr. Pasándole el tamaño real, SDL pone el búfer en tamaño * dpr: nítido y sin estirar.
    {
        int lw, lh, ww, wh;
        if (plat_lienzo(&lw, &lh) && SDL_GetWindowSize(a->win, &ww, &wh) && (lw != ww || lh != wh))
            SDL_SetWindowSize(a->win, lw, lh);
    }
#endif
    // 60 por segundo aunque la pantalla vaya a 120 o 144; sin correr para alcanzar. Los videos no: deciden
    // cada cuadro por el reloj (movie_cuadro), así que con cada refresco de la pantalla cada cuadro sale en el
    // primero que corresponde (a 144 Hz, pautado a 60 salía cada 2 o 3 refrescos: tironeos)
    if (pautar_aca && !app.video) {
        static Uint64 prox;
        Uint64 ahora = SDL_GetTicksNS();
        if (!prox) prox = ahora;
        if (ahora + 2000000ull < prox) return SDL_APP_CONTINUE;   // todavía no (2 ms de margen por el vsync)
        prox += 1000000000ull / 60;
        if (ahora > prox + 100000000ull) prox = ahora;
    }
    static int fps = -1;   // CCRT_FPS=1: vueltas por segundo y estado, para ver si una plataforma no llega a 60
    static Uint64 fps_t;
    static int fps_n;
    static Uint64 fps_max, fps_suma;   // la vuelta más lenta y el tiempo ocupado en el último segundo (ns)
    static Uint64 fps_ant, fps_hueco;  // el mayor intervalo entre dos vueltas (lo que se ve como traba)
    if (fps < 0) { fps = getenv("CCRT_FPS") != NULL; fps_t = SDL_GetTicks(); }
    if (fps) {
        Uint64 t = SDL_GetTicksNS();
        if (fps_ant && t - fps_ant > fps_hueco) fps_hueco = t - fps_ant;
        fps_ant = t;
    }
    if (fps && (++fps_n, SDL_GetTicks() - fps_t >= 1000)) {
        fprintf(stderr, "fps %d, escena %d, espera %d, título %d, video %d, mouse %.0f,%.0f, eventos %d, lenta %.1f ms, "
                "ocupado %.0f%%, hueco %.1f ms, menú %d, historial %d\n", fps_n, vm->scene, vm->wait, a->in_title, a->video ? movie_mostrados(a->video) : -1, a->mx,
                a->my, entrada_contados(), fps_max / 1e6, fps_suma / 1e7, fps_hueco / 1e6, a->in_menu, a->in_bl);
        fps_n = 0;
        fps_max = fps_suma = fps_hueco = 0;
        fps_t = SDL_GetTicks();
    }
    if (a->video) {
        Uint64 t0 = fps ? SDL_GetTicksNS() : 0;
        app_video(a);
        if (fps) {
            Uint64 d = SDL_GetTicksNS() - t0;
            fps_suma += d;
            if (d > fps_max) fps_max = d;
        }
        return a->running ? SDL_APP_CONTINUE : SDL_APP_SUCCESS;
    }
    vm->playtime++;   // DAT_00514aa4: cuadros, en todos los modos (0x4150c4)
    Entrada in = {0};
    in.qsave = p->qsave_at && a->frame == p->qsave_at;
    in.qload = p->qload_start && a->frame == 1;
    in.open_sl_mode = -1;
    if (p->max_frames && ++a->frame > p->max_frames) return SDL_APP_SUCCESS;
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
    if (!a->running) return SDL_APP_SUCCESS;
    vm_rumble_step(vm);
    entrada_rumble(vm->rumble_lo, vm->rumble_hi);
    if (pantallas_cuadro(a, &in)) return a->running ? SDL_APP_CONTINUE : SDL_APP_SUCCESS;
    juego_cuadro(a, &in);
    return a->running ? SDL_APP_CONTINUE : SDL_APP_SUCCESS;
}

SDL_AppResult SDL_AppEvent(void *estado, SDL_Event *e)
{
    entrada_evento(e);   // los lee el próximo cuadro (entrada_leer, el video)
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *estado, SDL_AppResult resultado)
{
    if (!iniciado) return;   // falló SDL_AppInit: como antes, salir sin más
    App *a = &app;
    Pruebas *p = a->pr;
    Vm *vm = &a->vm;
    uint8_t *sd = a->sd;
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
    propias_close(&a->prop);
    splash_free(&a->splash);
    if (a->opt.sh.n) sheet_free(&a->opt.sh);
    if (a->title.sh.n) sheet_free(&a->title.sh);
    sheet_free(&sys0);
    fx_free();
    SDL_DestroyTexture(a->screen);
    trans_free(&a->trans);
    cpk_close(&bg_cpk);
    snd_quit();
    entrada_quit();   // SDL_Quit lo llama SDL después de SDL_AppQuit
}
