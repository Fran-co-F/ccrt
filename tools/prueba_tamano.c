// El trabajo de prueba_tamano.py: pasa cada página del guion por pagina.c en los cuatro tamaños y mide lo que
// queda, sin ventana. Lee de la entrada las instrucciones de texto de cada escena, en orden, y solo escribe números.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/cadena.h"
#include "../src/componer.h"
#include "../src/font.h"
#include "../src/fuentes.h"
#include "../src/letras.h"
#include "../src/pagina.h"
#include "../src/render.h"
#include "../src/vm.h"

typedef struct { int op, w, pc; const char *s; } Texto;
static const int TAM[] = {100, 115, 130, 150};
static Vm vm;
static Texto pag[256];
static int n, paginas, letras, elecciones;
static struct { int chicas, cortadas, afuera, cursor, cambios, movidas, vuelta, ch_chicas, ch_afuera; float menor; } R[4];

static int ventana(int w) { return w == 13 ? 1 : w == 0x46 ? 2 : w == 0x47 ? 3 : 0; }

typedef struct { int wi; } A;
static void celda(void *u, const uint8_t *p, int x, int y, int delay, int fade)
{
    int len;
    if (vm.nglyph < VM_GLYPHS)
        vm.glyph[vm.nglyph++] = (VmGlyph){.code = vm_glyph_code(p, &len), .x = x, .y = y, .win = (uint8_t)((A *)u)->wi,
                                          .scale = vm.win[((A *)u)->wi].sx * 0.85714287f};
}

static void limpiar(void)
{
    for (int i = 0; i < 4; i++) vm.win[i].pen_x = vm.win[i].pen_y = vm.win[i].line_h = 0;
    vm.nglyph = 0;
    pagina_vaciar(&vm);
}

static void agregar(const Texto *t)   // como op_text y el op 48
{
    int wi = ventana(t->w);
    vm.pc = (uint32_t)t->pc;
    pagina_agregar(&vm, wi, t->op, t->s, 2);
    if (t->op == 0x48) vm_salto(&vm.win[wi]);
    else if (pagina_propia(&vm, wi)) pagina_componer(&vm, wi);
    else vm_renglones(&vm.win[wi], (const uint8_t *)t->s, t->op, 2, celda, &(A){wi});
}

static int en_pantalla(const char *s)   // cuántos VmGlyph tienen que quedar
{
    if (!cad_libre(s)) return componer_contar(s);
    Cadena c = cad_abrir(s);
    CadLetra l;
    Letra f;
    int k = 0;
    while (cad_letra(&c, &l)) {
        if (l.u == '\n' || cad_invisible(l.u)) continue;
        if (l.utf8) fuentes_letra(l.u, &f);
        k += !l.utf8 || f.cod >= 0;
    }
    return k;
}

static void pagina(void)
{
    if (!n) return;
    paginas++;
    int esperadas[4] = {0};
    static VmGlyph orig[VM_GLYPHS], antes[VM_GLYPHS];
    int norig = 0;
    for (int z = 0; z < 4; z++) {
        letras_aplicar_tam(TAM[z]);
        limpiar();
        int total = 0;
        memset(esperadas, 0, sizeof esperadas);
        bool cambio = false, movida = false;
        float tam = 0;
        for (int i = 0; i < n; i++) {
            int na = 0;
            for (int k = 0; k < vm.nglyph; k++) if (vm.glyph[k].win == 0) antes[na++] = vm.glyph[k];
            agregar(&pag[i]);
            int q = en_pantalla(pag[i].s);
            esperadas[ventana(pag[i].w)] += q;
            total += q;
            if (ventana(pag[i].w) || pag[i].op == 0x48 || !pagina_propia(&vm, 0)) continue;
            if (tam && tam != vm.pag[0].tam) {
                cambio = true;
                if (getenv("CCRT_PRUEBA_VER")) printf("escena %d, %x: de %.2f a %.2f\n", vm.scene, vm.pc, tam, vm.pag[0].tam);
            }
            tam = vm.pag[0].tam;
            for (int k = 0, j = 0; k < vm.nglyph && j < na; k++)
                if (vm.glyph[k].win == 0) {
                    if (memcmp(&antes[j].x, &vm.glyph[k].x, 2 * sizeof(float)) || antes[j].code != vm.glyph[k].code) movida = true;
                    j++;
                }
        }
        if (z == 0) letras += total;
        int cuantas[4] = {0};
        bool afuera = false, cursor = false;
        const Window *w = &vm.win[0];
        for (int k = 0; k < vm.nglyph; k++) {
            const VmGlyph *g = &vm.glyph[k];
            cuantas[g->win]++;
            if (g->win) continue;
            // sin el espacio: no tiene tinta
            if (!(g->code & LETRA_LIBRE) && !font_tiene(g->code)) continue;
            Letra l = {.x0 = 3, .y0 = 3, .x1 = 45, .y1 = 45};
            if (g->code & LETRA_LIBRE) fuentes_letra((uint32_t)(g->code & ~LETRA_LIBRE), &l);
            if (l.x1 <= l.x0) continue;
            float e = g->scale, x0 = g->x + l.x0 * e, y0 = g->y + l.y0 * e, x1 = g->x + l.x1 * e, y1 = g->y + l.y1 * e;
            if (x0 < 0 || y0 < 0 || x1 > 1280 || y1 > 720) afuera = true;
            bool nuestra = z || vm.pag[0].utf8;
            if (nuestra && w->style == 0 && (y0 < (float)w->y + 3 || y1 > (float)w->y + 149)) afuera = true;
            if (nuestra && vm.cursor_mode == 1 && x1 > 1196 && y1 > 647) cursor = true;
        }
        for (int i = 0; i < 4; i++) if (cuantas[i] != esperadas[i]) { R[z].cortadas++; break; }
        R[z].afuera += afuera;
        R[z].cursor += cursor;
        R[z].cambios += cambio;
        R[z].movidas += movida;
        if (tam && tam < (float)TAM[z] / 100 - 0.001f) R[z].chicas++;
        if (tam && (!R[z].menor || tam < R[z].menor)) R[z].menor = tam;
        if (z == 0) { memcpy(orig, vm.glyph, sizeof orig); norig = vm.nglyph; }
        else {   // volver a 100 con la página abierta: igual que si nunca hubiera cambiado
            letras_aplicar_tam(100);
            pagina_revisar(&vm);
            bool igual = vm.nglyph == norig;
            for (int wi = 0; wi < 4 && igual; wi++)
                for (int a = 0, b = 0;; a++, b++) {
                    while (a < norig && orig[a].win != wi) a++;
                    while (b < norig && vm.glyph[b].win != wi) b++;
                    if (a >= norig || b >= norig) break;
                    if (orig[a].x != vm.glyph[b].x || orig[a].y != vm.glyph[b].y || orig[a].scale != vm.glyph[b].scale ||
                        orig[a].code != vm.glyph[b].code) { igual = false; break; }
                }
            R[z].vuelta += !igual;
        }
    }
    n = 0;
    limpiar();
}

static void eleccion(void)
{
    elecciones++;
    for (int z = 1; z < 4; z++) {
        letras_aplicar_tam(TAM[z]);
        float t = choice_tam(&vm.choice), alto = 48 + (t - 1) * 36;
        R[z].ch_chicas += t < (float)TAM[z] / 100 - 0.001f;
        int y0 = choice_y0(vm.choice.nopt), y1 = y0 + (vm.choice.nopt - 1) * 72 + 48;
        bool mal = t < 1 || alto > 72 || (float)y0 - (alto - 48) / 2 < 0 || (float)y1 + (alto - 48) / 2 > 720 || t * 40 > alto;
        for (int i = 0; i < vm.choice.nopt; i++) mal |= componer_ancho(vm.choice.sjis[i], 0.85714287f * t) > 930;
        R[z].ch_afuera += mal;
    }
}

int main(int argc, char **argv)
{
    if (argc != 3 || vm_load(&vm, argv[1]) || font_load(argv[2])) return 2;
    vm_reset(&vm);
    for (int i = 0; i < 4; i++) vm.win[i].visible = 1;
    char r[256];
    int op, a, b, c, d, e;
    while (fgets(r, sizeof r, stdin)) {
        if (sscanf(r, "E %d", &a) == 1) { pagina(); vm.scene = a; }
        else if (sscanf(r, "T %x %d %d %d", &op, &a, &b, &c) == 4) {
            if (n == 256) return 3;
            pag[n++] = (Texto){op, a, b, c >= 0 ? (const char *)vm.dec + c : ""};
        } else if (r[0] == 'F') pagina();
        else if (sscanf(r, "P %d %d %d", &a, &b, &c) == 3) { Window *w = &vm.win[ventana(a)]; w->x = (int16_t)b; w->y = (int16_t)c; }
        else if (sscanf(r, "R %d %d %d %d %d", &a, &b, &c, &d, &e) == 5) {
            Window *w = &vm.win[ventana(a)];
            w->rx = (int16_t)b; w->ry = (int16_t)c; w->rw = (int16_t)d; w->rh = (int16_t)e;
        } else if (sscanf(r, "S %d %d", &a, &b) == 2) vm.win[ventana(a)].style = (uint8_t)b;
        else if (sscanf(r, "C %d", &a) == 1) vm.cursor_mode = a;
        else if (sscanf(r, "O %d", &a) == 1) snprintf(vm.choice.sjis[vm.choice.nopt++], sizeof vm.choice.sjis[0], "%s", (const char *)vm.dec + a);
        else if (r[0] == 'M') { eleccion(); vm.choice.nopt = 0; }
    }
    pagina();
    printf("%d páginas, %d letras, %d elecciones, %d letras sin fuente\n", paginas, letras, elecciones, fuentes_faltan());
    int mal = 0;
    for (int z = 0; z < 4; z++) {
        printf("%3d %%: %d con letras de menos, %d afuera, %d sobre el cursor, %d cambian de tamaño, %d con letras movidas, "
               "%d no vuelven a 100 igual; no entran al tamaño pedido %d (el menor, %.2f); elecciones: %d más chicas, %d mal\n",
               TAM[z], R[z].cortadas, R[z].afuera, R[z].cursor, R[z].cambios, R[z].movidas, R[z].vuelta, R[z].chicas,
               R[z].menor, R[z].ch_chicas, R[z].ch_afuera);
        if (z) mal += R[z].cortadas + R[z].afuera + R[z].cursor + R[z].cambios + R[z].movidas + R[z].vuelta + R[z].ch_afuera;
    }
    return mal ? 1 : 0;
}
