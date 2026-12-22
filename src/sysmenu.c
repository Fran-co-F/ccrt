#include "sysmenu.h"
#include "exe.h"
#include "snd.h"
#include <stdio.h>

// Rectángulos del mouse (0x4c9290): 12 ítems de 312x48 en x = 0, y = 28 + 56 i; BACK 128x32 en (1136, 684)
static int hit(const UiInput *in)
{
    if (in->mx >= 1136 && in->mx < 1136 + 128 && in->my >= 684 && in->my < 684 + 32) return SM_BACK;
    if (in->mx < 0 || in->mx >= 312) return -1;
    for (int i = 0; i < 12; i++)
        if (in->my >= 28 + 56 * i && in->my < 28 + 56 * i + 48) return i;
    return -1;
}

int sysmenu_frame(SysMenu *m, const UiInput *in, int disabled)
{
    int h = hit(in);
    if (h >= 0 && h != m->hover && h != m->sel) snd_sys_play(4);
    m->hover = h;
    m->pressed = in->held ? h : -1;
    if (h >= 0 && h < 12) m->sel = h;
    if (in->up) { snd_sys_play(4); m->sel = m->sel == 0 ? 11 : m->sel - 1; return SM_NONE; }
    if (in->down) { snd_sys_play(4); m->sel = m->sel == 11 ? 0 : m->sel + 1; return SM_NONE; }
    if (in->cancel || in->rclick || (in->click && h == SM_BACK)) { snd_sys_play(2); return SM_BACK; }
    if (in->ok || (in->click && h >= 0)) {
        // 0x435e84: ítem deshabilitado suena 3 y no cierra el menú
        if (disabled & (1 << m->sel)) { snd_sys_play(3); return SM_NONE; }
        snd_sys_play(1);
        return m->sel;
    }
    return SM_NONE;
}

void sysmenu_draw(SysMenu *m, Sheet *sys0, int scene_title, int bgm,
                  void (*text)(const char *sjis, float x, float y))
{
    sheet_quad(sys0, 0, 0, 0, 1, 0, NULL);
    for (int i = 0; i < 12; i++) {
        // FUN_004110e0(i, i + 13): con el mouse encima, otro tono; con teclado, el elegido resaltado
        int id = i + 1;
        if (m->pressed == i) id = 20000 + i + 13;
        else if (m->sel == i) id = i + 13;
        sheet_quad(sys0, id, 0, 28 + 56 * i, 1, 0, NULL);
    }
    // FUN_00410f30: BACK apretado = 20141 (dorado), si no 140 (o 141 elegido)
    sheet_quad(sys0, m->pressed == SM_BACK ? 20141 : m->hover == SM_BACK ? 141 : 140, 1136, 684, 1, 0, NULL);

    // FUN_00430860: música (0x4c8968) en (353, 609) y escena (0x4c82c8, op 3b) en (353, 555)
    char line[200];
    const char *nm = bgm >= 0 && bgm < 27 ? exe_str_table(0x4c8968, bgm) : NULL;
    if (nm) snprintf(line, sizeof line, "\x81\xf4\x81\x46%s", nm);
    else snprintf(line, sizeof line, "\x81\xf4\x81\x46\x81|\x81|\x81|\x81|\x81|\x81|");
    text(line, 353, 609);
    nm = scene_title >= 0 && scene_title < 45 ? exe_str_table(0x4c82c8, scene_title) : NULL;
    if (nm) snprintf(line, sizeof line, "\x83V\x81[\x83\x93\x81@\x81@\x81\x46%s", nm);
    else snprintf(line, sizeof line, "\x83V\x81[\x83\x93\x81@\x81@\x81\x46\x81|\x81|\x81|\x81|\x81|\x81|");
    text(line, 353, 555);
}
