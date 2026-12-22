#include "cp932.h"

#include "cp932_tabla.h"

long cp932_a_unicode(const unsigned char *s, size_t n, int *largo)
{
    if (!n) return -1;
    unsigned c = s[0];
    int l = c >= 0x81 && c <= 0x9f ? (int)c - 0x81 : c >= 0xe0 && c <= 0xfc ? (int)c - 0xe0 + 31 : -1;
    if (l < 0) {
        *largo = 1;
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
