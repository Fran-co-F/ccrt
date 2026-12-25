// Un cuadro de juego (modo 0xd, FUN_00430a30): diálogo de volver al título, AUTO / SKIP, menú de sistema,
// pantallas pedidas con atajos, guardado rápido, avance del guion, videos, fin de capítulo y el dibujo de la
// escena con sus capas de interfaz.
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "cadena.h"
#include "exe.h"
#include "fx.h"
#include "movie.h"
#include "nitido.h"
#include "pagina.h"
#include "pruebas.h"
#include "render.h"
#include "save.h"
#include "snd.h"
#include "texthooker.h"

static void dib_menu(App *a)
{
    sysmenu_draw(&a->sysmenu, &sys0, a->vm.scene_title, snd_bgm_current(), menu_text);
}

/* Salida a Yomitan (opción de ccrt): cuando la página queda esperando el clic se manda lo que se agregó
 * desde la última vez (op 47 puede seguir la misma página después de un clic). No durante el salto ni
 * la reproducción del historial. Los saltos de línea del guion se sacan: en japonés cortan la frase. */
// Shift-JIS del juego (%N = salto) a UTF-8 de una sola línea. En los textos de un mod el salto entre dos palabras
// de una escritura con espacios pasa a ser uno.
static void a_utf8_sin_saltos(const char *sjis, char *o, size_t cap)
{
    if (cad_libre(sjis)) {
        Cadena c = cad_abrir(sjis);
        CadLetra l;
        size_t n = 0;
        uint32_t antes = 0;
        bool salto = false;
        while (cad_letra(&c, &l)) {
            if (l.u == '\n' || l.u == '\r') { salto = true; continue; }
            char b[5] = " ";
            bool junta = salto && antes && !cad_espacio(antes) && !cad_espacio(l.u) && cad_con_espacios(antes) && cad_con_espacios(l.u);
            size_t k = cad_poner(b + junta, l.u) + junta;
            if (n + k >= cap) break;
            memcpy(o + n, b, k);
            n += k;
            antes = l.u;
            salto = false;
        }
        o[n] = 0;
        return;
    }
    char u[VM_TEXT_MAX * 3];
    vm_sjis_to_utf8(sjis, u, sizeof u);
    size_t j = 0;
    for (size_t i = 0; u[i] && j + 1 < cap; i++)
        if (u[i] != '\n' && u[i] != '\r') o[j++] = u[i];
    o[j] = 0;
}

static void texto_para_yomitan(App *a)
{
    static char enviado[VM_TEXT_MAX];
    static size_t n_env;
    static int marca = -1;
    Vm *vm = &a->vm;
    if (vm->wait != W_CLICK || a->skip_mode || vm->replay || vm->skip_jump) return;
    const char *cur = vm->win[0].log;
    size_t n = strlen(cur);
    int m = vm->log_head * (VM_LOG + 1) + vm->log_n;   // cambia con cada página que pasa al historial
    if (m != marca || n < n_env || strncmp(cur, enviado, n_env)) n_env = 0;
    marca = m;
    if (n <= n_env) return;
    char limpio[VM_TEXT_MAX * 3];
    a_utf8_sin_saltos(cur + n_env, limpio, sizeof limpio);
    memcpy(enviado, cur, n + 1);
    n_env = n;
    char habl[512] = "", pag[VM_TEXT_MAX * 3];
    if (vm->win[1].log[0]) vm_sjis_to_utf8(vm->win[1].log, habl, sizeof habl);   // ventana 13: nombre
    a_utf8_sin_saltos(cur, pag, sizeof pag);
    TxLinea l = {limpio, habl, vm->voice_id, vm->scene, pag};
    texthooker_linea(&l);
}

// Para minar desde el historial (texthooker «buscar»): k = 0 la página en pantalla, k >= 1 el historial
// del más nuevo al más viejo (FUN_0042cf60: tipos 1 texto o nombre, 2 con voz, 10 elección).
static App *app_hist;

static int entrada_historial(int k, TxLinea *out)
{
    static char u[VM_TEXT_MAX * 3];
    Vm *vm = &app_hist->vm;
    memset(out, 0, sizeof *out);
    out->texto = out->pagina = u;
    out->hablante = "";
    out->voz = -1;
    out->escena = -1;
    u[0] = 0;
    if (k == 0) {
        a_utf8_sin_saltos(vm->win[0].log, u, sizeof u);
        out->voz = vm->voice_id;
        out->escena = vm->scene;
        return 1;
    }
    if (!vm->log || k > vm->log_n) return 0;
    const VmLog *e = &vm->log[(vm->log_head + vm->log_n - k) % VM_LOG];
    if (e->type == 1 || e->type == 2 || e->type == 10) a_utf8_sin_saltos(e->sjis, u, sizeof u);
    out->voz = e->type == 2 ? e->voice : -1;
    return 1;
}

void juego_texthooker(App *a)
{
    app_hist = a;
    texthooker_historial(entrada_historial);
}

void juego_cuadro(App *a, Entrada *in)
{
    Pruebas *p = a->pr;
    // Estado 0x96 (FUN_00430a30, 0x4366xx): cuadro Sí/No de volver al título. El guion no avanza.
    // prueba: SKIP desde ese cuadro; vuelve a prenderse después de cada elección de -a
    if (p->skip_at && a->frame >= p->skip_at && !a->skip_mode && a->vm.wait != W_CHOICE) { a->skip_mode = 1; a->auto_mode = 0; }
    if (p->tconf_at && a->frame == p->tconf_at && in->in_game) { a->tconf = 1; a->tconf_sel = 1; p->autoplay = 0; }
    if (p->tconf_at && a->frame == p->tconf_at + 30 && a->tconf == 1) in->ui.left = 1;
    if (p->tconf_at && a->frame == p->tconf_at + 31 && a->tconf == 1) in->ui.ok = 1;
    if (a->tconf == 1) {
        int h = exe_hitbox(0x4c9ef4, 2, in->ui.mx, in->ui.my);
        if (h >= 0 && h != a->tconf_sel) { snd_sys_play(4); a->tconf_sel = h; }
        if (in->ui.left && a->tconf_sel != 0) { snd_sys_play(4); a->tconf_sel = 0; }
        if (in->ui.right && a->tconf_sel != 1) { snd_sys_play(4); a->tconf_sel = 1; }
        if (in->ui.cancel || in->ui.rclick) {   // cancelar: No y vuelve al juego
            snd_sys_play(2);
            a->tconf_sel = 1;
            a->tconf = 0;
        } else if (in->ui.ok || (in->ui.click && h >= 0)) {   // 0x436751: confirmar suena 1 aunque sea No
            if (in->ui.click) a->tconf_sel = h;
            snd_sys_play(1);
            if (a->tconf_sel == 0) {
                // estado 0x97: FUN_004204c0 con EAX = 2 (configuración + control de integridad) y después 0x38
                sd_wr32(a->sd + SD_PLAYTIME, a->vm.playtime);
                sd_flush();
                a->tconf = 2;
                a->tconf_fade = 0;   // DAT_06981ae0
            } else a->tconf = 0;
        }
        in->click = 0;
        in->ui.click = in->ui.ok = in->ui.rclick = in->ui.cancel = 0;
        in->ui.wheel = 0;
        in->key_a = in->key_z = in->ctrl_edge = 0;
        a->ctrl_latch = 0;
    }

    if (a->jump_mode) {   // estado 0x46 (0x430a30.c:3165): fundiendo a negro, ignora entrada
        in->click = 0;
        in->ui.click = in->ui.ok = in->ui.rclick = in->ui.cancel = 0;
        in->ui.wheel = 0;
        in->key_a = in->key_z = in->ctrl_edge = 0;
        in->jump_req = 0;
        a->ctrl_latch = 0;
    }

    // prueba CCRT_RUTA: mantiene Ctrl apretado y lo vuelve a apretar al quedar quieto (como og_ruta.py)
    if (a->pr->ctrl) {
        in->ctrl_held = 1;
        if (!a->skip_mode && !a->in_menu && !a->tconf && !a->jump_mode &&
            (a->vm.wait == W_CLICK || a->vm.wait == W_TEXT))
            in->ctrl_edge = 1;
    }

    // Continuación y cancelación de AUTO / SKIP (FUN_00430a30, 0x430a30.c:293-358, asm 0x430cf0-0x430ef2)
    int mode_cancelled = 0;
    if (a->auto_mode) {
        if (a->vm.wait == W_CHOICE) {
            a->auto_mode = 0;
        } else if (in->click || in->ui.rclick || in->ui.cancel || in->key_a) {
            snd_sys_play(2);
            a->auto_mode = 0;
            a->auto_wait_t = -1;
            mode_cancelled = 1;
            in->click = in->ui.rclick = in->ui.cancel = in->key_a = 0;
        }
    }
    if (a->skip_mode == 10) {
        // 0x430a30.c:302-305 (0x430d2f-0x430d47): con DAT_06981b24 == 10 sigue mientras Ctrl / RB siga
        // apretado (DAT_067cf5e0 & 0x200 == 0); al soltarlo, DAT_06981b24 = 0.
        // 0x430dc6-0x430dce: con b24 == 10 no lo cancelan B / clic derecho / Backspace / Z.
        if (a->vm.wait == W_CHOICE || !in->ctrl_held) {
            a->skip_mode = 0;
        } else {
            // 0x430a30.c:563: con DAT_06981b24 != 0, case 1 salta la entrada de menú y atajos
            in->click = in->ui.rclick = in->ui.cancel = 0;
            in->key_a = in->key_z = in->qsave = in->qload = in->jump_req = 0;
            in->open_sl_mode = -1;
            in->open_opt = in->open_help = in->open_bl = in->open_prop = 0;
        }
    } else if (a->skip_mode) {
        if (a->vm.wait == W_CHOICE) {
            a->skip_mode = 0;
        } else if (in->click || in->ui.rclick || in->ui.cancel || in->key_z) {
            snd_sys_play(2);
            a->skip_mode = 0;
            mode_cancelled = 1;
            in->click = in->ui.rclick = in->ui.cancel = in->key_z = 0;
        }
    }

    // Estado 0x1f6 (W_TEXT, 0x430a30.c:425-465, asm 0x436c10-0x436c7a): apretar Ctrl / RB mientras
    // aparece el texto lo completa y guarda DAT_0681a860 (ctrl_latch) para arrancar al llegar a W_CLICK.
    if (!a->in_menu && !a->tconf && !a->jump_mode && !a->auto_mode && !a->skip_mode &&
        a->vm.wait == W_TEXT && in->ctrl_edge) {
        vm_text_complete(&a->vm);
        a->ctrl_latch = 1;
    }

    // Arranque de salto con Ctrl / RB (0x430a30.c:869-877, asm 0x431748-0x43179a),
    // SKIP con Z / START (0x43179f) o AUTO con A / BACK (0x4317f8).
    if (!mode_cancelled && !a->in_menu && !a->tconf && !a->jump_mode && !a->skip_mode) {
        if (a->vm.wait == W_CLICK && (in->ctrl_edge || a->ctrl_latch) && (a->vm.sysflags & 8) == 0) {
            // 0x43176b-0x431795: FUN_00402e10(1), DAT_06981b18 = DAT_06981b14 = 0,
            // DAT_06981b04 = 0x78, DAT_06981b24 = 10 y DAT_06981b0c = 0.
            snd_sys_play(1);
            a->banner_t = 0x78;
            a->skip_mode = 10;
            a->auto_mode = 0;
            a->auto_wait_t = -1;
        } else if (a->vm.wait == W_CHOICE && (in->ctrl_edge || a->ctrl_latch) && (a->vm.sysflags & 8) == 0) {
            // 0x430a30.c:1376 (asm 0x432550-0x432575): en elección no arranca, suena 3
            snd_sys_play(3);
        } else if (a->vm.wait == W_CLICK || a->vm.wait == W_TEXT) {
            if (in->key_a && (a->vm.sysflags & 0x10) == 0) {
                snd_sys_play(1);
                a->auto_mode = 1;
                a->skip_mode = 0;
                a->banner_t = 0x78;
                a->auto_wait_t = -1;
            } else if (in->key_z && (a->vm.sysflags & 8) == 0) {
                snd_sys_play(1);
                a->skip_mode = 1;
                a->auto_mode = 0;
                a->banner_t = 0x78;
            }
        }
    }
    // 0x430a30.c:1037 / 1594 / 1827 / 3041: DAT_0681a860 se limpia tras evaluar W_CLICK o W_CHOICE
    if (a->vm.wait == W_CLICK || a->vm.wait == W_CHOICE) a->ctrl_latch = 0;

    // Rueda del mouse hacia arriba abre el backlog en juego (FUN_00430a30)
    if (!a->in_menu && in->ui.wheel > 0 && (a->vm.wait == W_CLICK || a->vm.wait == W_CHOICE)) in->open_bl = 1;

    if (p->menu_at && a->frame >= p->menu_at && a->vm.wait == W_CLICK && !a->in_menu) { in->ui.rclick = 1; p->menu_at = 0; p->autoplay = 0; }
    // menú de sistema (estado 0x1e): se abre con clic derecho esperando clic o elección
    if (!a->in_menu && in->ui.rclick && (a->vm.wait == W_CLICK || a->vm.wait == W_CHOICE)) {
        a->in_menu = 1;
        a->sysmenu.hover = -1;
        a->skip_mode = a->auto_mode = a->ctrl_latch = 0;   // 0x430a30.c:916
        vm_rumble_stop(&a->vm);   // 0x430a30.c:914 (DAT_067cf428 = 0)
        in->ui.rclick = 0;
    }
    if (in->open_prop && (a->tconf || a->jump_mode || a->chend_fade >= 0 || (a->vm.wait != W_CLICK && a->vm.wait != W_CHOICE)))
        in->open_prop = 0;
    if (in->open_prop) a->in_menu = 0;   // extra: la página de ccrt también desde el menú, como OPTION
    if (a->in_menu) {
        // 0x430a30.c:2378/2394 (0x435dbb/0x435e28): ítems 2 y 3 requieren (DAT_0681a6d0 & 0x40) == 0 y no estar en elección (3/0x28)
        int dis = ((a->vm.sysflags & 0x40) || a->vm.wait == W_CHOICE)
                  ? (1 << SM_SCENE_JUMP) | (1 << SM_READ_JUMP) : 0;
        int act = sysmenu_frame(&a->sysmenu, &in->ui, dis);
        if (act != SM_NONE) a->in_menu = 0;
        switch (act) {
        case SM_AUTO: a->auto_mode = 1; a->skip_mode = 0; a->banner_t = 0x78; a->auto_wait_t = -1; break;   // DAT_06981b0c = 1
        case SM_SKIP: a->skip_mode = 1; a->auto_mode = 0; a->banner_t = 0x78; break;                     // DAT_06981b24 = 1
        case SM_SCENE_JUMP: in->jump_req = 1; break;   // ítem 2 (0x435dfd): _DAT_067d05e4 = 1 -> estado 0x46
        case SM_READ_JUMP: in->jump_req = 2; break;    // ítem 3 (0x435e5e): _DAT_067d05e4 = 2 -> estado 0x46
        case SM_BACKLOG: in->open_bl = 1; break;
        case SM_HELP: in->open_help = 1; break;
        case SM_QUICK_SAVE: in->qsave = 1; break;
        case SM_QUICK_LOAD: in->open_sl_mode = SL_MODE_QLOAD; break;
        case SM_SAVE: in->open_sl_mode = SL_MODE_SAVE; break;
        case SM_LOAD: in->open_sl_mode = SL_MODE_LOAD; break;
        case SM_OPTION: in->open_opt = 1; break;
        case SM_TITLE:   // ítem 11: estado 0x96 con No elegido (DAT_06981ae4 = 1), botones 0x4c9ef4
            a->tconf = 1;
            a->tconf_sel = 1;
            a->skip_mode = a->auto_mode = 0;
            break;
        }
        if (a->in_menu) { pantalla_mostrar(a, dib_menu, "m"); return; }
        in->click = 0;
    }

    // Saltos de escena / siguiente no leído (0x430a30.c:672/688/2378/2394):
    // cortan voz, música y efectos (FUN_00402a20/402c10/402b70), fijan _DAT_067d05e4 y pasan al estado 0x46
    if (a->pr->salto_at && a->frame >= a->pr->salto_at && !a->jump_mode && a->vm.wait == W_CLICK) {
        in->jump_req = a->pr->salto_modo;
        a->pr->salto_at = 0;
        a->pr->salto_hecho = 1;
    }
    if (in->jump_req && (a->vm.sysflags & 0x40) == 0 && a->vm.wait != W_CHOICE) {
        if (in->in_game) snd_sys_play(1);   // 0x4312da / 0x431306 (en el menú ya sonó en sysmenu_frame)
        snd_voice_play(-1);
        snd_bgm_play(-1);
        snd_se_stop_all();
        vm_rumble_stop(&a->vm);   // 0x435e07: DAT_067cf3f8 = 0, DAT_067cf428 = 0
        a->jump_mode = in->jump_req;
        a->jump_fade = 0;
        a->skip_mode = a->auto_mode = 0;
        in->click = 0;
    }

    if (in->open_sl_mode >= 0) {
        vm_rumble_stop(&a->vm);
        saveload_open(&a->sl, in->open_sl_mode, 0);
        a->in_sl = 1;
        a->skip_mode = a->auto_mode = 0;
        return;
    }
    if (in->open_opt) {
        if (!option_open(&a->opt, 0)) { vm_rumble_stop(&a->vm); xf_grab(); a->in_opt = 1; a->skip_mode = a->auto_mode = 0; return; }
    }
    if (in->open_prop && pantalla_propias(a)) { vm_rumble_stop(&a->vm); a->skip_mode = a->auto_mode = 0; return; }
    if (in->open_help) {
        if (!help_open(&a->help)) { vm_rumble_stop(&a->vm); xf_grab(); a->in_help = 1; a->skip_mode = a->auto_mode = 0; return; }
    }
    if (in->open_bl) {
        vm_rumble_stop(&a->vm);
        backlog_open(&a->bl, &a->vm);
        a->in_bl = 1;
        a->skip_mode = a->auto_mode = 0;
        return;
    }

    if (in->qsave && a->vm.slot_ok) {
        sd_wr32(a->sd + SD_PLAYTIME, a->vm.playtime);
        if (sd_quick(a->vm.slot900, 0) >= 0) {
            a->qnote = 0x78;   // DAT_06981ae8: aviso Q-SAVE
            snd_sys_play(5);
        } else fprintf(stderr, "no pude guardar\n");
    }
    if (in->qload && !load_slot(&a->vm, SAVE_QUICK, sd_newest(SAVE_QUICK))) trans_reset(&a->trans);

    // Avance automático en modo AUTO (cc.asm:57608-57638): espera fin de voz o pow(2, SD_AUTO_WAIT+1)+1 cuadros
    if (a->auto_mode && a->vm.wait == W_CLICK) {
        if (a->vm.voice_id >= 0 && snd_voice_playing()) {
            a->auto_wait_t = -1;
        } else {
            if (a->auto_wait_t < 0) {
                int aw = (int)sd_rd32(a->sd + SD_AUTO_WAIT);
                if (a->vm.voice_id >= 0 || aw <= 0) a->auto_wait_t = 0;
                else {
                    if (aw > 10) aw = 10;
                    a->auto_wait_t = (1 << (aw + 1)) + 1;
                }
            }
            if (a->auto_wait_t <= 0) {
                vm_click(&a->vm);
                a->auto_wait_t = -1;
            } else {
                a->auto_wait_t--;
            }
        }
    } else {
        a->auto_wait_t = -1;
    }

    // 0x430a30.c:302-317 / 0x42a7a0.c:115: DAT_06981b24 == 1 (Z) respeta DAT_06981b20 (SD_SKIP_READ),
    // DAT_06981b24 == 10 (Ctrl / RB) respeta DAT_06981b1c (SD_CTRL_READ). Si se suelta o se corta
    // (elección, línea no leída u op 39), DAT_06981b24 queda en 0 hasta un nuevo flanco de apretar.
    a->vm.skip = a->skip_mode == 1 || (a->skip_mode == 10 && in->ctrl_held);
    a->vm.skip_ro = a->skip_mode == 10 ? sd_rd32(a->sd + SD_CTRL_READ) == 1
                                       : a->skip_mode == 1 && sd_rd32(a->sd + SD_SKIP_READ) == 1;

    if (a->vm.wait == W_CHOICE) {
        int choose_ok = in->ui.ok || (in->ui.click && a->hover >= 0) || (p->autoplay && in->click);
        if (choose_ok && a->hover >= 0) {
            snd_sys_play(1);
            vm_choose(&a->vm, a->hover);
            a->hover = -1;
        }
    } else if (in->click) {
        if (a->vm.wait == W_TEXT) vm_text_complete(&a->vm);
        else vm_click(&a->vm);
    }
    if (!a->tconf && !a->jump_mode && a->chend_fade < 0 && !vm_run_frame(&a->vm)) {
        fprintf(stderr, "fin del guion\n");
        if (a->pr->ruta) pruebas_ruta_registro(a->pr, &a->vm);
        a->running = 0;
    }
    texto_para_yomitan(a);
    if (a->vm.movie) {   // op 39 subcomando 2: FUN_00403880 bloquea hasta que termina o se corta el video
        int idx = a->vm.movie - 1;
        a->vm.movie = 0;
        if (getenv("CCRT_SAVE_BEFORE_MOVIE")) {   // prueba: guardado rápido de la última página y salir
            sd_wr32(a->sd + SD_PLAYTIME, a->vm.playtime);
            int q = a->vm.slot_ok ? sd_quick(a->vm.slot900, 0) : -1;
            fprintf(stderr, "video %d en escena %d: guardado rápido %d\n", idx, a->vm.scene, q);
            a->running = 0;
            return;
        }
        snd_voice_play(-1);
        SDL_SetRenderTarget(ren, frame_tex);
        const char *mf = getenv("CCRT_MOVIE_FRAMES"), *ms = getenv("CCRT_MOVIE_SHOT");
        a->video = movie_abrir(ren, a->data, idx, sd_rd32(a->sd + SD_MOVIE_SKIP) == 1, present, !a->pace, mf ? atoi(mf) : 0, ms);
        if (a->video) {   // el resto de este cuadro, cuando termine el video (app_video en main.c)
            a->video_origen = 0;
            a->video_in = *in;
            return;
        }
        trans_reset(&a->trans);
    }
    juego_cuadro_resto(a, in);
}

// Segunda mitad del cuadro del guion: en el original corre después de que vuelve FUN_00403880
void juego_cuadro_resto(App *a, Entrada *in)
{
    Pruebas *p = a->pr;
    if (a->vm.stop_skip) { a->skip_mode = a->auto_mode = 0; a->vm.stop_skip = 0; }
    if (a->vm.game_end) {   // estado 0x97 (op 00): igual que confirmar «volver al título»
        a->vm.game_end = 0;
        a->skip_mode = a->auto_mode = 0;
        sd_wr32(a->sd + SD_PLAYTIME, a->vm.playtime);
        sd_flush();
        a->tconf = 2;
        a->tconf_fade = 0;
    }
    if (a->vm.chapter_end) {   // op 39 subcomando 26, estado 0x98: guardar la configuración y empezar 0x39
        a->vm.chapter_end = 0;
        sd_wr32(a->sd + SD_PLAYTIME, a->vm.playtime);
        sd_flush();
        a->chend_fade = 0;
    }
    if (a->vm.autosave) {   // ops 3b / 31: guardado automático con el aviso Q-SAVE y su sonido
        sd_wr32(a->sd + SD_PLAYTIME, a->vm.playtime);
        if (sd_quick(a->vm.autosave_slot, a->vm.autosave) >= 0) { a->qnote = 0x78; snd_sys_play(5); }
        a->vm.autosave = 0;
        a->vm.sd_dirty = 0;
    }
    if (a->vm.sd_dirty) { sd_flush(); a->vm.sd_dirty = 0; }
    pagina_revisar(&a->vm);
    fx_emit(&a->vm);
    snd_update();

    // Escena (capas <= 0x2c) en `a->screen`
    if (!p->nodraw) nitido_lienzo(a->screen);
    if (!p->nodraw) draw_scene(&a->vm);
    else scene_anim_logic(&a->vm);
    fx_step();
    anim_clock++;
    if (!p->nodraw) { draw_frames(&a->vm); draw_glyphs(&a->vm); }
    vm_update_glyphs(&a->vm);

    // Captura de transición en capa 0x2e (FUN_0040c9f0)
    if (a->vm.trans_cmd) {
        int cmd = a->vm.trans_cmd;
        a->vm.trans_cmd = 0;
        if (cmd == 6 || cmd == 3) trans_capture(&a->trans, a->screen, 1);
        else if (cmd == 4 || cmd == 2) trans_capture(&a->trans, a->screen, 0);
        else if (cmd == 7) a->trans.frozen = 1;
        else if (cmd == 5 || cmd == -1) trans_reset(&a->trans);
    }

    if (!p->nodraw) nitido_lienzo(frame_tex);
    if (a->trans.frozen && !a->vm.trans_active && a->vm.trans_t >= a->vm.trans_n && a->vm.trans_n) {
        trans_reset(&a->trans);
        a->vm.trans_n = 0;
    }
    if (!p->nodraw) trans_render(&a->trans, a->screen, a->vm.trans_active, a->vm.trans_effect, a->vm.trans_t, a->vm.trans_n, a->vm.slot[0].img);

    // Capas sobre 0x2e (0x2f y 0x31 en cc.exe): elecciones, cursor, título de escena, Q-SAVE, AUTO/SKIP, fundido
    if (a->vm.wait == W_CHOICE) {
        // FUN_00430a30 (0x430c20) + FUN_0040ec70 (sys0 tex 66/67/20067) + FUN_004260a0 (texto centrado)
        int color_seen = sd_rd32(a->sd + SD_CHOICE_COLOR) == 1;
        for (int i = 0; i < a->vm.choice.nopt; i++) {
            int id = (in->ui.held && a->hover == i) ? 20067 : (a->hover == i ? 67 : 66);
            int seen = color_seen && vm_choice_seen(&a->vm, i);
            uint8_t br = (i == a->hover) ? 255 : 128;
            uint8_t gb = seen ? (uint8_t)(br / 2) : br;
            uint8_t col[4] = {br, gb, gb, 255};
            draw_choice(&a->vm, i, id, col);
        }
    }
    if (a->vm.wait == W_CLICK && !a->auto_mode && !a->skip_mode) {
        if (!a->vm.skip) { a->vm.cursor_t += 8; if (a->vm.cursor_t > 128) a->vm.cursor_t = 128; }
        draw_cursor(&a->vm);
    }
    if (a->vm.name_t > 0 && sd_rd32(a->sd + SD_SCENE_NAME)) {
        // FUN_004309b0 (op 7b): nombre de la escena en (64, 36), entra y sale en 128 cuadros
        int c = a->vm.name_n - a->vm.name_t, al = c < 0x80 ? c : a->vm.name_t >= 0x80 ? 0x80 : a->vm.name_t;
        const char *nm = a->vm.scene_title >= 0 ? exe_str_table(0x4c82c8, a->vm.scene_title) : NULL;
        if (nm) {
            text_alpha = al / 128.0f;
            menu_text(nm, 64, 36);
            text_alpha = 1.0f;
        }
    }
    if (a->qnote) {   // FUN_00430a30: Q-SAVE entra desde la derecha en (1280 - x, 470) y se desvanece
        float off = a->qnote == 0x78 ? 0 : a->qnote == 0x77 ? 80 : a->qnote == 0x76 ? 120 : a->qnote == 0x75 ? 140 : 160;
        a->qnote--;
        int al = a->qnote < 0x11 ? a->qnote * 8 : 0x80;
        uint8_t c[4] = {(uint8_t)(al * 255 / 128), 255, 255, 255};
        sheet_quad(&sys0, 25, 1280 - off, 470, 1, 0, c);
    }
    if (a->skip_mode || a->auto_mode) {
        // 0x430a30.c:293-377 (asm 0x430cf0-0x430f93): tanto DAT_06981b24 == 1 (Z) como == 10 (Ctrl/RB)
        // dibujan 0x67c30b4 (sys0 tex 63, SKIP) en (1120, 506); AUTO dibuja 0x67c30e0 (sys0 tex 64).
        if (a->banner_t > 0) a->banner_t--;
        int al = (a->banner_t < 25 ? a->banner_t * 8 : 192) + 63;
        uint8_t c[4] = {(uint8_t)al, 255, 255, 255};
        sheet_quad(&sys0, a->skip_mode ? 63 : 64, 1120.0f, 506.0f, 1, 0, c);
    }
    if (a->tconf == 1) {   // FUN_0041f5b0(0x31, 0x4c45a4 / 0x4c4568 / 0x4c3f8c, DAT_06981ae4 + 1)
        ui_dialog_draw(&sys0, exe_str(0x4c45a4), exe_str(0x4c4568), exe_str(0x4c3f8c), a->tconf_sel + 1,
                       draw_sjis_line);
    } else if (a->chend_fade >= 0) {   // estado 0x39: igual que 0x38 pero termina en EXTRA STORY / DIARY
        a->chend_fade += 2;
        ui_fade(a->chend_fade >= 0x80 ? 255 : a->chend_fade * 255 / 128);
    } else if (a->tconf == 2) {   // estado 0x38: negro += 2 por cuadro; en 0x80 corta sonido y va al título
        a->tconf_fade += 2;
        ui_fade(a->tconf_fade >= 0x80 ? 255 : a->tconf_fade * 255 / 128);
    } else if (a->jump_mode) {    // estado 0x46 (0x430a30.c:3165): negro += 8 por cuadro; pasado 0x87 salta y recarga
        a->jump_fade += 8;
        int vis = a->jump_fade > 0x80 ? 0x80 : a->jump_fade;
        ui_fade(vis * 255 / 128);
    }
    if (load_fade > 0) {   // estado 0x3c: aclarar desde negro después de cargar
        load_fade -= 2;
        if (load_fade < 0) load_fade = 0;
        ui_fade(load_fade * 255 / 128);
    }
    pruebas_captura_juego(p, a);
    if (!p->nodraw) present();
    if (a->jump_mode && a->jump_fade > 0x87) {
        // 0x430a30.c:3171-3190: pasado 0x87 corre FUN_0042f660 (tabla 0x4c7e08), reinicia texto/capas/partículas
        // (FUN_00423630/4237c0/423860) y carga el punto de guardado 0x67d5e90 (modo 0xd, submodo 10 = vm_replay)
        int mode = a->jump_mode;
        a->jump_mode = 0;
        a->jump_fade = 0;
        snd_hold(1);
        uint32_t antes = a->vm.scene_off[a->vm.scene] + a->vm.pc;
        vm_skip_jump(&a->vm, mode);
        if (a->pr->salto_hecho)
            fprintf(stderr, "salto %d: %x -> escena %d pc %x (%x)\n", mode, antes, a->vm.scene, a->vm.pc,
                    a->vm.scene_off[a->vm.scene] + a->vm.pc);
        if (a->vm.slot_ok && !load_raw_slot(&a->vm, a->vm.slot900, -1)) trans_reset(&a->trans);
        else snd_hold(0);
        a->skip_mode = a->auto_mode = 0;
        return;
    }
    if (a->chend_fade >= 0x80) {
        // fin de 0x39: FUN_0040b630 (partículas 10..13), FUN_00402c10 / 402b70 (música y efectos) y modo
        // (DAT_00514a90 > 9) + 10: 10 EXTRA STORY (FUN_0040eeb0), 11 DIARY (FUN_0040f540), en el capítulo jugado
        a->chend_fade = -1;
        fx_reset();
        snd_voice_play(-1);
        snd_se_stop_all();
        snd_bgm_play(-1);
        int k = a->vm.start_mode > 9 ? ES_DIARY : ES_EXTRA_STORY;
        int sel = a->vm.start_mode - (k == ES_EXTRA_STORY ? 1 : 10);
        vm_sound_defaults(&a->vm);   // FUN_0040eeb0:57-61 / 40f540: volúmenes del guion en 100
        snd_bgm_play(0);   // FUN_0040eeb0: FUN_00402ba0(0) al volver del juego
        a->skip_mode = a->auto_mode = 0;
        trans_reset(&a->trans);
        if (!extrastory_open(&a->es, k, sel)) a->in_es = 1;
        else if (!open_title(&a->title)) a->in_title = 1;
        return;
    }
    if (a->tconf == 2 && a->tconf_fade >= 0x80) {   // fin del estado 0x38: corta partículas y sonido, modo 1 (título)
        a->tconf = 0;
        fx_reset();
        snd_voice_play(-1);
        snd_se_stop_all();
        snd_bgm_play(-1);
        if (!open_title(&a->title)) { a->in_title = 1; trans_reset(&a->trans); a->skip_mode = a->auto_mode = 0; }
        vm_sound_defaults(&a->vm);   // FUN_00443ce0:36-41, ya en el título (medido: ruta 1, registro final)
    }
}
