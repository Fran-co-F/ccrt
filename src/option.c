// Pantalla de configuración OPTION: FUN_00412ca0 (lógica), FUN_00412340 (marco/pestañas/botones),
// FUN_004126b0 (ítems/barras/descripciones), FUN_00412c60 (restablecer pestaña) y FUN_0043aba0 (mapa a savedata.bin).
#include "option.h"

#include <math.h>
#include <string.h>

#include "exe.h"
#include "propias.h"
#include "save.h"
#include "snd.h"

#define OPT_TABS_VA   0x4c8798u   // 3 pares (uint32 items_va, int32 count)
#define OPT_DESCS_VA  0x4c84a0u   // tabla de punteros a descripciones Shift-JIS
#define HIT_OPTION    0x4c97d8u   // 42 hitboxes (0x2a)
#define HIT_YESNO     0x4c9ef4u   // 2 hitboxes (Sí / No)
#define STR_RESET_TAB 0x4c3af0u   // FUN_00412ca0 caso 0x14 (cc.asm:0x4139c8)
#define STR_RESET_ALL 0x4c3b28u   // FUN_00412ca0 caso 0x15 (cc.asm:0x4139dc)

typedef struct {
    int32_t type;       // +0x00: 0/4/5/6 barra deslizable, 1 interruptor de 2 opciones, 3 deshabilitado
    int16_t x, y;       // +0x04, +0x06
    int32_t label_tex;  // +0x08: textura de etiqueta en sys4 (+1 seleccionada)
    uint32_t var_va;    // +0x0c: dirección global en cc.exe
    int32_t p10;        // +0x10: slider bar_tex / toggle opt0_tex
    int32_t p14;        // +0x14: slider step (con signo) / toggle opt1_tex
    int32_t v0, v1;     // +0x18, +0x1c: rango (slider) o valores (toggle)
    int32_t def_val;    // +0x20: valor por defecto (FUN_00412c60)
    int32_t desc_idx;   // +0x24: índice en OPT_DESCS_VA
} OptItem;

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

// Mapa exacto de variables globales de cc.exe a desplazamientos de savedata.bin (FUN_0043aba0)
static int va_to_sd(uint32_t va)
{
    if (va >= 0x6981ba8u && va <= 0x6981be4u && ((va - 0x6981ba8u) & 3u) == 0)
        return 0x14 + (int)(va - 0x6981ba8u);
    switch (va) {
    case 0x69822f8u: return 0x08;   // SD_TEXT_SPEED
    case 0x6981becu: return 0x0c;   // SD_OPACITY
    case 0x6981be8u: return 0x10;
    case 0x6981b9cu: return 0x54;   // SD_VOL_VOICE
    case 0x6981b98u: return 0x58;   // SD_VOL_BGM
    case 0x6981b90u: return 0x5c;   // SD_VOL_SE
    case 0x6981b80u: return 0x60;   // SD_VOL_SYS
    case 0x6981b20u: return 0x64;
    case 0x6981b1cu: return 0x68;
    case 0x6981b10u: return 0x6c;
    case 0x6981b08u: return 0x70;
    case 0x6981afcu: return 0x74;   // SD_VOICE_SYNC
    case 0x6981ba4u: return 0x78;
    case 0x6981af8u: return 0x7c;
    case 0x6981af4u: return 0x80;   // SD_CHOICE_COLOR
    case 0x6981af0u: return 0x84;
    case 0x6981aecu: return 0x88;   // SD_AUTOSAVE
    case 0x6981ad4u: return 0x8c;
    case 0x681a80cu: return 0x90;
    case 0x681a808u: return 0x94;
    case 0x681a804u: return 0x98;   // SD_SCENE_NAME
    case 0x6981accu: return 0x9c;
    case 0x6981ac8u: return 0xa0;
    case 0x67cfbdcu: return 0xa4;   // SD_SL_DISP
    case 0x681a6d8u: return 0xa8;
    case 0x681a68cu: return 0xac;
    case 0x681a5b0u: return 0xb0;
    case 0x681a5acu: return 0xb4;
    case 0x6982b88u: return 0xb8;
    case 0x681a5a4u: return 0xbc;
    case 0x6984ca0u: return 0xc0;
    case 0x67d6214u: return 0xc4;   // SD_SL_CONFIRM
    case 0x67d5e8cu: return 0xc8;
    case 0x67d53fcu: return 0xcc;
    case 0x67d5074u: return 0xd0;
    }
    return -1;
}

static int is_slider(int type) { return type == 0 || type == 4 || type == 5 || type == 6; }

static int tab_info(int tab, uint32_t *items_va)
{
    if (tab < 0 || tab >= 3) return 0;
    const uint8_t *p = exe_ptr(OPT_TABS_VA + (uint32_t)tab * 8, 8);
    if (!p) return 0;
    if (items_va) *items_va = le32(p);
    int n = (int32_t)le32(p + 4);
    if (n < 0) n = 0;
    if (n > 9) n = 9;
    return n;
}

static int read_item(int tab, int i, OptItem *it)
{
    uint32_t va = 0;
    int n = tab_info(tab, &va);
    if (i < 0 || i >= n) return 0;
    const uint8_t *p = exe_ptr(va + (uint32_t)i * 0x28u, 0x28);
    if (!p) return 0;
    it->type = (int32_t)le32(p + 0x00);
    it->x = (int16_t)le16(p + 0x04);
    it->y = (int16_t)le16(p + 0x06);
    it->label_tex = (int32_t)le32(p + 0x08);
    it->var_va = le32(p + 0x0c);
    it->p10 = (int32_t)le32(p + 0x10);
    it->p14 = (int32_t)le32(p + 0x14);
    it->v0 = (int32_t)le32(p + 0x18);
    it->v1 = (int32_t)le32(p + 0x1c);
    it->def_val = (int32_t)le32(p + 0x20);
    it->desc_idx = (int32_t)le32(p + 0x24);
    return 1;
}

static int32_t item_get(const OptItem *it)
{
    int off = va_to_sd(it->var_va);
    if (off < 0) return it->def_val;
    return (int32_t)sd_rd32(sd_data() + off);
}

static void item_set(const OptItem *it, int32_t v)
{
    int off = va_to_sd(it->var_va);
    if (off < 0) return;
    sd_wr32(sd_data() + off, (uint32_t)v);
}

// FUN_00412c60: restablecer todos los ítems de una pestaña a sus valores por defecto (+0x20)
static void reset_tab(int tab)
{
    int n = tab_info(tab, NULL);
    for (int i = 0; i < n; i++) {
        OptItem it;
        if (read_item(tab, i, &it)) item_set(&it, it.def_val);
    }
}

void option_apply(Vm *vm)
{
    const uint8_t *sd = sd_data();
    snd_set_volumes((int)sd_rd32(sd + SD_VOL_VOICE), (int)sd_rd32(sd + SD_VOL_BGM),
                    (int)sd_rd32(sd + SD_VOL_SE), (int)sd_rd32(sd + SD_VOL_SYS));
    if (vm) {
        vm->text_speed = (int)sd_rd32(sd + SD_TEXT_SPEED);
        vm->win_opacity = (int)sd_rd32(sd + SD_OPACITY);
        vm->voice_sync = (int)sd_rd32(sd + SD_VOICE_SYNC);
    }
}

// FUN_00412140: qué hitboxes de 0x4c97d8 están activas para la pestaña actual
static int hitbox_enabled(int tab, int h)
{
    if (h < 0 || h >= 0x2a) return 0;
    if (h < 6) return 1;
    int n = tab_info(tab, NULL);
    if (h >= 6 && h < 0x18) {
        int i = (h - 6) / 2;
        OptItem it;
        return i < n && read_item(tab, i, &it) && it.type == 1;
    }
    if (h >= 0x18 && h < 0x21) {
        int i = h - 0x18;
        OptItem it;
        return i < n && read_item(tab, i, &it) && is_slider(it.type);
    }
    int i = h - 0x21;
    return i >= 0 && i < n;
}

// Botón de la página de ccrt (no está en el original): sigue la fila de los de reiniciar, a la misma distancia
#define H_CCRT 0x2a
#define CCRT_X 780
#define CCRT_Y 672
static int con_ccrt;
void option_boton_ccrt(int si) { con_ccrt = si; }

static int option_hitbox(int tab, float mx, float my)
{
    for (int h = 0; h < 0x2a; h++) {
        if (!hitbox_enabled(tab, h)) continue;
        if (exe_hitbox_at(HIT_OPTION, h, mx, my)) return h;
    }
    if (con_ccrt && mx >= CCRT_X && mx < CCRT_X + 272 && my >= CCRT_Y && my < CCRT_Y + 40) return H_CCRT;
    return -1;
}

int option_open(Option *opt, int from_title)
{
    memset(opt, 0, sizeof *opt);
    if (sheet_load(&opt->sh, 4)) return -1;
    opt->from_title = from_title;
    opt->dragging = -1;
    opt->hover = opt->pressed = -1;
    return 0;
}

void option_close(Option *opt)
{
    if (opt->sh.n) sheet_free(&opt->sh);
    sd_flush();
}

static int confirm_frame(Option *opt, const UiInput *in)
{
    int h = exe_hitbox(HIT_YESNO, 2, in->mx, in->my);
    if (h >= 0) {
        int want = h + 1;
        if (opt->confirm_sel != want) { snd_sys_play(4); opt->confirm_sel = want; }
    }
    if (in->left) {
        if (opt->confirm_sel != 1) snd_sys_play(4);
        opt->confirm_sel = 1;
        return 0;
    }
    if (in->right) {
        if (opt->confirm_sel != 2) snd_sys_play(4);
        opt->confirm_sel = 2;
        return 0;
    }
    if (in->cancel || in->rclick) {
        snd_sys_play(2);
        return 2;
    }
    if (in->ok || (in->click && h >= 0)) {
        if (h >= 0) opt->confirm_sel = h + 1;
        snd_sys_play(opt->confirm_sel == 1 ? 1 : 2);
        return opt->confirm_sel;
    }
    return 0;
}

static void slider_from_mouse(const OptItem *it, float mx, Vm *vm)
{
    int dx = (int)mx - 0x175;
    if (dx < 0) dx = 0;
    if (dx > 0x13e) dx = 0x13e;
    int32_t v = it->v0 + (int32_t)lround((double)dx / (double)0x13e * (double)(it->v1 - it->v0));
    int32_t lo = it->v0 < it->v1 ? it->v0 : it->v1;
    int32_t hi = it->v0 > it->v1 ? it->v0 : it->v1;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    item_set(it, v);
    option_apply(vm);
}

int option_frame(Option *opt, const UiInput *in, Vm *vm)
{
    if (opt->confirm) {
        int r = confirm_frame(opt, in);
        if (!r) return OPT_ACT_NONE;
        int which = opt->confirm;
        opt->confirm = 0;
        if (r == 1) {
            if (which == 1) reset_tab(opt->tab);
            else for (int t = 0; t < 3; t++) reset_tab(t);
            option_apply(vm);
        }
        return OPT_ACT_NONE;
    }

    int n = tab_info(opt->tab, NULL);
    if (opt->sel[opt->tab] < 0) opt->sel[opt->tab] = 0;
    if (n > 0 && opt->sel[opt->tab] >= n) opt->sel[opt->tab] = n - 1;

    int h = option_hitbox(opt->tab, in->mx, in->my);
    opt->hover = h;
    opt->pressed = in->held ? h : -1;

    // Arrastrar barra deslizable (FUN_00412ca0 0x412fdc)
    if (opt->dragging >= 0) {
        OptItem it;
        if (read_item(opt->tab, opt->dragging, &it)) slider_from_mouse(&it, in->mx, vm);
        if (!in->held) {
            if (in->click) snd_sys_play(1);
            opt->dragging = -1;
        }
        return OPT_ACT_NONE;
    }
    if (in->held && h >= 0x18 && h < 0x21) {
        int i = h - 0x18;
        OptItem it;
        if (read_item(opt->tab, i, &it) && is_slider(it.type)) {
            opt->dragging = i;
            opt->sel[opt->tab] = i;
            opt->focus = 0;
            slider_from_mouse(&it, in->mx, vm);
            return OPT_ACT_NONE;
        }
    }

    // Hover con mouse sobre filas, controles, pestañas, reinicio y BACK
    if (h >= 0x21 && h < 0x2a) {
        int i = h - 0x21;
        if (opt->focus != 0 || opt->sel[opt->tab] != i) {
            opt->focus = 0;
            opt->sel[opt->tab] = i;
            snd_sys_play(4);
        }
    } else if (h >= 6 && h < 0x18) {
        int i = (h - 6) / 2;
        if (opt->focus != 0 || opt->sel[opt->tab] != i) {
            opt->focus = 0;
            opt->sel[opt->tab] = i;
            snd_sys_play(4);
        }
    } else if (h >= 0x18 && h < 0x21) {
        int i = h - 0x18;
        if (opt->focus != 0 || opt->sel[opt->tab] != i) {
            opt->focus = 0;
            opt->sel[opt->tab] = i;
            snd_sys_play(4);
        }
    } else if (h >= 0 && h < 3) {
        if (opt->focus != 1 || opt->tab_sel != h) {
            opt->focus = 1;
            opt->tab_sel = h;
            snd_sys_play(4);
        }
    } else if (h == 3 || h == 4 || h == H_CCRT) {
        int rs = h == H_CCRT ? 2 : h - 3;
        if (opt->focus != 2 || opt->reset_sel != rs) {
            opt->focus = 2;
            opt->reset_sel = rs;
            snd_sys_play(4);
        }
    } else if (h == 5) {
        if (opt->focus != 3) {
            opt->focus = 3;
            snd_sys_play(4);
        }
    }

    // Clic sobre interruptores (hitboxes 6..23) o barra deslizable (24..32)
    if (in->click && h >= 6 && h < 0x18) {
        int i = (h - 6) / 2, which = (h - 6) & 1;
        OptItem it;
        if (read_item(opt->tab, i, &it) && it.type == 1) {
            int32_t oldv = item_get(&it);
            int32_t newv = which == 0 ? it.v0 : it.v1;
            opt->sel[opt->tab] = i;
            opt->focus = 0;
            if (oldv != newv) {
                item_set(&it, newv);
                option_apply(vm);
                snd_sys_play(1);
            }
            return OPT_ACT_NONE;
        }
    }
    if (in->click && h >= 0x18 && h < 0x21) {
        int i = h - 0x18;
        OptItem it;
        if (read_item(opt->tab, i, &it) && is_slider(it.type)) {
            opt->sel[opt->tab] = i;
            opt->focus = 0;
            slider_from_mouse(&it, in->mx, vm);
            snd_sys_play(1);
            return OPT_ACT_NONE;
        }
    }

    // Cambio de pestaña con PgUp / PgDn (0x41350f / 0x413540)
    if (in->pgup && opt->tab > 0) {
        opt->tab--;
        snd_sys_play(6);
        return OPT_ACT_NONE;
    }
    if (in->pgdn && opt->tab < 2) {
        opt->tab++;
        snd_sys_play(6);
        return OPT_ACT_NONE;
    }

    // Teclado arriba / abajo (0x4136c0..0x4137a0)
    if (in->up) {
        if (opt->focus == 0) {
            if (opt->sel[opt->tab] > 0) opt->sel[opt->tab]--;
            else opt->focus = 1;
            snd_sys_play(4);
        } else if (opt->focus == 2) {
            opt->focus = 0;
            snd_sys_play(4);
        } else if (opt->focus == 3) {
            opt->focus = 2;
            snd_sys_play(4);
        }
        return OPT_ACT_NONE;
    }
    if (in->down) {
        if (opt->focus == 0) {
            if (opt->sel[opt->tab] < n - 1) opt->sel[opt->tab]++;
            else opt->focus = 2;
            snd_sys_play(4);
        } else if (opt->focus == 1) {
            opt->focus = 0;
            snd_sys_play(4);
        } else if (opt->focus == 2) {
            opt->focus = 3;
            snd_sys_play(4);
        }
        return OPT_ACT_NONE;
    }

    // Teclado izquierda / derecha: cambia valor del ítem, pestaña enfocada o botón de reinicio
    if (in->left || in->right) {
        int dir = in->right ? 1 : -1;
        if (opt->focus == 0) {
            OptItem it;
            if (read_item(opt->tab, opt->sel[opt->tab], &it)) {
                int32_t oldv = item_get(&it), newv = oldv;
                if (is_slider(it.type)) {
                    newv = oldv + dir * it.p14;
                    int32_t lo = it.v0 < it.v1 ? it.v0 : it.v1;
                    int32_t hi = it.v0 > it.v1 ? it.v0 : it.v1;
                    if (newv < lo) newv = lo;
                    if (newv > hi) newv = hi;
                } else if (it.type == 1) {
                    newv = dir < 0 ? it.v0 : it.v1;
                }
                if (newv != oldv) {
                    item_set(&it, newv);
                    option_apply(vm);
                    snd_sys_play(4);
                }
            }
        } else if (opt->focus == 1) {
            opt->tab_sel = (opt->tab_sel + (dir > 0 ? 1 : 2)) % 3;
            snd_sys_play(4);
        } else if (opt->focus == 2) {
            if (con_ccrt) opt->reset_sel = (opt->reset_sel + 3 + dir) % 3;
            else opt->reset_sel ^= 1;
            snd_sys_play(4);
        }
        return OPT_ACT_NONE;
    }

    // Salir (Backspace / clic derecho / clic en BACK)
    if (in->cancel || in->rclick || (in->click && h == 5)) {
        snd_sys_play(2);
        return OPT_ACT_CLOSE;
    }

    // Confirmar (Enter / clic en pestaña o botón de reinicio)
    if (in->ok || (in->click && ((h >= 0 && h < 5) || h == H_CCRT))) {
        if (in->click && h >= 0 && h < 3) { opt->focus = 1; opt->tab_sel = h; }
        else if (in->click && (h == 3 || h == 4)) { opt->focus = 2; opt->reset_sel = h - 3; }
        else if (in->click && h == H_CCRT) { opt->focus = 2; opt->reset_sel = 2; }

        if (opt->focus == 1) {
            if (opt->tab != opt->tab_sel) {
                opt->tab = opt->tab_sel;
                snd_sys_play(6);
            }
        } else if (opt->focus == 2 && opt->reset_sel == 2) {
            snd_sys_play(1);
            return OPT_ACT_CCRT;
        } else if (opt->focus == 2) {
            snd_sys_play(1);
            opt->confirm = opt->reset_sel == 0 ? 1 : 2;
            opt->confirm_sel = 2;   // No por defecto (DAT_067cf20c = 1 -> sel 2)
        } else if (opt->focus == 3) {
            snd_sys_play(2);
            return OPT_ACT_CLOSE;
        }
        return OPT_ACT_NONE;
    }

    return OPT_ACT_NONE;
}

void option_draw(Option *opt, Sheet *sys0, const SlDrawCb *cb)
{
    // Orden inverso al de emisión D3D9 de FUN_00412340 + FUN_004126b0:
    // 1. Fondo (sys4 tex 0 en 0, 0)
    sheet_quad(&opt->sh, 0, 0, 0, 1, 0, NULL);

    // 2. Botón BACK (sys0 tex 140/141/20141 en 1136, 684)
    int back_id = opt->pressed == 5 ? 20141 : (opt->focus == 3 || opt->hover == 5) ? 141 : 140;
    sheet_quad(sys0, back_id, 1136, 684, 1, 0, NULL);

    // 3. Botones de reinicio (FUN_00412340: 0x48 en 96,672 y 0x4a en 438,672)
    {
        int foc0 = opt->focus == 2 && opt->reset_sel == 0;
        int id0 = opt->pressed == 3 ? 20000 + 0x49 : foc0 ? 0x49 : 0x48;
        sheet_quad(&opt->sh, id0, 96, 672, 1, 0, NULL);

        int foc1 = opt->focus == 2 && opt->reset_sel == 1;
        int id1 = opt->pressed == 4 ? 20000 + 0x4b : foc1 ? 0x4b : 0x4a;
        sheet_quad(&opt->sh, id1, 438, 672, 1, 0, NULL);
    }
    if (con_ccrt)
        propias_boton(&opt->sh, "ccrt options", CCRT_X, CCRT_Y, opt->focus == 2 && opt->reset_sel == 2, opt->pressed == H_CCRT);

    // 4. Pestañas (FUN_00412340: x = 0x58 + i*0xd4, y = 100, tex 1+2*i / 2+2*i)
    for (int i = 0; i < 3; i++) {
        int active = opt->tab == i;
        int base = active ? 2 + 2 * i : 1 + 2 * i;
        int id;
        if (opt->pressed == i) id = 20000 + 2 + 2 * i;
        else if (opt->hover == i || (opt->focus == 1 && opt->tab_sel == i)) id = base;
        else id = 10000 + base;
        sheet_quad(&opt->sh, id, (float)(0x58 + i * 0xd4), 100, 1, 0, NULL);
    }

    // 5. Ítems de la pestaña actual (FUN_004126b0)
    int n = tab_info(opt->tab, NULL);
    uint8_t white[4] = {255, 255, 255, 255};
    for (int i = 0; i < n; i++) {
        OptItem it;
        if (!read_item(opt->tab, i, &it)) continue;
        int is_sel = opt->sel[opt->tab] == i;
        int32_t val = item_get(&it);

        if (it.type == 0) {
            // Marco de barra (bar_tex en x + 0x140, y) y relleno recortado (bar_tex + 1 en x + 0x175, y + 0x0e)
            sheet_quad(&opt->sh, it.p10, (float)(it.x + 0x140), (float)it.y, 1, 0, NULL);
            double pct = 0.0;
            if (it.p14 < 0 && it.v0 != it.v1) pct = (double)(it.v0 - val) * 100.0 / (double)(it.v0 - it.v1);
            else if (it.v1 != it.v0) pct = (double)(val - it.v0) * 100.0 / (double)(it.v1 - it.v0);
            if (pct < 0.0) pct = 0.0;
            if (pct > 100.0) pct = 100.0;
            int fw = (int)(pct * 318.0 / 100.0);
            if (fw > 0) {
                ui_clip(it.x + 0x175, it.y + 0x0e, fw, 0x0c);
                sheet_quad(&opt->sh, it.p10 + 1, (float)(it.x + 0x175), (float)(it.y + 0x0e), 1, 0, NULL);
                ui_unclip();
            }
        } else if (it.type == 1) {
            int h0 = 6 + 2 * i, h1 = 7 + 2 * i;
            int id0 = opt->pressed == h0 ? 20000 + it.p10 + 1
                      : (opt->hover == h0 ? it.p10 + (val == it.v0) : 10000 + it.p10 + (val == it.v0));
            sheet_quad(&opt->sh, id0, (float)(it.x + 0x140), (float)it.y, 1, 0, NULL);

            int id1 = opt->pressed == h1 ? 20000 + it.p14 + 1
                      : (opt->hover == h1 ? it.p14 + (val == it.v1) : 10000 + it.p14 + (val == it.v1));
            sheet_quad(&opt->sh, id1, (float)(it.x + 0x208), (float)it.y, 1, 0, NULL);
        }

        // Etiqueta del ítem (x + 0x40, y)
        sheet_quad(&opt->sh, it.label_tex + (is_sel ? 1 : 0), (float)(it.x + 0x40), (float)it.y, 1, 0, NULL);

        // Descripción del ítem seleccionado en (784, 141, 405, 532), escala 0.64285713, avance 13.5, interlineado 29
        if (is_sel && cb && cb->text_box) {
            const char *desc = exe_str_table(OPT_DESCS_VA, it.desc_idx);
            if (desc && desc[0])
                cb->text_box(desc, 784, 141, 405, 532, 0.64285713f, 13.5f, 29.0f, white);
        }
    }

    // 6. Cuadro de confirmación Sí/No (FUN_00412ca0 casos 0x14 y 0x15)
    if (opt->confirm && cb && cb->text_line) {
        const char *msg = exe_str(opt->confirm == 1 ? STR_RESET_TAB : STR_RESET_ALL);
        ui_dialog_draw(sys0, msg, NULL, NULL, opt->confirm_sel, cb->text_line);
    }
}
