#include "nitido.h"

#include <math.h>

#include "letras.h"

#define ANCHO 1280
#define ALTO 720
#define LIENZOS 6
#define RECTS 48

typedef struct {
    SDL_Texture *base, *hoja;
    int w, h;                 // de la hoja
    int hay;                  // tiene letras aparte
    SDL_FRect r[RECTS];       // dónde están (1280x720)
    int nr;
} Lienzo;

static SDL_Renderer *ren;
static Lienzo lz[LIENZOS];
static Lienzo *act;           // donde se está dibujando
static int activo;            // en este cuadro las letras van aparte
static int W, H;              // el área de 1280x720 en píxeles de la ventana
static float K = 1;           // W / 1280
static SDL_Texture *sobre;    // lo dibujado encima de alguna letra, todavía sin aplicar
static int en_sobre;
static SDL_FRect pend;        // qué parte de `sobre`
static SDL_Texture *aux[2], *plana;
static int aux_w, aux_h;
static SDL_Rect recorte;
static int hay_recorte;
static SDL_BlendMode SOLO_LETRA, POR_ALFA, POR_RESTO, SUMA;

static SDL_Texture *nueva(int w, int h)
{
    SDL_Texture *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h);
    if (t) SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
    return t;
}

void nitido_init(SDL_Renderer *r)
{
    ren = r;
    // encima de la hoja, solo donde ya hay letra: c = c_s * a_d + c_d * (1 - a_s), a = a_d
    SOLO_LETRA = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_DST_ALPHA, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                            SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    POR_ALFA = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                          SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    POR_RESTO = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                           SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    SUMA = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
                                      SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
}

// ¿el renderer hace estas mezclas? (el de software no). Se prueba una vez, con la textura que las va a usar.
static int sirve(void)
{
    static int r = -1;
    if (r >= 0) return r;
    sobre = nueva(ANCHO, ALTO);
    plana = nueva(ANCHO, ALTO);
    r = sobre && plana && SDL_SetTextureBlendMode(sobre, SOLO_LETRA) && SDL_SetTextureBlendMode(sobre, POR_ALFA) &&
        SDL_SetTextureBlendMode(sobre, POR_RESTO) && SDL_SetTextureBlendMode(sobre, SUMA);
    if (!r) SDL_Log("texto nitido: este renderer no puede (%s)", SDL_GetRendererName(ren));
    return r;
}

static void destino(SDL_Texture *t, float k)
{
    SDL_SetRenderTarget(ren, t);
    if (!hay_recorte) { SDL_SetRenderClipRect(ren, NULL); return; }
    SDL_Rect r = recorte;
    if (k != 1) {
        int x1 = (int)lroundf((float)(r.x + r.w) * k), y1 = (int)lroundf((float)(r.y + r.h) * k);
        r.x = (int)lroundf((float)r.x * k);
        r.y = (int)lroundf((float)r.y * k);
        r.w = x1 - r.x;
        r.h = y1 - r.y;
    }
    SDL_SetRenderClipRect(ren, &r);
}

static void entera(SDL_Texture *a)   // de destino y sin recorte
{
    SDL_SetRenderTarget(ren, a);
    SDL_SetRenderClipRect(ren, NULL);
}

static void vacia(SDL_Texture *a)
{
    entera(a);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 0);
    SDL_RenderClear(ren);
}

static void poner(SDL_Texture *t, SDL_BlendMode m, float alfa)
{
    SDL_BlendMode era;
    SDL_GetTextureBlendMode(t, &era);
    SDL_SetTextureBlendMode(t, m);
    SDL_SetTextureColorModFloat(t, alfa, alfa, alfa);
    SDL_SetTextureAlphaModFloat(t, alfa);
    SDL_RenderTexture(ren, t, NULL, NULL);
    SDL_SetTextureColorModFloat(t, 1, 1, 1);
    SDL_SetTextureAlphaModFloat(t, 1);
    SDL_SetTextureBlendMode(t, era);
}

static Lienzo *lienzo(SDL_Texture *base)
{
    Lienzo *libre = NULL;
    for (int i = 0; i < LIENZOS; i++) {
        if (lz[i].base == base) return &lz[i];
        if (!lz[i].base && !libre) libre = &lz[i];
    }
    if (libre) libre->base = base;
    return libre;
}

// La hoja del tamaño de ahora, vacía
static int hoja_lista(Lienzo *l)
{
    if (l->hoja && (l->w != W || l->h != H)) { SDL_DestroyTexture(l->hoja); l->hoja = NULL; }
    if (!l->hoja) {
        l->hoja = nueva(W, H);
        l->w = W;
        l->h = H;
    }
    if (!l->hoja) return 0;
    vacia(l->hoja);
    return 1;
}

static void sin_letras(Lienzo *l) { l->hay = 0; l->nr = 0; }

// Se apagó o la ventana volvió a 1280x720: las letras de lo que ya estaba dibujado van a su imagen
static void apagar(void)
{
    for (int i = 0; i < LIENZOS; i++) {
        if (lz[i].hay) {
            entera(lz[i].base);
            poner(lz[i].hoja, SDL_BLENDMODE_BLEND_PREMULTIPLIED, 1);
        }
        SDL_DestroyTexture(lz[i].hoja);
        lz[i].hoja = NULL;
        sin_letras(&lz[i]);
    }
    for (int i = 0; i < 2; i++) { SDL_DestroyTexture(aux[i]); aux[i] = NULL; }
}

static void medir(void)
{
    int ow = ANCHO, oh = ALTO;
    SDL_GetRenderOutputSize(ren, &ow, &oh);
    float k = fminf((float)ow / ANCHO, (float)oh / ALTO);
    int w = (int)lroundf(ANCHO * k), h = (int)lroundf(ALTO * k);
    int va = letras_nitido() && w > ANCHO && sirve();
    if (activo && !va) apagar();
    activo = va;
    W = w;
    H = h;
    K = (float)w / ANCHO;
}

void nitido_lienzo(SDL_Texture *base)
{
    nitido_cerrar();
    hay_recorte = 0;
    medir();
    act = activo ? lienzo(base) : NULL;
    if (act) sin_letras(act);
    SDL_SetRenderTarget(ren, base);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
}

static void bajar(void)   // lo de `sobre` a la hoja y a la imagen
{
    if (!en_sobre) return;
    en_sobre = 0;
    float x0 = floorf(pend.x), y0 = floorf(pend.y), x1 = ceilf(pend.x + pend.w), y1 = ceilf(pend.y + pend.h);
    SDL_FRect s = {x0, y0, x1 - x0, y1 - y0}, d = {x0 * K, y0 * K, (x1 - x0) * K, (y1 - y0) * K};
    entera(act->hoja);
    SDL_SetTextureBlendMode(sobre, SOLO_LETRA);
    SDL_RenderTexture(ren, sobre, &s, &d);
    entera(act->base);
    SDL_SetTextureBlendMode(sobre, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    SDL_RenderTexture(ren, sobre, &s, &s);
}

void nitido_cerrar(void)
{
    if (!act) return;
    bajar();
    destino(act->base, 1);
}

static int tocan(const SDL_FRect *a, const SDL_FRect *b)
{
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

static SDL_FRect union_de(const SDL_FRect *a, const SDL_FRect *b)
{
    float x = fminf(a->x, b->x), y = fminf(a->y, b->y);
    return (SDL_FRect){x, y, fmaxf(a->x + a->w, b->x + b->w) - x, fmaxf(a->y + a->h, b->y + b->h) - y};
}

float nitido_texto(float x, float y, float w, float h)
{
    if (!act) return 1;
    SDL_FRect r = {x - 2, y - 2, w + 4, h + 4};
    if (en_sobre && tocan(&r, &pend)) bajar();
    if (!act->hay) {
        if (!hoja_lista(act)) { destino(act->base, 1); return 1; }
        act->hay = 1;
    }
    if (act->nr < RECTS) act->r[act->nr++] = r;
    else act->r[RECTS - 1] = union_de(&act->r[RECTS - 1], &r);
    destino(act->hoja, K);
    return K;
}

void nitido_texto_fin(void)
{
    if (act) destino(act->base, 1);
}

void nitido_imagen(float x, float y, float w, float h)
{
    if (!act || !act->hay) return;
    // un píxel más de cada lado: los quads van corridos medio píxel
    float x0 = fmaxf(x - 1, 0), y0 = fmaxf(y - 1, 0), x1 = fminf(x + w + 1, ANCHO), y1 = fminf(y + h + 1, ALTO);
    if (hay_recorte) {
        x0 = fmaxf(x0, (float)recorte.x);
        y0 = fmaxf(y0, (float)recorte.y);
        x1 = fminf(x1, (float)(recorte.x + recorte.w));
        y1 = fminf(y1, (float)(recorte.y + recorte.h));
    }
    if (x1 <= x0 || y1 <= y0) return;
    SDL_FRect r = {x0, y0, x1 - x0, y1 - y0};
    int tapa = en_sobre && tocan(&r, &pend);
    for (int i = 0; i < act->nr && !tapa; i++) tapa = tocan(&r, &act->r[i]);
    if (!tapa) { destino(act->base, 1); return; }
    if (en_sobre) pend = union_de(&pend, &r);
    else {
        vacia(sobre);
        pend = r;
        en_sobre = 1;
    }
    destino(sobre, 1);
}

void nitido_recorte(const SDL_Rect *r)
{
    hay_recorte = r != NULL;
    if (r) recorte = *r;
    SDL_SetRenderClipRect(ren, r);
}

static void copiar_rects(Lienzo *a, const Lienzo *de)
{
    a->nr = de->nr;
    SDL_memcpy(a->r, de->r, sizeof a->r);
}

void nitido_copiar(SDL_Texture *a, SDL_Texture *de)
{
    if (!activo) return;
    nitido_cerrar();
    Lienzo *A = lienzo(a), *D = lienzo(de);
    if (!A || !D || A == D) return;
    sin_letras(A);
    if (!D->hay) return;
    SDL_Texture *era = SDL_GetRenderTarget(ren);
    if (hoja_lista(A)) {
        poner(D->hoja, SDL_BLENDMODE_NONE, 1);
        A->hay = 1;
        copiar_rects(A, D);
    }
    SDL_SetRenderTarget(ren, era);
}

void nitido_pasar(SDL_Texture *a, SDL_Texture *de)
{
    if (!activo) return;
    nitido_cerrar();
    Lienzo *A = lienzo(a), *D = lienzo(de);
    if (!A || !D || A == D) return;
    SDL_Texture *t = A->hoja;
    int w = A->w, h = A->h;
    A->hoja = D->hoja; A->w = D->w; A->h = D->h; A->hay = D->hay;
    copiar_rects(A, D);
    D->hoja = t; D->w = w; D->h = h;
    sin_letras(D);
}

/* Las letras de los dos lados cubren cu = 1 - (1 - cn)(1 - cv). Lo que se ve de cada lado, escrito como
 *     imagen * (1 - cu) + resto,   resto = imagen * (la cobertura que solo tiene el otro) + sus letras
 * deja mezclar las dos imágenes por un lado (con su filtro) y los dos restos por el otro, y la suma da justo
 * el fundido de los dos cuadros terminados. */
static void resto(SDL_Texture *en, SDL_Texture *imagen, const Lienzo *propio, const Lienzo *otro)
{
    vacia(en);
    if (otro->hay) {
        poner(imagen, SDL_BLENDMODE_NONE, 1);
        poner(otro->hoja, POR_ALFA, 1);
    }
    if (propio->hay) poner(propio->hoja, SDL_BLENDMODE_BLEND_PREMULTIPLIED, 1);
}

void nitido_mezclar(SDL_Texture *a, SDL_Texture *nuevo, SDL_Texture *viejo, float alfa, SDL_Texture *mascara)
{
    if (!activo) return;
    nitido_cerrar();
    Lienzo *A = lienzo(a), *N = lienzo(nuevo), *V = lienzo(viejo);
    if (!A || !N || !V) return;
    if (!N->hay && !V->hay) { sin_letras(A); return; }
    if (aux[0] && (aux_w != W || aux_h != H)) for (int i = 0; i < 2; i++) { SDL_DestroyTexture(aux[i]); aux[i] = NULL; }
    for (int i = 0; i < 2; i++) if (!aux[i]) aux[i] = nueva(W, H);
    aux_w = W;
    aux_h = H;
    if (!aux[0] || !aux[1]) return;
    SDL_Texture *era = SDL_GetRenderTarget(ren);
    resto(aux[0], nuevo, N, V);
    if (mascara) poner(mascara, POR_RESTO, 1);
    resto(aux[1], viejo, V, N);
    if (mascara) poner(mascara, POR_ALFA, 1);
    if (hoja_lista(A)) {
        poner(aux[0], SUMA, mascara ? 1 : 1 - alfa);
        poner(aux[1], SUMA, mascara ? 1 : alfa);
        A->hay = 1;
        A->nr = 1;
        A->r[0] = (SDL_FRect){0, 0, ANCHO, ALTO};
    } else sin_letras(A);
    SDL_SetRenderTarget(ren, era);
}

SDL_Texture *nitido_completa(SDL_Texture *base)
{
    if (!activo) return base;
    nitido_cerrar();
    Lienzo *l = lienzo(base);
    if (!l || !l->hay) return base;
    SDL_Texture *era = SDL_GetRenderTarget(ren);
    entera(plana);
    poner(base, SDL_BLENDMODE_NONE, 1);
    poner(l->hoja, SDL_BLENDMODE_BLEND_PREMULTIPLIED, 1);
    SDL_SetTextureBlendMode(plana, SDL_BLENDMODE_BLEND);
    SDL_SetRenderTarget(ren, era);
    return plana;
}

SDL_Surface *nitido_leer(SDL_Texture *base)
{
    SDL_Texture *t = nitido_completa(base), *era = SDL_GetRenderTarget(ren);
    SDL_SetRenderTarget(ren, t);
    SDL_Surface *s = SDL_RenderReadPixels(ren, NULL);
    SDL_SetRenderTarget(ren, era);
    return s;
}

void nitido_presentar(SDL_Texture *base)
{
    Lienzo *l = activo ? lienzo(base) : NULL;
    if (!l || !l->hay) return;
    // sin la presentación lógica: la hoja va píxel por píxel
    int lw, lh, ow, oh;
    SDL_RendererLogicalPresentation modo;
    SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &modo);
    SDL_SetRenderLogicalPresentation(ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_GetRenderOutputSize(ren, &ow, &oh);
    SDL_FRect d = {(float)((ow - W) / 2), (float)((oh - H) / 2), (float)W, (float)H};
    SDL_SetTextureBlendMode(l->hoja, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    SDL_RenderTexture(ren, l->hoja, NULL, &d);
    SDL_SetRenderLogicalPresentation(ren, lw, lh, modo);
}
