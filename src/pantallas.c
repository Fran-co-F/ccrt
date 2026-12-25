// Pantallas de sistema: logos, título, guardar / cargar, OPTION, HELP, backlog y los EXTRA. Cada una
// atiende su cuadro; si sigue abierta lo dibuja y usa el cuadro entero. Si se cerró, el clic ya se usó y
// el cuadro sigue con la siguiente (o con el juego).
#include "app.h"
#include "fx.h"
#include "movie.h"
#include "pruebas.h"
#include "render.h"
#include "snd.h"

void pantalla_mostrar(App *a, void (*dibujar)(App *a), const char *prefijo)
{
    snd_update();
    SDL_SetRenderTarget(ren, frame_tex);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    dibujar(a);
    pruebas_captura(a->pr, a->frame, prefijo);
    present();
}

static void dib_splash(App *a) { splash_draw(&a->splash); }
static void dib_sl(App *a) { saveload_draw(&a->sl, &sys0, &a->vm, &a->sl_cb); }
static void dib_opt(App *a) { option_draw(&a->opt, &sys0, &a->sl_cb); }
static void dib_help(App *a) { help_draw(&a->help, &sys0); }
static void dib_bl(App *a) { backlog_draw(&a->bl, &sys0, &a->vm, &a->sl_cb, anim_clock); }
static void dib_es(App *a) { extrastory_draw(&a->es, &sys0); }
static void dib_alb(App *a) { album_draw(&a->alb, &sys0, a->sd, &a->sl_cb); }
static void dib_mus(App *a) { music_draw(&a->mus, &sys0, a->sd, &a->sl_cb); }
static void dib_pl(App *a) { playlog_draw(&a->pl, &sys0, a->sd, &a->sl_cb); }
static void dib_prop(App *a) { propias_draw(&a->prop, &sys0); }
static void dib_title(App *a)
{
    if (a->in_sl) saveload_draw(&a->sl, &sys0, &a->vm, &a->sl_cb);
    else if (a->in_opt) option_draw(&a->opt, &sys0, &a->sl_cb);
    else title_draw(&a->title);
}

// el clic ya lo usó una pantalla que se cerró en este cuadro
static void consumir(Entrada *in)
{
    in->click = in->ctrl_edge = 0;
    in->ui.click = in->ui.ok = in->ui.rclick = 0;
}

// volver de un EXTRA al título, con el ítem k elegido
static void volver_extra(App *a, int k)
{
    if (!a->title.sh.n) open_title(&a->title);
    title_back_extra(&a->title, k);
    a->in_title = 1;
}

int pantalla_propias(App *a)
{
    if (propias_open(&a->prop)) return 0;
    xf_grab();   // el mismo fundido que OPTION
    a->in_prop = 1;
    return 1;
}

int pantallas_cuadro(App *a, Entrada *in)
{
    UiInput *ui = &in->ui;

    if (a->soltar) {
        if (!ui->held) a->soltar = 0;
        ui->held = ui->click = 0;
    }
    if (a->in_prop) {
        if (propias_frame(&a->prop, ui, in->filtro_dir, in->open_prop)) {
            propias_close(&a->prop);
            xf_grab();
            a->in_prop = 0;
            a->soltar = 1;
        }
        if (a->in_prop) { pantalla_mostrar(a, dib_prop, "c"); return 1; }
        float mx = ui->mx, my = ui->my;   // nada de este cuadro llega a la pantalla de atrás
        *in = (Entrada){.open_sl_mode = -1};
        ui->mx = mx;
        ui->my = my;
    }

    if (a->in_splash) {
        if (splash_frame(&a->splash, ui, in->click)) {
            splash_free(&a->splash);
            a->in_splash = 0;
            if (!open_title(&a->title)) a->in_title = 1;
            else vm_start(&a->vm, a->scene, a->entry);
        }
        if (a->in_splash) { pantalla_mostrar(a, dib_splash, "p"); return 1; }
        consumir(in);
    }

    if (a->in_sl) {
        int act = saveload_frame(&a->sl, ui, &a->vm);
        if (act == SL_ACT_CLOSE || act == SL_ACT_SAVED) {
            a->in_sl = 0;
            if (a->sl.from_title) title_back(&a->title);
        } else if (act == SL_ACT_LOAD) {
            a->in_sl = 0;
            if (!load_slot(&a->vm, a->sl.kind, a->sl.chosen_slot)) {
                a->in_title = 0;
                trans_reset(&a->trans);
                a->skip_mode = a->auto_mode = a->ctrl_latch = 0;
            } else if (a->sl.from_title) {
                title_back(&a->title);
            }
        }
        if (a->in_sl) { pantalla_mostrar(a, dib_sl, "s"); return 1; }
        consumir(in);
    }

    if (a->in_opt) {
        int act = option_frame(&a->opt, ui, &a->vm);
        if ((act == OPT_ACT_CCRT || (in->open_prop && act == OPT_ACT_NONE && !a->opt.confirm && a->opt.dragging < 0)) &&
            pantalla_propias(a)) { pantalla_mostrar(a, dib_prop, "c"); return 1; }
        if (act == OPT_ACT_CLOSE) {
            option_close(&a->opt);
            xf_grab();   // FUN_00412ca0 0x41347f: DAT_00500a20 = 6 y efecto 3 al volver
            a->in_opt = 0;
            if (a->opt.from_title) title_back(&a->title);
        }
        if (a->in_opt) { pantalla_mostrar(a, dib_opt, "o"); return 1; }
        consumir(in);
    }

    if (a->in_help) {
        if (help_frame(&a->help, ui, in->key_h)) {
            help_close(&a->help);
            xf_grab();   // FUN_00413af0: DAT_00500a20 = 6 y efecto 3 al volver
            a->in_help = 0;
        }
        if (a->in_help) { pantalla_mostrar(a, dib_help, "h"); return 1; }
        consumir(in);
    }

    if (a->in_bl) {
        anim_clock++;
        int act = backlog_frame(&a->bl, ui, &a->vm, in->key_b, in->key_v);
        if (act == BL_ACT_CLOSE) {
            a->in_bl = 0;
        } else if (act == BL_ACT_JUMP) {
            a->in_bl = 0;
            if (!load_raw_slot(&a->vm, a->bl.jump_slot, -1)) {
                trans_reset(&a->trans);
                a->skip_mode = a->auto_mode = a->ctrl_latch = 0;
            }
        }
        if (a->in_bl) { pantalla_mostrar(a, dib_bl, "b"); return 1; }
        consumir(in);
    }

    if (a->in_es) {
        int act = extrastory_frame(&a->es, ui);
        if (act == ES_ACT_BACK) {
            int kind = a->es.kind;
            extrastory_close(&a->es);
            a->in_es = 0;
            volver_extra(a, kind == ES_EXTRA_STORY ? 0 : 1);
        } else if (act == ES_ACT_PLAY) {
            int sm = a->es.start_mode;
            extrastory_close(&a->es);
            a->in_es = 0;
            a->in_title = 0;
            app_new_game(a, sm);
        }
        if (a->in_es) { pantalla_mostrar(a, dib_es, "e"); return 1; }
        consumir(in);
    }

    if (a->in_alb) {
        const bool *ks = SDL_GetKeyboardState(NULL);
        if (album_frame(&a->alb, ui, a->sd, in->key_space,
                        ks[SDL_SCANCODE_UP] || in->hold_up, ks[SDL_SCANCODE_DOWN] || in->hold_down,
                        ks[SDL_SCANCODE_LEFT] || in->hold_left, ks[SDL_SCANCODE_RIGHT] || in->hold_right)) {
            album_close(&a->alb);
            a->in_alb = 0;
            volver_extra(a, 2);
        }
        if (a->in_alb && a->alb.movie) {   // estado 0x32: DAT_067ec52c = 0, siempre se puede cortar
            int idx = a->alb.movie - 1;
            a->alb.movie = 0;
            SDL_SetRenderTarget(ren, frame_tex);
            a->video = movie_abrir(ren, a->data, idx, 1, present, !a->pace, 0, NULL);
            if (a->video) a->video_origen = 1;   // movie_back al terminar (app_video en main.c)
            else a->alb.movie_back = 1;
            return 1;
        }
        if (a->in_alb) { pantalla_mostrar(a, dib_alb, "a"); return 1; }
        consumir(in);
    }

    if (a->in_mus) {
        if (music_frame(&a->mus, ui, a->sd)) {
            music_close(&a->mus);
            a->in_mus = 0;
            volver_extra(a, 3);
        }
        if (a->in_mus) { pantalla_mostrar(a, dib_mus, "u"); return 1; }
        consumir(in);
    }

    if (a->in_pl) {
        if (playlog_frame(&a->pl, ui)) {
            playlog_close(&a->pl);
            a->in_pl = 0;
            volver_extra(a, 4);
        }
        if (a->in_pl) { pantalla_mostrar(a, dib_pl, "l"); return 1; }
        consumir(in);
    }

    if (a->in_title) {
        if (in->open_prop && title_quieto(&a->title) && pantalla_propias(a)) { pantalla_mostrar(a, dib_prop, "c"); return 1; }
        int act = title_frame(&a->title, ui);
        if (act == TITLE_EXIT) app_request_exit(a, 0);   // 0x443ce0.c:418 (FUN_004157f0 -> WM_CLOSE)
        else if (act == TITLE_NEW_GAME) {
            app_new_game(a, 0);
            a->in_title = 0;
        } else if (act == TITLE_LOAD || act == TITLE_QUICK_LOAD) {
            saveload_open(&a->sl, act == TITLE_LOAD ? SL_MODE_LOAD : SL_MODE_QLOAD, 1);
            a->in_sl = 1;
        } else if (act == TITLE_OPTION) {
            if (!option_open(&a->opt, 1)) { xf_grab(); a->in_opt = 1; }
            else title_back(&a->title);
        } else if (act == TITLE_EXTRA_STORY) {
            if (!extrastory_open(&a->es, ES_EXTRA_STORY, 0)) { a->in_es = 1; a->in_title = 0; return 1; }
            else title_back_extra(&a->title, 0);
        } else if (act == TITLE_DIARY) {
            if (!extrastory_open(&a->es, ES_DIARY, 0)) { a->in_es = 1; a->in_title = 0; return 1; }
            else title_back_extra(&a->title, 1);
        } else if (act == TITLE_ALBUM) {
            if (!album_open(&a->alb, ren, &bg_cpk, a->sd)) { a->in_alb = 1; a->in_title = 0; return 1; }
            else title_back_extra(&a->title, 2);
        } else if (act == TITLE_MUSIC) {
            if (!music_open(&a->mus)) { a->in_mus = 1; a->in_title = 0; return 1; }
            else title_back_extra(&a->title, 3);
        } else if (act == TITLE_PLAYLOG) {
            if (!playlog_open(&a->pl, &a->vm, a->sd)) { a->in_pl = 1; a->in_title = 0; return 1; }
            else title_back_extra(&a->title, 4);
        }
        if (a->in_title) { pantalla_mostrar(a, dib_title, ""); return 1; }
        in->click = 0;
    }
    return 0;
}
