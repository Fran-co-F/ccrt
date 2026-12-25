// Dibujo de ccrt: caché de imágenes de bg.cpk, capas de la escena, texto con la fuente del juego, marcos de
// ventana, cursor, fundido de pantallas de sistema y presentación del cuadro.
#include "azar.h"
#include "render.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "componer.h"
#include "cadena.h"
#include "escala.h"
#include "fx.h"
#include "font.h"
#include "fuentes.h"
#include "letras.h"
#include "nitido.h"
#include "img.h"
#include "save.h"
#include "snd.h"
#include "texthooker.h"
SDL_Renderer *ren;
Cpk bg_cpk;

/* ---- caché de imágenes de bg.cpk ---- */

#define MAX_SUB 8
typedef struct {
    int id;
    int n;
    SDL_Texture *tex[MAX_SUB];
    int w[MAX_SUB], h[MAX_SUB], ox[MAX_SUB], oy[MAX_SUB];
    unsigned last_use;
} Pic;

#define PIC_CACHE 48
static Pic pics[PIC_CACHE];
static unsigned use_clock;

static void pic_free(Pic *p)
{
    for (int i = 0; i < p->n; i++) SDL_DestroyTexture(p->tex[i]);
    memset(p, 0, sizeof *p);
}

static Pic *pic_get(int id)
{
    if (id < 0) return NULL;
    Pic *lru = &pics[0];
    for (int i = 0; i < PIC_CACHE; i++) {
        if (pics[i].n && pics[i].id == id) { pics[i].last_use = ++use_clock; return &pics[i]; }
        if (!pics[i].n) { lru = &pics[i]; lru->last_use = 0; }
        else if (lru->n && pics[i].last_use < lru->last_use) lru = &pics[i];
    }
    pic_free(lru);
    size_t n;
    uint8_t *d = cpk_read(&bg_cpk, id, &n);
    if (!d) return NULL;
    Image im[MAX_SUB];
    int cnt = img_decode_container(d, n, im, MAX_SUB);
    free(d);
    for (int i = 0; i < cnt; i++) {
        SDL_Texture *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, im[i].w, im[i].h);
        SDL_UpdateTexture(t, NULL, im[i].rgba, im[i].w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        lru->tex[i] = t;
        lru->w[i] = im[i].w;
        lru->h[i] = im[i].h;
        lru->ox[i] = im[i].ox;
        lru->oy[i] = im[i].oy;
        img_free(&im[i]);
    }
    lru->n = cnt;
    lru->id = id;
    lru->last_use = ++use_clock;
    return cnt ? lru : NULL;
}

/* ---- dibujo de capas ---- */

// Conversión de ángulo de FUN_004375e0 (0x4375e0.c:625,669,719; 0x4386e4, 0x43887e):
// 4096 unidades = vuelta completa (12 bits con signo: ((int)r << 20) >> 16 * pi / 32768).
static float slot_rot_rad(int16_t r)
{
    int32_t s = ((int32_t)r << 20) >> 16;
    return (float)((double)s * 3.141592025756836 * 3.0517578125e-05);
}

// Transformación 3D completa + proyección en perspectiva de FUN_004375e0, FUN_0043c430 (vista, FUN_0040fb80)
// y FUN_0040fe50 (proyección RH fov=pi/4, 16:9). También usada en miniaturas (FUN_0041e120 / draw_slot_thumb).
// Mundo: v_w = T(x+dx-ox, y+dy-oy, 0) * Rz(rot[2]) * Ry(rot[1]) * Rx(rot[0]) * S(sx/256, sy/256, 1) * T(ox, oy, 0)
static void draw_quad_xf(SDL_Texture *t, float w, float h, float dx, float dy, const Slot *s,
                         float ox_dst, float oy_dst, float sx_dst, float sy_dst)
{
    float az = slot_rot_rad(s->rot[2]), ay = slot_rot_rad(s->rot[1]), ax = slot_rot_rad(s->rot[0]);
    float cz = cosf(az), sz = sinf(az);
    float cy = cosf(ay), sy = sinf(ay);
    float cx = cosf(ax), sx = sinf(ax);
    float kx = s->sx / 256.0f, ky = s->sy / 256.0f;
    float cr = s->rgba[1] / 128.0f, cg = s->rgba[2] / 128.0f, cb = s->rgba[3] / 128.0f, ca = s->rgba[0] / 128.0f;
    if (cr > 1) cr = 1;
    if (cg > 1) cg = 1;
    if (cb > 1) cb = 1;
    if (ca > 1) ca = 1;

    // Cámara (FUN_004375e0: 0x4375e0.c:365-373, FUN_0043c430 -> FUN_0040fb80):
    // DAT_06981ac8 (savedata + 0xa0): 0 -> z = -1158.8225 (4:3), != 0 -> z = -869.1169 (16:9)
    const uint8_t *sd = sd_data();
    int aspect = (int)sd_rd32(sd + 0xa0);
    uint32_t cy_bits = sd_rd32(sd + 0xb8);   // _DAT_06982b88 (def 360.0f = 0x43b40000)
    float cy_opt = 360.0f;
    if (cy_bits) memcpy(&cy_opt, &cy_bits, sizeof cy_opt);
    float cam_x = 640.0f;                    // _DAT_06982b84 (0x423130.c:171)
    float cam_z = aspect == 0 ? -1158.8225f : -869.1168823242188f;   // 0x4375e0.c:366/369, 0x4c45e4
    float cam_y = (cy_opt - 480.0f) * ((cam_z - -1158.8225f) / 289.70563f) + 480.0f;

    // Proyección (FUN_0040fe50: 0x40fe50.c:74-92, 0x4c4740 = pi/8, 0x4c4618 = 16/9)
    const float cot = 2.414213514783496f;    // cos(0.39269909262657166) / sin(0.39269909262657166)
    const float p00 = cot / 1.7777777910232544f;
    const float p11 = cot;

    SDL_Vertex v[4];
    float px[4] = {0, w, w, 0}, py[4] = {0, 0, h, h};
    for (int i = 0; i < 4; i++) {
        float x0 = px[i] + dx + s->x - s->ox;
        float y0 = py[i] + dy + s->y - s->oy;
        // Rz (FUN_00403cd0)
        float x1 = x0 * cz - y0 * sz;
        float y1 = x0 * sz + y0 * cz;
        // Ry (FUN_00403c60), con z1 = 0
        float x2 = x1 * cy;
        float y2 = y1;
        float z2 = -x1 * sy;
        // Rx (FUN_00403bf0)
        float x3 = x2;
        float y3 = y2 * cx - z2 * sx;
        float z3 = y2 * sx + z2 * cx;
        // Escala + traslación al origen (0x4375e0.c:470-496)
        float wx = x3 * kx + s->ox;
        float wy = y3 * ky + s->oy;
        float wz = z3;
        // Vista (FUN_0043c430 / FUN_0040fb80): eye=(cam_x, cam_y, cam_z), at=(cam_x, cam_y, 0), up=(0, -1, 0)
        float vx = wx - cam_x;
        float vy = cam_y - wy;
        float vz = cam_z - wz;
        // Proyección (FUN_0040fe50) + viewport 1280x720
        float cw = -vz;
        if (cw < 1.0f) cw = 1.0f;
        float sx_scr = (vx * p00 / cw + 1.0f) * 640.0f;
        float sy_scr = (1.0f - vy * p11 / cw) * 360.0f;
        v[i].position.x = ox_dst + sx_scr * sx_dst + D3D_OFS;
        v[i].position.y = oy_dst + sy_scr * sy_dst + D3D_OFS;
        v[i].color = (SDL_FColor){cr, cg, cb, ca};
        v[i].tex_coord.x = px[i] / w;
        v[i].tex_coord.y = py[i] / h;
    }
    int idx[6] = {0, 1, 2, 0, 2, 3};
    ui_sobre_letras(v, 4);
    SDL_SetTextureBlendMode(t, s->blend == 1 ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(ren, t, v, 4, idx, 6);
}

static void draw_quad(SDL_Texture *t, float w, float h, float dx, float dy, const Slot *s)
{
    draw_quad_xf(t, w, h, dx, dy, s, 0, 0, 1, 1);
}

static int16_t slot_rd16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }

// Miniatura de las 8 capas guardadas en una ranura de 900 bytes (FUN_0041e120 / FUN_0041bdd0)
void draw_slot_thumb(const uint8_t *slot, int x, int y, int w, int h)
{
    Slot ls[8];
    int ord[8], n = 0;
    for (int i = 0; i < 8; i++) {
        const uint8_t *d = slot + SL_LAYERS + i * 0x30;
        memset(&ls[i], 0, sizeof ls[i]);
        ls[i].img = slot_rd16(d + 0x00);
        ls[i].mode = slot_rd16(d + 0x02);
        ls[i].z = slot_rd16(d + 0x04);
        for (int k = 0; k < 3; k++) ls[i].rot[k] = slot_rd16(d + 0x06 + k * 2);
        ls[i].x = slot_rd16(d + 0x0c);
        ls[i].y = slot_rd16(d + 0x0e);
        ls[i].sx = slot_rd16(d + 0x10);
        ls[i].sy = slot_rd16(d + 0x12);
        ls[i].ox = slot_rd16(d + 0x14);
        ls[i].oy = slot_rd16(d + 0x16);
        memcpy(ls[i].rgba, d + 0x28, 4);
        ls[i].blend = slot_rd16(d + 0x2e);
        if (ls[i].mode && ls[i].img >= 0) ord[n++] = i;
    }
    // Ordenar de atrás hacia adelante (mayor z primero; empate: mayor índice primero)
    for (int i = 1; i < n; i++) {
        int cur = ord[i], j = i - 1;
        while (j >= 0 && (ls[ord[j]].z < ls[cur].z || (ls[ord[j]].z == ls[cur].z && ord[j] < cur))) {
            ord[j + 1] = ord[j];
            j--;
        }
        ord[j + 1] = cur;
    }
    ui_clip(x, y, w, h);
    SDL_FRect bg = {(float)x, (float)y, (float)w, (float)h};
    nitido_imagen(bg.x, bg.y, bg.w, bg.h);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderFillRect(ren, &bg);
    float sx = (float)w / SW, sy = (float)h / SH;
    for (int i = 0; i < n; i++) {
        Slot *s = &ls[ord[i]];
        Pic *p = pic_get(s->img);
        if (!p) continue;
        draw_quad_xf(p->tex[0], (float)p->w[0], (float)p->h[0], 0, 0, s, (float)x, (float)y, sx, sy);
    }
    ui_unclip();
}

static int mouth_frame(void)
{
    float l = snd_voice_level();
    return l > 0.12f ? 2 : l > 0.04f ? 1 : 0;
}

// Animaciones de boca y parpadeo de una capa (FUN_004375e0, 0x437790-0x437900). El original las avanza al
// dibujar la capa: subimagen k (0 = ninguna), y apaga la animación con anim_stop 1 cuando terminó la voz.
static int slot_anim(Vm *vm, Slot *s, int k)
{
    int sub = 0;
    if (s->anim[k] == 1 || s->anim[k] == 2) {
        sub = snd_voice_playing() ? mouth_frame() : 0;
    } else if (s->anim[k] == 3) {
        // parpadeo: espera al azar, después 3 cuadros por imagen (3, 4, 3)
        if (--s->blink[k] < 1) s->blink[k] = azar() % 8 == 0 ? 16 : azar() % 8 == 0 ? 0x1f0 : azar() % 0x78 + 0xc4;
        if (s->blink[k] < 0x11) {
            int ph = ((0x10 - s->blink[k]) / 4) & 3;
            sub = ph == 1 ? 4 : ph == 3 ? 0 : 3;
        }
    }
    // 0x4378c4: con cualquier animación, anim_stop 1 y DAT_069825a4 == 1 (la voz terminó) la apaga
    if (s->anim[k] && s->anim_stop[k] == 1 && vm->voice_done == 1) s->anim[k] = 0;
    return sub;
}

static void draw_slot(Vm *vm, Slot *s)
{
    Pic *p = pic_get(s->img);
    if (!p) return;
    if (s->mode == 2) {   // animación por tabla: una subimagen por vez
        int f = s->frame >= 0 && s->frame < p->n ? s->frame : 0;
        draw_quad(p->tex[f], p->w[f], p->h[f], p->ox[f], p->oy[f], s);
        return;
    }
    draw_quad(p->tex[0], p->w[0], p->h[0], 0, 0, s);
    if (s->rgba[0] != 128) return;   // las subimágenes solo con alfa normal, como el original
    for (int k = 0; k < 2; k++) {
        int sub = slot_anim(vm, s, k);
        if (sub > 0 && sub < p->n) draw_quad(p->tex[sub], p->w[sub], p->h[sub], p->ox[sub], p->oy[sub], s);
    }
}

static Vm *sort_vm;
static int cmp_slot(const void *a, const void *b)
{
    const Slot *x = &sort_vm->slot[*(const int *)a], *y = &sort_vm->slot[*(const int *)b];
    if (x->z != y->z) return y->z - x->z;   // mayor z = más atrás = primero
    return *(const int *)b - *(const int *)a;
}

void draw_scene(Vm *vm)
{
    int order[VM_SLOTS], n = 0;
    for (int i = 0; i < VM_SLOTS; i++)
        if (vm->slot[i].mode && vm->slot[i].img >= 0) order[n++] = i;
    sort_vm = vm;
    qsort(order, n, sizeof *order, cmp_slot);
    fx_scene_begin();
    for (int i = 0; i < n; i++) {
        fx_draw_upto(0x22 - vm->slot[order[i]].z);
        draw_slot(vm, &vm->slot[order[i]]);
    }
    fx_scene_end();
}

// Sin dibujo (pruebas con CCRT_NODRAW): solo el avance de las animaciones de las capas, en el mismo orden
void scene_anim_logic(Vm *vm)
{
    int order[VM_SLOTS], n = 0;
    for (int i = 0; i < VM_SLOTS; i++)
        if (vm->slot[i].mode && vm->slot[i].img >= 0) order[n++] = i;
    sort_vm = vm;
    qsort(order, n, sizeof *order, cmp_slot);
    for (int i = 0; i < n; i++) {
        Slot *s = &vm->slot[order[i]];
        if (s->mode == 2 || s->rgba[0] != 128) continue;
        for (int k = 0; k < 2; k++) slot_anim(vm, s, k);
    }
}

/* ---- texto ---- */

typedef struct { int code; float scale, k; SDL_Texture *t; int n, h, ox, oy; } Glyph;   // n: ancho; ox, oy: fuentes.h
#define GLYPHS 8192
#define GLYPHS_PIXELES (24 << 20)   // 96 MB: con el texto nítido a 4K cada uno ocupa hasta diez veces más
static Glyph glyphs[GLYPHS];
static int nglyphs_cached;
static size_t glyphs_pixeles;

void glyphs_clear_cache(void)
{
    for (int i = 0; i < GLYPHS; i++)
        if (glyphs[i].t) { SDL_DestroyTexture(glyphs[i].t); glyphs[i].t = NULL; }
    nglyphs_cached = 0;
    glyphs_pixeles = 0;
}

static Glyph *glyph_get(int code, float scale, float k)
{
    if (code < 0) return NULL;
    if (nglyphs_cached >= GLYPHS * 3 / 4 || glyphs_pixeles > GLYPHS_PIXELES) glyphs_clear_cache();
    unsigned h = ((unsigned)code * 2654435761u ^ (unsigned)(scale * k * 4096)) % GLYPHS;
    for (int i = 0; i < GLYPHS; i++) {
        Glyph *g = &glyphs[(h + i) % GLYPHS];
        if (g->t && g->code == code && g->scale == scale && g->k == k) return g;
        if (g->t) continue;
        if (code & LETRA_LIBRE) {
            LetraImagen im = {0};
            bool hay = fuentes_dibujar((uint32_t)(code & ~LETRA_LIBRE), scale * k, &im);
            if (!hay) { im.w = im.h = 1; im.rgba = calloc(1, 4); }   // un espacio: para no volver a buscarlo
            g->t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, im.w, im.h);
            if (g->t) SDL_UpdateTexture(g->t, NULL, im.rgba, im.w * 4);
            free(im.rgba);
            g->n = im.w;
            g->h = im.h;
            g->ox = im.ox;
            g->oy = im.oy;
            goto listo;
        }
        static uint8_t *px;
        static int lado;
        int max = (int)ceilf((FONT_CELL * scale + 1) * k) + 1;
        if (max < 128) max = 128;
        if (max > lado) {
            uint8_t *q = realloc(px, (size_t)max * max * 4);
            if (!q) return NULL;
            px = q;
            lado = max;
        }
        int n = font_render_k(code, scale, k, px, max);
        if (!n) return NULL;
        g->t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, n, n);
        SDL_UpdateTexture(g->t, NULL, px, n * 4);
        g->n = g->h = n;
        g->ox = g->oy = 0;
    listo:
        if (!g->t) return NULL;
        SDL_SetTextureBlendMode(g->t, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(g->t, SDL_SCALEMODE_NEAREST);
        g->code = code;
        g->scale = scale;
        g->k = k;
        glyphs_pixeles += (size_t)g->n * g->h;
        nglyphs_cached++;
        return g;
    }
    return NULL;
}

// FUN_0040d9c0 / FUN_00418110: ya viene muestreado a la grilla de píxeles; se copia 1:1
// k: lo que devolvió nitido_texto (1 = en la imagen de 1280x720, como siempre)
static void draw_cell_rgba(int code, float x, float y, float scale, float k, const uint8_t rgba[4])
{
    Glyph *g = glyph_get(code, scale, k);
    if (!g) return;
    SDL_SetTextureColorMod(g->t, rgba[0], rgba[1], rgba[2]);
    SDL_SetTextureAlphaMod(g->t, rgba[3]);
    SDL_FRect d = {floorf(x), floorf(y), g->n, g->h};
    if (code & LETRA_LIBRE) {   // cada una con su ancho: la pluma cae entre píxeles
        d.x = roundf(x * k) + g->ox;
        d.y = roundf(y * k) + g->oy;
    } else if (k != 1) { d.x = roundf(d.x * k); d.y = roundf(d.y * k); }
    SDL_RenderTexture(ren, g->t, NULL, &d);
}

static void draw_cell(int code, float x, float y, float scale, float k, float alpha)
{
    int a = (int)lroundf(alpha * 255.0f);
    if (a < 0) a = 0;
    if (a > 255) a = 255;
    uint8_t rgba[4] = {255, 255, 255, (uint8_t)a};
    draw_cell_rgba(code, x, y, scale, k, rgba);
}

// FUN_0040e6f0: una línea Shift-JIS con la fuente del juego (avance `adv` px por byte)
typedef struct { float x, y, scale, k, tope; const uint8_t *rgba; } Trazo;
static void trazar(void *u, const Puesta *p)
{
    const Trazo *t = u;
    if (p->y > t->tope) return;
    draw_cell_rgba(p->cod, t->x + p->x, t->y + p->y, t->scale, t->k, t->rgba);
}

void draw_sjis_line(const char *sjis, float x, float y, float scale, float adv, const uint8_t rgba[4])
{
    if (cad_libre(sjis)) {   // un texto de un mod
        float w = componer_ancho(sjis, scale);
        Trazo t = {x, y, scale, nitido_texto(x, y - 6, w + FONT_CELL * scale, FONT_CELL * scale + 14), 1e6f, rgba};
        Pluma p = {0};
        componer(sjis, &(Caja){.e = scale, .alto = 36}, &p, trazar, &t);
        nitido_texto_fin();
        return;
    }
    const uint8_t *p = (const uint8_t *)sjis;
    float k = nitido_texto(x, y, (float)strlen(sjis) * adv + FONT_CELL * scale, FONT_CELL * scale);
    while (*p) {
        if (p[0] == '%' && (p[1] == 'N' || p[1] == 'n')) { p += 2; continue; }
        if (p[0] == '\n') { p++; continue; }
        int len;
        int code = vm_glyph_code(p, &len);
        draw_cell_rgba(code, x, y, scale, k, rgba);
        x += len * adv;
        p += len;
    }
    nitido_texto_fin();
}

// FUN_0040e7e0: caja de texto Shift-JIS con salto de línea automático y recorte
void draw_sjis_box(const char *sjis, float x, float y, float w, float h, float scale, float adv, float lh,
                          const uint8_t rgba[4])
{
    const int asoma = cad_libre(sjis) ? 8 : 0;   // sus letras salen de la celda: acentos arriba, colas abajo
    ui_clip((int)floorf(x) - asoma, (int)floorf(y) - asoma, (int)ceilf(w) + 2 * asoma, (int)ceilf(h) + 2 * asoma);
    const uint8_t *p = (const uint8_t *)sjis;
    float cx = x, cy = y;
    float k = nitido_texto(x - (float)asoma, y - (float)asoma, w + 2 * (float)asoma, h + 2 * (float)asoma);
    if (cad_libre(sjis)) {
        Trazo t = {x, y, scale, k, h - lh * 0.5f, rgba};
        Pluma pl = {0};
        componer(sjis, &(Caja){.ancho = w, .e = scale, .alto = lh}, &pl, trazar, &t);
        p = (const uint8_t *)"";
    }
    while (*p && cy + lh * 0.5f <= y + h) {
        if (p[0] == '%' && (p[1] == 'N' || p[1] == 'n')) {
            p += 2;
            cx = x;
            cy += lh;
            continue;
        }
        if (p[0] == '\n') {
            p++;
            cx = x;
            cy += lh;
            continue;
        }
        int len;
        int code = vm_glyph_code(p, &len);
        float cw = len * adv;
        if (cx > x && cx + cw > x + w) {
            cx = x;
            cy += lh;
            if (cy + lh * 0.5f > y + h) break;
        }
        draw_cell_rgba(code, cx, cy, scale, k, rgba);
        cx += cw;
        p += len;
    }
    nitido_texto_fin();
    ui_unclip();
}

float text_alpha = 1.0f;
void menu_text(const char *sjis, float x, float y)
{
    int a = (int)lroundf(text_alpha * 255.0f);
    if (a < 0) a = 0;
    if (a > 255) a = 255;
    uint8_t rgba[4] = {255, 255, 255, (uint8_t)a};
    draw_sjis_line(sjis, x, y, 0.85714287f, 18.0f, rgba);
}

/* Cada cuadro se dibuja en frame_tex (1280x720) y present() lo copia a la ventana. Así el cuadro anterior
 * queda disponible para los fundidos de las pantallas de sistema: OPTION (FUN_00412ca0 casos 1/2 y 0xb/0xc) y
 * HELP (FUN_00413af0) ponen DAT_00500a20 = 6 (capturar la pantalla) y después el efecto 3 de la tabla
 * 0x4c9fe8 (FUN_0040bb70 con 16 cuadros): la captura se desvanece sobre la pantalla nueva. */
SDL_Texture *frame_tex;
static SDL_Texture *xf_tex;
static int xf_t, xf_n;

void xf_grab(void)
{
    if (!xf_tex) {
        xf_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, SW, SH);
        if (!xf_tex) return;
    }
    SDL_Texture *prev = SDL_GetRenderTarget(ren);
    SDL_SetRenderTarget(ren, xf_tex);
    SDL_SetTextureBlendMode(frame_tex, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(ren, frame_tex, NULL, NULL);
    SDL_SetRenderTarget(ren, prev);
    nitido_copiar(xf_tex, frame_tex);
    xf_t = 0;
    xf_n = 16;
}

// Para el canal JSON del texthooker: la pantalla actual (sin el filtro de escalado)
static SDL_Surface *leer_pantalla(void)
{
    return nitido_leer(frame_tex);
}

void present(void)
{
    nitido_cerrar();
    texthooker_poll(leer_pantalla);
    if (xf_n) {   // FUN_0040bb70: la captura con alfa 255 - t * 255 / n encima de lo nuevo
        uint8_t alfa = (uint8_t)(255 - xf_t * 255 / xf_n);
        nitido_mezclar(frame_tex, frame_tex, xf_tex, alfa / 255.0f, NULL);
        SDL_SetTextureBlendMode(xf_tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaMod(xf_tex, alfa);
        SDL_RenderTexture(ren, xf_tex, NULL, NULL);
        if (++xf_t >= xf_n) xf_n = 0;
    }
    SDL_Texture *fin = escala_procesar(ren, frame_tex);   // filtro de escalado elegido (F9)
    SDL_SetRenderTarget(ren, NULL);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    escala_final(ren, fin);
    nitido_presentar(frame_tex);
    escala_aviso(ren);
    // pruebas: CCRT_VENTANA_SHOT=archivo.bmp guarda la ventana ya escalada en el cuadro CCRT_VENTANA_CUADRO
    static int n_present;
    const char *vs = getenv("CCRT_VENTANA_SHOT"), *vc = getenv("CCRT_VENTANA_CUADRO");
    if (vs && ++n_present == (vc ? atoi(vc) : 1)) {
        SDL_Surface *sf = SDL_RenderReadPixels(ren, NULL);
        if (sf) { SDL_SaveBMP(sf, vs); SDL_DestroySurface(sf); }
    }
    SDL_RenderPresent(ren);
}

// FUN_004260a0 / FUN_00430a30: posición Y de la primera opción del menú de elecciones
int choice_y0(int nopt)
{
    int y0 = 0xf6 - (nopt * 0x48) / 2;
    return y0 < 0x18 ? 0x18 : y0;
}

// El tamaño del texto de las opciones, uno para todas: el mayor hasta el pedido (letras.h) con el que entran en su
// fila de 960. 0 = como el original.
float choice_tam(const Choice *c)
{
    int propia = letras_tam() > 100;
    for (int k = 0; k < c->nopt; k++) propia |= cad_libre(c->sjis[k]);
    if (!propia) return 0;
    float ancho = 1, t = (float)letras_tam() / 100;
    for (int k = 0; k < c->nopt; k++) ancho = fmaxf(ancho, componer_ancho(c->sjis[k], 0.85714287f));
    return ancho * t > 928 ? 928 / ancho : t;
}

// Con la letra agrandada las filas son más altas, alrededor del mismo centro; el paso no cambia
static float choice_alto(float t) { return t > 1 ? 48 + (t - 1) * 36 : 48; }

void draw_choice(const Vm *vm, int i, int id, const uint8_t rgba[4])
{
    const Choice *c = &vm->choice;
    const char *s = c->sjis[i];
    float by = (float)(choice_y0(c->nopt) + i * 72);
    float t = choice_tam(c), h = choice_alto(t);
    if (t == 0) {
        sheet_quad(&sys0, id, 0, by, 1, 0, NULL);
        float tx = 640.0f - (float)(strlen(s) * 18 / 2);
        draw_sjis_line(s, tx, by + 4, 0.85714287f, 18.0f, rgba);
        return;
    }
    sheet_quad_alto(&sys0, id, 0, by + 24 - h / 2, h);
    draw_sjis_line(s, 640.0f - componer_ancho(s, 0.85714287f * t) / 2, by + 24.5f - 20.5f * t, 0.85714287f * t, 18.0f * t, rgba);
}

// Hitboxes de elecciones (0x430a30.c:1675): x=160, w=960, h=48, paso 72
int choice_hit(const Choice *c, float mx, float my)
{
    int nopt = c->nopt;
    float mas = (choice_alto(choice_tam(c)) - 48) / 2;
    if (mx < 160.0f || mx >= 160.0f + 960.0f || nopt <= 0) return -1;
    int y0 = choice_y0(nopt);
    for (int i = 0; i < nopt; i++) {
        float by = (float)(y0 + i * 72);
        if (my >= by - mas && my < by + 48.0f + mas) return i;
    }
    return -1;
}

void draw_glyphs(Vm *vm)
{
    float x0 = SW, y0 = SH, x1 = 0, y1 = 0;
    for (int i = 0; i < vm->nglyph; i++) {
        VmGlyph *g = &vm->glyph[i];
        if (g->delay || g->state == 3) continue;
        x0 = fminf(x0, g->x);
        y0 = fminf(y0, g->y);
        x1 = fmaxf(x1, g->x + FONT_CELL * g->scale);
        y1 = fmaxf(y1, g->y + FONT_CELL * g->scale);
    }
    if (vm->pag[0].utf8 || vm->pag[1].utf8) { x0 -= 8; y0 -= 24; x1 += 32; y1 += 16; }   // las que asoman de la celda
    if (x1 <= x0) return;
    float k = nitido_texto(x0, y0, x1 - x0, y1 - y0);
    for (int i = 0; i < vm->nglyph; i++) {
        VmGlyph *g = &vm->glyph[i];
        if (g->delay || g->state == 3) continue;
        draw_cell(g->code, g->x, g->y, g->scale, k, g->alpha / 128.0f);
    }
    nitido_texto_fin();
}

/* ---- gráficos de la interfaz (sys.cpk, archivo 0: texturas 0x67c25e0 + i*0x2c de cc.exe) ---- */

enum { UI_CROSS = 74 };
Sheet sys0;

static void ui_quad(int k, float x, float y, float scale, float ang, const uint8_t *argb)
{
    sheet_quad(&sys0, k, x, y, scale, ang, argb);
}


int anim_clock;   // DAT_00514aa8

// FUN_004303f0 + FUN_0040e9d0: marcos de las ventanas visibles, de la 3 a la 0
void draw_frames(Vm *vm)
{
    static const int tex[4][2] = {{69, 70}, {71, 72}, {73, -1}, {83, -1}};
    for (int i = 3; i >= 0; i--) {
        Window *w = &vm->win[i];
        if (!w->visible || w->style > 3) continue;
        // 0x43043e: el alfa es la opacidad de la configuración, el color el de la ventana
        int op = vm->win_opacity * 255 >> 7;
        uint8_t c[4] = {(uint8_t)(op < 0 ? 0 : op > 255 ? 255 : op)};
        for (int k = 1; k < 4; k++) c[k] = w->argb[k] * 255 / 128 > 255 ? 255 : w->argb[k] * 255 / 128;
        const int *t = tex[w->style];
        if (t[1] >= 0) {
            // FUN_0043d7b0 encadena cada quad al principio de la lista de su capa: se dibujan al revés
            ui_quad(t[1], w->x, w->y, 1, 0, c);
            ui_quad(t[0], w->x, w->y, 1, 0, NULL);
        } else {
            ui_quad(t[0], w->x, w->y, 1, 0, w->style == 2 ? c : NULL);
        }
    }
}

// Cursor de espera (0x431873): aparece en 16 cuadros, de escala 2 a 1, cruz de 8 cuadros
void draw_cursor(Vm *vm)
{
    int t = vm->cursor_t;
    float scale = 1.0f + (128 - t) / 128.0f;
    uint8_t c[4] = {(uint8_t)(t * 255 / 128), 255, 255, 255};
    int f = UI_CROSS + ((anim_clock >> 3) & 7);
    float x, y;
    if (vm->cursor_mode == 1) { x = 1212; y = 647; }
    else {
        Window *w = &vm->win[vm->cursor_mode == 3 ? 2 : 0];
        x = w->x + w->rx + 4 + w->pen_x;
        y = w->y + w->ry + 4 + w->pen_y;
    }
    ui_quad(f, x, y, scale, 0, c);
}
void pics_clear_cache(void)
{
    for (int i = 0; i < PIC_CACHE; i++) pic_free(&pics[i]);
}

