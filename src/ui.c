#include "ui.h"
#include "nitido.h"
#include "arc.h"
#include "img.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Renderer *ren;
static Cpk sys_cpk;
static int sys_ok;

void ui_init(SDL_Renderer *r, const char *datadir)
{
    ren = r;
    char p[1200];
    snprintf(p, sizeof p, "%s/sys.cpk", datadir);
    if (cpk_open(&sys_cpk, p)) fprintf(stderr, "no pude abrir %s\n", p);
    else sys_ok = 1;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static SDL_Texture *make_tex(const uint8_t *px, int w, int h)
{
    SDL_Texture *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    SDL_UpdateTexture(t, NULL, px, w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return t;
}

static int sheet_from_buf(Sheet *s, const uint8_t *d, size_t dn)
{
    if (dn < 4) return -1;
    uint32_t first = le32(d);
    if (first > dn) first = (uint32_t)dn;
    int cnt = (int)(first / 16);
    s->n = cnt;
    s->tex = calloc(cnt, sizeof *s->tex);
    s->dim = calloc(cnt, sizeof *s->dim);
    s->hue = calloc(cnt, sizeof *s->hue);
    s->gray = calloc(cnt, sizeof *s->gray);
    s->px = calloc(cnt, sizeof *s->px);
    s->w = calloc(cnt, sizeof *s->w);
    s->h = calloc(cnt, sizeof *s->h);
    for (int k = 0; k < cnt; k++) {
        uint32_t off = le32(d + k * 16), sz = le32(d + k * 16 + 4);
        if ((size_t)off + sz > dn) continue;
        Image im;
        if (img_decode_xtx(d + off, sz, &im)) continue;
        s->tex[k] = make_tex(im.rgba, im.w, im.h);
        s->w[k] = im.w;
        s->h[k] = im.h;
        s->px[k] = im.rgba;   // se queda con los píxeles
    }
    return 0;
}

static uint8_t *sys_read_decomp(int file, size_t *out_n)
{
    if (!sys_ok) return NULL;
    size_t n;
    uint8_t *raw = cpk_read(&sys_cpk, file, &n);
    if (!raw) return NULL;
    uint8_t *d = raw;
    size_t dn = n;
    if (n >= 4 && le32(raw) > n) {   // LZSS
        d = lzss_decompress(raw, n, &dn);
        free(raw);
        if (!d) return NULL;
    }
    *out_n = dn;
    return d;
}

int sheet_load(Sheet *s, int file)
{
    memset(s, 0, sizeof *s);
    size_t dn;
    uint8_t *d = sys_read_decomp(file, &dn);
    if (!d) return -1;
    int r = sheet_from_buf(s, d, dn);
    free(d);
    return r;
}

int sheet_load_sub(Sheet *s, int file, int sub)
{
    memset(s, 0, sizeof *s);
    size_t dn;
    uint8_t *d = sys_read_decomp(file, &dn);
    if (!d) return -1;
    if (dn < 4 || sub < 0) { free(d); return -1; }
    uint32_t first = le32(d);
    if (first > dn || (uint32_t)(sub + 1) * 16 > first) { free(d); return -1; }
    uint32_t off = le32(d + sub * 16), sz = le32(d + sub * 16 + 4);
    if ((size_t)off + sz > dn) { free(d); return -1; }
    int r = sheet_from_buf(s, d + off, sz);
    free(d);
    return r;
}

void sheet_free(Sheet *s)
{
    for (int k = 0; k < s->n; k++) {
        if (s->tex[k]) SDL_DestroyTexture(s->tex[k]);
        if (s->dim[k]) SDL_DestroyTexture(s->dim[k]);
        if (s->hue[k]) SDL_DestroyTexture(s->hue[k]);
        if (s->gray[k]) SDL_DestroyTexture(s->gray[k]);
        free(s->px[k]);
    }
    free(s->tex); free(s->dim); free(s->hue); free(s->gray); free(s->px); free(s->w); free(s->h);
    memset(s, 0, sizeof *s);
}

// Pixel shader 13 de sys.cpk #11 (FUN_00417e90, constante c1 = tono en grados, saturación, luz):
//   Y = .3R + .59G + .11B; C = |(R-Y, B-Y)| * (1 + sat); θ = atan2(R-Y, B-Y) + tono
//   Y' = luz >= 0 ? Y + (1-Y) luz : Y (1 + luz)
//   R = Y' + C sin θ; B = Y' + C cos θ; G = Y' - (.3/.59) C sin θ - (.11/.59) C cos θ
static SDL_Texture *hsl_variant(Sheet *s, int k, float hue, float sat, float light)
{
    int w = s->w[k], h = s->h[k];
    uint8_t *o = malloc((size_t)w * h * 4);
    const uint8_t *p = s->px[k];
    for (int i = 0; i < w * h; i++) {
        float r = p[i * 4] / 255.0f, g = p[i * 4 + 1] / 255.0f, b = p[i * 4 + 2] / 255.0f;
        float y = 0.3f * r + 0.59f * g + 0.11f * b;
        float cr = r - y, cb = b - y;
        float c = sqrtf(cr * cr + cb * cb) * (1 + sat);
        float th = atan2f(cr, cb) + hue * (float)M_PI / 180.0f;
        float yy = light >= 0 ? y + (1 - y) * light : y * (1 + light);
        float sn = sinf(th), cs = cosf(th);
        float rgb[3] = {yy + c * sn, yy - 0.508475f * c * sn - 0.186441f * c * cs, yy + c * cs};
        for (int j = 0; j < 3; j++) {
            float v = rgb[j] < 0 ? 0 : rgb[j] > 1 ? 1 : rgb[j];
            o[i * 4 + j] = (uint8_t)lroundf(v * 255);
        }
        o[i * 4 + 3] = p[i * 4 + 3];
    }
    SDL_Texture *t = make_tex(o, w, h);
    free(o);
    return t;
}

void ui_sobre_letras(const SDL_Vertex *v, int n)
{
    float x0 = v[0].position.x, y0 = v[0].position.y, x1 = x0, y1 = y0;
    for (int i = 1; i < n; i++) {
        x0 = fminf(x0, v[i].position.x);
        y0 = fminf(y0, v[i].position.y);
        x1 = fmaxf(x1, v[i].position.x);
        y1 = fmaxf(y1, v[i].position.y);
    }
    nitido_imagen(x0, y0, x1 - x0, y1 - y0);
}

// La textura de ese id (con su variante de color) y su índice en la hoja; NULL si no hay
static SDL_Texture *de_id(Sheet *s, int id, int *cual)
{
    int k = id >= 30000 ? id - 30000 : id >= 20000 ? id - 20000 : id >= 10000 ? id - 10000 : id;
    if (k < 0 || k >= s->n || !s->tex[k]) return NULL;
    SDL_Texture *t = s->tex[k];
    *cual = k;
    if (id >= 30000) {
        if (!s->gray[k]) s->gray[k] = hsl_variant(s, k, 0, -1, -0.5f);
        t = s->gray[k];
    } else if (id >= 20000) {
        if (!s->hue[k]) s->hue[k] = hsl_variant(s, k, getenv("CCRT_HUE") ? (float)atof(getenv("CCRT_HUE")) : -155, 0, 0);
        t = s->hue[k];
    } else if (id >= 10000) {
        if (!s->dim[k]) s->dim[k] = hsl_variant(s, k, 0, 0, -0.2f);
        t = s->dim[k];
    }
    *cual = k;
    return t;
}

void sheet_quad_alto(Sheet *s, int id, float x, float y, float h)
{
    int k;
    SDL_Texture *t = de_id(s, id, &k);
    if (!t) return;
    const float w = s->w[k], alto = s->h[k], b = 8;
    const float py[4] = {0, b, h - b, h}, ty[4] = {0, b, alto - b, alto};
    nitido_imagen(x, y, w, h);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    for (int i = 0; i < 3; i++) {
        SDL_FRect de = {0, ty[i], w, ty[i + 1] - ty[i]}, a = {x + D3D_OFS, y + py[i] + D3D_OFS, w, py[i + 1] - py[i]};
        SDL_RenderTexture(ren, t, &de, &a);
    }
}

void sheet_boton(Sheet *s, int id, const BotonCorte *c, float x, float y, float w, float h)
{
    int k;
    SDL_Texture *t = de_id(s, id, &k);
    if (!t) return;
    float punta = fminf(c->punta * h / c->alto, w / 2);
    nitido_imagen(x, y, w, h);
    SDL_FRect o = {c->x1 - c->punta, c->y0, c->punta, c->alto}, liso = {c->liso, c->y0, 1, c->alto};
    SDL_FRect izq = {x, y, punta, h}, medio = {x + punta, y, w - 2 * punta, h}, der = {x + w - punta, y, punta, h};
    SDL_RenderTextureRotated(ren, t, &o, &izq, 0, NULL, SDL_FLIP_HORIZONTAL);
    SDL_RenderTexture(ren, t, &liso, &medio);
    SDL_RenderTexture(ren, t, &o, &der);
}

void sheet_quad(Sheet *s, int id, float x, float y, float scale, float ang, const uint8_t *argb)
{
    int k;
    SDL_Texture *t = de_id(s, id, &k);
    if (!t) return;
    float w = s->w[k], h = s->h[k], cx = x + w / 2, cy = y + h / 2;
    float c = cosf(ang), sn = sinf(ang);
    SDL_FColor col = {1, 1, 1, 1};
    if (argb) col = (SDL_FColor){argb[1] / 255.0f, argb[2] / 255.0f, argb[3] / 255.0f, argb[0] / 255.0f};
    SDL_Vertex v[4];
    float px[4] = {0, w, w, 0}, py[4] = {0, 0, h, h};
    for (int i = 0; i < 4; i++) {
        float dx = (x + px[i] - cx) * scale, dy = (y + py[i] - cy) * scale;
        v[i].position.x = cx + dx * c - dy * sn + D3D_OFS;
        v[i].position.y = cy + dx * sn + dy * c + D3D_OFS;
        v[i].color = col;
        v[i].tex_coord.x = px[i] / w;
        v[i].tex_coord.y = py[i] / h;
    }
    int idx[6] = {0, 1, 2, 0, 2, 3};
    ui_sobre_letras(v, 4);
    SDL_RenderGeometry(ren, t, v, 4, idx, 6);
}

void ui_fade_rgb(uint8_t r, uint8_t g, uint8_t b, int alpha)
{
    if (alpha <= 0) return;
    nitido_imagen(0, 0, 1280, 720);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, r, g, b, (uint8_t)(alpha > 255 ? 255 : alpha));
    SDL_RenderFillRect(ren, NULL);
}

void ui_fade(int alpha)
{
    ui_fade_rgb(0, 0, 0, alpha);
}

void ui_rect_rgba(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    SDL_FRect rc = {x, y, w, h};
    nitido_imagen(x, y, w, h);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, r, g, b, a);
    SDL_RenderFillRect(ren, &rc);
}

void ui_clip(int x, int y, int w, int h)
{
    SDL_Rect r = {x, y, w < 0 ? 0 : w, h < 0 ? 0 : h};
    nitido_recorte(&r);
}

void ui_unclip(void)
{
    nitido_recorte(NULL);
}
