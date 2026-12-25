#include "cadena.h"

#include <string.h>

#include "cp932.h"

static bool lead(uint8_t c) { return (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc); }

bool cad_salto(const uint8_t *p) { return p[0] == '%' && (p[1] == 'N' || p[1] == 'n'); }

static uint32_t leer_utf8(const uint8_t *p, uint8_t *n)
{
    uint8_t a = p[0], min = 0x80, max = 0xbf;
    *n = 1;
    if (a < 0x80) return a;
    int k = a >= 0xc2 && a < 0xe0 ? 1 : a >= 0xe0 && a < 0xf0 ? 2 : a >= 0xf0 && a < 0xf5 ? 3 : 0;
    // ni formas largas, ni sustitutos, ni más de U+10FFFF
    if (a == 0xe0) min = 0xa0;
    else if (a == 0xed) max = 0x9f;
    else if (a == 0xf0) min = 0x90;
    else if (a == 0xf4) max = 0x8f;
    uint32_t v = a & (0x3fu >> k);
    int i = 0;
    for (; i < k; i++) {
        uint8_t b = p[1 + i];
        if (b < min || b > max) break;   // también en el 0 del final
        v = v << 6 | (b & 0x3fu);
        min = 0x80;
        max = 0xbf;
    }
    *n = (uint8_t)(1 + i);
    return k && i == k ? v : CAD_MALA;
}

bool cad_letra(Cadena *c, CadLetra *l)
{
    while (*c->p == CAD_MARCA) { c->utf8 = !c->utf8; c->p++; }
    if (!*c->p) return false;
    l->b = c->p;
    l->utf8 = c->utf8;
    if (cad_salto(c->p)) { l->u = '\n'; l->n = 2; }
    else if (c->utf8) l->u = leer_utf8(c->p, &l->n);
    else {
        int n = 1;
        l->n = lead(c->p[0]) && c->p[1] && c->p[1] != CAD_MARCA ? 2 : 1;
        long u = cp932_a_unicode(c->p, l->n, &n);
        l->u = u < 0 ? CAD_MALA : (uint32_t)u;
    }
    c->p += l->n;
    return true;
}

bool cad_libre(const char *s) { return strchr(s, CAD_MARCA) != NULL; }

static bool queda_utf8(const char *s)
{
    Cadena c = cad_abrir(s);
    CadLetra l;
    while (cad_letra(&c, &l)) {}
    return c.utf8;
}

size_t cad_cerrar(char *s, size_t cap)
{
    size_t n = strlen(s);
    if (!cad_libre(s) || !queda_utf8(s)) return n;
    if (n + 1 >= cap) {   // sin lugar para la marca: se va la última letra
        while (n && (s[n - 1] & 0xc0) == 0x80) n--;
        if (n) n--;
        s[n] = 0;
        if (!queda_utf8(s)) return n;
    }
    s[n++] = (char)CAD_MARCA;
    s[n] = 0;
    return n;
}

size_t cad_copiar(char *dst, size_t cap, const char *s)
{
    if (!cap) return 0;
    Cadena c = cad_abrir(s);
    CadLetra l;
    size_t n = 0;
    while (cad_letra(&c, &l)) {
        size_t t = (size_t)(c.p - (const uint8_t *)s);   // con sus marcas
        if (t + 1 >= cap) break;
        n = t;
    }
    memcpy(dst, s, n);
    dst[n] = 0;
    return cad_cerrar(dst, cap);
}

size_t cad_poner(char o[4], uint32_t u)
{
    if (u < 0x80) { o[0] = (char)u; return 1; }
    if (u < 0x800) { o[0] = (char)(0xc0 | u >> 6); o[1] = (char)(0x80 | (u & 63)); return 2; }
    if (u < 0x10000) {
        o[0] = (char)(0xe0 | u >> 12);
        o[1] = (char)(0x80 | (u >> 6 & 63));
        o[2] = (char)(0x80 | (u & 63));
        return 3;
    }
    o[0] = (char)(0xf0 | u >> 18);
    o[1] = (char)(0x80 | (u >> 12 & 63));
    o[2] = (char)(0x80 | (u >> 6 & 63));
    o[3] = (char)(0x80 | (u & 63));
    return 4;
}

/* ---- qué clase de letra es ---- */

typedef struct { uint32_t a, b; } Rango;

static bool en(const Rango *r, size_t n, uint32_t u)
{
    for (size_t i = 0; i < n && u >= r[i].a; i++)
        if (u <= r[i].b) return true;
    return false;
}
#define EN(r, u) en(r, sizeof r / sizeof *r, u)

bool cad_marca(uint32_t u)
{
    // las Mn de las escrituras que se dibujan letra por letra, y de las que salen aproximadas
    static const Rango R[] = {
        {0x300, 0x34e}, {0x350, 0x36f}, {0x483, 0x489}, {0x591, 0x5bd}, {0x5bf, 0x5bf}, {0x5c1, 0x5c2},
        {0x5c4, 0x5c5}, {0x5c7, 0x5c7}, {0x610, 0x61a}, {0x64b, 0x65f}, {0x670, 0x670}, {0x6d6, 0x6dc},
        {0x6df, 0x6e4}, {0x6e7, 0x6e8}, {0x6ea, 0x6ed}, {0x900, 0x902}, {0x93a, 0x93a}, {0x93c, 0x93c},
        {0x941, 0x948}, {0x94d, 0x94d}, {0x951, 0x957}, {0xe31, 0xe31}, {0xe34, 0xe3a}, {0xe47, 0xe4e},
        {0xeb1, 0xeb1}, {0xeb4, 0xebc}, {0xec8, 0xece}, {0x17b7, 0x17bd}, {0x17c6, 0x17c6}, {0x17c9, 0x17d3},
        {0x1ab0, 0x1aff}, {0x1dc0, 0x1dff}, {0x20d0, 0x20f0}, {0x302a, 0x302d}, {0x3099, 0x309a}, {0xfe20, 0xfe2f}};
    return u >= 0x300 && EN(R, u);
}

bool cad_invisible(uint32_t u)
{
    static const Rango R[] = {
        {0x0, 0x9}, {0xb, 0x1f}, {0x7f, 0x9f}, {0xad, 0xad}, {0x34f, 0x34f}, {0x61c, 0x61c}, {0x180b, 0x180f},
        {0x200b, 0x200f}, {0x202a, 0x202e}, {0x2060, 0x206f}, {0xfe00, 0xfe0f}, {0xfeff, 0xfeff}, {0xfff9, 0xfffb},
        {0xe0000, 0xe0fff}};
    return (u < 0x20 || u >= 0x7f) && EN(R, u);
}

static bool hangul(uint32_t u)
{
    return (u >= 0x1100 && u < 0x1200) || (u >= 0x3130 && u < 0x3190) || (u >= 0xa960 && u < 0xa980) ||
           (u >= 0xac00 && u < 0xd800);
}

static bool ancha(uint32_t u)   // East Asian Width W y F
{
    static const Rango R[] = {
        {0x1100, 0x115f}, {0x2e80, 0x303e}, {0x3041, 0x4dbf}, {0x4e00, 0xa4cf}, {0xa960, 0xa97f}, {0xac00, 0xd7a3},
        {0xf900, 0xfaff}, {0xfe30, 0xfe6f}, {0xff01, 0xff60}, {0xffe0, 0xffe6}, {0x16fe0, 0x18dff}, {0x1aff0, 0x1b2ff},
        {0x1f300, 0x1f64f}, {0x1f680, 0x1f6ff}, {0x1f900, 0x1f9ff}, {0x20000, 0x3fffd}};
    return u >= 0x1100 && EN(R, u);
}

// Las griegas, las cirílicas y la puntuación general ocupan dos bytes y una celda en CP932, pero en cualquier
// otra fuente son como las latinas; las flechas, los signos y los dibujos, no.
bool cad_ancha(uint32_t u)
{
    return ancha(u) || (u >= 0x2100 && u < 0x2e80 && cp932_desde_unicode(u) >= 0);
}

bool cad_con_espacios(uint32_t u) { return hangul(u) || !ancha(u); }

bool cad_espacio(uint32_t u)
{
    return u == ' ' || u == 0x3000 || u == 0x1680 || (u >= 0x2000 && u <= 0x200b && u != 0x2007) || u == 0x205f;
}

static bool esta(const uint16_t *v, size_t n, uint32_t u)
{
    for (size_t i = 0; i < n; i++)
        if (v[i] == u) return true;
    return false;
}

static bool cierra(uint32_t u)   // no empieza un renglón
{
    static const uint16_t N[] = {
        '!', ')', ',', '.', ':', ';', '?', ']', '}', 0xbb, 0x2019, 0x201d, 0x2025, 0x2026, 0x3001, 0x3002, 0x3005, 0x3009,
        0x300b, 0x300d, 0x300f, 0x3011, 0x3015, 0x3017, 0x301c, 0x309b, 0x309c, 0x309d, 0x309e, 0x30fb, 0x30fc, 0x30fd,
        0x30fe, 0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x308e, 0x30a1, 0x30a3, 0x30a5,
        0x30a7, 0x30a9, 0x30c3, 0x30e3, 0x30e5, 0x30e7, 0x30ee, 0x30f5, 0x30f6, 0xff01, 0xff09, 0xff0c, 0xff0e, 0xff1a,
        0xff1b, 0xff1f, 0xff3d, 0xff5d, 0xff5e};
    return esta(N, sizeof N / sizeof *N, u);
}

static bool abre(uint32_t u)   // no termina un renglón
{
    static const uint16_t N[] = {'(', '[', '{', 0xa1, 0xab, 0xbf, 0x2018, 0x201c, 0x3008, 0x300a, 0x300c, 0x300e,
                                 0x3010, 0x3014, 0x3016, 0xff08, 0xff3b, 0xff5b};
    return esta(N, sizeof N / sizeof *N, u);
}

bool cad_corta(uint32_t antes, uint32_t a, uint32_t b)
{
    if (cad_marca(b) || cad_espacio(b) || (cad_invisible(b) && b != '\n')) return false;
    if (cad_espacio(a)) return true;
    if ((a == '-' || a == 0x2010 || a == 0x2013 || a == 0x2014) && antes && !cad_espacio(antes)) return !cierra(b) && b != a;
    if (a == 0x200d || a == 0x2060 || a == 0xfeff || a == 0xa0 || b == 0xa0 || a == 0x202f || b == 0x202f) return false;
    if (cad_marca(a)) a = antes;   // una letra con su marca
    // los guiones y puntos suspensivos dobles van juntos
    if (a == b && (a == 0x2015 || a == 0x2014 || a == 0x2500 || a == 0x2026)) return false;
    return ((ancha(a) && !hangul(a)) || (ancha(b) && !hangul(b))) && !cierra(b) && !abre(a);
}
