#include "playlog.h"
#include "exe.h"
#include "save.h"
#include "snd.h"
#include <stdio.h>
#include <string.h>

// Tablas de cc.exe (FUN_00407de0 / FUN_00407b10 / FUN_004079c0):
//   0x4c9be8: 7 hitboxes (0..2 pestañas, 3 arriba, 4 barra, 5 abajo, 6 BACK)
//   0x4ca194: 6 etiquetas del resumen (Tab 0)
//   0x4ca1ac: 10 nombres de finales (Tab 1)
//   0x4c82c8: 37 nombres de escenas (Tab 2)
//   0x4cb1c8: 16 páginas del álbum {ptr, cnt} (entradas de 0x18 bytes, shorts en +8..+22)
//   0x4c87bc: 27 pistas de música (stride 16, bgm_id en +0)

static int bit_get(const uint8_t *sd, int off, int max_bytes, int bit)
{
    if (!sd || bit < 0 || bit >= max_bytes * 8) return 0;
    return (sd_rd32(sd + off + (bit >> 5) * 4) >> (bit & 31)) & 1;
}

static void compute_stats(PlayLog *pl, const Vm *vm, const uint8_t *sd)
{
    // 0: Endings (10 bits en SD_CLEARED)
    int g = 0;
    for (int i = 0; i < PL_ENDINGS; i++) g += bit_get(sd, SD_CLEARED, 8, i);
    pl->got[0] = g;
    pl->total[0] = PL_ENDINGS;

    // 1: Escenas (37 bits en SD_SCENES_SEEN)
    g = 0;
    for (int i = 0; i < PL_SCENES; i++) g += bit_get(sd, SD_SCENES_SEEN, 0x40, i);
    pl->got[1] = g;
    pl->total[1] = PL_SCENES;

    // 2: Álbum CG (0x4cb1c8, 16 páginas; cada entrada de 0x18 bytes tiene hasta 8 int16 de CG en +8)
    int cg_got = 0, cg_tot = 0;
    for (int p = 0; p < 16; p++) {
        const uint8_t *hdr = exe_ptr(0x4cb1c8u + (uint32_t)p * 8u, 8);
        if (!hdr) continue;
        uint32_t ptr = sd_rd32(hdr);
        int cnt = (int)(int32_t)sd_rd32(hdr + 4);
        cg_tot += cnt;
        for (int j = 0; j < cnt; j++) {
            const uint8_t *ent = exe_ptr(ptr + (uint32_t)j * 0x18u, 0x18);
            if (!ent) continue;
            for (int k = 0; k < 8; k++) {
                int16_t id = (int16_t)(ent[8 + k * 2] | ent[8 + k * 2 + 1] << 8);
                if (id == -1) break;
                if (bit_get(sd, SD_FLAGS, 0x1b0, id)) { cg_got++; break; }
            }
        }
    }
    pl->got[2] = cg_got;
    pl->total[2] = cg_tot > 0 ? cg_tot : 1;

    // 3: Música (27 pistas de 0x4c87bc en SD_FLAGS2)
    g = 0;
    for (int i = 0; i < 27; i++) {
        const uint8_t *e = exe_ptr(0x4c87bcu + (uint32_t)i * 16u, 4);
        int id = e ? (int)(int32_t)sd_rd32(e) : i;
        g += bit_get(sd, SD_FLAGS2, 0x0c, id);
    }
    pl->got[3] = g;
    pl->total[3] = 27;

    // 4 y 5: Líneas de texto leídas y opciones elegidas (FUN_00407b10, última entrada de sn.bin)
    int lines_tot = 1, lines_got = 0, ch_tot = 1, ch_got = 0;
    if (vm && vm->dec && vm->nscenes >= 2) {
        uint32_t meta = vm->scene_off[vm->nscenes - 1];
        uint32_t last = meta + (uint32_t)(vm->nscenes - 1) * 16u;
        if ((size_t)last + 12 <= vm->dec_len) {
            lines_tot = (int)(int32_t)sd_rd32(vm->dec + last);
            ch_tot = (int)(int32_t)sd_rd32(vm->dec + last + 4);
            for (int i = 0; i < lines_tot; i++) lines_got += bit_get(sd, SD_TEXT_SEEN, 0x1d4c, i);
            for (int i = 0; i < ch_tot; i++) ch_got += bit_get(sd, SD_CHOICES_SEEN, 0x40, i);
        }
    }
    pl->got[4] = lines_got;
    pl->total[4] = lines_tot > 0 ? lines_tot : 1;
    pl->got[5] = ch_got;
    pl->total[5] = ch_tot > 0 ? ch_tot : 1;
}

int playlog_open(PlayLog *pl, const Vm *vm, const uint8_t *sd)
{
    memset(pl, 0, sizeof *pl);
    if (sheet_load(&pl->sh, 8)) return -1;
    compute_stats(pl, vm, sd);
    pl->hover_hb = pl->pressed_hb = -1;
    pl->fade_in = 64;   // FUN_00407de0: FUN_0040ba70(0,0,0) + efecto 1 (0x40 cuadros) desde negro
    return 0;
}

void playlog_close(PlayLog *pl)
{
    if (pl->sh.n) sheet_free(&pl->sh);
}

static void scroll_from_y(PlayLog *pl, float my)
{
    float t = (my - 193.0f) / (float)0x196;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    pl->scroll = (int)(t * PL_MAX_SCROLL + 0.5f);
}

int playlog_frame(PlayLog *pl, const UiInput *in)
{
    if (pl->fade_in > 0) {
        pl->fade_in--;
        return 0;
    }
    if (pl->closing) {
        pl->fade_t += 2;
        if (pl->fade_t > 0x7f) return 1;
        return 0;
    }

    int hb = exe_hitbox(0x4c9be8u, 7, in->mx, in->my);
    if (pl->tab != 2 && hb >= 3 && hb <= 5) hb = -1;
    if (hb >= 0 && hb <= 2 && hb != pl->hover_hb) snd_sys_play(4);
    pl->hover_hb = hb;
    pl->pressed_hb = in->held ? hb : -1;

    if (!in->held) pl->dragging = 0;
    if (pl->tab == 2 && in->held && (hb == 4 || pl->dragging)) {
        pl->dragging = 1;
        scroll_from_y(pl, in->my);
    }

    if (pl->tab == 2 && in->wheel != 0) {
        pl->scroll -= in->wheel;
        if (pl->scroll < 0) pl->scroll = 0;
        if (pl->scroll > PL_MAX_SCROLL) pl->scroll = PL_MAX_SCROLL;
    }

    if (in->left || in->pgup) {
        pl->tab = (pl->tab + 2) % 3;
        snd_sys_play(4);
    } else if (in->right || in->pgdn || in->tab) {
        pl->tab = (pl->tab + 1) % 3;
        snd_sys_play(4);
    } else if (pl->tab == 2 && in->up) {
        if (pl->scroll > 0) { pl->scroll--; snd_sys_play(4); }
    } else if (pl->tab == 2 && in->down) {
        if (pl->scroll < PL_MAX_SCROLL) { pl->scroll++; snd_sys_play(4); }
    } else if (in->click && hb >= 0 && hb <= 2) {
        if (pl->tab != hb) { pl->tab = hb; snd_sys_play(1); }
    } else if (pl->tab == 2 && in->click && hb == 3) {
        if (pl->scroll > 0) { pl->scroll--; snd_sys_play(4); }
    } else if (pl->tab == 2 && in->click && hb == 5) {
        if (pl->scroll < PL_MAX_SCROLL) { pl->scroll++; snd_sys_play(4); }
    } else if (in->cancel || in->rclick || (in->click && hb == 6)) {
        snd_sys_play(2);
        pl->closing = 1;
        pl->fade_t = 0;
    }
    return 0;
}

static int btn_id(int base, int hb_idx, int hover, int pressed)
{
    if (pressed == hb_idx) return 20000 + base;
    if (hover == hb_idx) return base;
    return 10000 + base;
}

void playlog_draw(const PlayLog *pl, Sheet *sys0, const uint8_t *sd, const SlDrawCb *cb)
{
    Sheet *sh = (Sheet *)&pl->sh;
    sheet_quad(sh, 0, 0, 0, 1, 0, NULL);   // fondo (0x67c0fe0)

    // 3 pestañas (0x408aea..0x408c59: tex 7, 9, 11 en x = 140 + i * 344, y = 100)
    for (int i = 0; i < 3; i++) {
        int base = 7 + i * 2;
        int id = 30000 + base;
        if (pl->tab == i) id = base;
        else if (pl->pressed_hb == i) id = 20000 + base;
        else if (pl->hover_hb == i) id = 10000 + base;
        sheet_quad(sh, id, (float)(0x8c + i * 0x158), 100.0f, 1, 0, NULL);
    }

    // Botón BACK (FUN_00410f30 / 0x411010)
    int bid = (pl->pressed_hb == 6) ? 20141 : (pl->hover_hb == 6 ? 141 : 140);
    sheet_quad(sys0, bid, 1136, 684, 1, 0, NULL);

    const uint8_t white[4] = {255, 255, 255, 255};
    // 10 signos de interrogación de ancho completo (0x4b361c en cc.exe)
    static const char q10[] = "\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48";

    if (pl->tab == 0) {
        // Resumen: 6 filas (0x4ca194 + FUN_004079c0)
        for (int i = 0; i < 6; i++) {
            float y = (float)(0xb2 + i * 0x30);
            const char *lbl = exe_str_table(0x4ca194u, i);
            if (lbl && cb->text_line) cb->text_line(lbl, 96.0f, y, 0.85714287f, 18.0f, white);
            char val[128];
            double pct = pl->total[i] > 0 ? (double)pl->got[i] * 100.0 / (double)pl->total[i] : 0.0;
            snprintf(val, sizeof val, "%d/%d(%3.3f%%)", pl->got[i], pl->total[i], pct);
            float vx = 1200.0f - (float)strlen(val) * 18.0f;
            if (cb->text_line) cb->text_line(val, vx, y, 0.85714287f, 18.0f, white);
        }
    } else if (pl->tab == 1) {
        // 10 finales (0x4ca1ac, desbloqueados por SD_CLEARED bits 0..9)
        for (int i = 0; i < PL_ENDINGS; i++) {
            float y = (float)(0xb2 + i * 0x30);
            const char *s = bit_get(sd, SD_CLEARED, 8, i) ? exe_str_table(0x4ca1acu, i) : q10;
            if (!s) s = q10;
            if (cb->text_line) cb->text_line(s, 96.0f, y, 0.85714287f, 18.0f, white);
        }
    } else {
        // 37 escenas (0x4c82c8, desbloqueadas por SD_SCENES_SEEN bits 0..36) + barra de desplazamiento
        for (int i = 0; i < PL_ROWS; i++) {
            int idx = pl->scroll + i;
            float y = (float)(0xb2 + i * 0x30);
            const char *s = bit_get(sd, SD_SCENES_SEEN, 0x40, idx) ? exe_str_table(0x4c82c8u, idx) : q10;
            if (!s) s = q10;
            if (cb->text_line) cb->text_line(s, 96.0f, y, 0.85714287f, 18.0f, white);
        }
        float thumb_y = 193.0f + (float)((pl->scroll * 0x196) / PL_MAX_SCROLL);
        sheet_quad(sh, btn_id(2, 4, pl->hover_hb, pl->pressed_hb), 1221, thumb_y, 1, 0, NULL);
        sheet_quad(sh, btn_id(4, 3, pl->hover_hb, pl->pressed_hb), 1221, 168, 1, 0, NULL);
        sheet_quad(sh, btn_id(5, 5, pl->hover_hb, pl->pressed_hb), 1221, 632, 1, 0, NULL);
    }

    if (pl->fade_in > 0) ui_fade((pl->fade_in * 255) / 64);
    if (pl->closing) ui_fade((pl->fade_t * 255) / 128);
}
