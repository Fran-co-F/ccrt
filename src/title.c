#include "title.h"
#include "snd.h"
#include <string.h>

// Posición de los ítems (0x4c7aa8, de a 4 shorts) y rectángulos para el mouse (0x4c89d8): 400x48
#define ITEM_X 440
#define ITEM_Y 420
#define ITEM_W 400
#define ITEM_H 48

enum {
    ST_MAIN_IN = 10, ST_MAIN = 0xb, ST_MAIN_OUT = 0xc,
    ST_CONT_IN = 0x14, ST_CONT = 0x15, ST_CONT_OUT = 0x16,
    ST_EXTRA_IN = 0x28, ST_EXTRA = 0x29, ST_EXTRA_OUT = 0x2a,
    ST_START = 100, ST_LOAD = 200, ST_QLOAD = 0xd2, ST_OPTION = 300, ST_TO_EXTRA = 310,
};

int title_init(Title *t, int have_saves, int have_quick)
{
    memset(t, 0, sizeof *t);
    if (sheet_load(&t->sh, 3)) return -1;
    // FUN_00443ce0, primer cuadro: si hay partidas el cursor arranca en CONTINUE (y en LOAD o QUICK LOAD)
    if (have_saves) { t->sel[0] = 1; t->sel[1] = 0; }
    else if (have_quick) { t->sel[0] = 1; t->sel[1] = 1; }
    t->state = ST_MAIN_IN;   // 0x271c -> 10
    t->hover = t->pressed = -1;
    t->fade_in = 128;        // FUN_00443ce0: FUN_0040ba70(0,0,0) (captura en negro) + efecto 0 (FUN_0040bb70, 128 cuadros)
    snd_bgm_play(0);         // FUN_004492bb(bgm, 0)
    return 0;
}

int title_quieto(const Title *t)
{
    return t->fade_in <= 0 && (t->state == ST_MAIN || t->state == ST_CONT || t->state == ST_EXTRA);
}

void title_back(Title *t)
{
    // FUN_00412ca0 vuelve a ST_MAIN (0xb); FUN_00421760 / FUN_0041fac0 vuelven a ST_CONT (0x15)
    t->state = t->state == ST_OPTION ? ST_MAIN : ST_CONT;
}

void title_back_extra(Title *t, int extra_sel)
{
    // FUN_00443ce0:121-166: volver de los extras entra directo a ST_EXTRA_IN con sel[2] y BGM 0
    if (extra_sel < 0 || extra_sel > 4) extra_sel = 0;
    t->sel[0] = 3;
    t->sel[2] = extra_sel;
    t->state = ST_EXTRA_IN;
    t->t = 0;
    t->hover = t->pressed = -1;
    t->fade_in = 128;   // la entrada al modo 1 (FUN_00443ce0:76) es la misma: negro + efecto 0, 128 cuadros
    snd_bgm_play(0);
}

static int hit(const UiInput *in, int n)
{
    if (in->mx < ITEM_X || in->mx >= ITEM_X + ITEM_W) return -1;
    for (int i = 0; i < n; i++)
        if (in->my >= ITEM_Y + i * ITEM_H && in->my < ITEM_Y + (i + 1) * ITEM_H) return i;
    return -1;
}

// Navegación común de los menús (casos 0xb, 0x15, 0x29): mouse encima, arriba/abajo con vuelta.
// Devuelve 1 si se confirmó.
static int nav(Title *t, int *sel, int n, const UiInput *in)
{
    t->hover = hit(in, n);
    t->pressed = in->held ? t->hover : -1;
    if (t->hover >= 0) {
        if (*sel != t->hover) snd_sys_play(4);
        *sel = t->hover;
    }
    if (in->up) { snd_sys_play(4); *sel = *sel == 0 ? n - 1 : *sel - 1; }
    else if (in->down) { snd_sys_play(4); *sel = *sel == n - 1 ? 0 : *sel + 1; }
    else if (in->ok || (in->click && t->hover >= 0)) return 1;
    return 0;
}

int title_frame(Title *t, const UiInput *in)
{
    // FUN_00443ce0: mientras dura el fundido (DAT_00500a20 != 0) solo dibuja
    if (t->fade_in > 0) { t->fade_in--; return TITLE_NONE; }
    switch (t->state) {
    case ST_MAIN_IN: case ST_CONT_IN: case ST_EXTRA_IN:
        t->hover = t->pressed = -1;
        t->t += 4;
        if (t->t > 0x7f) { t->t = 0x80; t->state++; }
        break;
    case ST_MAIN_OUT: case ST_CONT_OUT: case ST_EXTRA_OUT:
        t->hover = t->pressed = -1;
        t->t -= 4;
        if (t->t < 1) { t->t = 0; t->state = t->next; }
        break;
    case ST_MAIN:
        if (!nav(t, &t->sel[0], 5, in)) break;
        snd_sys_play(1);
        switch (t->sel[0]) {
        case 0: t->next = ST_START; t->state = ST_MAIN_OUT; break;
        case 1: t->next = ST_CONT_IN; t->state = ST_MAIN_OUT; break;
        case 2: t->state = ST_OPTION; return TITLE_OPTION;   // OPTION (FUN_00412ca0)
        case 3: t->next = ST_EXTRA_IN; t->state = ST_MAIN_OUT; break;
        case 4: return TITLE_EXIT;   // FUN_004157f0: WM_CLOSE (el original pregunta antes)
        }
        break;
    case ST_CONT:
        if (in->cancel || in->rclick) { snd_sys_play(2); t->next = ST_MAIN_IN; t->state = ST_CONT_OUT; break; }
        if (!nav(t, &t->sel[1], 2, in)) break;
        snd_sys_play(1);
        t->state = t->sel[1] == 0 ? ST_LOAD : ST_QLOAD;
        return t->sel[1] == 0 ? TITLE_LOAD : TITLE_QUICK_LOAD;
    case ST_EXTRA:
        if (in->cancel || in->rclick) { snd_sys_play(2); t->next = ST_MAIN_IN; t->state = ST_EXTRA_OUT; break; }
        if (!nav(t, &t->sel[2], 5, in)) break;
        if ((t->sel[2] == 0 || t->sel[2] == 1) && !t->cleared) {
            // 0x443ce0.c:700-733: EXTRA STORY y DIARY bloqueados hasta completar el juego (SD_CLEARED & 1)
            snd_sys_play(2);
            break;
        }
        snd_sys_play(1);
        t->next = ST_TO_EXTRA;
        t->state = ST_EXTRA_OUT;
        break;
    case ST_TO_EXTRA:
        t->t += 2;
        if (t->t > 0x7f) {
            static const int acts[5] = {
                TITLE_EXTRA_STORY, TITLE_DIARY, TITLE_ALBUM, TITLE_MUSIC, TITLE_PLAYLOG
            };
            return acts[t->sel[2]];
        }
        break;
    case ST_START:
        t->t += 2;
        if (t->t > 0x7f) {
            snd_bgm_play(-1);   // FUN_00402c10
            return TITLE_NEW_GAME;
        }
        break;
    }
    return TITLE_NONE;
}

static void item(Title *t, int i, int normal, int hi)
{
    int sel = (t->state >= ST_EXTRA_IN && t->state <= ST_EXTRA_OUT) ? t->sel[2]
              : (t->state >= ST_CONT_IN && t->state <= ST_QLOAD) ? t->sel[1] : t->sel[0];
    // FUN_004110e0: el apretado con el mouse (DAT_067ceee4 2/3) va con el tono del PS 13 (dorado);
    // el elegido (también el que está bajo el mouse), resaltado
    int id = normal;
    if (t->pressed == i) id = 20000 + hi;
    else if (sel == i) id = hi;
    uint8_t c[4] = {(uint8_t)(t->t * 255 / 128), 255, 255, 255};   // FUN_00443c30
    sheet_quad(&t->sh, id, ITEM_X, ITEM_Y + i * ITEM_H, 1, 0, c);
}

void title_draw(Title *t)
{
    sheet_quad(&t->sh, 0, 0, 0, 1, 0, NULL);     // fondo
    sheet_quad(&t->sh, 2, 0, 680, 1, 0, NULL);   // ©
    sheet_quad(&t->sh, 1, 128, 48, 1, 0, NULL);  // logo (FUN_0043c960 en 0x4c7aa0)
    switch (t->state) {
    case ST_MAIN_IN: case ST_MAIN: case ST_MAIN_OUT: case ST_OPTION:
        for (int i = 0; i < 5; i++) item(t, i, 4 + 2 * i, 5 + 2 * i);
        break;
    case ST_CONT_IN: case ST_CONT: case ST_CONT_OUT: case ST_LOAD: case ST_QLOAD:
        item(t, 0, 14, 15);
        item(t, 1, 16, 17);
        break;
    case ST_EXTRA_IN: case ST_EXTRA: case ST_EXTRA_OUT:
        item(t, 0, t->cleared ? 18 : 28, t->cleared ? 19 : 29);
        item(t, 1, t->cleared ? 26 : 28, t->cleared ? 27 : 29);
        item(t, 2, 20, 21);
        item(t, 3, 22, 23);
        item(t, 4, 24, 25);
        break;
    case ST_START:
    case ST_TO_EXTRA:
        ui_fade(t->t * 255 / 128);
        break;
    }
    if (t->fade_in > 0) ui_fade((t->fade_in * 255) / 128);
}
