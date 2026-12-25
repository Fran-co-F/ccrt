#include "font.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arc.h"
#include "cp932.h"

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
    if (cp >= 0x21 && cp <= 0x7e) cp += 0xfee0;   // ASCII -> ancho completo
    else if (cp == ' ') cp = 0x3000;
    return cp932_desde_unicode(cp);   // solo los de dos bytes (cp932.c)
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
/* ---- gaiji con una fuente TrueType (stb_truetype) ---- */

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#include "ext/stb_truetype.h"   // la implementación, en fuentes.c
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static stbtt_fontinfo ttf;
static unsigned char *ttf_datos;
// Celda de 48 con el mismo valor por píxel que font48 (0..1): hasta 0.5 el contorno negro, de ahí al
// blanco el relleno (font_render: alfa = min(1, 2v), color = max(0, 2v - 1)).
static float gaiji_celda[FONT_CELL * FONT_CELL];
static int gaiji_celda_de = -1;
// Medidas del ASCII de font48 (font_render a escala 1, relleno blanco): mayúsculas de 33 px y minúsculas
// de 23 con la base en y = 40, la n de 11 px de ancho, centradas en x = 14 de la media celda, trazos de
// 3 px y contorno de 2
#define CONTORNO 2
#define ALTO_MAYUS 33.0f
#define ALTO_X 23.0f
#define BASE 40
#define ANCHO_N 11.0f
#define CENTRO_MEDIO 14

// Índice de glyph_code (fila JIS * 94 + columna) -> código Shift-JIS de dos bytes
static int indice_a_sjis(int i)
{
    int r = i / 94, c = i % 94, hi = r / 2, lo;
    if (r & 1) lo = c + 0x9f;
    else { lo = c + 0x40; if (lo >= 0x7f) lo++; }
    return (hi + (hi < 31 ? 0x81 : 0xc1)) << 8 | lo;
}

int font_gaiji_load(const char *gaiji_txt, const char *ttf_path)
{
    size_t tam;
    char *todo = (char *)read_file(gaiji_txt, &tam);   // plat: también en el navegador
    if (!todo) return 0;
    int n = 0;
    char l[256];
    for (size_t pos = 0; pos < tam;) {
        size_t k = 0;
        while (pos < tam && todo[pos] != '\n' && k + 1 < sizeof l) l[k++] = todo[pos++];
        while (pos < tam && todo[pos] != '\n') pos++;
        pos++;
        l[k] = 0;
        char *eq = strchr(l, '=');
        if (!eq) continue;
        int codigo = (int)strtol(l, NULL, 16);
        const unsigned char *u = (const unsigned char *)eq + 1;   // un carácter UTF-8
        uint32_t cp = u[0];
        if (cp >= 0xf0 && u[1] && u[2] && u[3]) cp = (cp & 7) << 18 | (u[1] & 63u) << 12 | (u[2] & 63u) << 6 | (u[3] & 63u);
        else if (cp >= 0xe0 && u[1] && u[2]) cp = (cp & 15) << 12 | (u[1] & 63u) << 6 | (u[2] & 63u);
        else if (cp >= 0xc0 && u[1]) cp = (cp & 31) << 6 | (u[1] & 63u);
        if (cp >= 0x20) {
            cp932_gaiji(codigo, cp);
            n++;
        }
    }
    free(todo);
    if (ttf_path) {
        size_t tam;
        free(ttf_datos);
        ttf_datos = read_file(ttf_path, &tam);
        if (ttf_datos && !stbtt_InitFont(&ttf, ttf_datos, stbtt_GetFontOffsetForIndex(ttf_datos, 0))) {
            free(ttf_datos);
            ttf_datos = NULL;
        }
        if (!ttf_datos) fprintf(stderr, "fuente: no pude usar %s\n", ttf_path);
    }
    gaiji_celda_de = -1;
    return n;
}

// El carácter en la celda de 48 con el tamaño de los de font48. Los de un byte (medio ancho) van en la
// mitad izquierda, angostados como el ASCII de font48; los de dos, centrados en la celda.
static int gaiji_rasterizar(uint32_t cp, int medio)
{
    if (!ttf_datos) return 0;
    int g = stbtt_FindGlyphIndex(&ttf, (int)cp);
    if (!g) return 0;
    static unsigned char cob[FONT_CELL * FONT_CELL];
    memset(cob, 0, sizeof cob);
    // escala vertical: entre la que iguala las mayúsculas (H) y la que iguala las minúsculas (x) de font48;
    // horizontal (medio ancho): la n con el ancho de la de font48. Sin esas letras, el alto de la fuente.
    int hx0, hy0, hx1, hy1, x0, y0, x1, y1;
    float k = stbtt_ScaleForPixelHeight(&ttf, 40.0f), kx;
    if (stbtt_GetCodepointBox(&ttf, 'H', &hx0, &hy0, &hx1, &hy1) && hy1 > hy0) {
        float kh = ALTO_MAYUS / (float)(hy1 - hy0);
        k = kh;
        if (stbtt_GetCodepointBox(&ttf, 'x', &x0, &y0, &x1, &y1) && y1 > y0) k = (kh + ALTO_X / (float)(y1 - y0)) / 2;
    }
    kx = k;
    int ancho = medio ? FONT_CELL / 2 : FONT_CELL, centro = medio ? CENTRO_MEDIO : FONT_CELL / 2;
    if (medio) {
        if (stbtt_GetCodepointBox(&ttf, 'n', &x0, &y0, &x1, &y1) && x1 > x0) kx = ANCHO_N / (float)(x1 - x0);
        stbtt_GetGlyphBox(&ttf, g, &x0, &y0, &x1, &y1);
        if ((x1 - x0) * kx > ancho - 8) kx = (float)(ancho - 8) / (float)(x1 - x0);   // que entre (m, w): 16 px como la m de font48
    }
    stbtt_GetGlyphBitmapBox(&ttf, g, kx, k, &x0, &y0, &x1, &y1);
    int w = x1 - x0, h = y1 - y0;
    int px = centro - w / 2, py = BASE + y0;   // centrado por la caja del carácter, como los de font48
    if (w <= 0 || h <= 0) return 1;   // espacio
    static unsigned char tmp[FONT_CELL * 2 * FONT_CELL * 2];
    if (w > FONT_CELL * 2 || h > FONT_CELL * 2) return 0;
    stbtt_MakeGlyphBitmap(&ttf, tmp, w, h, w, kx, k, g);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int cx = px + x, cy = py + y;
            if (cx >= 0 && cy >= 0 && cx < FONT_CELL && cy < FONT_CELL) cob[cy * FONT_CELL + cx] = tmp[y * w + x];
        }
    // trazo más grueso (font48 los tiene de 3 px): medio píxel de cada lado en horizontal
    static unsigned char gru[FONT_CELL * FONT_CELL];
    for (int y = 0; y < FONT_CELL; y++)
        for (int x = 0; x < FONT_CELL; x++) {
            int v = cob[y * FONT_CELL + x];
            int l = x > 0 ? cob[y * FONT_CELL + x - 1] : 0, r = x < FONT_CELL - 1 ? cob[y * FONT_CELL + x + 1] : 0;
            int m = (l > r ? l : r) * 5 / 8;
            gru[y * FONT_CELL + x] = (unsigned char)(v > m ? v : m);
        }
    memcpy(cob, gru, sizeof cob);
    // contorno: el máximo de la cobertura en un disco de radio CONTORNO
    for (int y = 0; y < FONT_CELL; y++)
        for (int x = 0; x < FONT_CELL; x++) {
            float rel = cob[y * FONT_CELL + x] / 255.0f, con = 0;
            for (int dy = -CONTORNO; dy <= CONTORNO; dy++)
                for (int dx = -CONTORNO; dx <= CONTORNO; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if (xx < 0 || yy < 0 || xx >= FONT_CELL || yy >= FONT_CELL) continue;
                    float d = sqrtf((float)(dx * dx + dy * dy)), peso = d <= CONTORNO - 0.5f ? 1 : d < CONTORNO + 0.5f ? CONTORNO + 0.5f - d : 0;
                    float v = cob[yy * FONT_CELL + xx] / 255.0f * peso;
                    if (v > con) con = v;
                }
            gaiji_celda[y * FONT_CELL + x] = 0.5f * con + 0.5f * rel;
        }
    return 1;
}

static float gaiji_nib(int lx, int ly)
{
    if (lx < 0 || ly < 0 || lx >= FONT_CELL || ly >= FONT_CELL) return 0;
    return gaiji_celda[ly * FONT_CELL + lx];
}

int font_render(int i, float scale, uint8_t *rgba, int max) { return font_render_k(i, scale, 1, rgba, max); }

int font_render_k(int i, float scale, float k, uint8_t *rgba, int max)
{
    int es_gaiji = 0;
    // un byte 0xA1-0xDF: glyph_code (vm.c) da 0x2ad + byte; dos bytes fuera de font48: los de usuario
    uint32_t cp = i >= 0x2ad + 0xa1 && i <= 0x2ad + 0xdf ? cp932_gaiji_de(i - 0x2ad) : 0;
    int medio = cp != 0;
    if (!cp && i >= 0 && !(lin && i / 4 < (fw / FONT_CELL) * (fh / FONT_CELL))) cp = cp932_gaiji_de(indice_a_sjis(i));
    if (cp) {
        if (gaiji_celda_de != i) {
            if (!gaiji_rasterizar(cp, medio)) return 0;
            gaiji_celda_de = i;
        }
        es_gaiji = 1;
    } else if (i >= 0 && !(lin && i / 4 < (fw / FONT_CELL) * (fh / FONT_CELL))) {
        return 0;
    }
    if ((!lin && !es_gaiji) || i < 0) return 0;
    int cell = i / 4, plane = i % 4;
    int cols = fw ? fw / FONT_CELL : 1;
    int cx = (cell % cols) * FONT_CELL, cy = (cell / cols) * FONT_CELL;
    if (!es_gaiji && cy + FONT_CELL > fh) return 0;
    float W = FONT_CELL * scale;
    int n = (int)ceilf(k == 1 ? W : (W + 0.5f) * k);
    if (n > max) n = max;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            // k > 1: el píxel x de la ventana cae en (x + 0.5) / k - 0.5 de los de 1280x720 (centros de D3D9)
            float px = k == 1 ? x : (x + 0.5f) / k - 0.5f, py = k == 1 ? y : (y + 0.5f) / k - 0.5f;
            float u = px / W * FONT_CELL - 0.5f, v = py / W * FONT_CELL - 0.5f;
            int x0 = (int)floorf(u), y0 = (int)floorf(v);
            float fx = u - x0, fy = v - y0;
            float a = es_gaiji ?
                      gaiji_nib(x0, y0) * (1 - fx) * (1 - fy) + gaiji_nib(x0 + 1, y0) * fx * (1 - fy) +
                      gaiji_nib(x0, y0 + 1) * (1 - fx) * fy + gaiji_nib(x0 + 1, y0 + 1) * fx * fy :
                      cell_nib(cx, cy, x0, y0, plane) * (1 - fx) * (1 - fy) +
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

int font_tiene(int i)
{
    if (!lin || i < 0) return 0;
    int cell = i / 4, cols = fw / FONT_CELL, cx = cell % cols * FONT_CELL, cy = cell / cols * FONT_CELL;
    if (cy + FONT_CELL > fh) return 0;
    for (int y = 0; y < FONT_CELL; y++)
        for (int x = 0; x < FONT_CELL; x++)
            if (cell_nib(cx, cy, x, y, i % 4) > 0) return 1;
    return 0;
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
