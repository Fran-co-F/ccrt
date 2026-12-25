// Pantallas de SAVE (FUN_004204c0), LOAD (FUN_00421760), QUICK LOAD (FUN_0041fac0) y su dibujo (FUN_0041bdd0).
#include "saveload.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cadena.h"
#include "exe.h"
#include "plat.h"
#include "save.h"
#include "snd.h"

#define HIT_SAVELOAD 0x4c9610u
#define HIT_YESNO    0x4c9ef4u
#define MSG_TABLE    0x4cb710u
#define STR_YES      0x4c4388u
#define STR_SLASH    0x4c4390u
#define STR_NO       0x4c4394u
#define SCENE_TABLE  0x4c82c8u

// FUN_0041bbc0: extrae la línea de texto en Shift-JIS a partir de la instrucción guardada en la ranura.
static void slot_snippet(const Vm *vm, const uint8_t *slot, char *out, size_t outsz)
{
    out[0] = 0;
    if (!vm || !vm->dec || !slot) return;
    uint32_t pc = sd_rd32(slot + SL_PC);
    if (pc >= vm->dec_len) return;
    const uint8_t *p = vm->dec + pc;
    const uint8_t *end = vm->dec + vm->dec_len;
    size_t len = 0;
    uint8_t op = p[0];

    // Helper: copiar cadena C terminada en 0 con límite
    #define APPEND_CSTR(src) do { \
        const uint8_t *q_ = (src); \
        if (memchr(q_, 0, (size_t)(end - q_)) && cad_libre((const char *)q_)) \
            len += cad_copiar(out + len, outsz - len, (const char *)q_); \
        else while (q_ < end && *q_ && len + 1 < outsz) out[len++] = (char)*q_++; \
        out[len] = 0; \
    } while (0)

    if (op == 0x45) {
        if (p + 5 <= end) {
            int16_t w = (int16_t)(p[1] | p[2] << 8);
            if (w == -1 || w == 10) APPEND_CSTR(p + 5);
        }
    } else if (op == 0x47 || op == 0x90) {
        if (p + 3 <= end) {
            int16_t w = (int16_t)(p[1] | p[2] << 8);
            if (w == 13) {
                const uint8_t *q = p + 3;
                if (op == 0x47) APPEND_CSTR(q);
                if (cad_libre(out) && len + 2 < outsz) { out[len++] = ' '; out[len] = 0; }   // Ana Hola: sin 「 que separe
                while (q < end && *q) q++;
                if (q < end) q++;   // salta el NUL
                if (q < end && *q == 0x44) q += 6;   // salta op 44 (voz) + op 59
                if (q + 5 <= end && *q == 0x45) {
                    int16_t w2 = (int16_t)(q[1] | q[2] << 8);
                    if (w2 == -1 || w2 == 10) APPEND_CSTR(q + 5);
                }
            } else if ((w == -1 || w == 10) && p + 5 <= end) {
                APPEND_CSTR(p + 5);
            }
        }
    }
    #undef APPEND_CSTR
}

// FUN_0041f5b0: cuadro de confirmación con textura 83 en (0, 256) y 1..3 líneas centradas + Sí / No.
void ui_dialog_draw(Sheet *sys0, const char *l1, const char *l2, const char *l3, int sel,
                    void (*text_line)(const char *sjis, float x, float y, float scale, float adv,
                                      const uint8_t rgba[4]))
{
    const float bx = 0.0f, by = 256.0f;
    uint8_t bg_c[4] = {0xe5, 255, 255, 255};
    sheet_quad(sys0, 83, bx, by, 1, 0, bg_c);
    const char *lines[3] = {l1, l2, l3};
    int nl = (l1 && l1[0]) + (l2 && l2[0]) + (l3 && l3[0]);
    int y = (sel ? 0x55 : 0x68) - (nl * 0x26 - 2) / 2;
    uint8_t white[4] = {255, 255, 255, 255};
    for (int i = 0; i < 3; i++) {
        if (!lines[i] || !lines[i][0]) continue;
        size_t n = strlen(lines[i]);
        float x = bx + 640.0f - (float)(n * 18 / 2);
        text_line(lines[i], x, by + (float)y, 0.85714287f, 18.0f, white);
        y += 0x26;
    }
    if (sel == 1 || sel == 2) {
        const char *yes = exe_str(STR_YES);
        const char *slash = exe_str(STR_SLASH);
        const char *no = exe_str(STR_NO);
        if (!yes) yes = "YES";
        if (!slash) slash = "/";
        if (!no) no = "NO";
        // FUN_0041f5b0 (0x41f821 / 0x41f8c4): elegido = (255, 127, 127), otro = (95, 95, 95), "/" = blanco
        uint8_t hi[4] = {255, 127, 127, 255};
        uint8_t dim[4] = {95, 95, 95, 255};
        text_line(yes, bx + 0x214, by + 0x8e, 0.85714287f, 18.0f, sel == 1 ? hi : dim);
        text_line(slash, bx + 0x25c, by + 0x8e, 0.85714287f, 18.0f, white);
        text_line(no, bx + 0x280, by + 0x8e, 0.85714287f, 18.0f, sel == 2 ? hi : dim);
    }
}

void saveload_open(SaveLoad *sl, int mode, int from_title)
{
    memset(sl, 0, sizeof *sl);
    sl->mode = mode;
    sl->kind = mode == SL_MODE_QLOAD ? SAVE_QUICK : SAVE_NORMAL;
    sl->from_title = from_title;
    sl->hover = sl->pressed = -1;
    sl->chosen_slot = -1;
    sl->disp = (int)(sd_rd32(sd_data() + SD_SL_DISP) % 3);
    int idx = 0;
    if (mode == SL_MODE_QLOAD) {
        // FUN_0041fac0 caso 0: última ranura rápida usada
        int i = 0;
        while (i < SAVE_SLOTS && sd_used(SAVE_QUICK, i)) i++;
        idx = i > 0 ? i - 1 : 0;
    } else {
        // FUN_0041b590: ranura normal más reciente
        int newest = sd_newest(SAVE_NORMAL);
        idx = newest >= 0 ? newest : 0;
    }
    if (idx < 14) {
        sl->scroll = 0;
        sl->row = idx;
    } else {
        sl->scroll = idx - 14;
        if (sl->scroll > 85) sl->scroll = 85;
        sl->row = idx - sl->scroll;
    }
}

static int do_save(SaveLoad *sl, const Vm *vm)
{
    if (!vm->slot_ok) return SL_ACT_CLOSE;
    int idx = (sl->scroll + sl->row) % SAVE_SLOTS;
    sd_wr32(sd_data() + SD_PLAYTIME, vm->playtime);
    if (sd_write_slot(SAVE_NORMAL, idx, vm->slot900, 0) == 0) {
        sl->chosen_slot = idx;
        return SL_ACT_SAVED;
    }
    return SL_ACT_CLOSE;
}

static void start_load_fade(SaveLoad *sl)
{
    sl->chosen_slot = (sl->scroll + sl->row) % SAVE_SLOTS;
    sl->fading = 1;
    sl->fade_t = 0;
}

// Lógica del cuadro Sí/No (FUN_0041b2b0): devuelve 0 abierto, 1 Sí, 2 No
static int confirm_frame(SaveLoad *sl, const UiInput *in)
{
    int h = exe_hitbox(HIT_YESNO, 2, in->mx, in->my);
    if (h >= 0) {
        int want = h + 1;
        if (sl->confirm_sel != want) { snd_sys_play(4); sl->confirm_sel = want; }
    }
    if (in->left) {
        if (sl->confirm_sel != 1) snd_sys_play(4);
        sl->confirm_sel = 1;
        return 0;
    }
    if (in->right) {
        if (sl->confirm_sel != 2) snd_sys_play(4);
        sl->confirm_sel = 2;
        return 0;
    }
    if (in->cancel || in->rclick) {
        snd_sys_play(2);
        return 2;
    }
    if (in->ok || (in->click && h >= 0)) {
        if (h >= 0) sl->confirm_sel = h + 1;
        snd_sys_play(sl->confirm_sel == 1 ? 1 : 2);
        return sl->confirm_sel;
    }
    return 0;
}

int saveload_frame(SaveLoad *sl, const UiInput *in, const Vm *vm)
{
    // Fundido a negro tras elegir partida a cargar (FUN_00421760 caso 5 / FUN_0041fac0 caso 2)
    if (sl->fading) {
        sl->fade_t += 2;
        if (sl->fade_t > 0x80) {
            sl->fade_t = 0x80;
            // FUN_0041fac0 (0x4202e2): si se carga un autoguardado con el bit de autoguardado activo, lo libera
            if (sl->mode == SL_MODE_QLOAD && sl->chosen_slot >= 0) {
                uint8_t *sd = sd_data();
                uint8_t *s = sd_slot(SAVE_QUICK, sl->chosen_slot);
                uint32_t aec = sd_rd32(sd + SD_AUTOSAVE);
                uint32_t fl = s ? sd_rd32(s + SL_USED) : 0;
                if (((aec & 1) && (fl & 0x11) == 0x11) || ((aec & 2) && (fl & 0x21) == 0x21)) {
                    sd_wr32(s + SL_USED, 0);
                    sd_flush();
                }
            }
            return SL_ACT_LOAD;
        }
        return SL_ACT_NONE;
    }

    if (sl->confirm) {
        int r = confirm_frame(sl, in);
        if (!r) return SL_ACT_NONE;
        sl->confirm = 0;
        if (r != 1) return SL_ACT_NONE;
        if (sl->mode == SL_MODE_SAVE) return do_save(sl, vm);
        start_load_fade(sl);
        return SL_ACT_NONE;
    }

    int h = exe_hitbox(HIT_SAVELOAD, 19, in->mx, in->my);
    sl->hover = h;
    sl->pressed = in->held ? h : -1;
    if (!in->held) sl->dragging = 0;

    // Hover sobre las 15 filas (hitboxes 3..17) y BACK (18)
    if (h >= 3 && h < 18) {
        int r = h - 3;
        if (sl->row != r || sl->on_back) {
            sl->row = r;
            sl->on_back = 0;
            snd_sys_play(4);
        }
    } else if (h == 18) {
        if (!sl->on_back) {
            sl->on_back = 1;
            snd_sys_play(4);
        }
    }

    // Barra de desplazamiento (hitbox 1: y de 0x6a a 0x267 -> scroll 0..85, FUN_004204c0 0x4208bd)
    if (in->held && (h == 1 || sl->dragging)) {
        sl->dragging = 1;
        int dy = (int)in->my - 0x6a;
        if (dy < 0) dy = 0;
        if (dy > 0x1fe) dy = 0x1fe;
        int ns = ((dy + 3) * 0x56) / 0x204;
        if (ns < 0) ns = 0;
        if (ns > 85) ns = 85;
        sl->scroll = ns;
        sl->on_back = 0;
        return SL_ACT_NONE;
    }

    // Flechas de la barra (hitboxes 0 y 2)
    if (in->click && h == 0) {
        if (sl->scroll > 0) sl->scroll--;
        sl->on_back = 0;
        snd_sys_play(4);
        return SL_ACT_NONE;
    }
    if (in->click && h == 2) {
        if (sl->scroll < 85) sl->scroll++;
        sl->on_back = 0;
        snd_sys_play(4);
        return SL_ACT_NONE;
    }

    // Rueda del mouse (DAT_067ceee4 == 0xb)
    if (in->wheel != 0) {
        int ns = sl->scroll - in->wheel;
        if (ns < 0) ns = 0;
        if (ns > 85) ns = 85;
        if (ns != sl->scroll) {
            sl->scroll = ns;
            sl->on_back = 0;
            snd_sys_play(4);
        }
        return SL_ACT_NONE;
    }

    // Teclado: arriba / abajo / página / cambiar vista
    if (in->up) {
        snd_sys_play(4);
        if (sl->on_back) sl->on_back = 0;
        else if (sl->row > 0) sl->row--;
        else if (sl->scroll > 0) sl->scroll--;
        return SL_ACT_NONE;
    }
    if (in->down) {
        snd_sys_play(4);
        if (!sl->on_back) {
            if (sl->row == 14 && sl->scroll == 85) sl->on_back = 1;
            else if (sl->row < 14) sl->row++;
            else if (sl->scroll < 85) sl->scroll++;
        }
        return SL_ACT_NONE;
    }
    if ((in->left || in->pgup) && !sl->on_back) {
        snd_sys_play(4);
        if (sl->scroll == 0) sl->row = 0;
        sl->scroll -= 15;
        if (sl->scroll < 0) sl->scroll = 0;
        return SL_ACT_NONE;
    }
    if ((in->right || in->pgdn) && !sl->on_back) {
        snd_sys_play(4);
        if (sl->scroll == 85) sl->row = 14;
        sl->scroll += 15;
        if (sl->scroll > 85) sl->scroll = 85;
        return SL_ACT_NONE;
    }
    if (in->tab) {
        snd_sys_play(6);
        sl->disp = (sl->disp + 1) % 3;
        sd_wr32(sd_data() + SD_SL_DISP, (uint32_t)sl->disp);
        return SL_ACT_NONE;
    }

    // Cancelar (Backspace / clic derecho / clic en BACK)
    if (in->cancel || in->rclick || (in->click && h == 18)) {
        snd_sys_play(2);
        return SL_ACT_CLOSE;
    }

    // Confirmar (Enter / Espacio / clic en fila)
    int clicked_row = in->click && h >= 3 && h < 18;
    if (in->ok || clicked_row) {
        if (clicked_row) { sl->row = h - 3; sl->on_back = 0; }
        if (sl->on_back) { snd_sys_play(2); return SL_ACT_CLOSE; }
        int idx = (sl->scroll + sl->row) % SAVE_SLOTS;
        int used = sd_used(sl->kind, idx);
        int confirm_on = sd_rd32(sd_data() + SD_SL_CONFIRM) == 1;
        if (sl->mode == SL_MODE_SAVE) {
            snd_sys_play(1);
            if (!used || !confirm_on) return do_save(sl, vm);
            // Ranura ocupada con DAT_067d6214 == 1: pedir confirmación de sobrescritura (msg 0x10)
            sl->confirm = 1;
            sl->confirm_sel = 2;   // No por defecto (FUN_0041b230)
            sl->confirm_msg = 0x10;
            return SL_ACT_NONE;
        }
        // LOAD / QUICK LOAD
        if (!used) {
            snd_sys_play(3);   // sonido de ranura vacía (0x41fedc)
            return SL_ACT_NONE;
        }
        snd_sys_play(1);
        if (!confirm_on) {
            start_load_fade(sl);
            return SL_ACT_NONE;
        }
        // Confirmación de carga (msg 0x13, DAT_067d6214 == 1)
        sl->confirm = 1;
        sl->confirm_sel = 2;
        sl->confirm_msg = 0x13;
        return SL_ACT_NONE;
    }
    return SL_ACT_NONE;
}

// FUN_0041bdd0(mode): orden inverso de emisión de cc.exe (lo último emitido en D3D9 se dibuja primero)
void saveload_draw(const SaveLoad *sl, Sheet *sys0, const Vm *vm, const SlDrawCb *cb)
{
    int m = sl->mode;
    // 1. Fondo (tex 33+m)
    sheet_quad(sys0, 33 + m, 0, 0, 1, 0, NULL);
    // 2. Decoración (tex 54 = 0x36, DAT_00514a90 por defecto 0)
    sheet_quad(sys0, 54, 0, 0, 1, 0, NULL);
    // 3. Panel izquierdo de información (tex 49+m en 64, 335)
    sheet_quad(sys0, 49 + m, 64, 335, 1, 0, NULL);
    // 4. Marco superior / lista (tex 46+m en 0, 0)
    sheet_quad(sys0, 46 + m, 0, 0, 1, 0, NULL);
    // 5. Botón BACK (hitbox 18 en 1136, 684)
    int back_id = sl->pressed == 18 ? 20141 : (sl->on_back || sl->hover == 18) ? 141 : 140;
    sheet_quad(sys0, back_id, 1136, 684, 1, 0, NULL);

    // 6. Barra de desplazamiento: flechas (40+m, 43+m) y pulgar (37+m)
    if (sl->scroll != 85) {
        int id = sl->pressed == 2 ? 20000 + 43 + m : sl->hover == 2 ? 43 + m : 10000 + 43 + m;
        sheet_quad(sys0, id, 1211, 633, 1, 0, NULL);
    }
    if (sl->scroll != 0) {
        int id = sl->pressed == 0 ? 20000 + 40 + m : sl->hover == 0 ? 40 + m : 10000 + 40 + m;
        sheet_quad(sys0, id, 1211, 65, 1, 0, NULL);
    }
    {
        int id = (sl->pressed == 1 || sl->dragging) ? 20000 + 37 + m : sl->hover == 1 ? 37 + m : 10000 + 37 + m;
        float ty = 90.0f + (float)sl->scroll * 510.0f / 85.0f;
        sheet_quad(sys0, id, 1211, ty, 1, 0, NULL);
    }

    // 7. Fecha y hora actual arriba a la derecha (904, 24), escala 0.7619048, avance 16 px/byte
    uint8_t white[4] = {255, 255, 255, 255};
    {
        struct timespec ts;
        sd_now(&ts);
        time_t now = ts.tv_sec;
        struct tm tm;
        plat_hora_local(now, &tm);
        char buf[64];
        snprintf(buf, sizeof buf, "%04d/%02d/%02d %02d:%02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                 tm.tm_hour, tm.tm_min, tm.tm_sec);
        cb->text_line(buf, 904, 24, 0.7619048f, 16.0f, white);
    }

    // 8. Barra de selección de la fila actual (tex 36 en 782, 84 + row * 37)
    {
        int id = sl->pressed == sl->row + 3 ? 20036 : 36;
        sheet_quad(sys0, id, 782, (float)(84 + sl->row * 37), 1, 0, NULL);
    }

    // 9. Las 15 filas visibles (x=807, y=85 + i*37, w=373, h=35, escala 0.8095238, avance 17)
    for (int i = 0; i < 15; i++) {
        int idx = (sl->scroll + i) % SAVE_SLOTS;
        const uint8_t *s = sd_slot(sl->kind, idx);
        char line[1100];
        if (!s || !sd_used(sl->kind, idx)) {
            snprintf(line, sizeof line, "%03d: NO DATA ", idx + 1);
        } else if (sl->disp == 0) {
            const uint8_t *t = s + SL_TIME;
            uint16_t yr = t[0] | t[1] << 8, mo = t[2] | t[3] << 8, dy = t[6] | t[7] << 8;
            uint16_t hr = t[8] | t[9] << 8, mi = t[10] | t[11] << 8;
            snprintf(line, sizeof line, "%03d:%04d/%02d/%02d %02d:%02d", idx + 1, yr, mo, dy, hr, mi);
        } else if (sl->disp == 1) {
            int16_t sc = (int16_t)(s[SL_SCENE] | s[SL_SCENE + 1] << 8);
            const char *nm = sc >= 0 && sc < 45 ? exe_str_table(SCENE_TABLE, sc) : NULL;
            if (nm) snprintf(line, sizeof line, "%03d:%s", idx + 1, nm);
            else snprintf(line, sizeof line, "%03d:\x81|\x81|\x81|\x81|\x81|\x81|", idx + 1);
        } else {
            char snip[1024];
            slot_snippet(vm, s, snip, sizeof snip);
            snprintf(line, sizeof line, "%03d:%s", idx + 1, snip);
        }
        cb->text_box(line, 807, (float)(85 + i * 37), 373, 35, 0.8095238f, 17.0f, 34.0f, white);
    }

    // 10. Detalles de la ranura elegida a la izquierda + miniatura en (416, 132, 320x180)
    int sel_idx = (sl->scroll + sl->row) % SAVE_SLOTS;
    const uint8_t *sel = sd_slot(sl->kind, sel_idx);
    if (sel && sd_used(sl->kind, sel_idx)) {
        const uint8_t *t = sel + SL_TIME;
        uint16_t yr = t[0] | t[1] << 8, mo = t[2] | t[3] << 8, dy = t[6] | t[7] << 8;
        uint16_t hr = t[8] | t[9] << 8, mi = t[10] | t[11] << 8, se = t[12] | t[13] << 8;
        char buf[64];
        snprintf(buf, sizeof buf, "%04d/%02d/%02d %02d:%02d:%02d", yr, mo, dy, hr, mi, se);
        cb->text_line(buf, 96, 386, 0.8095238f, 17.0f, white);

        int16_t sc = (int16_t)(sel[SL_SCENE] | sel[SL_SCENE + 1] << 8);
        const char *nm = sc >= 0 && sc < 45 ? exe_str_table(SCENE_TABLE, sc) : NULL;
        cb->text_box(nm ? nm : "\x81|\x81|\x81|\x81|\x81|\x81|", 96, 462, 628, 35, 0.8095238f, 17.0f, 34.0f, white);

        char snip[2048];
        slot_snippet(vm, sel, snip, sizeof snip);
        if (snip[0]) cb->text_box(snip, 96, 538, 646, 107, 0.8095238f, 17.0f, 34.0f, white);

        if (cb->thumb) cb->thumb(sel, 416, 132, 320, 180);
    } else {
        sheet_quad(sys0, 52, 416, 132, 1, 0, NULL);   // NO DATA
    }
    // Marco de la miniatura encima (tex 53 en 416, 132)
    sheet_quad(sys0, 53, 416, 132, 1, 0, NULL);

    // 11. Cuadro de confirmación Sí/No encima de todo
    if (sl->confirm) {
        const char *l1 = exe_str_table(MSG_TABLE, sl->confirm_msg * 3 + 0);
        const char *l2 = exe_str_table(MSG_TABLE, sl->confirm_msg * 3 + 1);
        const char *l3 = exe_str_table(MSG_TABLE, sl->confirm_msg * 3 + 2);
        ui_dialog_draw(sys0, l1, l2, l3, sl->confirm_sel, cb->text_line);
    }

    // 12. Fundido a negro al confirmar carga
    if (sl->fading) ui_fade(sl->fade_t * 255 / 128);
}
