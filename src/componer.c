#include "componer.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "cadena.h"
#include "fuentes.h"
#include "vm.h"

typedef struct {
    Letra l;
    uint32_t u;
    bool marca, espacio;
} Suelta;

static void medir(const CadLetra *c, Suelta *s)
{
    s->u = c->u;
    s->marca = c->utf8 && cad_marca(c->u);
    s->espacio = cad_espacio(c->u);
    if (c->utf8) { fuentes_letra(c->u, &s->l); return; }
    int len;   // en CP932, la celda del juego y su avance de siempre
    s->l = (Letra){.cod = vm_glyph_code(c->b, &len), .x0 = 3, .y0 = 3, .y1 = 45};
    s->l.ancho = c->n == 2 ? 42 : 21;
    s->l.x1 = c->n == 2 ? 45 : 24;
}

// Las combinantes, centradas sobre la tinta de su letra y sin pisarla ni pisarse entre ellas
typedef struct { float centro, techo, piso; } Apoyo;

static void apoyar(Apoyo *a, const Letra *l, float x)
{
    a->centro = x + (l->x1 > l->x0 ? (l->x0 + l->x1) / 2 : l->ancho / 2);
    a->techo = l->y0;
    a->piso = l->y1;
}

static float poner_marca(Apoyo *a, uint32_t u, const Letra *m)   // -> cuánto se corre en vertical
{
    bool cruza = (u >= 0x334 && u <= 0x338) || (u >= 0x20d2 && u < 0x20f0 && u != 0x20d6 && u != 0x20d7 && u != 0x20db);
    float dy = 0;
    if (cruza) return 0;
    if (m->y1 <= 40) {   // encima (la base de la letra está en 40)
        if (m->y1 > a->techo - 2) dy = a->techo - 2 - m->y1;
        a->techo = m->y0 + dy;
    } else if (m->y0 >= 39) {
        if (m->y0 < a->piso + 2) dy = a->piso + 2 - m->y0;
        a->piso = m->y1 + dy;
    }
    return dy;
}

static void renglon_nuevo(Pluma *p, const Caja *c)
{
    p->y += p->alto + c->sep;
    p->x = p->alto = 0;
}

void componer(const char *s, const Caja *c, Pluma *p, Poner poner, void *u)
{
    size_t cap = strlen(s), n = 0;
    Suelta *v = malloc((cap + 1) * sizeof *v);
    if (!v) return;
    Cadena k = cad_abrir(s);
    CadLetra cl;
    while (cad_letra(&k, &cl)) {
        if (cl.u != '\n' && cad_invisible(cl.u)) {   // no se dibujan, pero un U+2060 o un U+200B deciden el corte
            v[n] = (Suelta){.u = cl.u, .espacio = cad_espacio(cl.u)};
            v[n++].l.cod = -1;
            continue;
        }
        medir(&cl, &v[n++]);
    }
    float e = c->e, vacio = c->alto_vacio > 0 ? c->alto_vacio : c->alto;
    bool primera = c->cuelga;
    Apoyo ap = {0, 40, 40};
    for (size_t i = 0; i < n;) {
        if (v[i].u == '\n') {
            renglon_nuevo(p, c);
            primera = c->cuelga;
            i++;
            continue;
        }
        size_t ini = i;
        float x0 = p->x;
        bool afuera = primera && (v[i].u == 0x300c || v[i].u == 0xff08 || v[i].u == 0x300a) && v[i].l.ancho >= 42;
        if (afuera) ini++;
        // hasta dónde llega el renglón
        float x = x0;
        size_t j = ini;
        for (; j < n && v[j].u != '\n'; j++) {
            float a = v[j].l.ancho * e;
            if (c->ancho > 0 && a > 0 && !v[j].espacio && x + a > c->ancho + 0.01f) break;
            x += a;
        }
        bool corta = j < n && v[j].u != '\n';
        if (corta) {
            size_t q = j;
            while (q > ini && !cad_corta(q > 1 ? v[q - 2].u : 0, v[q - 1].u, v[q].u)) q--;
            if (q > ini) j = q;
            else if (p->x > 0 && !afuera) { renglon_nuevo(p, c); continue; }   // la palabra entera, al que sigue
            else if (j == ini) j++;
            else while (j > ini + 1 && (v[j].marca || cad_invisible(v[j].u))) j--;   // más larga que el renglón
        }
        bool lleno = false;
        for (size_t q = i; q < j && !lleno; q++) lleno = !v[q].espacio;
        float alto = lleno ? c->alto : vacio;
        if (alto > p->alto) p->alto = alto;
        for (size_t q = i; q < j; q++) {
            Letra *l = &v[q].l;
            float px = p->x, dy = 0;
            if (q < ini) px -= l->ancho * e;
            if (v[q].marca) {
                dy = poner_marca(&ap, v[q].u, l);
                px = (ap.centro - (l->x0 + l->x1) / 2) * e;
            } else if (l->cod >= 0) apoyar(&ap, l, px / e);
            if (!v[q].marca && !cad_invisible(v[q].u)) p->n++;
            if (l->cod >= 0) {
                float py = p->y + p->alto - c->alto + dy * e;
                Puesta o = {.cod = l->cod, .x = px, .y = py, .n = p->n > 0 ? p->n - 1 : 0};
                o.x0 = px + (l->x0 - 2) * e;
                o.y0 = py + (l->y0 - 2) * e;
                o.x1 = px + (l->x1 + 2) * e;
                o.y1 = py + (l->y1 + 2) * e;
                if (v[q].espacio || l->x1 <= l->x0) o.x1 = o.x0, o.y1 = o.y0;
                poner(u, &o);
            }
            if (q >= ini) p->x += l->ancho * e;
        }
        primera = false;
        i = j;
        if (corta) renglon_nuevo(p, c);
    }
    free(v);
}

int componer_contar(const char *s)
{
    Cadena k = cad_abrir(s);
    CadLetra l;
    int n = 0;
    while (cad_letra(&k, &l)) n += l.u != '\n' && !(l.utf8 && cad_marca(l.u)) && !cad_invisible(l.u);
    return n;
}

float componer_ancho(const char *s, float e)
{
    Cadena k = cad_abrir(s);
    CadLetra l;
    float w = 0;
    while (cad_letra(&k, &l)) {
        if (l.u == '\n' || cad_invisible(l.u)) continue;
        Suelta v;
        medir(&l, &v);
        w += v.l.ancho * e;
    }
    return w;
}

bool componer_vacio(const char *s)
{
    Cadena k = cad_abrir(s);
    CadLetra l;
    while (cad_letra(&k, &l))
        if (l.u != '\n' && !cad_espacio(l.u) && !cad_invisible(l.u)) return false;
    return true;
}
