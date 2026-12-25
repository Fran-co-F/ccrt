#include "azar.h"
#include "album.h"
#include "exe.h"
#include "img.h"
#include "nitido.h"
#include "save.h"
#include "snd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Tablas en cc.exe (FUN_00404df0):
//   0x4c8a50: 30 hitboxes (0 barra BGM, 1..12 miniaturas, 13..28 páginas 0..15, 29 BACK)
//   0x4cb1c8: 16 páginas {ptr, cnt}; cada entrada de 0x18 bytes: +0 int16 thumb_id, +2 u8 tipo (4=video), +8 int16[8] cg_id
//   0x4cb258: 12 coordenadas {int16 x, int16 y} de los marcos de miniatura
//   0x4c87bc: 27 pistas de música (stride 16, bgm_id en +0)
//   0x4c8968: nombres de pistas de música

static int bit_get(const uint8_t *sd, int off, int max_bytes, int bit)
{
    if (!sd || bit < 0 || bit >= max_bytes * 8) return 0;
    return (sd_rd32(sd + off + (bit >> 5) * 4) >> (bit & 31)) & 1;
}

static int track_bgm_id(int i)
{
    const uint8_t *p = exe_ptr(0x4c87bcu + (uint32_t)i * 16u, 4);
    return p ? (int)(int32_t)sd_rd32(p) : i;
}

// FUN_004048a0: avanzar o retroceder a la siguiente pista BGM desbloqueada (dir = +1 o -1)
static void cycle_bgm(Album *a, const uint8_t *sd, int dir)
{
    int any = 0;
    for (int i = 0; i < 27; i++)
        if (bit_get(sd, SD_FLAGS2, 0x0c, track_bgm_id(i))) { any = 1; break; }
    if (!any) { a->bgm_idx = 0; return; }
    for (int step = 0; step < 27; step++) {
        a->bgm_idx = (a->bgm_idx + (dir < 0 ? 26 : 1)) % 27;
        if (bit_get(sd, SD_FLAGS2, 0x0c, track_bgm_id(a->bgm_idx))) return;
    }
}

static int page_count(int page)
{
    const uint8_t *h = exe_ptr(0x4cb1c8u + (uint32_t)page * 8u, 8);
    return h ? (int)(int32_t)sd_rd32(h + 4) : 0;
}

static const uint8_t *slot_entry(int page, int idx)
{
    const uint8_t *h = exe_ptr(0x4cb1c8u + (uint32_t)page * 8u, 8);
    if (!h) return NULL;
    uint32_t ptr = sd_rd32(h);
    int cnt = (int)(int32_t)sd_rd32(h + 4);
    if (idx < 0 || idx >= cnt) return NULL;
    return exe_ptr(ptr + (uint32_t)idx * 0x18u, 0x18);
}

static int16_t rd16s(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }

static int slot_unlocked(const uint8_t *ent, const uint8_t *sd)
{
    if (!ent) return 0;
    for (int k = 0; k < 8; k++) {
        int16_t id = rd16s(ent + 8 + k * 2);
        if (id == -1) break;
        if (bit_get(sd, SD_FLAGS, 0x1b0, id)) return 1;
    }
    return 0;
}

static void thumb_pos(int idx, int *x, int *y)
{
    const uint8_t *p = exe_ptr(0x4cb258u + (uint32_t)idx * 4u, 4);
    if (!p) { *x = 0; *y = 0; return; }
    *x = rd16s(p);
    *y = rd16s(p + 2);
}

static void cg_free(AlbCg *c)
{
    for (int i = 0; i < c->n; i++) SDL_DestroyTexture(c->tex[i]);
    memset(c, 0, sizeof *c);
}

static int cg_load(Album *a, int buf_idx, int bg_id)
{
    AlbCg *c = &a->cg[buf_idx & 1];
    cg_free(c);
    if (bg_id < 0 || !a->bg_cpk || !a->ren) return -1;
    size_t n;
    uint8_t *d = cpk_read(a->bg_cpk, bg_id, &n);
    if (!d) return -1;
    Image im[ALB_MAX_SUB];
    int cnt = img_decode_container(d, n, im, ALB_MAX_SUB);
    free(d);
    if (cnt <= 0) return -1;
    for (int i = 0; i < cnt; i++) {
        SDL_Texture *t = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, im[i].w, im[i].h);
        SDL_UpdateTexture(t, NULL, im[i].rgba, im[i].w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        c->tex[i] = t;
        c->w[i] = im[i].w;
        c->h[i] = im[i].h;
        c->ox[i] = im[i].ox;
        c->oy[i] = im[i].oy;
        img_free(&im[i]);
    }
    c->n = cnt;
    return 0;
}

static void clamp_grid_cursor(Album *a)
{
    int cnt = page_count(a->page);
    if (cnt <= 0 || a->col + a->row * 4 >= cnt) {
        a->col = 0;
        a->row = 0;
    }
}

int album_open(Album *a, SDL_Renderer *ren, Cpk *bg_cpk, const uint8_t *sd)
{
    memset(a, 0, sizeof *a);
    a->ren = ren;
    a->bg_cpk = bg_cpk;
    if (sheet_load(&a->sh, 6)) return -1;
    if (sheet_load_sub(&a->thumbs, 6, 0)) { sheet_free(&a->sh); return -1; }
    a->bgm_idx = azar() % 27;
    cycle_bgm(a, sd, 1);
    snd_bgm_play(track_bgm_id(a->bgm_idx));   // FUN_00404df0: música al azar de las desbloqueadas
    a->focus = 1;
    a->hover_hb = a->pressed_hb = -1;
    a->fade_in = 64;   // FUN_00404df0: FUN_0040ba70(0,0,0) + efecto 1 (FUN_0040bb70, 0x40 cuadros) desde negro
    return 0;
}

void album_close(Album *a)
{
    cg_free(&a->cg[0]);
    cg_free(&a->cg[1]);
    if (a->sh.n) sheet_free(&a->sh);
    if (a->thumbs.n) sheet_free(&a->thumbs);
}

static void open_variation(Album *a, int var)
{
    const uint8_t *ent = slot_entry(a->page, a->col + a->row * 4);
    if (!ent || var < 0 || var >= 8) { a->state = 0; return; }
    int16_t id = rd16s(ent + 8 + var * 2);
    if (id == -1 || cg_load(a, var & 1, id)) {
        if (var == 0) { a->state = 0; return; }
        a->t = 0;
        a->state = 0xdc;
        return;
    }
    a->view_var = var;
    if (var == 0) {
        a->fit_mode = 0;
        a->pan_x = a->pan_y = 0;
    }
    a->t = 0;
    a->state = 200;
}

static float fit_scale(const Album *a)
{
    if (a->cg_w <= 0 || a->cg_h <= 0) return 1.0f;
    float sx = 1280.0f / (float)a->cg_w;
    float sy = 720.0f / (float)a->cg_h;
    return sy <= sx ? sy : sx;
}

int album_frame(Album *a, const UiInput *in, const uint8_t *sd, int key_space,
                int hold_up, int hold_down, int hold_left, int hold_right)
{
    if (a->movie_back) {   // FUN_00404df0 caso 0x32: después de FUN_00403880, FUN_00402ba0(pista elegida)
        a->movie_back = 0;
        snd_bgm_play(track_bgm_id(a->bgm_idx));
    }
    if (a->fade_in > 0) {
        a->fade_in--;
        return 0;
    }

    // Saliendo al título (caso 5)
    if (a->state == 5) {
        a->t += 2;
        if (a->t > 0x7f) return 1;
        return 0;
    }

    // Animaciones y control del visor de CG (casos 200, 201, 210..213, 220)
    if (a->state == 200) {
        a->t++;
        if (a->t > 0x1f) { a->t = 0; a->state = 0xc9; }
        return 0;
    }
    if (a->state == 0xc9) {
        a->t++;
        if (a->t > 0x0f) {
            if (a->view_var == 0) {
                a->t = 0;
                const AlbCg *c = &a->cg[0];
                a->cg_w = c->n > 0 ? c->w[0] : 1280;
                a->cg_h = c->n > 0 ? c->h[0] : 720;
                a->scroll_type = (a->cg_w > 1280 ? 2 : 0) + (a->cg_h > 720 ? 1 : 0);
                a->pan_x = a->pan_y = 0;
                a->state = 0xd2 + a->scroll_type;   // 210 normal, 211 alto, 212 ancho, 213 ambos
            } else {
                a->state = 0xd2;
            }
        }
        return 0;
    }
    if (a->state == 0xd3) {   // paneo automático vertical (FUN_00404df0:962-972)
        int diff = a->cg_h - 720;
        int half = diff / 8;
        a->t++;
        if (a->t < half) a->pan_y = -a->t * 8;
        else a->pan_y = (a->t - half) * 8 - diff;
        if (a->t >= half * 2 || in->ok || in->click || in->cancel || in->rclick) {
            if (in->ok || in->click || in->cancel || in->rclick) snd_sys_play(1);
            a->state = 0xd2;
        }
        return 0;
    }
    if (a->state == 0xd4) {   // paneo automático horizontal (FUN_00404df0:973-983)
        int diff = a->cg_w - 1280;
        int half = diff / 8;
        a->t++;
        if (a->t < half) a->pan_x = -a->t * 8;
        else a->pan_x = (a->t - half) * 8 - diff;
        if (a->t >= half * 2 || in->ok || in->click || in->cancel || in->rclick) {
            if (in->ok || in->click || in->cancel || in->rclick) snd_sys_play(1);
            a->state = 0xd2;
        }
        return 0;
    }
    if (a->state == 0xd5) {   // paneo automático en ambos ejes (FUN_00404df0:1012-1041)
        int dx = a->cg_w - 1280, dy = a->cg_h - 720;
        int hx = dx / 8, hy = dy / 8;
        a->t++;
        if (a->t < hx) a->pan_x = -a->t * 8;
        else if (a->t < hx + hy) a->pan_y = (hx - a->t) * 8;
        else if (a->t < hx * 2 + hy) a->pan_x = (a->t - hy - hx) * 8 - dx;
        else a->pan_y = (a->t - hy - hx * 2) * 8 - dy;
        if (a->t >= hx * 2 + hy * 2 || in->ok || in->click || in->cancel || in->rclick) {
            if (in->ok || in->click || in->cancel || in->rclick) snd_sys_play(1);
            a->state = 0xd2;
        }
        return 0;
    }
    if (a->state == 0xd2) {   // vista interactiva del CG
        if (in->cancel || in->rclick) {
            snd_sys_play(2);
            a->t = 0;
            a->state = 0xdc;
            return 0;
        }
        if ((key_space || in->tab) && a->scroll_type > 0) {
            snd_sys_play(1);
            a->fit_mode ^= 1;
            return 0;
        }
        if (in->ok || in->click) {
            snd_sys_play(1);
            const uint8_t *ent = slot_entry(a->page, a->col + a->row * 4);
            int nxt = a->view_var + 1;
            if (ent && nxt < 8 && rd16s(ent + 8 + nxt * 2) != -1) {
                open_variation(a, nxt);
            } else {
                a->t = 0;
                a->state = 0xdc;
            }
            return 0;
        }
        // Paneo manual con flechas (16 px/cuadro en modo 1:1)
        if (a->fit_mode == 0) {
            if ((a->scroll_type == 1 || a->scroll_type == 3)) {
                if (hold_up || in->up) { a->pan_y += 16; if (a->pan_y > 0) a->pan_y = 0; }
                if (hold_down || in->down) { a->pan_y -= 16; if (a->pan_y < 720 - a->cg_h) a->pan_y = 720 - a->cg_h; }
            }
            if ((a->scroll_type == 2 || a->scroll_type == 3)) {
                if (hold_left || in->left) { a->pan_x += 16; if (a->pan_x > 0) a->pan_x = 0; }
                if (hold_right || in->right) { a->pan_x -= 16; if (a->pan_x < 1280 - a->cg_w) a->pan_x = 1280 - a->cg_w; }
            }
        }
        return 0;
    }
    if (a->state == 0xdc) {   // cierre con fundido hacia la grilla (32 cuadros)
        a->t++;
        if (a->t > 0x1f) a->state = 0;
        return 0;
    }

    // Estado 0: grilla de miniaturas
    int cnt = page_count(a->page);
    int hb = exe_hitbox(0x4c8a50u, 30, in->mx, in->my);
    if (hb >= 1 && hb <= 12 && hb - 1 >= cnt) hb = -1;
    a->hover_hb = hb;
    a->pressed_hb = in->held ? hb : -1;

    if (hb == 0) {
        if (a->focus != 0) snd_sys_play(4);
        a->focus = 0;
    } else if (hb >= 1 && hb <= 12) {
        int idx = hb - 1;
        int nc = idx % 4, nr = idx / 4;
        if (a->focus != 1 || a->col != nc || a->row != nr) snd_sys_play(4);
        a->focus = 1;
        a->col = nc;
        a->row = nr;
    } else if (hb >= 13 && hb < 13 + ALB_PAGES) {
        int np = hb - 13;
        if (a->focus != 3 || a->page_focus != np) snd_sys_play(4);
        a->focus = 3;
        a->page_focus = np;
    } else if (hb == 29) {
        if (a->focus != 4) snd_sys_play(4);
        a->focus = 4;
    }

    // Navegación por teclado (0x404df0.c:333-495)
    if (in->up) {
        if (a->focus == 1) {
            snd_sys_play(4);
            if (a->row == 0) a->focus = 0;
            else a->row--;
        } else if (a->focus == 3) {
            snd_sys_play(4);
            a->focus = 1;
        } else if (a->focus == 4) {
            snd_sys_play(4);
            a->focus = 3;
        }
    } else if (in->down) {
        if (a->focus == 0) {
            snd_sys_play(4);
            a->focus = 1;
        } else if (a->focus == 1) {
            snd_sys_play(4);
            if (a->col + (a->row + 1) * 4 < cnt) a->row++;
            else a->focus = 3;
        } else if (a->focus == 3) {
            snd_sys_play(4);
            a->focus = 4;
        }
    } else if (in->left) {
        if (a->focus == 1) {
            int idx = a->col + a->row * 4;
            if (idx > 0) {
                idx--;
                a->col = idx % 4;
                a->row = idx / 4;
                snd_sys_play(4);
            }
        } else if (a->focus == 3) {
            snd_sys_play(4);
            a->page_focus = (a->page_focus + ALB_PAGES - 1) % ALB_PAGES;
        }
    } else if (in->right) {
        if (a->focus == 1) {
            int idx = a->col + a->row * 4;
            if (idx + 1 < cnt) {
                idx++;
                a->col = idx % 4;
                a->row = idx / 4;
                snd_sys_play(4);
            }
        } else if (a->focus == 3) {
            snd_sys_play(4);
            a->page_focus = (a->page_focus + 1) % ALB_PAGES;
        }
    } else if (in->pgup || in->wheel > 0) {
        snd_sys_play(4);
        a->page = (a->page + ALB_PAGES - 1) % ALB_PAGES;
        a->page_focus = a->page;
        clamp_grid_cursor(a);
    } else if (in->pgdn || in->wheel < 0) {
        snd_sys_play(4);
        a->page = (a->page + 1) % ALB_PAGES;
        a->page_focus = a->page;
        clamp_grid_cursor(a);
    } else if (in->ok || (in->click && hb >= 0)) {
        if (a->focus == 0) {
            snd_sys_play(1);
            cycle_bgm(a, sd, 1);
            snd_bgm_play(track_bgm_id(a->bgm_idx));
        } else if (a->focus == 1) {
            const uint8_t *ent = slot_entry(a->page, a->col + a->row * 4);
            if (ent && slot_unlocked(ent, sd) && ent[2] == 4) {
                // FUN_00404df0 (0x405926): tipo 4 = video rd16(+6) de FUN_00403880; corta la música (402c10)
                snd_bgm_play(-1);
                a->movie = 1 + rd16s(ent + 6);
            } else if (ent && slot_unlocked(ent, sd)) {
                snd_sys_play(1);
                open_variation(a, 0);
            } else {
                snd_sys_play(2);
            }
        } else if (a->focus == 3) {
            snd_sys_play(1);
            a->page = a->page_focus;
            clamp_grid_cursor(a);
        } else if (a->focus == 4) {
            snd_sys_play(2);
            a->t = 0;
            a->state = 5;
        }
    } else if (in->cancel || in->rclick) {
        snd_sys_play(2);
        a->t = 0;
        a->state = 5;
    }
    return 0;
}

// Dibuja un AlbCg según FUN_004049f0: anchored=0 centrado/ajustado, anchored=1 escalado desde la miniatura o 1:1 con paneo
static void draw_cg_buf(const Album *a, int buf_idx, int anchored, int alpha128, float scale)
{
    const AlbCg *c = &a->cg[buf_idx & 1];
    if (!c->n || alpha128 <= 0) return;
    if (alpha128 > 128) alpha128 = 128;
    float fa = (float)alpha128 / 128.0f;

    float base_x = 0.0f, base_y = 0.0f, piv_x = 0.0f, piv_y = 0.0f;
    if (!anchored) {
        // Modo ajustado a pantalla: centrar en 1280x720
        float sw = (float)c->w[0] * scale;
        float sh = (float)c->h[0] * scale;
        base_x = (1280.0f - sw) * 0.5f;
        base_y = (720.0f - sh) * 0.5f;
        for (int i = 0; i < c->n; i++) {
            SDL_FRect dst = {
                base_x + (float)c->ox[i] * scale + D3D_OFS,
                base_y + (float)c->oy[i] * scale + D3D_OFS,
                (float)c->w[i] * scale,
                (float)c->h[i] * scale
            };
            SDL_SetTextureAlphaModFloat(c->tex[i], fa);
            nitido_imagen(dst.x, dst.y, dst.w, dst.h);
            SDL_RenderTexture(a->ren, c->tex[i], NULL, &dst);
        }
        return;
    }

    int tx, ty;
    thumb_pos(a->col + a->row * 4, &tx, &ty);
    piv_x = (float)(tx + 0x84);
    piv_y = (float)(ty + 0x50);
    base_x = (float)a->pan_x;
    base_y = (float)a->pan_y;
    for (int i = 0; i < c->n; i++) {
        float x0 = (base_x + (float)c->ox[i] - piv_x) * scale + piv_x;
        float y0 = (base_y + (float)c->oy[i] - piv_y) * scale + piv_y;
        SDL_FRect dst = {x0 + D3D_OFS, y0 + D3D_OFS, (float)c->w[i] * scale, (float)c->h[i] * scale};
        SDL_SetTextureAlphaModFloat(c->tex[i], fa);
        nitido_imagen(dst.x, dst.y, dst.w, dst.h);
        SDL_RenderTexture(a->ren, c->tex[i], NULL, &dst);
    }
}

void album_draw(const Album *a, Sheet *sys0, const uint8_t *sd, const SlDrawCb *cb)
{
    Sheet *sh = (Sheet *)&a->sh;
    Sheet *th = (Sheet *)&a->thumbs;

    // Fondo de la grilla (sys.cpk #6[1], 0x67c100c)
    sheet_quad(sh, 1, 0, 0, 1, 0, NULL);

    // Barra de BGM arriba a la derecha (tex 24 en (774, 26)) + "♪<nombre>" en (784, 36)
    int bgm_btn = (a->pressed_hb == 0) ? 20024 : (a->focus == 0 || a->hover_hb == 0 ? 24 : 10024);
    sheet_quad(sh, bgm_btn, 774, 26, 1, 0, NULL);
    const char *bnm = exe_str_table(0x4c8968u, track_bgm_id(a->bgm_idx));
    if (bnm && cb->text_line) {
        char line[256];
        snprintf(line, sizeof line, "\x81\xf4%s", bnm);   // 0x81 0xf4 = ♪ en Shift-JIS (0x404df0.c:1098)
        const uint8_t white[4] = {255, 255, 255, 255};
        cb->text_line(line, 784.0f, 36.0f, 0.6666667f, 14.0f, white);
    }

    // Grilla de miniaturas de la página actual (FUN_00404df0:1155-1180)
    int cnt = page_count(a->page);
    for (int i = 0; i < cnt; i++) {
        int x, y;
        thumb_pos(i, &x, &y);
        sheet_quad(sh, 2, (float)x, (float)y, 1, 0, NULL);   // marco (tex 2)
        const uint8_t *ent = slot_entry(a->page, i);
        if (ent && slot_unlocked(ent, sd)) {
            int tid = rd16s(ent);
            sheet_quad(th, tid, (float)(x + 12), (float)(y + 12), 1, 0, NULL);   // miniatura en +12,+12
        }
    }
    // Cursor de selección sobre la grilla (tex 3)
    if (a->focus == 1 && a->col + a->row * 4 < cnt) {
        int x, y;
        thumb_pos(a->col + a->row * 4, &x, &y);
        sheet_quad(sh, 3, (float)x, (float)y, 1, 0, NULL);
    }

    // 16 pestañas de página abajo (tex 6..21 en x = 64 + p*72, y = 620) + marcador activo (tex 22)
    for (int p = 0; p < ALB_PAGES; p++) {
        float px = (float)(64 + p * 72);
        int base = 6 + p;
        int id = 30000 + base;
        if (p == a->page) id = base;
        else if (a->pressed_hb == 13 + p) id = 20000 + base;
        else if (a->hover_hb == 13 + p || (a->focus == 3 && a->page_focus == p)) id = 10000 + base;
        sheet_quad(sh, id, px, 620.0f, 1, 0, NULL);
        if (p == a->page) sheet_quad(sh, 22, px, 620.0f, 1, 0, NULL);
    }

    // Botón BACK (FUN_00410f30)
    int bid = (a->pressed_hb == 29) ? 20141 : (a->focus == 4 || a->hover_hb == 29 ? 141 : 140);
    sheet_quad(sys0, bid, 1136, 684, 1, 0, NULL);

    // Visor de CG a pantalla completa encima de la grilla (casos 200..220)
    if (a->state >= 200) {
        float sc = a->fit_mode ? fit_scale(a) : 1.0f;
        int cur = a->view_var & 1;
        int prev = (a->view_var - 1) & 1;
        if (a->state == 200) {
            if (a->view_var > 0) {
                if (a->fit_mode) ui_fade(255);
                draw_cg_buf(a, prev, !a->fit_mode, 128, sc);
                draw_cg_buf(a, cur, !a->fit_mode, a->t * 4, sc);
            } else {
                float z = (float)a->t * 0.875f / 32.0f + 0.125f;
                draw_cg_buf(a, cur, 1, a->t * 4, z);
            }
        } else if (a->state == 0xc9) {
            if (a->fit_mode) ui_fade(255);
            if (a->view_var > 0) draw_cg_buf(a, prev, !a->fit_mode, (16 - a->t) * 8, sc);
            draw_cg_buf(a, cur, !a->fit_mode, 128, sc);
        } else if (a->state >= 0xd2 && a->state <= 0xd5) {
            if (a->fit_mode) ui_fade(255);
            draw_cg_buf(a, cur, !a->fit_mode, 128, sc);
        } else if (a->state == 0xdc) {
            int al = (32 - a->t) * 4;
            if (a->fit_mode) ui_fade((al * 255) / 128);
            draw_cg_buf(a, cur, !a->fit_mode, al, sc);
        }
    }

    if (a->fade_in > 0) ui_fade((a->fade_in * 255) / 64);
    if (a->state == 5) ui_fade((a->t * 255) / 128);
}
