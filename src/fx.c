// Efectos del op 34: emisor FUN_00439db0, alta única FUN_004276b0, pool de partículas 0x4de608
// (FUN_0040b490, tabla 0x4c9fbc) y comandos de postproceso (FUN_004192c0, FUN_00419c60, FUN_00419870, FUN_00419570).
#include "azar.h"
#include "fx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FX_W 1280
#define FX_H 720

static SDL_Renderer *ren;
static Sheet *sys0_sh;

/* ---- partículas (0x4de608, stride 0x20) ---- */

typedef struct {
    int16_t type, ch;           // +0, +2 (canal del op 34 + 10)
    uint16_t t;                 // +4
    int16_t delay, x, y;        // +6, +8, +0xa
    int16_t bucket;             // +0x10
    int16_t p8, p9, p10, p11, p12;   // +0x12, +0x14, +0x16, +0x18, +0x1a (según el tipo)
} Particle;

#define PARTICLES 4096
static Particle parts[PARTICLES];
static int nparts;

#define BMIN (-0x40)
#define BMAX 0x80
#define NB (BMAX - BMIN + 1)

static int16_t clamp_bucket(int b) { return (int16_t)(b < BMIN ? BMIN : b > BMAX ? BMAX : b); }

static void spawn(const Particle *p)
{
    if (nparts < PARTICLES) parts[nparts++] = *p;
}

// FUN_0040b630: sacar las partículas de un canal
static void clear_ch(int ch)
{
    int k = 0;
    for (int i = 0; i < nparts; i++)
        if (parts[i].ch != ch) parts[k++] = parts[i];
    nparts = k;
}

void fx_reset(void) { nparts = 0; }

/* ---- efectos de pantalla que el emisor manda cada cuadro ---- */

enum { E_GRAY, E_BLUR, E_REFRACT };
typedef struct {
    int kind, bucket;
    uint8_t r, g, b, a;   // E_GRAY: color del vértice (FUN_00441640)
    int axis;             // E_BLUR: 0 horizontal, 1 vertical (FUN_00443220)
    float f;              // E_BLUR: sigma; E_REFRACT: c0.x del PS 11 (FUN_00441f90)
} Eff;

#define EFFS 16
static Eff effs[EFFS];
static int neffs;
static int has_refract;

static void add_eff(Eff e)
{
    e.bucket = clamp_bucket(e.bucket);
    if (neffs < EFFS) effs[neffs++] = e;
}

static unsigned fx_frame;    // DAT_00514aa8
static int fx_warned[32];

static uint8_t *pix, *tmp, *nmap;   // RGBA, FX_W x FX_H
static SDL_Texture *out_tex;

void fx_init(SDL_Renderer *r, Sheet *sys0)
{
    ren = r;
    sys0_sh = sys0;
}

void fx_free(void)
{
    if (out_tex) { SDL_DestroyTexture(out_tex); out_tex = NULL; }
    free(pix); free(tmp); free(nmap);
    pix = tmp = nmap = NULL;
}

void fx_emit(Vm *vm)
{
    fx_frame++;
    neffs = 0;
    has_refract = 0;
    for (int c = 0; c < 4; c++) {
        int16_t *f = vm->fx[c];   // tipo, capa (a), parámetro (b), cantidad (c)
        int is_new = (vm->fx_new & (1 << c)) != 0;
        if (is_new && f[0] == -2) clear_ch(c + 10);   // FUN_004276b0:151-153
        // FUN_004276b0:111-131: al activar tipo 14 (0xe) con cantidad > 0, crea `f[3]` partículas tipo 6 en grupo 0
        if (is_new && f[0] == 14 && f[3] > 0) {
            clear_ch(c + 10);
            for (int i = 0; i < f[3]; i++) {
                int16_t phase = (int16_t)(azar() % 360);
                int16_t rot = (int16_t)(((azar() % 360) * 0x10000) / 360);
                int16_t sc = (int16_t)((azar() & 0x7f) + 0x100);
                int16_t spd = (int16_t)((azar() & 0xff) + 0x40);
                int16_t y = (int16_t)(azar() % 0x4d0 - 0x100);
                int16_t x = (int16_t)(azar() % 0x500 - 0x80);
                Particle p = {.type = 6, .ch = (int16_t)(c + 10), .t = 0, .delay = 0,
                              .x = x, .y = y, .bucket = 0,
                              .p8 = spd, .p9 = f[2], .p10 = sc, .p11 = rot, .p12 = phase};
                spawn(&p);
            }
        }
        int bucket = 0x23 - f[1];
        switch (f[0]) {
        case -1: case -2: break;
        case 2:   // 0x439ea4: cuatro destellos por cuadro en lugares al azar, con hasta 31 cuadros de demora
            for (int k = 0; k < 4; k++) {
                Particle p = {.type = 2, .ch = (int16_t)(c + 10), .x = (int16_t)(azar() % 0x500),
                              .y = (int16_t)(azar() % 0x2d0), .delay = (int16_t)(azar() & 31),
                              .bucket = clamp_bucket(bucket), .p8 = (int16_t)((azar() & 63) + 0x40),
                              .p9 = 0xff, .p10 = 0xff, .p11 = 0xff};
                spawn(&p);
            }
            break;
        case 3:   // 0x439f26: un rayo de luz cada 8 cuadros desde arriba a la izquierda, fuera de pantalla
            if ((fx_frame & 7) == 0) {
                int k = azar() % 3 + 1;
                int16_t step = (int16_t)((int16_t)((k << 16) / 360) / 4);   // 45, 91 o 136 por cuadro
                int16_t thick = (int16_t)((azar() & 7) + 4);
                int16_t len = (int16_t)(azar() % 0xe1 + 0x96);
                int16_t delay = (int16_t)(azar() % 10);
                int16_t y = (int16_t)-(azar() % 0xc0);
                int16_t x = (int16_t)-(azar() % 0xc0);
                Particle p = {.type = 3, .ch = (int16_t)(c + 10), .x = x, .y = y, .delay = delay,
                              .bucket = clamp_bucket(bucket), .p8 = len, .p9 = thick,
                              .p10 = 0x2000, .p11 = step};
                spawn(&p);
            }
            break;
        case 10:  // 0x43a1ca: FUN_00441640, gris (c = 0) o sepia (c = 1) con alfa b (0..255)
            if (f[3] == 0) add_eff((Eff){.kind = E_GRAY, .bucket = bucket, .r = 0xff, .g = 0xff, .b = 0xff,
                                         .a = (uint8_t)f[2]});
            else if (f[3] == 1) add_eff((Eff){.kind = E_GRAY, .bucket = bucket, .r = 0x6b, .g = 0x4a, .b = 0x2b,
                                              .a = (uint8_t)f[2]});
            break;
        case 11:  // 0x43a231: FUN_00443220, desenfoque gaussiano sigma = b / 10 (c: 0 ambos, 1 x, 2 y)
            if (f[2] != 0) {
                float s = (float)(f[2] * 10.0 / 100.0);
                if (f[3] == 0 || f[3] == 1) add_eff((Eff){.kind = E_BLUR, .bucket = bucket, .axis = 0, .f = s});
                if (f[3] == 0 || f[3] == 2) add_eff((Eff){.kind = E_BLUR, .bucket = bucket, .axis = 1, .f = s});
            }
            break;
        case 14:  // 0x43a3e1: refracción (grupo 0: partículas tipo 6 -> PS 12 -> blur 5 -> mapa; grupo 0x23-a: PS 11)
            has_refract = 1;
            add_eff((Eff){.kind = E_REFRACT, .bucket = bucket, .f = (float)(f[2] * 0.0078125)});
            break;
        default:
            if (f[0] >= 0 && f[0] < 32 && !fx_warned[f[0]]) {
                fx_warned[f[0]] = 1;
                fprintf(stderr, "efecto %d del op 34 sin implementar\n", f[0]);
            }
            break;
        }
    }
    vm->fx_new = 0;
}

/* ---- dibujo de partículas ---- */

// FUN_00409060 (tipo 2): cuadrado de 2x2 girado 45 grados, baja medio píxel por cuadro y se apaga en 32
static void draw_spark(const Particle *p)
{
    float cx = p->x + 1.0f, cy = p->y + (p->t >> 1) + 1.0f, r = 1.41421356f;
    uint8_t a = (uint8_t)((32 - p->t) * 0x3fc >> 7);
    SDL_FColor col = {(uint8_t)p->p9 / 255.0f, (uint8_t)p->p10 / 255.0f, (uint8_t)p->p11 / 255.0f, a / 255.0f};
    SDL_Vertex v[4] = {
        {{cx + D3D_OFS, cy - r + D3D_OFS}, col, {0, 0}},
        {{cx + r + D3D_OFS, cy + D3D_OFS}, col, {0, 0}},
        {{cx + D3D_OFS, cy + r + D3D_OFS}, col, {0, 0}},
        {{cx - r + D3D_OFS, cy + D3D_OFS}, col, {0, 0}},
    };
    static const int idx[6] = {0, 1, 2, 0, 2, 3};
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(ren, NULL, v, 4, idx, 6);
}

// FUN_00409ad0 (tipo 3): rayo de luz. Rectángulo (0,0)-(2*p8, 2*p9), gris 0x80, alfa |sin(t*pi/32768)|*255
// en el borde x=0 y 0 en el otro; giro p10 (0x2000 = 45°), traslación (2x, 2y), mezcla aditiva (SRCALPHA + ONE).
static void draw_ray(const Particle *p)
{
    float s = sinf((float)(p->t * 3.141592025756836 * 3.0517578125e-05));
    int al = abs((int)(s * 255.0));
    if (al > 255) al = 255;
    float ang = (float)(p->p10 * 3.141592025756836 * 3.0517578125e-05);
    float c = cosf(ang), sn = sinf(ang);
    float w = (float)(p->p8 * 2), h = (float)(p->p9 * 2);
    float tx = p->x * 2.0f, ty = p->y * 2.0f;
    const float lu[4] = {0, 0, w, w}, lv[4] = {0, h, 0, h};
    SDL_Vertex v[4];
    for (int i = 0; i < 4; i++) {
        v[i].position.x = tx + lu[i] * c - lv[i] * sn + D3D_OFS;
        v[i].position.y = ty + lu[i] * sn + lv[i] * c + D3D_OFS;
        v[i].color = (SDL_FColor){128 / 255.0f, 128 / 255.0f, 128 / 255.0f, i < 2 ? al / 255.0f : 0.0f};
        v[i].tex_coord = (SDL_FPoint){0, 0};
    }
    static const int idx[6] = {0, 1, 2, 1, 3, 2};
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);
    SDL_RenderGeometry(ren, NULL, v, 4, idx, 6);
}

// FUN_0040ada0 (tipo 6): mapa de altura del efecto 14; dibuja sys.cpk #0[88] (256x256, 0x67c3500) en grupo 0
static void draw_heat_blob(const Particle *p)
{
    if (!sys0_sh) return;
    float scale = (float)p->p10 * 0.00390625f;
    int16_t sway_i = (int16_t)((((int)p->t + (int)p->p12) * 0x10000) / 360);
    float px = (float)p->x + sinf((float)(sway_i * 3.141592025756836 * 3.0517578125e-05)) * 16.0f;
    float py = (float)p->y - (float)((int)p->p8 * (int)p->t) * 0.00390625f;
    int16_t al_i = (int16_t)(int)(((double)p->t * 0.30000001192092896 + (double)p->p12) * 65536.0 / 360.0);
    uint8_t al = (uint8_t)(int)(sinf((float)(al_i * 3.141592025756836 * 3.0517578125e-05)) * 127.0f + 128.0f);
    float ang = (float)(p->p11 * 3.141592025756836 * 3.0517578125e-05);
    uint8_t argb[4] = {al, 255, 255, 255};
    sheet_quad(sys0_sh, 88, px, py, scale, ang, argb);
}

static void draw_particle(const Particle *p)
{
    if (p->delay) return;
    if (p->type == 2) draw_spark(p);
    else if (p->type == 3) draw_ray(p);
}

/* ---- efectos de pantalla en CPU sobre una copia del render target ---- */

static int ensure_bufs(void)
{
    if (!pix) {
        pix = malloc((size_t)FX_W * FX_H * 4);
        tmp = malloc((size_t)FX_W * FX_H * 4);
        nmap = malloc((size_t)FX_W * FX_H * 4);
    }
    return (pix && tmp && nmap) ? 0 : -1;
}

static int grab(void)
{
    if (ensure_bufs()) return -1;
    SDL_Surface *s = SDL_RenderReadPixels(ren, NULL);
    if (!s) return -1;
    if (s->format != SDL_PIXELFORMAT_ABGR8888) {
        SDL_Surface *cv = SDL_ConvertSurface(s, SDL_PIXELFORMAT_ABGR8888);
        SDL_DestroySurface(s);
        if (!(s = cv)) return -1;
    }
    if (s->w != FX_W || s->h != FX_H) { SDL_DestroySurface(s); return -1; }
    for (int y = 0; y < FX_H; y++)
        memcpy(pix + (size_t)y * FX_W * 4, (uint8_t *)s->pixels + (size_t)y * s->pitch, FX_W * 4);
    SDL_DestroySurface(s);
    return 0;
}

static void put(const uint8_t *src)
{
    if (!out_tex) {
        out_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, FX_W, FX_H);
        if (!out_tex) return;
        SDL_SetTextureBlendMode(out_tex, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(out_tex, SDL_SCALEMODE_NEAREST);
    }
    SDL_UpdateTexture(out_tex, NULL, src, FX_W * 4);
    SDL_RenderTexture(ren, out_tex, NULL, NULL);
}

// PS 7 (FUN_004192c0): gris = 0.30*R + 0.59*G + 0.11*B, multiplicado por color de vértice y mezclado con alfa
static void eff_gray(const Eff *e)
{
    if (grab()) return;
    float cr = e->r / 255.0f, cg = e->g / 255.0f, cb = e->b / 255.0f, a = e->a / 255.0f;
    for (size_t i = 0; i < (size_t)FX_W * FX_H * 4; i += 4) {
        uint8_t *q = pix + i;
        float g = q[2] / 255.0f * 0.11f + (q[0] / 255.0f * 0.30f + q[1] / 255.0f * 0.59f);
        q[0] = (uint8_t)((g * cr * a + q[0] / 255.0f * (1.0f - a)) * 255.0f + 0.5f);
        q[1] = (uint8_t)((g * cg * a + q[1] / 255.0f * (1.0f - a)) * 255.0f + 0.5f);
        q[2] = (uint8_t)((g * cb * a + q[2] / 255.0f * (1.0f - a)) * 255.0f + 0.5f);
        q[3] = 255;
    }
    put(pix);
}

// PS 9/10 (FUN_00419c60 / FUN_00419b60): desenfoque gaussiano de 16 muestras en ±1, ±3, ..., ±15 px (CLAMP)
static void blur_buf(const uint8_t *src_buf, uint8_t *dst_buf, int axis, float sigma)
{
    float w[8], sum = 0.0f, s2 = sigma * sigma;
    for (int i = 0; i < 8; i++) {
        float x = (float)(i * 2 + 1);
        w[i] = expf(-(x * x) * 0.5f / s2);
        sum += w[i] * 2.0f;
    }
    int wi[8];
    for (int i = 0; i < 8; i++) wi[i] = (int)(w[i] / sum * 65536.0f + 0.5f);
    int n = axis ? FX_H : FX_W, m = axis ? FX_W : FX_H;
    size_t step = axis ? (size_t)FX_W * 4 : 4, line = axis ? 4 : (size_t)FX_W * 4;
    for (int j = 0; j < m; j++) {
        const uint8_t *src = src_buf + j * line;
        uint8_t *dst = dst_buf + j * line;
        for (int i = 0; i < n; i++) {
            int acc[3] = {0, 0, 0};
            for (int k = 0; k < 8; k++) {
                int d = 2 * k + 1, l = i - d, r = i + d;
                if (l < 0) l = 0;
                if (r >= n) r = n - 1;
                const uint8_t *a = src + l * step, *b = src + r * step;
                acc[0] += wi[k] * (a[0] + b[0]);
                acc[1] += wi[k] * (a[1] + b[1]);
                acc[2] += wi[k] * (a[2] + b[2]);
            }
            uint8_t *q = dst + i * step;
            for (int ch = 0; ch < 3; ch++) {
                int v = (acc[ch] + 32768) >> 16;
                q[ch] = (uint8_t)(v > 255 ? 255 : v);
            }
            q[3] = 255;
        }
    }
}

static void eff_blur(const Eff *e)
{
    if (grab()) return;
    blur_buf(pix, tmp, e->axis, e->f);
    put(tmp);
}

// Grupo 0 del efecto 14 (0x43a3e1..0x43a510 + FUN_0040ada0 + FUN_00419870 PS 12 + blur sigma 5):
// dibuja las partículas tipo 6 sobre negro, calcula el mapa de normales PS 12 (mezclado con alfa 0.5+0.5*R
// sobre el render target), lo desenfoca en X e Y (sigma 5), lo guarda en `nmap` y vuelve a limpiar a negro.
static void build_refract_map(void)
{
    if (ensure_bufs()) return;
    for (int i = 0; i < nparts; i++)
        if (parts[i].type == 6 && !parts[i].delay) draw_heat_blob(&parts[i]);
    if (grab()) return;
    // PS 12: r1.x = 0.5*(H(x-1,y)-H(x+1,y))+0.5, r1.y = 0.5*(H(x,y-1)-H(x,y+1))+0.5, r1.z = 1.0, a = 0.5*H+0.5
    // Mezcla SRCALPHA / INVSRCALPHA sobre el RT (`pix`)
    for (int y = 0; y < FX_H; y++) {
        int yu = y > 0 ? y - 1 : 0, yd = y < FX_H - 1 ? y + 1 : FX_H - 1;
        const uint8_t *row = pix + (size_t)y * FX_W * 4;
        const uint8_t *rowu = pix + (size_t)yu * FX_W * 4;
        const uint8_t *rowd = pix + (size_t)yd * FX_W * 4;
        uint8_t *dst = tmp + (size_t)y * FX_W * 4;
        for (int x = 0; x < FX_W; x++) {
            int xl = x > 0 ? x - 1 : 0, xr = x < FX_W - 1 ? x + 1 : FX_W - 1;
            float hc = row[x * 4] / 255.0f;
            float nx = 0.5f * ((row[xl * 4] - row[xr * 4]) / 255.0f) + 0.5f;
            float ny = 0.5f * ((rowu[x * 4] - rowd[x * 4]) / 255.0f) + 0.5f;
            float a = 0.5f * hc + 0.5f;
            float ia = 1.0f - a;
            uint8_t *q = dst + x * 4;
            q[0] = (uint8_t)((nx * a + (row[x * 4 + 0] / 255.0f) * ia) * 255.0f + 0.5f);
            q[1] = (uint8_t)((ny * a + (row[x * 4 + 1] / 255.0f) * ia) * 255.0f + 0.5f);
            q[2] = (uint8_t)((1.0f * a + (row[x * 4 + 2] / 255.0f) * ia) * 255.0f + 0.5f);
            q[3] = 255;
        }
    }
    blur_buf(tmp, pix, 0, 5.0f);
    blur_buf(pix, nmap, 1, 5.0f);
    // FUN_0043c500(0xff000000, 0): limpiar el RT a negro antes de las capas de la escena
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
}

// PS 11 (FUN_00419570): muestrea la escena en uv - 2 * c0.x * T.z * (T.xy - 0.5) con bilineal y CLAMP
static void eff_refract(const Eff *e)
{
    if (grab()) return;
    float sx = -2.0f * e->f * FX_W;
    float sy = -2.0f * e->f * FX_H;
    for (int y = 0; y < FX_H; y++) {
        const uint8_t *nm = nmap + (size_t)y * FX_W * 4;
        uint8_t *q = tmp + (size_t)y * FX_W * 4;
        for (int x = 0; x < FX_W; x++, nm += 4, q += 4) {
            float tz = nm[2] / 255.0f;
            float dx = (nm[0] / 255.0f - 0.5f) * tz * sx;
            float dy = (nm[1] / 255.0f - 0.5f) * tz * sy;
            float fx_p = (float)x + dx, fy_p = (float)y + dy;
            int x0 = (int)floorf(fx_p), y0 = (int)floorf(fy_p);
            int wx = (int)((fx_p - x0) * 256.0f + 0.5f);
            int wy = (int)((fy_p - y0) * 256.0f + 0.5f);
            int x1 = x0 + 1, y1 = y0 + 1;
            if (x0 < 0) x0 = 0; else if (x0 >= FX_W) x0 = FX_W - 1;
            if (x1 < 0) x1 = 0; else if (x1 >= FX_W) x1 = FX_W - 1;
            if (y0 < 0) y0 = 0; else if (y0 >= FX_H) y0 = FX_H - 1;
            if (y1 < 0) y1 = 0; else if (y1 >= FX_H) y1 = FX_H - 1;
            const uint8_t *r0 = pix + (size_t)y0 * FX_W * 4;
            const uint8_t *r1 = pix + (size_t)y1 * FX_W * 4;
            for (int ch = 0; ch < 3; ch++) {
                int top = r0[x0 * 4 + ch] * (256 - wx) + r0[x1 * 4 + ch] * wx;
                int bot = r1[x0 * 4 + ch] * (256 - wx) + r1[x1 * 4 + ch] * wx;
                q[ch] = (uint8_t)((top * (256 - wy) + bot * wy + 32768) >> 16);
            }
            q[3] = 255;
        }
    }
    put(tmp);
}

/* ---- recorrido por grupos ---- */

static int part_to, eff_to;
static uint16_t pcount[NB];

void fx_scene_begin(void)
{
    if (has_refract) build_refract_map();
    part_to = eff_to = BMIN - 1;
    memset(pcount, 0, sizeof pcount);
    for (int i = 0; i < nparts; i++)
        if (parts[i].type != 6) pcount[parts[i].bucket - BMIN]++;
}

// En un mismo grupo el orden LIFO dibuja: partículas -> capas -> efectos de pantalla (del último canal al primero)
static void draw_effs(int b)
{
    for (int i = neffs - 1; i >= 0; i--) {
        if (effs[i].bucket != b) continue;
        if (effs[i].kind == E_GRAY) eff_gray(&effs[i]);
        else if (effs[i].kind == E_BLUR) eff_blur(&effs[i]);
        else eff_refract(&effs[i]);
    }
}

void fx_draw_upto(int L)
{
    if (L > BMAX + 1) L = BMAX + 1;
    for (int b = (part_to < eff_to ? part_to : eff_to) + 1; b <= L; b++) {
        if (b > part_to && b <= BMAX && pcount[b - BMIN])
            for (int i = 0; i < nparts; i++)
                if (parts[i].type != 6 && parts[i].bucket == b) draw_particle(&parts[i]);
        if (b < L && b > eff_to && neffs) draw_effs(b);
    }
    if (L > part_to) part_to = L;
    if (L - 1 > eff_to) eff_to = L - 1;
}

void fx_scene_end(void) { fx_draw_upto(BMAX + 1); }

// Avance por cuadro después de dibujar (FUN_00409060, FUN_00409ad0, FUN_0040ada0)
void fx_step(void)
{
    int k = 0;
    for (int i = 0; i < nparts; i++) {
        Particle *p = &parts[i];
        int dead = 0;
        if (p->delay) p->delay--;
        else if (p->type == 2) {
            if (p->t < 0x20) p->t++;
            else dead = 1;
        } else if (p->type == 3) {
            p->t = (uint16_t)(p->t + p->p11);
            dead = p->t > 0x7fff;
        } else if (p->type == 6) {
            float py = (float)p->y - (float)((int)p->p8 * (int)p->t) * 0.00390625f;
            float sc = (float)p->p10 * 0.00390625f;
            p->t++;
            if (sc * 256.0f + py < 0.0f) {
                p->y = 0x3d0;
                p->t = 0;
            }
        } else {
            dead = 1;
        }
        if (!dead) parts[k++] = *p;
    }
    nparts = k;
}
