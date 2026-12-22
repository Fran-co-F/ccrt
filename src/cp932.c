#include "cp932.h"

#include "cp932_tabla.h"

// 0xA1-0xDF (63, un byte) y 0xF040-0xF9FC: 10 bytes altos x 188 bajos (0x40-0xfc sin 0x7f)
static uint32_t gaiji[63 + 10 * 188];

static int gaiji_pos(int codigo)
{
    if (codigo >= 0xa1 && codigo <= 0xdf) return codigo - 0xa1 + 10 * 188;
    int hi = codigo >> 8, lo = codigo & 0xff;
    if (hi < 0xf0 || hi > 0xf9 || lo < 0x40 || lo > 0xfc || lo == 0x7f) return -1;
    return (hi - 0xf0) * 188 + lo - 0x40 - (lo > 0x7f);
}

void cp932_gaiji(int codigo, uint32_t u)
{
    int p = gaiji_pos(codigo);
    if (p >= 0) gaiji[p] = u;
}

uint32_t cp932_gaiji_de(int codigo)
{
    int p = gaiji_pos(codigo);
    return p < 0 ? 0 : gaiji[p];
}

long cp932_a_unicode(const unsigned char *s, size_t n, int *largo)
{
    if (!n) return -1;
    unsigned c = s[0];
    if (c >= 0xf0 && c <= 0xf9 && n >= 2) {
        uint32_t g = cp932_gaiji_de(c << 8 | s[1]);
        if (g) { *largo = 2; return (long)g; }
    }
    int l = c >= 0x81 && c <= 0x9f ? (int)c - 0x81 : c >= 0xe0 && c <= 0xfc ? (int)c - 0xe0 + 31 : -1;
    if (l < 0) {
        *largo = 1;
        if (c >= 0xa1 && c <= 0xdf && gaiji[c - 0xa1 + 10 * 188]) return (long)gaiji[c - 0xa1 + 10 * 188];
        return cp932_1[c] == 0xffff ? -1 : cp932_1[c];
    }
    if (n < 2 || s[1] < 0x40 || s[1] > 0xfc) return -1;
    uint16_t u = cp932_2[l][s[1] - 0x40];
    *largo = 2;
    return u == 0xffff ? -1 : u;
}

int cp932_desde_unicode(uint32_t cp)
{
    int lo = 0, hi = CP932_REV_N - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (cp932_rev[m][0] == cp) return cp932_rev[m][1];
        if (cp932_rev[m][0] < cp) lo = m + 1;
        else hi = m - 1;
    }
    return -1;
}
