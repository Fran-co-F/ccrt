#include "pagina.h"

#include <math.h>
#include <string.h>

#include "cadena.h"
#include "componer.h"
#include "letras.h"

#define ESCALA 0.85714287f   // del diálogo sobre la celda de 48 (vm.c, add_glyph)
#define TAM_MIN 0.3f         // más chico no se lee: lo que no entre así se sale

static bool agregar(Pagina *p, int op, const char *s, int por_letra)
{
    size_t n = strlen(s) + 1;
    if (p->nt == PAG_TEXTOS || (size_t)p->n + n > PAG_BYTES) return false;
    p->t[p->nt].ini = (uint16_t)p->n;
    p->t[p->nt].op = (uint8_t)op;
    p->t[p->nt++].por_letra = (int16_t)(por_letra > 0x7fff ? 0x7fff : por_letra);
    memcpy(p->txt + p->n, s, n);
    p->n += (int)n;
    if (cad_libre(s)) p->utf8 = 1;
    return true;
}

void pagina_agregar(Vm *vm, int wi, int op, const char *s, int por_letra)
{
    if (!vm->pag[wi].nt) vm->pag[wi].pedido = letras_tam();
    agregar(&vm->pag[wi], op, s, por_letra);
}

int pagina_propia(const Vm *vm, int wi)
{
    return vm->pag[wi].utf8 || (wi != 1 && letras_tam() > LETRAS_TAM_MIN);   // la placa del nombre ya está llena
}

void pagina_vaciar(Vm *vm)
{
    for (int i = 0; i < 4; i++) {
        Pagina *p = &vm->pag[i];
        p->n = p->nt = p->utf8 = p->sucia = p->dy = p->hecha = 0;
        p->tam = 1;
    }
}

/* ---- dónde puede ir el texto ---- */

// Lo de adentro del marco de cada estilo (sys.cpk, texturas 69 a 73 y 83), desde la esquina de la ventana
static void marco(const Vm *vm, int wi, float *x1, float *y0, float *y1)
{
    static const struct { int y0, y1; } M[4] = {{5, 147}, {3, 45}, {14, 706}, {8, 200}};
    const Window *w = &vm->win[wi];
    const int e = w->style < 4 ? w->style : 0;
    *y0 = (float)(w->ry < M[e].y0 ? w->ry : M[e].y0);
    *y1 = (float)(w->ry + w->rh > M[e].y1 ? w->ry + w->rh : M[e].y1);
    if ((float)w->y + *y1 > 720) *y1 = (float)(720 - w->y);
    *x1 = w->rw;
    // el cursor de espera, abajo a la derecha (render.c, draw_cursor): 32 px en (1212, 647), y entra al doble
    if (wi == 0 && vm->cursor_mode == 1 && (float)w->y + *y1 > 631 && (float)(w->x + w->rx) + *x1 > 1192)
        *x1 = (float)(1192 - w->x - w->rx);
}

/* ---- componer ---- */

typedef struct {
    Vm *vm;
    int wi;
    bool medir;
    float x0, y0, x1, y1;    // tinta, desde la esquina del rectángulo del texto
    // al dibujar:
    int desde, viejos;       // letras de esta ventana que ya estaban, y dónde están
    const VmGlyph *antes;
    int op, por_letra;
    float ox, oy, escala;
} Obra;

static void juntar(Obra *o, float x0, float y0, float x1, float y1)
{
    if (x1 <= x0) return;
    o->x0 = fminf(o->x0, x0);
    o->y0 = fminf(o->y0, y0);
    o->x1 = fmaxf(o->x1, x1);
    o->y1 = fmaxf(o->y1, y1);
}

static void nueva(Obra *o, int cod, float x, float y, float escala, int delay, int fade)
{
    Vm *vm = o->vm;
    if (vm->nglyph >= VM_GLYPHS) return;
    VmGlyph g = {.code = cod, .x = x, .y = y, .delay = (int16_t)(delay > 0x7fff ? 0x7fff : delay),
                 .alpha = fade ? 0 : 128, .state = fade ? 1 : 0, .win = (uint8_t)o->wi, .scale = escala};
    if (o->desde < o->viejos) {   // ya estaba: sigue apareciendo por donde iba
        const VmGlyph *v = &o->antes[o->desde];
        g.delay = v->delay;
        g.alpha = v->alpha;
        g.state = v->state;
    }
    o->desde++;
    vm->glyph[vm->nglyph++] = g;
}

static void poner_libre(void *u, const Puesta *p)
{
    Obra *o = u;
    if (o->medir) { juntar(o, p->x0, p->y0, p->x1, p->y1); return; }
    int fade = o->op == 0x45;
    nueva(o, p->cod, o->ox + p->x, o->oy + p->y, o->escala, fade ? p->n * o->por_letra : 0, fade);
}

static void poner_celda(void *u, const uint8_t *p, int x, int y, int delay, int fade)
{
    Obra *o = u;
    float e = o->vm->win[o->wi].sx * ESCALA;
    if (o->medir) { juntar(o, (float)x - o->ox + e, (float)y - o->oy + e, (float)x - o->ox + 47 * e, (float)y - o->oy + 47 * e); return; }
    int len;
    nueva(o, vm_glyph_code(p, &len), (float)x, (float)y, e, delay, fade);
}

// Todos los textos de la página, desde arriba, con ese tamaño. Deja la pluma en w.
static void recorrer(Obra *o, const Pagina *p, Window *w, float tam, float ancho)
{
    w->pen_x = w->pen_y = w->line_h = 0;
    for (int i = 0; i < p->nt; i++) {
        const char *s = p->txt + p->t[i].ini;
        o->op = p->t[i].op;
        o->por_letra = p->t[i].por_letra;
        if (tam == 1 && !cad_libre(s)) {
            if (o->op == 0x48) vm_salto(w);
            else vm_renglones(w, (const uint8_t *)s, o->op, o->por_letra, poner_celda, o);
            continue;
        }
        float e = ESCALA * w->sx * tam;
        o->escala = e;
        Caja c = {.ancho = o->wi == 1 ? 0 : ancho, .e = e, .alto = 36 * w->sy * tam, .sep = 2, .alto_vacio = 36 * w->sy, .cuelga = o->op == 0x45};
        Pluma k = {(float)w->pen_x, (float)w->pen_y, (float)w->line_h, 0};
        if (o->op == 0x48) {
            k.y += (k.alto > 0 ? k.alto : c.alto_vacio) + c.sep;
            k.x = k.alto = 0;
        } else {
            if (o->op == 0x47) {   // centrado en el rectángulo; el nombre puede asomar de los dos lados
                k.x = ((float)w->rw - componer_ancho(s, e)) / 2;
                if (o->wi != 1 && k.x < 0) k.x = 0;
            }
            componer(s, &c, &k, poner_libre, o);
        }
        w->pen_x = (int)ceilf(k.x);
        w->pen_y = (int)lroundf(k.y);
        w->line_h = (int)lroundf(k.alto);
    }
}

static Obra medida(Vm *vm, int wi, const Pagina *p, float tam, float ancho)
{
    static Window w;   // una copia: la pluma de la de verdad no se toca
    w = vm->win[wi];
    Obra o = {.vm = vm, .wi = wi, .medir = true, .x0 = 1e6f, .y0 = 1e6f, .x1 = -1e6f, .y1 = -1e6f,
              .ox = (float)(w.x + w.rx), .oy = (float)(w.y + w.ry)};
    recorrer(&o, p, &w, tam, ancho);
    return o;
}

// El mayor tamaño (hasta `tam`) con el que entra p en la ventana, y cuánto hay que subirla
static void elegir(Vm *vm, int wi, const Pagina *p, float *tam, int *dy)
{
    float x1, y0, y1;
    marco(vm, wi, &x1, &y0, &y1);
    const Window *w = &vm->win[wi];
    float ry = w->ry;
    for (int t = (int)lroundf(*tam * 100);; t--) {
        *dy = 0;
        *tam = (float)t / 100;
        if (t <= 100 && !p->utf8) { *tam = 1; return; }   // como el original, entre o no
        if (*tam <= TAM_MIN) return;
        Obra o = medida(vm, wi, p, *tam, x1);
        if (o.x1 < o.x0) return;   // nada que se vea
        if (wi == 1) {             // el nombre: un renglón, en su placa
            if (o.x1 - o.x0 <= x1 + 16) return;
            continue;
        }
        if (o.y1 - o.y0 > y1 - y0) continue;
        if (ry + o.y1 > y1) *dy = (int)floorf(y1 - ry - o.y1);
        if (ry + o.y0 + (float)*dy < y0) continue;
        return;
    }
}

// Lo que ya se escribió más cada camino por el que puede seguir la página: vale el tamaño del que menos admite
typedef struct { Vm *vm; int wi; float tam; int dy; } Eleccion;

static void camino(void *u, const VmTexto *t, int n)
{
    Eleccion *e = u;
    static Pagina todo;
    todo = e->vm->pag[e->wi];
    for (int i = 0; i < n; i++) agregar(&todo, t[i].op, t[i].s, 0);
    int dy;
    float era = e->tam;
    elegir(e->vm, e->wi, &todo, &e->tam, &dy);
    if (e->tam < era || dy < e->dy) e->dy = dy;
}

void pagina_componer(Vm *vm, int wi)
{
    Pagina *p = &vm->pag[wi];
    if (vm->replay || vm->skip_jump) { p->sucia = 1; return; }
    p->sucia = 0;
    Eleccion e = {vm, wi, wi == 1 ? 1 : (float)letras_tam() / 100, 0};
    if (p->hecha && p->pedido == letras_tam()) { e.tam = p->tam; e.dy = p->dy; }
    if (wi == 1) camino(&e, NULL, 0);
    else {
        vm_adelante(vm, wi, camino, &e);
        float t = e.tam;
        if (t != 1) { vm_adelante(vm, wi, camino, &e); if (e.tam != t) e.tam = fminf(t, e.tam); }   // dy, con el tamaño que quedó
    }
    p->tam = e.tam;
    p->dy = e.dy;
    p->hecha = 1;
    p->pedido = letras_tam();

    static VmGlyph antes[VM_GLYPHS];
    int n = 0, k = 0;
    for (int i = 0; i < vm->nglyph; i++) {
        if (vm->glyph[i].win == wi) antes[n++] = vm->glyph[i];
        else vm->glyph[k++] = vm->glyph[i];
    }
    vm->nglyph = k;
    Window *w = &vm->win[wi];
    float x1, y0, y1;
    marco(vm, wi, &x1, &y0, &y1);
    int ry = w->ry;
    w->ry = (int16_t)(ry + p->dy);
    Obra o = {.vm = vm, .wi = wi, .antes = antes, .viejos = n, .ox = (float)(w->x + w->rx), .oy = (float)(w->y + w->ry)};
    recorrer(&o, p, w, p->tam, x1);
    w->ry = (int16_t)ry;
    w->pen_y += p->dy;
}

void pagina_revisar(Vm *vm)
{
    for (int i = 0; i < 4; i++)
        if (vm->pag[i].sucia || (vm->pag[i].nt && vm->pag[i].pedido != letras_tam() && i != 1)) pagina_componer(vm, i);
}
