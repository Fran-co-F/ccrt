#include "help.h"
#include "snd.h"
#include <string.h>

// FUN_00413af0: muestra sys.cpk #5 en (0, 0) y el botón BACK (0x4c9bcc: 1136, 684, 128x32).
// Se cierra con clic derecho, Backspace, tecla H, clic en BACK o Enter cuando BACK tiene foco.
static int hit_back(const UiInput *in)
{
    return in->mx >= 1136.0f && in->mx < 1136.0f + 128.0f && in->my >= 684.0f && in->my < 684.0f + 32.0f;
}

int help_open(Help *h)
{
    memset(h, 0, sizeof *h);
    if (sheet_load(&h->sh, 5) || h->sh.n < 1) return -1;
    h->focus = 4;
    h->fade_in = 16;
    return 0;
}

void help_close(Help *h)
{
    if (h->sh.n) sheet_free(&h->sh);
}

int help_frame(Help *h, const UiInput *in, int key_h)
{
    // FUN_00413af0 caso 3: mientras dura el fundido (DAT_00500a20 != 0) solo dibuja
    if (h->fade_in > 0) { h->fade_in--; return 0; }
    int hb = hit_back(in);
    if (hb && !h->hover && h->focus != 3) snd_sys_play(4);
    h->hover = hb;
    h->pressed = (hb && in->held) ? 1 : 0;
    if (hb) h->focus = 3;

    if (in->up || in->down || in->left || in->right) {
        if (h->focus == 4) {
            snd_sys_play(4);
            h->focus = 3;
        }
        return 0;
    }
    if (in->cancel || in->rclick || key_h || (in->click && hb) || (in->ok && h->focus == 3)) {
        snd_sys_play(2);
        return 1;
    }
    return 0;
}

void help_draw(const Help *h, Sheet *sys0)
{
    if (h->sh.n > 0) sheet_quad((Sheet *)&h->sh, 0, 0, 0, 1, 0, NULL);
    int bid = h->pressed ? 20141 : (h->hover || h->focus == 3) ? 141 : 140;
    sheet_quad(sys0, bid, 1136, 684, 1, 0, NULL);
}
