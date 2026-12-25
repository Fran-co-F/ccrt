#include "backlog.h"
#include "cadena.h"
#include "componer.h"
#include "exe.h"
#include "fuentes.h"
#include "save.h"
#include "snd.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HIT_BACKLOG    0x4c93c8u   // 24 hitboxes: 0..9 voz, 10..19 líneas, 20 arriba, 21 barra, 22 abajo, 23 BACK
#define HIT_YESNO      0x4c9ef4u   // 2 hitboxes: 0 Sí, 1 No
#define STR_JUMP_CONF  0x4c4510u   // FUN_0041f5b0(0x31, &DAT_004c4510, 0, ...)
#define STR_SCENE_FMT  0x4c442cu   // "SCENE：%s" (FUN_00422ef0)

static int is_lead(uint8_t c) { return (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc); }

// Un texto con UTF-8, al ancho de 60 bytes: componer.c dice en qué renglón cae cada letra
typedef struct { int n, r; float alto; uint8_t *renglon; int cap; } EnRenglon;
static void anotar(void *u, const Puesta *p)
{
    EnRenglon *e = u;
    int r = (int)(p->y / e->alto + 0.5f);
    for (; e->n <= p->n && e->n < e->cap; e->n++) e->renglon[e->n] = (uint8_t)(r > 255 ? 255 : r);
}

static int wrap_libre(const char *s, char out[][sizeof((BlLine *)0)->sjis], int max_out)
{
    static uint8_t renglon[4096];
    EnRenglon e = {.alto = 10, .renglon = renglon, .cap = sizeof renglon};
    Pluma p = {0};
    componer(s, &(Caja){.ancho = 60 * 18, .e = 0.85714287f, .alto = 10}, &p, anotar, &e);
    Cadena c = cad_abrir(s);
    CadLetra l;
    int n = 0, k = 0, r = -1;
    size_t len = 0;
    bool utf8 = false;
    while (cad_letra(&c, &l) && n <= max_out) {
        if (l.u == '\n') continue;
        bool cuenta = !(l.utf8 && cad_marca(l.u)) && !cad_invisible(l.u);
        int de = cuenta && k < e.n ? renglon[k] : r < 0 ? 0 : r;
        k += cuenta;
        if (de != r) {
            if (r >= 0 && len) { cad_cerrar(out[n++], sizeof out[0]); }
            if (n == max_out) return n;
            r = de;
            len = 0;
            utf8 = false;
        }
        if (len + l.n + 3 >= sizeof out[0]) continue;
        if (l.utf8 != utf8) { out[n][len++] = (char)CAD_MARCA; utf8 = l.utf8; }
        memcpy(out[n] + len, l.b, l.n);
        len += l.n;
        out[n][len] = 0;
    }
    if (len && n < max_out) cad_cerrar(out[n++], sizeof out[0]);
    if (!n && max_out > 0) out[0][0] = 0;
    return n;
}

// Parte una entrada Shift-JIS en líneas de hasta 60 bytes (30 caracteres de ancho completo),
// respetando "%N" y caracteres de 2 bytes (FUN_0040df50).
static int wrap_entry(const char *sjis, char out[][sizeof((BlLine *)0)->sjis], int max_out)
{
    if (cad_libre(sjis)) return wrap_libre(sjis, out, max_out);
    int n = 0;
    const uint8_t *p = (const uint8_t *)sjis;
    while (*p && n < max_out) {
        int col = 0, len = 0;
        while (*p && len < 90) {
            if (p[0] == '%' && (p[1] == 'N' || p[1] == 'n')) {
                p += 2;
                break;
            }
            if (p[0] == '\n') {
                p++;
                break;
            }
            int cl = (is_lead(p[0]) && p[1]) ? 2 : 1;
            if (col > 0 && col + cl > 60) break;
            memcpy(out[n] + len, p, (size_t)cl);
            len += cl;
            col += cl;
            p += cl;
        }
        out[n][len] = 0;
        if (len > 0) n++;
    }
    if (n == 0 && max_out > 0) {
        out[0][0] = 0;
        return 0;
    }
    return n;
}

// FUN_00422ef0: arma la lista visual desde la entrada más nueva hacia atrás
void backlog_open(Backlog *bl, const Vm *vm)
{
    BlLine *buf = bl->lines;
    memset(bl, 0, sizeof *bl);
    if (!buf) buf = calloc(BL_MAX_LINES, sizeof *buf);
    bl->lines = buf;
    bl->hover = bl->pressed = bl->playing_entry = -1;
    if (!bl->lines || !vm->log || vm->log_n <= 0) return;

    const char *scene_fmt = exe_str(STR_SCENE_FMT);
    if (!scene_fmt) scene_fmt = "SCENE:%s";

    static char wrapped[32][sizeof((BlLine *)0)->sjis];
    char formatted[600];
    for (int k = 0; k < vm->log_n && bl->nlines < BL_MAX_LINES; k++) {
        int idx = (vm->log_head + vm->log_n - 1 - k + VM_LOG) % VM_LOG;
        const VmLog *e = &vm->log[idx];
        const char *src = e->sjis;
        if (e->type == 0x14) {
            snprintf(formatted, sizeof formatted, scene_fmt, e->sjis);
            src = formatted;
        }
        int nl = wrap_entry(src, wrapped, 32);
        // Orden de abajo (más nuevo) hacia arriba: la última sublínea de la entrada va más abajo
        for (int j = nl - 1; j >= 0 && bl->nlines < BL_MAX_LINES; j--) {
            BlLine *ln = &bl->lines[bl->nlines++];
            ln->entry_idx = idx;
            ln->is_first = (j == 0);
            snprintf(ln->sjis, sizeof ln->sjis, "%s", wrapped[j]);
        }
    }
}

void backlog_close(Backlog *bl)
{
    free(bl->lines);
    bl->lines = NULL;
    bl->nlines = 0;
}

static int max_scroll(const Backlog *bl) { return bl->nlines > 10 ? bl->nlines - 10 : 0; }

static const VmLog *line_entry(const Backlog *bl, const Vm *vm, int vis_row)
{
    int idx = bl->scroll + vis_row;
    if (idx < 0 || idx >= bl->nlines || !vm->log) return NULL;
    return &vm->log[bl->lines[idx].entry_idx];
}

static void play_entry_voice(Backlog *bl, const Vm *vm, int vis_row)
{
    int idx = bl->scroll + vis_row;
    if (idx < 0 || idx >= bl->nlines || !vm->log) return;
    int eidx = bl->lines[idx].entry_idx;
    const VmLog *e = &vm->log[eidx];
    if (e->voice >= 0) {
        snd_voice_play(e->voice);
        bl->playing_entry = eidx;
    }
}

static void start_jump(Backlog *bl, const VmLog *e)
{
    memcpy(bl->jump_slot, e->slot900, VM_SLOT_SIZE);
    snd_voice_play(-1);
    snd_se_stop_all();
    snd_bgm_play(-1);
    bl->confirm = 0;
    bl->fading = 1;
    bl->fade_t = 0;
}

static int hit_backlog(float mx, float my)
{
    if (mx < 0 || my < 0) return -1;
    int h = exe_hitbox(HIT_BACKLOG, 24, mx, my);
    if (h >= 0) return h;
    // Respaldo con las coordenadas exactas de 0x4c93c8 si cc.exe no está cargado
    if (mx >= 1136 && mx < 1264 && my >= 684 && my < 716) return 23;
    if (mx >= 1221 && mx < 1237) {
        if (my >= 287 && my < 311) return 20;
        if (my >= 312 && my < 650) return 21;
        if (my >= 651 && my < 675) return 22;
    }
    if (mx >= 54 && mx < 1202 && my >= 293 && my < 673) {
        int r = (673 - 1 - (int)my) / 38;
        if (r >= 0 && r < 10) return mx < 88 ? r : 10 + r;
    }
    return -1;
}

int backlog_frame(Backlog *bl, const UiInput *in, const Vm *vm, int key_b, int key_v)
{
    if (bl->playing_entry >= 0 && !snd_voice_playing()) bl->playing_entry = -1;

    if (bl->fading) {
        bl->fade_t += 8;
        if (bl->fade_t >= 0x80) {
            bl->fade_t = 0x80;
            return BL_ACT_JUMP;
        }
        return BL_ACT_NONE;
    }

    // Cuadro de confirmación Sí/No (DAT_0681a86c == 1)
    if (bl->confirm) {
        int yh = exe_hitbox(HIT_YESNO, 2, in->mx, in->my);
        if (yh >= 0 && bl->confirm_sel != yh + 1) {
            snd_sys_play(4);
            bl->confirm_sel = yh + 1;
        }
        if (in->left || in->right) {
            snd_sys_play(4);
            bl->confirm_sel = bl->confirm_sel == 1 ? 2 : 1;
        }
        if (in->cancel || in->rclick) {
            snd_sys_play(2);
            bl->confirm = 0;
            return BL_ACT_NONE;
        }
        if (in->ok || (in->click && yh >= 0)) {
            int sel = (in->click && yh >= 0) ? yh + 1 : bl->confirm_sel;
            if (sel == 1) {
                snd_sys_play(1);
                const VmLog *e = line_entry(bl, vm, bl->row);
                if (e && e->has_slot) start_jump(bl, e);
                else bl->confirm = 0;
            } else {
                snd_sys_play(2);
                bl->confirm = 0;
            }
        }
        return BL_ACT_NONE;
    }

    int ms = max_scroll(bl);
    int vis = bl->nlines < 10 ? bl->nlines : 10;
    int h = hit_backlog(in->mx, in->my);
    bl->hover = h;
    bl->pressed = in->held ? h : -1;

    // Arrastrar barra de desplazamiento (hitbox 21: y = 312..650)
    if (!in->held) bl->dragging = 0;
    if (in->held && h == 21 && ms > 0) bl->dragging = 1;
    if (bl->dragging && ms > 0) {
        float frac = (in->my - 312.0f) / 306.0f;
        if (frac < 0.0f) frac = 0.0f;
        if (frac > 1.0f) frac = 1.0f;
        // Arriba (frac=0) = más viejo (scroll=ms); abajo (frac=1) = más nuevo (scroll=0)
        bl->scroll = ms - (int)lroundf(frac * (float)ms);
        if (bl->scroll < 0) bl->scroll = 0;
        if (bl->scroll > ms) bl->scroll = ms;
        return BL_ACT_NONE;
    }

    // Mouse sobre líneas o BACK
    if (h >= 0 && h < 20) {
        int r = h >= 10 ? h - 10 : h;
        if (r < vis && (bl->on_back || bl->row != r)) {
            snd_sys_play(4);
            bl->row = r;
            bl->on_back = 0;
        }
    } else if (h == 23 && !bl->on_back) {
        snd_sys_play(4);
        bl->on_back = 1;
    }

    // Rueda del mouse: arriba (>0) va hacia entradas más viejas (+scroll), abajo (<0) hacia más nuevas (-scroll)
    if (in->wheel > 0 && ms > 0) {
        if (bl->scroll < ms) {
            bl->scroll += 2;
            if (bl->scroll > ms) bl->scroll = ms;
        }
    } else if (in->wheel < 0) {
        if (bl->scroll > 0) {
            bl->scroll -= 2;
            if (bl->scroll < 0) bl->scroll = 0;
        } else {
            snd_sys_play(2);
            snd_voice_play(-1);
            return BL_ACT_CLOSE;
        }
    }

    // Flechas arriba/abajo y PgUp/PgDn (0x430a30.c:3500-3548)
    if (in->up) {
        if (bl->on_back) {
            bl->on_back = 0;
            bl->row = 0;
            snd_sys_play(4);
        } else if (bl->row + 1 < vis) {
            bl->row++;
            snd_sys_play(4);
        } else if (bl->scroll < ms) {
            bl->scroll++;
            snd_sys_play(4);
        }
    } else if (in->down) {
        if (!bl->on_back) {
            if (bl->row > 0) {
                bl->row--;
                snd_sys_play(4);
            } else if (bl->scroll > 0) {
                bl->scroll--;
                snd_sys_play(4);
            } else {
                bl->on_back = 1;
                snd_sys_play(4);
            }
        }
    } else if (in->pgup) {
        bl->on_back = 0;
        if (bl->scroll < ms) {
            bl->scroll += 10;
            if (bl->scroll > ms) bl->scroll = ms;
            snd_sys_play(4);
        } else if (vis > 0 && bl->row != vis - 1) {
            bl->row = vis - 1;
            snd_sys_play(4);
        }
    } else if (in->pgdn) {
        bl->on_back = 0;
        if (bl->scroll > 0) {
            bl->scroll -= 10;
            if (bl->scroll < 0) bl->scroll = 0;
            snd_sys_play(4);
        } else if (bl->row != 0) {
            bl->row = 0;
            snd_sys_play(4);
        }
    }

    // Flechas de la barra de desplazamiento (hitboxes 20 y 22)
    if (in->click && h == 20 && bl->scroll < ms) {
        bl->scroll++;
        snd_sys_play(4);
        return BL_ACT_NONE;
    }
    if (in->click && h == 22 && bl->scroll > 0) {
        bl->scroll--;
        snd_sys_play(4);
        return BL_ACT_NONE;
    }

    // Reproducir voz (clic en ícono 0..9 o tecla V)
    if (key_v && !bl->on_back) {
        play_entry_voice(bl, vm, bl->row);
        return BL_ACT_NONE;
    }
    if (in->click && h >= 0 && h < 10 && h < vis) {
        bl->row = h;
        bl->on_back = 0;
        play_entry_voice(bl, vm, h);
        return BL_ACT_NONE;
    }

    // Cerrar: clic derecho, Backspace, tecla B, clic en BACK o Enter en BACK
    if (in->cancel || in->rclick || key_b || (in->click && h == 23) || (in->ok && bl->on_back)) {
        snd_sys_play(2);
        snd_voice_play(-1);
        return BL_ACT_CLOSE;
    }

    // Saltar a la línea elegida (0x430a30.c:3598-3655): clic en fila 10..19 o Enter
    if ((in->click && h >= 10 && h < 20 && h - 10 < vis) || (in->ok && !bl->on_back && vis > 0)) {
        if (in->click && h >= 10 && h < 20) bl->row = h - 10;
        const VmLog *e = line_entry(bl, vm, bl->row);
        if (e && e->has_slot) {
            snd_sys_play(1);
            int ask = vm->sd ? (sd_rd32(vm->sd + SD_JUMP_CONFIRM) != 0) : 1;
            if (ask) {
                bl->confirm = 1;
                bl->confirm_sel = 1;
            } else {
                start_jump(bl, e);
            }
        }
    }
    return BL_ACT_NONE;
}

void backlog_draw(const Backlog *bl, Sheet *sys0, const Vm *vm, const SlDrawCb *cb, int anim_clock)
{
    // Fondo del backlog: sys0 tex 26 (0x67c2a58 en cc.asm:62194)
    sheet_quad(sys0, 26, 0, 0, 1, 0, NULL);

    // Miniatura (FUN_0041e120: 320x180 en (64, 90)) y vista previa (560, 158) / (560, 196)
    const VmLog *sel = (!bl->on_back && bl->nlines > 0) ? line_entry(bl, vm, bl->row) : NULL;
    if (sel) {
        if (sel->has_slot && cb->thumb) cb->thumb(sel->slot900, 64, 90, 320, 180);
        static const uint8_t white[4] = {255, 255, 255, 255};
        if (sel->scene_title >= 0) {
            const char *sc = exe_str_table(0x4c82c8, sel->scene_title);
            if (sc) cb->text_line(sc, 560.0f, 158.0f, 0.8095238f, 17.0f, white);
        }
        cb->text_box(sel->sjis, 560.0f, 196.0f, 660.0f, 80.0f, 0.8095238f, 17.0f, 34.0f, white);
    }

    // Barra de selección pulsante (cc.asm:62129-62171): rect (51, 635 - row*38, 1152, 38)
    if (!bl->on_back && bl->nlines > 0) {
        float ang = (float)((anim_clock * 5) % 360) * (float)(M_PI / 180.0);
        int a = (int)lroundf(128.0f + 32.0f * sinf(ang));
        if (a < 0) a = 0;
        if (a > 255) a = 255;
        ui_rect_rgba(51.0f, (float)(635 - bl->row * 38), 1152.0f, 38.0f, 0, 0, 0, (uint8_t)a);
    }

    // Líneas visibles recortadas en (0, 293, 1280, 380) (cc.asm:62002-62006)
    bool libre = false;   // las letras de un mod salen un poco de su renglón: acentos y colas
    for (int r = 0; r < 10 && bl->scroll + r < bl->nlines; r++) libre |= cad_libre(bl->lines[bl->scroll + r].sjis);
    if (libre) ui_clip(0, 285, 1280, 396);
    else ui_clip(0, 293, 1280, 380);
    for (int r = 0; r < 10; r++) {
        int li = bl->scroll + r;
        if (li >= bl->nlines) break;
        const BlLine *ln = &bl->lines[li];
        const VmLog *e = &vm->log[ln->entry_idx];
        float y = (float)(635 - r * 38);
        // Colores de 0x430a30.c:3843-3856 (en memoria [A,R,G,B])
        uint8_t col[4] = {255, 255, 255, 255};
        if (e->type == 2) { col[0] = 255; col[1] = 255; col[2] = 192; }         // 0xc0ffffff: voz
        else if (e->type == 10) { col[0] = 255; col[1] = 192; col[2] = 255; }   // 0xffc0ffff: elección
        else if (e->type == 0x14) { col[0] = 192; col[1] = 255; col[2] = 255; } // 0xffffc0ff: escena
        cb->text_line(ln->sjis, 91.0f, y, 0.85714287f, 18.0f, col);

        // Ícono de voz (cc.asm:61950-61989): sys0 tex 27/28/20028 en (55, y + 3)
        if (ln->is_first && e->voice >= 0) {
            int vid = 27;
            if (bl->playing_entry == ln->entry_idx || bl->pressed == r) vid = 20028;
            else if (bl->hover == r) vid = 28;
            sheet_quad(sys0, vid, 55.0f, y + 3.0f, 1, 0, NULL);
        }
    }
    ui_unclip();

    // Barra de desplazamiento (cc.asm:62028-62125): tex 29 pulgar, 30 arriba (287), 31 abajo (651) en x=1221
    int ms = max_scroll(bl);
    if (ms > 0) {
        int ty = 0x138 + ((ms - bl->scroll) * 0x132) / ms;
        int tid = (bl->pressed == 21 || bl->dragging) ? 20029 : bl->hover == 21 ? 29 : 10029;
        sheet_quad(sys0, tid, 1221.0f, (float)ty, 1, 0, NULL);
        if (bl->scroll < ms) {
            int uid = bl->pressed == 20 ? 20030 : bl->hover == 20 ? 30 : 10030;
            sheet_quad(sys0, uid, 1221.0f, 287.0f, 1, 0, NULL);
        }
        if (bl->scroll > 0) {
            int did = bl->pressed == 22 ? 20031 : bl->hover == 22 ? 31 : 10031;
            sheet_quad(sys0, did, 1221.0f, 651.0f, 1, 0, NULL);
        }
    }

    // Botón BACK (hitbox 23 en 0x4c93c8)
    int bid = bl->pressed == 23 ? 20141 : (bl->hover == 23 || bl->on_back) ? 141 : 140;
    sheet_quad(sys0, bid, 1136.0f, 684.0f, 1, 0, NULL);

    if (bl->confirm) {
        const char *msg = exe_str(STR_JUMP_CONF);
        ui_dialog_draw(sys0, msg, NULL, NULL, bl->confirm_sel, cb->text_line);
    }
    if (bl->fading) ui_fade((bl->fade_t * 255) >> 7);
}
