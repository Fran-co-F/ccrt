#include "fuentes.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "arc.h"
#include "cadena.h"
#include "cp932.h"
#include "font.h"
#include "plat.h"
#include "vm.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#define STB_TRUETYPE_IMPLEMENTATION   // el único lugar: font.c usa las mismas
#include "ext/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// Mayúsculas y minúsculas un poco más bajas que las de font48 (33 y 23): con el ancho natural de la fuente se
// ven igual de grandes, y las letras con acentos encima y las que bajan del renglón entran en la celda
#define MAYUS 31.0f
#define EQUIS 22.5f
#define BASE 40.0f        // la de font48
#define CONTORNO 2.0f
#define EM_ANCHA 42.0f    // los ideogramas del juego avanzan 42

typedef struct {
    stbtt_fontinfo f;
    uint8_t *datos;
    float k, ka;          // escala de las letras comunes y de las anchas
    char ruta[256];       // el final, para no abrir dos veces la misma
} Fuente;

#define FUENTES 256
static Fuente *fu[FUENTES];
static int nfu;
static int del_mod;       // las primeras son del mod
static int faltan;

enum { DE_NADIE = -1, DEL_JUEGO = -2, INVISIBLE = -3 };
typedef struct {
    uint32_t u;           // + 1; 0 = libre
    int de;               // índice en fu, o uno de arriba
    int g;
    Letra l;
} Vista;
static Vista *tab;
static size_t cap, usadas;

static bool nombre_jp(const stbtt_fontinfo *f)
{
    int n = 0;
    const char *s = stbtt_GetFontNameString(f, &n, STBTT_PLATFORM_ID_MICROSOFT, STBTT_MS_EID_UNICODE_BMP, STBTT_MS_LANG_ENGLISH, 1);
    for (int i = 0; s && i + 5 < n; i += 2)
        if (!s[i] && s[i + 1] == ' ' && s[i + 3] == 'J' && s[i + 5] == 'P') return true;
    return false;
}

static float alto_de(const stbtt_fontinfo *f, int c)
{
    int x0, y0, x1, y1;
    return stbtt_GetCodepointBox(f, c, &x0, &y0, &x1, &y1) && y1 > 0 ? (float)y1 : 0;
}

static const char *final_de(const char *ruta)
{
    size_t n = strlen(ruta);
    return n > 255 ? ruta + n - 255 : ruta;
}

static Fuente *abrir(const char *ruta)
{
    size_t n;
    for (int i = 0; i < nfu; i++) if (!strcmp(fu[i]->ruta, final_de(ruta))) return NULL;
    if (!plat_existe(ruta)) return NULL;
    uint8_t *d = read_file(ruta, &n);
    if (!d) return NULL;
    Fuente *f = calloc(1, sizeof *f);
    int cuantas = n > 16 ? stbtt_GetNumberOfFonts(d) : 0, cual = -1;
    for (int i = 0; f && i < cuantas; i++) {   // en una colección, la japonesa si hay
        int off = stbtt_GetFontOffsetForIndex(d, i);
        if (off < 0 || (size_t)off + 12 > n || !stbtt_InitFont(&f->f, d, off)) continue;
        if (cual < 0) cual = i;
        if (cuantas > 1 && nombre_jp(&f->f)) { cual = i; break; }
    }
    if (!f || cual < 0 || !stbtt_InitFont(&f->f, d, stbtt_GetFontOffsetForIndex(d, cual))) {
        free(f);
        free(d);
        return NULL;
    }
    f->datos = d;
    snprintf(f->ruta, sizeof f->ruta, "%s", final_de(ruta));
    float em = stbtt_ScaleForMappingEmToPixels(&f->f, 1), may = alto_de(&f->f, 'H'), equis = alto_de(&f->f, 'x');
    f->ka = EM_ANCHA * em;
    f->k = may > 0 ? MAYUS / may : 43 * em;
    if (may > 0 && equis > 0) f->k = (f->k + EQUIS / equis) / 2;
    return f;
}

static bool agregar(const char *ruta, bool mod)
{
    if (nfu == FUENTES) return false;
    Fuente *f = abrir(ruta);
    if (!f) return false;
    int donde = mod ? del_mod++ : nfu;
    memmove(fu + donde + 1, fu + donde, (size_t)(nfu - donde) * sizeof *fu);
    fu[donde] = f;
    nfu++;
    if (tab) memset(tab, 0, cap * sizeof *tab);
    usadas = 0;
    return true;
}

bool fuentes_mod(const char *ruta) { return agregar(ruta, true); }
bool fuentes_respaldo(const char *ruta) { return agregar(ruta, false); }

/* ---- las del sistema ---- */

static bool parecido(const char *s, const char *p)   // * = cualquier cosa
{
    for (; *p; p++, s++) {
        if (*p == '*') {
            for (p++; ; s++) {
                if (parecido(s, p)) return true;
                if (!*s) return false;
            }
        }
        if (SDL_tolower((unsigned char)*p) != SDL_tolower((unsigned char)*s)) return false;
    }
    return !*s;
}

// Abre la siguiente que haya. Primero las de letras comunes, después chino, japonés y coreano, y al final
// símbolos y el resto de las escrituras
static bool una_mas(void)
{
    static const char *const F[] = {
        "segoeui.ttf", "arial.ttf", "NotoSans-Regular.*", "DejaVuSans.ttf", "LiberationSans-Regular.*", "Roboto-Regular.ttf",
        "Helvetica.ttc", "msyh.ttc", "malgun.ttf", "simsun.ttc", "NotoSansCJK-Regular.*", "NotoSansCJKjp-Regular.*",
        "NotoSansJP-Regular.*", "NotoSansKR-Regular.*", "NotoSansSC-Regular.*", "SourceHanSans-Regular.*",
        "SourceHanSansJP-Regular.*", "SourceHanSansKR-Regular.*", "SourceHanSansCN-Regular.*", "NanumGothic.ttf", "wqy-*",
        "PingFang.ttc", "AppleSDGothicNeo.ttc", "simsunb.ttf", "HanaMinA.*", "HanaMinB.*", "tahoma.ttf", "Nirmala.*",
        "LeelawUI.ttf", "ebrima.ttf", "NotoSansArabic-Regular.*", "NotoSansHebrew-Regular.*", "NotoSansDevanagari-Regular.*",
        "NotoSansThai-Regular.*", "NotoNaskhArabic-Regular.*", "seguisym.ttf", "seguiemj.ttf", "NotoSansSymbols-Regular.*",
        "NotoSansSymbols*Regular.*", "NotoSansMath-Regular.*", "NotoEmoji*", "Symbola*", "NotoSans*-Regular.*", "NotoSans*-VF.*",
        "unifont.*"};
    enum { DIRS = 8, NF = sizeof F / sizeof *F };
    static char **lista[DIRS];
    static int cuantos[DIRS], ndirs = -1, k, d, i;
    if (ndirs < 0) {
        const char *dir;
        for (ndirs = 0; ndirs < DIRS && (dir = plat_fuentes(ndirs)); ndirs++) lista[ndirs] = plat_listar(dir, &cuantos[ndirs]);
    }
    for (; k < NF; k++, d = 0)
        for (; d < ndirs; d++, i = 0)
            while (lista[d] && i < cuantos[d]) {
                const char *rel = lista[d][i++], *b = strrchr(rel, '/');
                const char *ext = strrchr(rel, '.');
                if (!ext || !parecido(b ? b + 1 : rel, F[k])) continue;
                if (SDL_strcasecmp(ext, ".ttf") && SDL_strcasecmp(ext, ".otf") && SDL_strcasecmp(ext, ".ttc")) continue;
                char ruta[1200];
                snprintf(ruta, sizeof ruta, "%s/%s", plat_fuentes(d), rel);
                Fuente *f = nfu < FUENTES ? abrir(ruta) : NULL;
                if (f) { fu[nfu++] = f; return true; }
            }
    return false;
}

/* ---- buscar una letra ---- */

// 0 si no está (o si está vacía sin ser un espacio: fuentes de dibujos en colores)
static int glifo(const Fuente *f, uint32_t u)
{
    int g = stbtt_FindGlyphIndex(&f->f, (int)u);
    return g && (cad_espacio(u) || !stbtt_IsGlyphEmpty(&f->f, g)) ? g : 0;
}

static int indice_font48(uint32_t u)
{
    int c = cp932_desde_unicode(u);
    if (c < 0) return -1;
    uint8_t b[3] = {(uint8_t)(c >> 8), (uint8_t)c, 0};
    int len, i = vm_glyph_code(b, &len);
    return font_tiene(i) ? i : -1;
}

static void medir(Vista *v, uint32_t u)
{
    Letra *l = &v->l;
    *l = (Letra){.cod = LETRA_LIBRE | (int)u};
    v->de = INVISIBLE;
    if (cad_invisible(u)) { l->cod = -1; return; }
    bool ancha = cad_ancha(u);
    int de = DE_NADIE, g = 0, i48 = -1;
    for (int i = 0; i < nfu && de < 0; i++) {
        if (i == del_mod && ancha && (i48 = indice_font48(u)) >= 0) break;
        if ((g = glifo(fu[i], u))) de = i;
    }
    if (de < 0 && ancha && i48 < 0) i48 = indice_font48(u);
    while (de < 0 && i48 < 0 && una_mas())
        if ((g = glifo(fu[nfu - 1], u))) de = nfu - 1;
    if (de < 0 && i48 < 0) i48 = u > 0x20 && u < 0x7f ? (int)u + 0x2cf : indice_font48(u);   // las del ASCII son de media celda
    if (de >= 0) {
        const Fuente *f = fu[de];
        float k = ancha ? f->ka : f->k;
        int av, izq, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphHMetrics(&f->f, g, &av, &izq);
        stbtt_GetGlyphBox(&f->f, g, &x0, &y0, &x1, &y1);
        // un respiro: el contorno de cada letra cae sobre la de al lado
        l->ancho = cad_marca(u) ? 0 : (float)av * k + (ancha || cad_espacio(u) ? 0 : 1);
        l->x0 = (float)x0 * k;
        l->x1 = (float)x1 * k;
        l->y0 = BASE - (float)y1 * k;
        l->y1 = BASE - (float)y0 * k;
    } else if (i48 >= 0) {
        de = DEL_JUEGO;
        l->cod = i48;
        l->ancho = u < 0x7f ? 21 : 42;
        l->x0 = l->y0 = 3;
        l->x1 = u < 0x7f ? 24 : 45;
        l->y1 = 45;
    } else if (cad_espacio(u)) {
        de = INVISIBLE;
        l->cod = -1;
        l->ancho = u == 0x3000 ? 42 : u == 0x200b ? 0 : 12;
    } else {
        l->ancho = cad_marca(u) ? 0 : ancha ? 42 : 24;
        l->x0 = 4;
        l->y0 = 12;
        l->x1 = (ancha ? 42 : 24) - 4;
        l->y1 = BASE;
        faltan++;
    }
    v->de = de;
    v->g = g;
}

static const Vista *ver(uint32_t u)
{
    if (usadas * 2 >= cap) {
        size_t nc = cap ? cap * 2 : 1024;
        Vista *t = calloc(nc, sizeof *t);
        if (!t) abort();
        for (size_t i = 0; i < cap; i++) {
            if (!tab[i].u) continue;
            size_t h = tab[i].u * 2654435761u % nc;
            while (t[h].u) h = (h + 1) % nc;
            t[h] = tab[i];
        }
        free(tab);
        tab = t;
        cap = nc;
    }
    size_t h = (u + 1) * 2654435761u % cap;
    while (tab[h].u && tab[h].u != u + 1) h = (h + 1) % cap;
    if (!tab[h].u) {
        tab[h].u = u + 1;
        usadas++;
        medir(&tab[h], u);
    }
    return &tab[h];
}

void fuentes_letra(uint32_t u, Letra *l) { *l = ver(u)->l; }
int fuentes_faltan(void) { return faltan; }

/* ---- dibujar ---- */

// Contorno: el máximo de la cobertura en un disco de radio r (como los gaiji, font.c). Solo pintan el disco los
// píxeles del borde: los de adentro ya están llenos.
static void contornear(const uint8_t *cob, uint8_t *con, int w, int h, float r)
{
    memcpy(con, cob, (size_t)w * h);
    int R = (int)ceilf(r + 0.5f);
    int lado = 2 * R + 1;
    float *peso = malloc(sizeof *peso * (size_t)lado * lado);
    if (!peso) return;
    for (int y = -R; y <= R; y++)
        for (int x = -R; x <= R; x++) {
            float d = sqrtf((float)(x * x + y * y));
            peso[(y + R) * lado + x + R] = d <= r - 0.5f ? 1 : d < r + 0.5f ? r + 0.5f - d : 0;
        }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int c = cob[y * w + x];
            if (!c) continue;
            if (c == 255 && x && y && x < w - 1 && y < h - 1 && cob[y * w + x - 1] == 255 && cob[y * w + x + 1] == 255 &&
                cob[(y - 1) * w + x] == 255 && cob[(y + 1) * w + x] == 255) continue;
            for (int dy = -R; dy <= R; dy++) {
                if (y + dy < 0 || y + dy >= h) continue;
                for (int dx = -R; dx <= R; dx++) {
                    if (x + dx < 0 || x + dx >= w) continue;
                    uint8_t v = (uint8_t)((float)c * peso[(dy + R) * lado + dx + R] + 0.5f), *o = &con[(y + dy) * w + x + dx];
                    if (v > *o) *o = v;
                }
            }
        }
    free(peso);
}

bool fuentes_dibujar(uint32_t u, float e, LetraImagen *im)
{
    const Vista *v = ver(u);
    if (v->de < 0 && v->de != DE_NADIE) return false;
    float r = CONTORNO * e;
    int pad = (int)ceilf(r + 0.5f), base = (int)lroundf(BASE * e), x0, y0, x1, y1;
    float k = 0;
    if (v->de >= 0) {
        k = (cad_ancha(u) ? fu[v->de]->ka : fu[v->de]->k) * e;
        stbtt_GetGlyphBitmapBox(&fu[v->de]->f, v->g, k, k, &x0, &y0, &x1, &y1);
    } else {
        x0 = (int)lroundf(v->l.x0 * e);
        x1 = (int)lroundf(v->l.x1 * e);
        y0 = (int)lroundf(v->l.y0 * e) - base;
        y1 = 0;
    }
    int gw = x1 - x0, gh = y1 - y0;
    if (gw <= 0 || gh <= 0 || gw > 2048 || gh > 2048) return false;
    int w = gw + 2 * pad, h = gh + 2 * pad;
    uint8_t *cob = calloc((size_t)w * h, 1), *con = malloc((size_t)w * h);
    im->rgba = malloc((size_t)w * h * 4);
    if (!cob || !con || !im->rgba) { free(cob); free(con); free(im->rgba); return false; }
    uint8_t *adentro = cob + pad * w + pad;
    if (v->de >= 0) stbtt_MakeGlyphBitmap(&fu[v->de]->f, adentro, gw, gh, w, k, k, v->g);
    else {
        int gr = (int)ceilf(2 * e);   // el cuadro de la letra que nadie tiene
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++)
                if (x < gr || y < gr || x >= gw - gr || y >= gh - gr) adentro[y * w + x] = 255;
    }
    contornear(cob, con, w, h, r);
    for (int i = 0; i < w * h; i++) {
        // el shader del texto: alfa = min(1, 2v), color = max(0, 2v - 1), con v = (contorno + relleno) / 2
        int s = cob[i] + con[i];
        im->rgba[i * 4] = im->rgba[i * 4 + 1] = im->rgba[i * 4 + 2] = (uint8_t)(s > 255 ? s - 255 : 0);
        im->rgba[i * 4 + 3] = (uint8_t)(s > 255 ? 255 : s);
    }
    free(cob);
    free(con);
    im->w = w;
    im->h = h;
    im->ox = x0 - pad;
    im->oy = base + y0 - pad;
    return true;
}
