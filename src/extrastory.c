#include "extrastory.h"
#include "exe.h"
#include "snd.h"
#include <string.h>

// Tablas en cc.exe:
//   EXTRA STORY (FUN_0040eeb0 / FUN_0040f380): hitboxes 0x4c9c98 (10), pos 0x4cb850 (9x2f), nav 0x4c9f2c (9x4b)
//   DIARY       (FUN_0040f540 / FUN_0040fa20): hitboxes 0x4c9d88 (15), pos 0x4cb898 (14x2f), nav 0x4c9f50 (14x4b)

static uint32_t hb_va(int kind) { return kind == ES_EXTRA_STORY ? 0x4c9c98u : 0x4c9d88u; }
static uint32_t pos_va(int kind) { return kind == ES_EXTRA_STORY ? 0x4cb850u : 0x4cb898u; }
static uint32_t nav_va(int kind) { return kind == ES_EXTRA_STORY ? 0x4c9f2cu : 0x4c9f50u; }
static int mode_base(int kind) { return kind == ES_EXTRA_STORY ? 1 : 10; }

static int read_nav(int kind, int sel, int dir)
{
    const uint8_t *p = exe_ptr(nav_va(kind) + (uint32_t)(sel * 4 + dir), 1);
    return p ? (int)(int8_t)*p : sel;
}

static void read_pos(int kind, int sel, float *x, float *y)
{
    const uint8_t *p = exe_ptr(pos_va(kind) + (uint32_t)(sel * 8), 8);
    if (!p) { *x = 0; *y = 0; return; }
    memcpy(x, p, 4);
    memcpy(y, p + 4, 4);
}

int extrastory_open(ExtraStory *es, int kind, int initial_sel)
{
    memset(es, 0, sizeof *es);
    es->kind = kind;
    es->count = kind == ES_EXTRA_STORY ? 9 : 14;
    if (sheet_load(&es->sh, kind == ES_EXTRA_STORY ? 9 : 10)) return -1;
    if (initial_sel < 0 || initial_sel >= es->count) initial_sel = 0;
    es->sel = initial_sel;
    es->fade_in = 64;   // FUN_0040eeb0 / FUN_0040f540: FUN_0040ba70(0,0,0) + efecto 1 (0x40 cuadros)
    return 0;
}

void extrastory_close(ExtraStory *es)
{
    if (es->sh.n) sheet_free(&es->sh);
}

int extrastory_frame(ExtraStory *es, const UiInput *in)
{
    if (es->fade_in > 0) {
        es->fade_in--;
        return ES_ACT_NONE;
    }
    if (es->state == 10) {
        es->fade_t += 2;
        if (es->fade_t > 0x7f) return ES_ACT_BACK;
        return ES_ACT_NONE;
    }
    if (es->state == 12) {
        es->fade_t += 2;
        if (es->fade_t > 0x7f) {
            es->start_mode = mode_base(es->kind) + es->sel;
            snd_bgm_play(-1);
            return ES_ACT_PLAY;
        }
        return ES_ACT_NONE;
    }

    int hb = exe_hitbox(hb_va(es->kind), es->count + 1, in->mx, in->my);
    es->back_pressed = (hb == es->count && in->held) ? 1 : 0;
    if (hb >= 0 && hb < es->count) {
        if (es->focus_back != 0 || es->sel != hb) snd_sys_play(4);
        es->focus_back = 0;
        es->sel = hb;
    } else if (hb == es->count) {
        if (es->focus_back != 1) snd_sys_play(4);
        es->focus_back = 1;
    }

    // Navegación direccional (0x40eeb0.c:125-198 / 0x40f540.c:126-198)
    if (in->up) {
        if (es->focus_back) {
            snd_sys_play(4);
            es->focus_back = 0;
        } else {
            int nxt = read_nav(es->kind, es->sel, 0);
            if (nxt != es->sel) { es->sel = nxt; snd_sys_play(4); }
        }
    } else if (in->down) {
        if (!es->focus_back) {
            int nxt = read_nav(es->kind, es->sel, 1);
            snd_sys_play(4);
            if (nxt == es->sel) es->focus_back = 1;
            else es->sel = nxt;
        }
    } else if (in->left) {
        if (!es->focus_back) {
            es->sel = read_nav(es->kind, es->sel, 2);
            snd_sys_play(4);
        }
    } else if (in->right) {
        if (!es->focus_back) {
            es->sel = read_nav(es->kind, es->sel, 3);
            snd_sys_play(4);
        }
    } else if (in->ok || (in->click && hb >= 0)) {
        if (in->click && hb >= 0) {
            if (hb < es->count) { es->focus_back = 0; es->sel = hb; }
            else es->focus_back = 1;
        }
        if (!es->focus_back) {
            snd_sys_play(1);
            es->fade_t = 0;
            es->state = 12;
        } else {
            snd_sys_play(2);
            es->fade_t = 0;
            es->state = 10;
        }
    } else if (in->cancel || in->rclick) {
        snd_sys_play(2);
        es->fade_t = 0;
        es->state = 10;
    }
    return ES_ACT_NONE;
}

void extrastory_draw(const ExtraStory *es, Sheet *sys0)
{
    Sheet *sh = (Sheet *)&es->sh;
    sheet_quad(sh, 0, 0, 0, 1, 0, NULL);   // fondo (0x67c0fe0)
    if (es->kind == ES_EXTRA_STORY) {
        // FUN_0040f380: arte lateral (1+sel en 800,0), descripción (19+sel en 0,568), tarjeta activa (10+sel)
        sheet_quad(sh, 1 + es->sel, 800, 0, 1, 0, NULL);
        sheet_quad(sh, 19 + es->sel, 0, 568, 1, 0, NULL);
        if (!es->focus_back) {
            float x, y;
            read_pos(ES_EXTRA_STORY, es->sel, &x, &y);
            sheet_quad(sh, 10 + es->sel, x, y, 1, 0, NULL);
        }
    } else {
        // FUN_0040fa20: descripción (15+sel en 0,568), tarjeta activa (1+sel)
        sheet_quad(sh, 15 + es->sel, 0, 568, 1, 0, NULL);
        if (!es->focus_back) {
            float x, y;
            read_pos(ES_DIARY, es->sel, &x, &y);
            sheet_quad(sh, 1 + es->sel, x, y, 1, 0, NULL);
        }
    }
    int bid = es->back_pressed ? 20141 : es->focus_back ? 141 : 140;
    sheet_quad(sys0, bid, 1136, 684, 1, 0, NULL);   // FUN_00410f30
    if (es->fade_in > 0) ui_fade((es->fade_in * 255) / 64);
    if (es->state == 10 || es->state == 12) ui_fade((es->fade_t * 255) / 128);
}
