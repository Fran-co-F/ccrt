#include "azar.h"
#include "music.h"
#include "exe.h"
#include "save.h"
#include "snd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Tablas de cc.exe (FUN_00411390):
//   0x4c87bc: 27 entradas de 16 bytes {bgm_id, dur_frames, ...}
//   0x4c8968: tabla de punteros a nombres de pistas en Shift-JIS
//   0x4c2a0c: "  No.%02d    %s"
//   0x4c2a1c: "？？？？？？？？"
//   0x4c8d28: 15 hitboxes (0 modo, 1..10 filas, 11 arriba, 12 barra, 13 abajo, 14 BACK)

static int track_bgm_id(int i)
{
    const uint8_t *p = exe_ptr(0x4c87bcu + (uint32_t)i * 16u, 4);
    return p ? (int)(int32_t)sd_rd32(p) : i;
}

static int track_dur(int i)
{
    const uint8_t *p = exe_ptr(0x4c87bcu + (uint32_t)i * 16u + 4u, 4);
    return p ? (int)(int32_t)sd_rd32(p) : 6000;
}

static int bgm_unlocked(const uint8_t *sd, int bgm_id)
{
    if (!sd || bgm_id < 0 || bgm_id >= 0x0c * 8) return 0;
    return (sd_rd32(sd + SD_FLAGS2 + (bgm_id >> 5) * 4) >> (bgm_id & 31)) & 1;
}

static int any_unlocked(const uint8_t *sd)
{
    for (int i = 0; i < MUSIC_TRACKS; i++)
        if (bgm_unlocked(sd, track_bgm_id(i))) return 1;
    return 0;
}

// FUN_00411320: elegir la siguiente pista desbloqueada según play_mode (0 orden, 1 repetir 1, 2 al azar)
static int next_track(const Music *m, const uint8_t *sd)
{
    if (!any_unlocked(sd)) return -1;
    if (m->play_mode == 1) return m->playing - 1;
    int idx = (m->play_mode == 2) ? (azar() % MUSIC_TRACKS) : (m->playing - 1);
    for (int step = 0; step < MUSIC_TRACKS; step++) {
        idx = (idx + 1) % MUSIC_TRACKS;
        if (bgm_unlocked(sd, track_bgm_id(idx))) return idx;
    }
    return m->playing - 1;
}

static void start_track(Music *m, int idx)
{
    int id = track_bgm_id(idx);
    snd_bgm_play(-1);   // reiniciar incluso si era la misma pista (repetir una)
    snd_bgm_play(id);
    m->playing = idx + 1;
}

int music_open(Music *m)
{
    memset(m, 0, sizeof *m);
    if (sheet_load(&m->sh, 7)) return -1;
    snd_bgm_play(-1);   // FUN_00411390: detiene la música del título al abrir
    m->hover_hb = m->pressed_hb = -1;
    m->fade_in = 64;   // FUN_00411390: FUN_0040ba70(0,0,0) + efecto 1 (0x40 cuadros) desde negro
    return 0;
}

void music_close(Music *m)
{
    snd_bgm_set_scale(1.0f);
    if (m->sh.n) sheet_free(&m->sh);
}

static void scroll_from_y(Music *m, float my)
{
    float t = (my - 193.0f) / (float)0x196;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    m->scroll = (int)(t * MUSIC_MAX_SCROLL + 0.5f);
}

int music_frame(Music *m, const UiInput *in, const uint8_t *sd)
{
    if (m->fade_in > 0) {
        m->fade_in--;
        return 0;
    }
    if (m->closing) {
        m->fade_t += 2;
        if (m->fade_t > 0x7f) {
            snd_bgm_play(-1);
            return 1;
        }
        return 0;
    }

    // Fundido de salida en los últimos 120 cuadros (0x78) y salto automático a la siguiente pista (0x411390.c)
    if (m->playing > 0) {
        int dur = track_dur(m->playing - 1);
        int el = snd_bgm_elapsed_frames();
        if (dur > 0x78 && el >= dur - 0x78) {
            if (el < dur) {
                snd_bgm_set_scale((float)(dur - el) / 120.0f);
            } else {
                int nxt = next_track(m, sd);
                if (nxt >= 0) start_track(m, nxt);
                else { snd_bgm_play(-1); m->playing = 0; }
            }
        }
    }

    int hb = exe_hitbox(0x4c8d28u, 15, in->mx, in->my);
    if (hb >= 1 && hb <= MUSIC_ROWS && hb - 1 != m->sel && m->hover_hb != hb) snd_sys_play(4);
    m->hover_hb = hb;
    m->pressed_hb = in->held ? hb : -1;
    if (hb >= 1 && hb <= MUSIC_ROWS) m->sel = hb - 1;

    if (!in->held) m->dragging = 0;
    if (in->held && (hb == 12 || m->dragging)) {
        m->dragging = 1;
        scroll_from_y(m, in->my);
    }

    if (in->wheel != 0) {
        m->scroll -= in->wheel;
        if (m->scroll < 0) m->scroll = 0;
        if (m->scroll > MUSIC_MAX_SCROLL) m->scroll = MUSIC_MAX_SCROLL;
    }

    if (in->up) {
        if (m->sel > 0) { m->sel--; snd_sys_play(4); }
        else if (m->scroll > 0) { m->scroll--; snd_sys_play(4); }
    } else if (in->down) {
        if (m->sel < MUSIC_ROWS - 1) { m->sel++; snd_sys_play(4); }
        else if (m->scroll < MUSIC_MAX_SCROLL) { m->scroll++; snd_sys_play(4); }
    } else if (in->pgup) {
        if (m->scroll > 0) {
            m->scroll -= MUSIC_ROWS;
            if (m->scroll < 0) m->scroll = 0;
            snd_sys_play(4);
        }
    } else if (in->pgdn) {
        if (m->scroll < MUSIC_MAX_SCROLL) {
            m->scroll += MUSIC_ROWS;
            if (m->scroll > MUSIC_MAX_SCROLL) m->scroll = MUSIC_MAX_SCROLL;
            snd_sys_play(4);
        }
    } else if (in->left) {
        m->play_mode = (m->play_mode + 2) % 3;
        snd_sys_play(1);
    } else if (in->right) {
        m->play_mode = (m->play_mode + 1) % 3;
        snd_sys_play(1);
    } else if (in->click && hb == 0) {
        m->play_mode = (m->play_mode + 1) % 3;
        snd_sys_play(1);
    } else if (in->click && hb == 11) {
        if (m->scroll > 0) { m->scroll--; snd_sys_play(4); }
    } else if (in->click && hb == 13) {
        if (m->scroll < MUSIC_MAX_SCROLL) { m->scroll++; snd_sys_play(4); }
    } else if (in->click && hb == 14) {
        snd_sys_play(2);
        snd_bgm_play(-1);
        m->playing = 0;
        m->closing = 1;
        m->fade_t = 0;
    } else if (in->ok || (in->click && hb >= 1 && hb <= MUSIC_ROWS)) {
        int idx = m->scroll + m->sel;
        int id = track_bgm_id(idx);
        if (bgm_unlocked(sd, id)) {
            start_track(m, idx);
        } else {
            snd_sys_play(2);
        }
    } else if (in->cancel || in->rclick) {
        snd_sys_play(2);
        if (m->playing > 0) {
            snd_bgm_play(-1);
            m->playing = 0;
        } else {
            m->closing = 1;
            m->fade_t = 0;
        }
    }
    return 0;
}

static int btn_id(int base, int hb_idx, int hover, int pressed)
{
    if (pressed == hb_idx) return 20000 + base;
    if (hover == hb_idx) return base;
    return 10000 + base;
}

void music_draw(const Music *m, Sheet *sys0, const uint8_t *sd, const SlDrawCb *cb)
{
    Sheet *sh = (Sheet *)&m->sh;
    sheet_quad(sh, 0, 0, 0, 1, 0, NULL);   // fondo (0x67c0fe0)

    // Barra de selección (tex 1 en (88, 176 + sel * 48))
    sheet_quad(sh, btn_id(1, m->sel + 1, m->hover_hb, m->pressed_hb), 88, 176.0f + m->sel * 48.0f, 1, 0, NULL);

    // Botón de modo de reproducción (tex 3 + play_mode en (1024, 108))
    sheet_quad(sh, btn_id(3 + m->play_mode, 0, m->hover_hb, m->pressed_hb), 1024, 108, 1, 0, NULL);

    // Barra de desplazamiento (tex 6 pulgar, 8 arriba, 9 abajo)
    float thumb_y = 193.0f + (float)((m->scroll * 0x196) / MUSIC_MAX_SCROLL);
    sheet_quad(sh, btn_id(6, 12, m->hover_hb, m->pressed_hb), 1221, thumb_y, 1, 0, NULL);
    sheet_quad(sh, btn_id(8, 11, m->hover_hb, m->pressed_hb), 1221, 168, 1, 0, NULL);
    sheet_quad(sh, btn_id(9, 13, m->hover_hb, m->pressed_hb), 1221, 632, 1, 0, NULL);

    // Botón BACK (FUN_00410f30)
    int bid = (m->pressed_hb == 14) ? 20141 : (m->hover_hb == 14 ? 141 : 140);
    sheet_quad(sys0, bid, 1136, 684, 1, 0, NULL);

    const uint8_t white[4] = {255, 255, 255, 255};
    // Pista en reproducción (icono tex 2 en (56, 104) y título en (120, 110))
    if (m->playing > 0) {
        sheet_quad(sh, 2, 56, 104, 1, 0, NULL);
        int id = track_bgm_id(m->playing - 1);
        const char *nm = exe_str_table(0x4c8968u, id);
        if (nm && cb->text_line) cb->text_line(nm, 120.0f, 110.0f, 0.85714287f, 18.0f, white);
    }

    // 10 filas visibles (0x411a28..0x411b10: x = 93.43, y = 178 - 2.57 + i*48, escala 0.85714287, avance 18)
    const char *fmt = exe_str(0x4c2a0cu);
    const char *locked = exe_str(0x4c2a1cu);
    if (!fmt) fmt = "  No.%02d    %s";
    if (!locked) locked = "\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48\x81\x48";
    for (int i = 0; i < MUSIC_ROWS; i++) {
        int idx = m->scroll + i;
        int id = track_bgm_id(idx);
        const char *nm = bgm_unlocked(sd, id) ? exe_str_table(0x4c8968u, id) : locked;
        if (!nm) nm = locked;
        char line[256];
        snprintf(line, sizeof line, fmt, idx + 1, nm);
        if (cb->text_line)
            cb->text_line(line, 93.43f, 178.0f - 2.57f + i * 48.0f, 0.85714287f, 18.0f, white);
    }

    if (m->fade_in > 0) ui_fade((m->fade_in * 255) / 64);
    if (m->closing) ui_fade((m->fade_t * 255) / 128);
}
