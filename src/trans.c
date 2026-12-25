#include "azar.h"
#include "trans.h"
#include "img.h"
#include "nitido.h"
#include "ui.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

int trans_init(Trans *tr, SDL_Renderer *ren, Cpk *bg_cpk)
{
    memset(tr, 0, sizeof *tr);
    tr->ren = ren;
    tr->bg_cpk = bg_cpk;
    tr->mask_img = -1;
    tr->old = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, TRANS_W, TRANS_H);
    if (!tr->old) return -1;
    SDL_SetTextureBlendMode(tr->old, SDL_BLENDMODE_BLEND);
    return 0;
}

void trans_free(Trans *tr)
{
    if (tr->old) SDL_DestroyTexture(tr->old);
    if (tr->wipe_tex) SDL_DestroyTexture(tr->wipe_tex);
    free(tr->old_px);
    free(tr->mask);
    memset(tr, 0, sizeof *tr);
    tr->mask_img = -1;
}

void trans_reset(Trans *tr)
{
    tr->frozen = 0;
    tr->wipe_ready = 0;
    tr->shatter_ready = 0;
}

void trans_capture(Trans *tr, SDL_Texture *screen, int freeze)
{
    // FUN_0040c9f0 casos 4 y 6: captura incondicional del backbuffer en DAT_067c520c
    SDL_SetRenderTarget(tr->ren, tr->old);
    SDL_SetTextureBlendMode(screen, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(tr->ren, screen, NULL, NULL);
    SDL_SetTextureBlendMode(screen, SDL_BLENDMODE_BLEND);
    nitido_copiar(tr->old, screen);
    tr->frozen = freeze;
    tr->wipe_ready = 0;
    tr->shatter_ready = 0;
}

// Carga la máscara de transición desde bg.cpk (slot 0, 0x67cd668 en FUN_00418ef0).
// PS 6 de sys.cpk #11 lee el canal alfa (r0.w) de `detail` (s0); si la imagen es opaca (todo 255),
// usa el canal rojo como respaldo.
static int load_mask(Trans *tr, int img_id)
{
    if (img_id < 0) return -1;
    if (tr->mask && tr->mask_img == img_id) return 0;
    size_t n;
    uint8_t *d = cpk_read(tr->bg_cpk, img_id, &n);
    if (!d) return -1;
    Image im[2];
    int cnt = img_decode_container(d, n, im, 2);
    free(d);
    if (cnt < 1) return -1;
    if (!tr->mask) tr->mask = malloc(TRANS_W * TRANS_H);
    if (!tr->mask) {
        for (int i = 0; i < cnt; i++) img_free(&im[i]);
        return -1;
    }
    int mw = im[0].w, mh = im[0].h;
    const uint8_t *rgba = im[0].rgba;
    // Detectar si el canal alfa tiene variación (PS 6 usa r0.w)
    int alpha_varies = 0;
    if (mw > 0 && mh > 0) {
        uint8_t a0 = rgba[3];
        for (int i = 1; i < mw * mh; i++) {
            if (rgba[i * 4 + 3] != a0) { alpha_varies = 1; break; }
        }
    }
    int chan = alpha_varies ? 3 : 0;
    for (int y = 0; y < TRANS_H; y++) {
        int sy = (int)((long long)y * mh / TRANS_H);
        if (sy >= mh) sy = mh - 1;
        for (int x = 0; x < TRANS_W; x++) {
            int sx = (int)((long long)x * mw / TRANS_W);
            if (sx >= mw) sx = mw - 1;
            tr->mask[y * TRANS_W + x] = rgba[(sy * mw + sx) * 4 + chan];
        }
    }
    for (int i = 0; i < cnt; i++) img_free(&im[i]);
    tr->mask_img = img_id;
    return 0;
}

static int prepare_wipe(Trans *tr, int mask_img)
{
    if (load_mask(tr, mask_img)) return -1;
    if (!tr->old_px) tr->old_px = malloc(TRANS_W * TRANS_H * 4);
    if (!tr->wipe_tex) {
        tr->wipe_tex = SDL_CreateTexture(tr->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING,
                                         TRANS_W, TRANS_H);
        if (tr->wipe_tex) SDL_SetTextureBlendMode(tr->wipe_tex, SDL_BLENDMODE_BLEND);
    }
    if (!tr->old_px || !tr->wipe_tex) return -1;

    SDL_Texture *prev = SDL_GetRenderTarget(tr->ren);
    SDL_SetRenderTarget(tr->ren, tr->old);
    SDL_Surface *sf = SDL_RenderReadPixels(tr->ren, NULL);
    SDL_SetRenderTarget(tr->ren, prev);
    if (!sf) return -1;
    SDL_Surface *abgr = sf->format == SDL_PIXELFORMAT_ABGR8888 ? sf : SDL_ConvertSurface(sf, SDL_PIXELFORMAT_ABGR8888);
    if (abgr != sf) SDL_DestroySurface(sf);
    if (!abgr) return -1;
    for (int y = 0; y < TRANS_H && y < abgr->h; y++)
        memcpy(tr->old_px + y * TRANS_W * 4, (const uint8_t *)abgr->pixels + y * abgr->pitch, TRANS_W * 4);
    SDL_DestroySurface(abgr);
    tr->wipe_ready = 1;
    return 0;
}

// FUN_0040bcd0 + PS 6 de sys.cpk #11:
//   v0.a = (255 - t*255/n) / 255; m' = inv ? 1 - m : m;
//   suave (param_1=0): alfa = clamp(2*v0.a + m' - 1, 0, 1)
//   duro  (param_1=1): alfa = (v0.a + m' >= 1) ? 1 : 0
static void draw_wipe(Trans *tr, SDL_Texture *destino, SDL_Texture *screen, int effect, int t, int n, int mask_img)
{
    if (!tr->wipe_ready && prepare_wipe(tr, mask_img)) {
        // Sin máscara válida: degradar a fundido cruzado
        nitido_mezclar(destino, screen, tr->old, 1.0f - (float)t / n, NULL);
        SDL_SetTextureAlphaModFloat(tr->old, 1.0f - (float)t / n);
        SDL_RenderTexture(tr->ren, tr->old, NULL, NULL);
        return;
    }
    int group = (effect - 41) / 5;   // 0: suave, 1: suave inv, 2: duro, 3: duro inv
    int inv = (group & 1) != 0;      // param_2 de FUN_0040bcd0 (v0.r en PS 6)
    int hard = (group & 2) != 0;     // param_1 de FUN_0040bcd0 (v0.g en PS 6)
    int a_byte = 255 - (t * 255) / (n > 0 ? n : 1);
    if (a_byte < 0) a_byte = 0;
    if (a_byte > 255) a_byte = 255;

    void *pixels;
    int pitch;
    if (!SDL_LockTexture(tr->wipe_tex, NULL, &pixels, &pitch)) return;
    const uint8_t *src = tr->old_px;
    const uint8_t *msk = tr->mask;
    if (hard) {
        for (int y = 0; y < TRANS_H; y++) {
            uint8_t *dst = (uint8_t *)pixels + y * pitch;
            const uint8_t *srow = src + y * TRANS_W * 4;
            const uint8_t *mrow = msk + y * TRANS_W;
            for (int x = 0; x < TRANS_W; x++) {
                int m = inv ? (255 - mrow[x]) : mrow[x];
                dst[x * 4 + 0] = srow[x * 4 + 0];
                dst[x * 4 + 1] = srow[x * 4 + 1];
                dst[x * 4 + 2] = srow[x * 4 + 2];
                dst[x * 4 + 3] = (uint8_t)((a_byte + m >= 255) ? 255 : 0);
            }
        }
    } else {
        int base = 2 * a_byte - 255;
        for (int y = 0; y < TRANS_H; y++) {
            uint8_t *dst = (uint8_t *)pixels + y * pitch;
            const uint8_t *srow = src + y * TRANS_W * 4;
            const uint8_t *mrow = msk + y * TRANS_W;
            for (int x = 0; x < TRANS_W; x++) {
                int m = inv ? (255 - mrow[x]) : mrow[x];
                int a = base + m;
                if (a < 0) a = 0;
                else if (a > 255) a = 255;
                dst[x * 4 + 0] = srow[x * 4 + 0];
                dst[x * 4 + 1] = srow[x * 4 + 1];
                dst[x * 4 + 2] = srow[x * 4 + 2];
                dst[x * 4 + 3] = (uint8_t)a;
            }
        }
    }
    SDL_UnlockTexture(tr->wipe_tex);
    nitido_mezclar(destino, screen, tr->old, 1, tr->wipe_tex);
    SDL_RenderTexture(tr->ren, tr->wipe_tex, NULL, NULL);
}

// FUN_0040b6c0 (efectos 5..7): grilla 16x9 de cuadros de 80x80 partidos en 2 triángulos que caen con gravedad
static void init_shatter(Trans *tr)
{
    int k = 0;
    for (int c = 0; c < 32; c++) {
        for (int r = 0; r < 9; r++) {
            ShatterTri *q = &tr->tris[k++];
            q->col = c >> 1;
            q->half = c & 1;
            q->row = r;
            q->x0 = (float)(q->col * 80);
            q->y0 = (float)(r * 80);
            float ang = (float)(azar() % 360) * (float)(M_PI / 180.0);
            int d = (azar() % 100) + 1;
            float spd = 200.0f / (float)d;
            if (spd > 12.0f) spd = 12.0f;
            q->vx = sinf(ang) * spd * 0.4f;
            q->vy = cosf(ang) * spd * 0.4f;
        }
    }
    tr->shatter_ready = 1;
}

static void draw_shatter(Trans *tr, int t, int n)
{
    if (!tr->shatter_ready) init_shatter(tr);
    int iv = (t * 255) / (n > 0 ? n : 1);
    float grav = (float)(iv * iv * 0x3d4) * 1.52587890625e-05f;
    SDL_Vertex v[3];
    SDL_FColor white = {1, 1, 1, 1};
    static const int idx[3] = {0, 1, 2};
    // los pedazos se llevan las letras puestas; lo que tapan de la pantalla nueva, letras incluidas
    SDL_Texture *old = nitido_completa(tr->old);
    nitido_imagen(0, 0, TRANS_W, TRANS_H);
    for (int i = 0; i < SHATTER_N; i++) {
        const ShatterTri *q = &tr->tris[i];
        float ox = q->x0 + q->vx * (float)iv;
        float oy = q->y0 + q->vy * (float)iv + grav;
        if (oy > TRANS_H + 160.0f) continue;
        float u0 = q->x0 / TRANS_W, u1 = (q->x0 + 80.0f) / TRANS_W;
        float v0 = q->y0 / TRANS_H, v1 = (q->y0 + 80.0f) / TRANS_H;
        if (q->half == 0) {
            v[0] = (SDL_Vertex){{ox + D3D_OFS, oy + D3D_OFS}, white, {u0, v0}};
            v[1] = (SDL_Vertex){{ox + 80.0f + D3D_OFS, oy + D3D_OFS}, white, {u1, v0}};
            v[2] = (SDL_Vertex){{ox + D3D_OFS, oy + 80.0f + D3D_OFS}, white, {u0, v1}};
        } else {
            v[0] = (SDL_Vertex){{ox + 80.0f + D3D_OFS, oy + D3D_OFS}, white, {u1, v0}};
            v[1] = (SDL_Vertex){{ox + 80.0f + D3D_OFS, oy + 80.0f + D3D_OFS}, white, {u1, v1}};
            v[2] = (SDL_Vertex){{ox + D3D_OFS, oy + 80.0f + D3D_OFS}, white, {u0, v1}};
        }
        SDL_RenderGeometry(tr->ren, old, v, 3, idx, 3);
    }
}

void trans_render(Trans *tr, SDL_Texture *screen, int active, int effect, int t, int n, int mask_img)
{
    SDL_Texture *destino = SDL_GetRenderTarget(tr->ren);
    if (!tr->frozen && !active) {
        SDL_RenderTexture(tr->ren, screen, NULL, NULL);
        nitido_pasar(destino, screen);
        return;
    }
    if (active) {
        SDL_RenderTexture(tr->ren, screen, NULL, NULL);
        if (effect >= 41 && effect <= 60) {
            draw_wipe(tr, destino, screen, effect, t, n, mask_img);
        } else if (effect >= 5 && effect <= 7) {
            nitido_pasar(destino, screen);
            draw_shatter(tr, t, n);
        } else if (effect >= 0 && effect <= 4) {
            float a = n > 0 ? 1.0f - (float)t / (float)n : 0.0f;
            if (a < 0.0f) a = 0.0f;
            nitido_mezclar(destino, screen, tr->old, a, NULL);
            SDL_SetTextureAlphaModFloat(tr->old, a);
            SDL_RenderTexture(tr->ren, tr->old, NULL, NULL);
        } else nitido_pasar(destino, screen);
        return;
    }
    // frozen (DAT_00500a20 == 1): muestra el cuadro congelado
    nitido_copiar(destino, tr->old);
    SDL_SetTextureAlphaModFloat(tr->old, 1.0f);
    SDL_RenderTexture(tr->ren, tr->old, NULL, NULL);
}
