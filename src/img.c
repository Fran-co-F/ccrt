#include "img.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// XGAddress2DTiledOffset: índice (en texels) del texel (x,y) en una textura tileada de Xbox 360.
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

// Bloque DXT5 de 16 bytes (ya con las palabras de 16 bits en orden little-endian) -> 4x4 RGBA.
static void dxt5_block(const uint8_t *b, uint8_t out[16][4])
{
    uint8_t a[8] = {b[0], b[1]};
    if (a[0] > a[1]) for (int k = 2; k < 8; k++) a[k] = ((8 - k) * a[0] + (k - 1) * a[1]) / 7;
    else {
        for (int k = 2; k < 6; k++) a[k] = ((6 - k) * a[0] + (k - 1) * a[1]) / 5;
        a[6] = 0;
        a[7] = 255;
    }
    uint64_t ab = 0;
    for (int i = 0; i < 6; i++) ab |= (uint64_t)b[2 + i] << (8 * i);
    uint16_t c0 = b[8] | b[9] << 8, c1 = b[10] | b[11] << 8;
    int p[4][3];
    p[0][0] = (c0 >> 11 & 31) * 255 / 31; p[0][1] = (c0 >> 5 & 63) * 255 / 63; p[0][2] = (c0 & 31) * 255 / 31;
    p[1][0] = (c1 >> 11 & 31) * 255 / 31; p[1][1] = (c1 >> 5 & 63) * 255 / 63; p[1][2] = (c1 & 31) * 255 / 31;
    for (int k = 0; k < 3; k++) {
        p[2][k] = (2 * p[0][k] + p[1][k]) / 3;
        p[3][k] = (p[0][k] + 2 * p[1][k]) / 3;
    }
    uint32_t idx = b[12] | b[13] << 8 | b[14] << 16 | (uint32_t)b[15] << 24;
    for (int i = 0; i < 16; i++) {
        int ci = idx >> (2 * i) & 3;
        out[i][0] = p[ci][0];
        out[i][1] = p[ci][1];
        out[i][2] = p[ci][2];
        out[i][3] = a[ab >> (3 * i) & 7];
    }
}

int img_decode_xtx(const uint8_t *d, size_t n, Image *out)
{
    memset(out, 0, sizeof *out);
    if (n < 0x20 || memcmp(d, "xtx", 4)) return -1;
    // +4: formato (0 ARGB8888, 1 = 4444 de la fuente, 2 = DXT5), +8/+12: tamaño de la textura (alineado),
    // +16/+20: tamaño útil, +24/+28: posición. Los bytes por píxel se deducen del tamaño.
    uint32_t w = be32(d + 16), h = be32(d + 20);
    uint32_t aw = be32(d + 8), ah = be32(d + 12);
    if (aw < w) aw = (w + 31) & ~31u;
    if (ah < h) ah = (h + 31) & ~31u;
    if (!w || !h || w > 8192 || h > 8192) return -1;
    const uint8_t *px = d + 0x20;
    size_t avail = n - 0x20;
    int bpp = (int)(avail / ((size_t)aw * ah));
    out->w = w;
    out->h = h;
    out->ox = (int32_t)be32(d + 24);
    out->oy = (int32_t)be32(d + 28);
    out->rgba = calloc((size_t)w * h, 4);
    if (bpp == 1) {   // DXT5: bloques de 4x4 tileados como texels de 16 bytes
        uint32_t bw = aw / 4, bh = ah / 4;
        size_t nb = avail / 16;
        for (uint32_t by = 0; by < bh && by * 4 < h; by++)
            for (uint32_t bx = 0; bx < bw && bx * 4 < w; bx++) {
                size_t t = x360_offset(bx, by, bw, 16);
                if (t >= nb) continue;
                uint8_t blk[16], pix[16][4];
                for (int i = 0; i < 16; i += 2) { blk[i] = px[t * 16 + i + 1]; blk[i + 1] = px[t * 16 + i]; }
                dxt5_block(blk, pix);
                for (int i = 0; i < 16; i++) {
                    uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                    if (x < w && y < h) memcpy(out->rgba + ((size_t)y * w + x) * 4, pix[i], 4);
                }
            }
        return 0;
    }
    if (bpp != 4 && bpp != 2) { img_free(out); return -1; }
    size_t ntex = avail / bpp;
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *dst = out->rgba + (size_t)y * w * 4;
        for (uint32_t x = 0; x < w; x++, dst += 4) {
            size_t t = x360_offset(x, y, aw, bpp);
            if (t >= ntex) continue;
            const uint8_t *s = px + t * bpp;
            if (bpp == 4) {          // ARGB (big-endian)
                dst[0] = s[1]; dst[1] = s[2]; dst[2] = s[3]; dst[3] = s[0];
            } else {                 // 16 bits: crudo (la fuente se decodifica aparte)
                dst[0] = s[0]; dst[1] = s[1]; dst[2] = 0; dst[3] = 255;
            }
        }
    }
    return 0;
}

// PNG (de un mod): una sola imagen, RGBA sin premultiplicar como la que sale de xtx
static int decode_png(const uint8_t *d, size_t n, Image *out)
{
    SDL_Surface *s = SDL_LoadPNG_IO(SDL_IOFromConstMem(d, n), true);
    if (!s) return -1;
    SDL_Surface *c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(s);
    if (!c) return -1;
    memset(out, 0, sizeof *out);
    out->w = c->w;
    out->h = c->h;
    out->rgba = malloc((size_t)c->w * c->h * 4);
    if (out->rgba)
        for (int y = 0; y < c->h; y++)
            memcpy(out->rgba + (size_t)y * c->w * 4, (const uint8_t *)c->pixels + (size_t)y * c->pitch, (size_t)c->w * 4);
    SDL_DestroySurface(c);
    return out->rgba ? 0 : -1;
}

int img_decode_container(const uint8_t *d, size_t n, Image *out, int max)
{
    if (max > 0 && n >= 8 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8)) return decode_png(d, n, out) ? 0 : 1;
    if (n >= 4 && !memcmp(d, "xtx", 4)) return img_decode_xtx(d, n, out) ? 0 : 1;
    if (n < 16) return 0;
    uint32_t first = le32(d);
    if (first > n) first = (uint32_t)n;
    int cnt = (int)(first / 16), got = 0;
    for (int k = 0; k < cnt && got < max; k++) {
        uint32_t off = le32(d + k * 16), sz = le32(d + k * 16 + 4);
        if ((size_t)off + sz > n || sz < 0x20) continue;
        if (!img_decode_xtx(d + off, sz, &out[got])) got++;
    }
    return got;
}

void img_free(Image *im)
{
    free(im->rgba);
    im->rgba = NULL;
}
