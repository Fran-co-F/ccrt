#include "splash.h"
#include <string.h>

// FUN_00407260: secuencia 0x14 -> 0x15 -> 0x16 -> 0x17 -> 0x18 -> modo 1 (título).
// Carga sys.cpk #2 (4 texturas). Cada pantalla entra con efecto 3 (FUN_0040c710: 16 cuadros)
// desde negro (0) o blanco (1..3), espera hasta 0xc0 (192) cuadros o clic/Enter, y sale con
// DAT_004db5c4 += 4 hasta 0x80 (32 cuadros) hacia blanco (0..2) o negro (3).
enum { PH_IN = 0, PH_HOLD = 1, PH_OUT = 2 };

int splash_init(Splash *s)
{
    memset(s, 0, sizeof *s);
    if (sheet_load(&s->sh, 2) || s->sh.n < 1) return -1;
    s->idx = 0;
    s->phase = PH_IN;
    s->t = 0;
    return 0;
}

void splash_free(Splash *s)
{
    if (s->sh.n) sheet_free(&s->sh);
}

int splash_frame(Splash *s, const UiInput *in, int click)
{
    int skip = click || in->click || in->ok || in->rclick || in->cancel;
    switch (s->phase) {
    case PH_IN:
        if (skip) {
            s->phase = PH_OUT;
            s->t = 1;
            break;
        }
        if (++s->t >= 16) {
            s->phase = PH_HOLD;
            s->t = 0;
        }
        break;
    case PH_HOLD:
        s->t++;
        if (s->t >= 0xc0 || skip) {
            s->phase = PH_OUT;
            s->t = 1;
        }
        break;
    case PH_OUT:
        s->t += 4;
        if (s->t >= 0x80) {
            s->idx++;
            if (s->idx >= s->sh.n || s->idx >= 4) return 1;
            s->phase = PH_IN;
            s->t = 0;
        }
        break;
    }
    return 0;
}

void splash_draw(const Splash *s)
{
    if (s->idx < 0 || s->idx >= s->sh.n) return;
    sheet_quad((Sheet *)&s->sh, s->idx, 0, 0, 1, 0, NULL);
    if (s->phase == PH_IN) {
        // Caso 0x15 entra desde negro (FUN_0040ba70(0,0,0)); 0x16..0x18 desde blanco (0xff,0xff,0xff)
        uint8_t c = s->idx == 0 ? 0 : 255;
        int a = 255 - (s->t * 255) / 16;
        if (a > 0) ui_fade_rgb(c, c, c, a);
    } else if (s->phase == PH_OUT) {
        // Casos 0x15..0x17 salen a blanco; caso 0x18 (último) sale a negro
        uint8_t c = (s->idx + 1 < s->sh.n && s->idx < 3) ? 255 : 0;
        int a = (s->t * 255) >> 7;
        if (a > 255) a = 255;
        if (a > 0) ui_fade_rgb(c, c, c, a);
    }
}
