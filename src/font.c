#include "font.h"

#include <iconv.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "arc.h"

static uint8_t *lin;          // 16 bits por píxel, ya des-tileado (big-endian por píxel)
static int fw, fh;

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

// Igual que en img.c (XGAddress2DTiledOffset)
static uint32_t x360_offset(uint32_t x, uint32_t y, uint32_t width, uint32_t texel_pitch)
{
    uint32_t aw = (width + 31) & ~31u;
    uint32_t lb = (texel_pitch >> 2) + ((texel_pitch >> 1) >> (texel_pitch >> 2));
    uint32_t macro = ((x >> 5) + (y >> 5) * (aw >> 5)) << (lb + 7);
    uint32_t micro = ((x & 7) + ((y & 0xE) << 2)) << lb;
    uint32_t off = macro + ((micro & ~0xFu) << 1) + (micro & 0xF) + ((y & 1) << 4);
    uint32_t r = ((off & ~0x1FFu) << 3) + ((y & 16) << 7) + ((off & 0x1C0) << 2) +
                 (((((y & 8) >> 2) + (x >> 3)) & 3) << 6);
    return (r + (off & 0x3F)) >> lb;
}

int font_load(const char *path)
{
    size_t n;
    uint8_t *d = read_file(path, &n);
    if (!d || n < 0x20 || memcmp(d, "xtx", 4)) { free(d); return -1; }
    fw = be32(d + 8);
    fh = be32(d + 12);
    if ((size_t)fw * fh * 2 + 0x20 > n) { free(d); return -1; }
    lin = malloc((size_t)fw * fh * 2);
    for (int y = 0; y < fh; y++)
        for (int x = 0; x < fw; x++) {
            size_t t = x360_offset(x, y, fw, 2);
            memcpy(lin + ((size_t)y * fw + x) * 2, d + 0x20 + t * 2, 2);
        }
    free(d);
    return 0;
}

static int to_sjis(uint32_t cp)
{
    static iconv_t cd = (iconv_t)-1;
    if (cd == (iconv_t)-1) cd = iconv_open("CP932", "UTF-32LE");
    if (cp >= 0x21 && cp <= 0x7e) cp += 0xfee0;   // ASCII -> ancho completo
    else if (cp == ' ') cp = 0x3000;
    uint8_t in[4] = {cp, cp >> 8, cp >> 16, cp >> 24}, out[4];
    char *ib = (char *)in, *ob = (char *)out;
    size_t il = 4, ol = sizeof out;
    iconv(cd, NULL, NULL, NULL, NULL);
    if (iconv(cd, &ib, &il, &ob, &ol) == (size_t)-1 || sizeof out - ol != 2) return -1;
    return out[0] << 8 | out[1];
}

static float cell_nib(int cx, int cy, int lx, int ly, int plane)
{
    if (lx < 0 || ly < 0 || lx >= FONT_CELL || ly >= FONT_CELL) return 0;
    int gx = cx + lx, gy = cy + ly;
    if (gx < 0 || gy < 0 || gx >= fw || gy >= fh) return 0;
    const uint8_t *p = lin + ((size_t)gy * fw + gx) * 2;
    int v = plane == 0 ? p[0] >> 4 : plane == 1 ? p[0] & 15 : plane == 2 ? p[1] >> 4 : p[1] & 15;
    return v / 15.0f;
}

// Como lo dibuja el original: quad de 48*escala en una posición entera, muestreo bilineal del canal
// (centros de píxel de D3D9 en coordenadas enteras) y después el pixel shader 5 de sys.cpk #11:
// alfa = min(1, 2v), color = max(0, 2v - 1) (contorno negro, relleno blanco).
int font_render(int i, float scale, uint8_t *rgba, int max)
{
    if (!lin || i < 0) return 0;
    int cell = i / 4, plane = i % 4;
    int cols = fw / FONT_CELL;
    int cx = (cell % cols) * FONT_CELL, cy = (cell / cols) * FONT_CELL;
    if (cy + FONT_CELL > fh) return 0;
    float W = FONT_CELL * scale;
    int n = (int)ceilf(W);
    if (n > max) n = max;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float u = x / W * FONT_CELL - 0.5f, v = y / W * FONT_CELL - 0.5f;
            int x0 = (int)floorf(u), y0 = (int)floorf(v);
            float fx = u - x0, fy = v - y0;
            float a = cell_nib(cx, cy, x0, y0, plane) * (1 - fx) * (1 - fy) +
                      cell_nib(cx, cy, x0 + 1, y0, plane) * fx * (1 - fy) +
                      cell_nib(cx, cy, x0, y0 + 1, plane) * (1 - fx) * fy +
                      cell_nib(cx, cy, x0 + 1, y0 + 1, plane) * fx * fy;
            float al = 2 * a > 1 ? 1 : 2 * a, c = 2 * a - 1 < 0 ? 0 : 2 * a - 1;
            uint8_t *o = rgba + (y * n + x) * 4;
            o[0] = o[1] = o[2] = (uint8_t)lroundf(c * 255);
            o[3] = (uint8_t)lroundf(al * 255);
        }
    return n;
}

int font_index(uint32_t cp)
{
    int code = to_sjis(cp);
    if (code < 0) return -1;
    int hi = code >> 8, lo = code & 0xff;
    if (lo < 0x40 || lo == 0x7f || lo > 0xfc) return -1;
    int row = hi >= 0xe0 ? hi - 0xc1 : hi - 0x81;
    if (row < 0) return -1;
    return row * 188 + lo - 0x40 - (lo > 0x7f);
}
