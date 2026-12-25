// Página de opciones de ccrt. Usa el fondo y los botones de OPTION (sys.cpk #4) y la fuente del juego.
#include "propias.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "cp932.h"
#include "escala.h"
#include "mods.h"
#include "render.h"
#include "saveload.h"
#include "snd.h"
#include "texthooker.h"
#include "letras.h"

/* ---- medidas (el panel claro y el oscuro son los del fondo de OPTION) ---- */

#define PANEL_X 64
#define PANEL_Y 162
#define PANEL_W 680
#define ALTO_FILA 68        // con lugar para un dedo; entran 7
#define FILAS_VISTA 7
#define PANEL_H (ALTO_FILA * FILAS_VISTA)
#define ETIQ_X 80
#define VAL_X 328           // donde empiezan los valores
#define VAL_FIN 732
#define BARRA_X 716         // la barra de desplazamiento, si hace falta
#define ALTO_BOTON 40
#define TXT_X 784           // la caja de descripción de OPTION (FUN_004126b0)
#define TXT_Y 141
#define TXT_W 405
#define TXT_H 492
#define PIE_Y 672           // botones de abajo, donde OPTION tiene los de reiniciar
#define PIE_W 272
#define PIE_H 40

static const float PIE_X[2] = {96, 438};
static const int CAPTURAS[] = {0, 8, 16, 32, 64};
static const int TAMANOS[] = {100, 115, 130, 150};

static const uint8_t BLANCO[4] = {255, 255, 255, 255};
static const uint8_t CELESTE[4] = {140, 200, 255, 255};
static const uint8_t GRIS[4] = {176, 176, 184, 255};

// Botones de OPTION sin su letrero: el de abajo (tex 72/73, 272x40) y la pestaña (1/2, 208x48)
static const BotonCorte CORTE = {268, 4, 32, 14, 254};
static const BotonCorte CORTE_PEST = {204, 4, 40, 14, 190};

static FILE *volcado;   // propias_volcar

/* ---- texto ---- */

// UTF-8 a Shift-JIS para la fuente del juego. Lo que no está va sin acento, y si no con «?»
static void a_sjis(const char *u, char *o, size_t cap)
{
    static const char SIN_ACENTO[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";   // U+00C0..FF
    size_t j = 0;
    while (*u && j + 2 < cap) {
        const char *antes = u;
        uint32_t c = SDL_StepUTF8(&u, NULL);
        if (u == antes) break;
        if (c < 0x20) continue;
        if (c >= 0x300 && c < 0x370) continue;   // acento suelto (macOS)
        if (c < 0x7f) { o[j++] = (char)c; continue; }
        int s = cp932_desde_unicode(c);
        if (s > 0xff) { o[j++] = (char)(s >> 8); o[j++] = (char)s; }
        else o[j++] = c >= 0xc0 && c <= 0xff ? SIN_ACENTO[c - 0xc0] : '?';
    }
    o[j] = 0;
}

static int largo_car(const char *s)
{
    int n;
    vm_glyph_code((const uint8_t *)s, &n);
    return n;
}

// Si no entra en `max` medios anchos, saca del medio: los nombres largos suelen distinguirse por el final
static void acortar(char *s, int max)
{
    int n = (int)strlen(s);
    if (n <= max || max < 5) return;
    int cola = (max - 2) / 2, cab = max - 2 - cola, i = 0, corte = 0;
    while (i < n) {
        int l = largo_car(s + i);
        if (i + l <= cab) corte = i + l;
        if (i >= n - cola) break;
        i += l;
    }
    memmove(s + corte + 2, s + i, (size_t)(n - i) + 1);
    s[corte] = s[corte + 1] = '.';
}

// Una línea dentro de la caja, centrada a lo alto: si no entra se achica y después se acorta. alin 0 izquierda, 1 centro
static void texto(const char *s, SDL_FRect r, float adv, int alin, const uint8_t *color)
{
    char b[300];
    snprintf(b, sizeof b, "%s", s);
    int n = (int)strlen(b);
    if (!n) return;
    if ((float)n * adv > r.w) adv = fmaxf(floorf(r.w / (float)n * 2) / 2, 10.5f);
    acortar(b, (int)(r.w / adv));
    n = (int)strlen(b);
    float esc = adv / 21.0f, w = (float)n * adv;   // la proporción del juego: 18 de avance a escala 0,857
    float x = alin ? r.x + (r.w - w) / 2 : r.x, y = r.y + (r.h - 48 * esc) / 2;
    if (volcado) fprintf(volcado, "texto %g %g %g %g en %g %g %g %g: %s\n", x, y, w, 48 * esc, r.x, r.y, r.w, r.h, b);
    else draw_sjis_line(b, x, y, esc, adv, color);
}

// Párrafos (separados por \n) cortados entre palabras; devuelve la altura siguiente
static float parrafo(const char *s, float y, const uint8_t *color)
{
    const float adv = 13.5f, lh = 29;   // como la descripción de OPTION
    const int cols = (int)(TXT_W / adv);
    while (*s) {
        while (*s == ' ') s++;
        int n = 0, corte = 0;
        while (s[n] && s[n] != '\n') {
            int l = largo_car(s + n);
            if (n + l > cols) break;
            n += l;
            if (s[n] == ' ' || s[n] == '/' || s[n] == '\\' || l == 2) corte = n;
        }
        if (s[n] && s[n] != '\n' && s[n] != ' ' && corte) n = corte;   // no entró todo: hasta la última palabra
        if (y + lh > TXT_Y + TXT_H) return y;
        char b[80];
        snprintf(b, sizeof b, "%.*s", n, s);
        texto(b, (SDL_FRect){TXT_X, y, TXT_W, lh}, adv, 0, color);
        y += lh;
        s += n;
        if (*s == '\n') s++;
    }
    return y;
}

/* ---- valores ---- */

static int de_si_no(int que) { return que == PR_NITIDO || que == PR_TX || que == PR_PORTA; }

// Los valores que se eligen con un botón cada uno; 0 si el renglón abre una lista
static int segmentos(int que, const int **v)
{
    static const int SI_NO[] = {1, 0};
    *v = SI_NO;
    if (de_si_no(que)) return 2;
    if (que == PR_TAM) { *v = TAMANOS; return SDL_arraysize(TAMANOS); }
    if (que == PR_CAPT) { *v = CAPTURAS; return SDL_arraysize(CAPTURAS); }
    return 0;
}

static int entre(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int puerto_ini(void)
{
    int v = abs(conf_get_int("texthooker", TX_PUERTO));
    return v ? v : TX_PUERTO;
}

// Lo que se nota sin guardar
static void probar(int que, int v)
{
    if (que == PR_FILTRO) escala_elegir(v);
    else if (que == PR_NITIDO) letras_aplicar_nitido(v);
    else if (que == PR_TAM) letras_aplicar_tam(v);
}

static void poner(Propias *p, int que, int v)
{
    if (que == PR_FILTRO) p->filtro_malo = 0;
    if (p->val[que] == v) return;
    p->val[que] = v;
    probar(que, v);
    snd_sys_play(1);
}

static int mods_cambiaron(const Propias *p) { return mods_cuantos() && memcmp(p->mod, p->mod_antes, (size_t)mods_cuantos()); }

static void deshacer(Propias *p)
{
    for (int i = 0; i < PR_N; i++)
        if (p->val[i] != p->antes[i]) probar(i, p->antes[i]);
}

// Solo se escribe lo que cambió: un ini hecho a mano queda como está. 1 si se puede cerrar, 0 si hay un aviso
static int guardar(Propias *p)
{
    int mal = 0, tx = 0;
    for (int i = 0; i < PR_N; i++) {
        int v = p->val[i];
        if (i == PR_MODS || v == p->antes[i]) continue;
        switch (i) {
        case PR_FILTRO: mal |= escala_guardar(); break;
        case PR_NITIDO: mal |= conf_set_int("texto_nitido", v); break;
        case PR_TAM: mal |= conf_set_int("tam_texto", v); break;
        case PR_TX: mal |= conf_set_int("texthooker", v ? puerto_ini() : -puerto_ini()); tx = 1; break;
        case PR_CAPT: mal |= conf_set_int("capturas_historial", v); tx = 1; break;
        case PR_PORTA: mal |= conf_set_int("portapapeles", v); tx = 1; break;
        }
    }
    int mods = mods_cambiaron(p);
    if (mods) mal |= mods_guardar(p->mod);
    int sin_puerto = tx && texthooker_aplicar();
    if (mal) {
        snprintf(p->aviso[0], sizeof p->aviso[0], "ccrt.ini could not be saved.");
        snprintf(p->aviso[1], sizeof p->aviso[1], "These options will be lost when ccrt closes.");
    } else if (sin_puerto) {
        snprintf(p->aviso[0], sizeof p->aviso[0], "The texthooker could not open port %d.", puerto_ini());
        snprintf(p->aviso[1], sizeof p->aviso[1], "Another program is using it. ccrt will try again next time it starts.");
    } else if (mods) {
        snprintf(p->aviso[0], sizeof p->aviso[0], "The mods will change the next time ccrt starts.");
    }
    return !p->aviso[0][0];
}

/* ---- vistas ---- */

static int n_renglones(const Propias *p)
{
    return p->vista == PRV_FILTROS ? escala_cuantos() : p->vista == PRV_MODS ? mods_cuantos() : p->n_filas;
}

static float des_max(const Propias *p)
{
    int n = n_renglones(p) - FILAS_VISTA;
    return n > 0 ? (float)(n * ALTO_FILA) : 0;
}

static int n_botones(const Propias *p) { return p->vista == PRV_PAGINA ? 2 : 1; }

static void a_la_vista(Propias *p)
{
    if (p->sel >= n_renglones(p)) return;
    float y = (float)(p->sel * ALTO_FILA);
    if (p->des > y) p->des = y;
    if (p->des < y + ALTO_FILA - PANEL_H) p->des = y + ALTO_FILA - PANEL_H;
}

static void abrir_lista(Propias *p, int vista)
{
    p->sel_pagina = p->sel;
    p->vista = vista;
    p->sel = vista == PRV_FILTROS ? p->val[PR_FILTRO] : 0;   // sin mods, queda en BACK
    p->boton = 0;
    p->des = 0;
    a_la_vista(p);
    p->hover = p->apretada = (PrZona){0};
    snd_sys_play(6);
    xf_grab();
}

static void volver(Propias *p)
{
    p->vista = PRV_PAGINA;
    p->sel = p->sel_pagina;
    p->des = 0;
    p->hover = p->apretada = (PrZona){0};
    snd_sys_play(2);
    xf_grab();
}

int propias_open(Propias *p)
{
    memset(p, 0, sizeof *p);
    if (sheet_load(&p->sh, 4)) return -1;
    static const int TODAS[] = {
        PR_FILTRO, PR_NITIDO, PR_TAM,
#ifndef __EMSCRIPTEN__   // el navegador no deja abrir un servidor: el texto va a la página (plat_texto_linea)
        PR_TX, PR_CAPT,
#endif
        PR_PORTA, PR_MODS
    };
    p->n_filas = SDL_arraysize(TODAS);
    memcpy(p->filas, TODAS, sizeof TODAS);
    p->val[PR_FILTRO] = escala_actual();
    p->val[PR_NITIDO] = conf_get_int("texto_nitido", 1) != 0;
    p->val[PR_TAM] = entre(conf_get_int("tam_texto", 100), 100, 150);
    p->val[PR_TX] = conf_get_int("texthooker", TX_PUERTO) > 0;
    p->val[PR_CAPT] = entre(conf_get_int("capturas_historial", 16), 0, 64);
    p->val[PR_PORTA] = conf_get_int("portapapeles", 0) != 0;
    memcpy(p->antes, p->val, sizeof p->val);
    int n = mods_cuantos();
    p->mod = malloc((size_t)n + 1);
    p->mod_antes = malloc((size_t)n + 1);
    if (!p->mod || !p->mod_antes) { propias_close(p); return -1; }
    for (int i = 0; i < n; i++) p->mod[i] = p->mod_antes[i] = (uint8_t)mods_prendido(i);
    p->mx = p->my = -1e6f;
    return 0;
}

void propias_close(Propias *p)
{
    if (p->sh.n) sheet_free(&p->sh);
    free(p->mod);
    free(p->mod_antes);
    memset(p, 0, sizeof *p);
}

/* ---- entrada ---- */

static SDL_FRect caja_fila(const Propias *p, int i)
{
    float fin = des_max(p) > 0 ? BARRA_X : PANEL_X + PANEL_W;
    return (SDL_FRect){PANEL_X, PANEL_Y + (float)(i * ALTO_FILA) - p->des, fin - PANEL_X, ALTO_FILA};
}

// El botón s de los n de un renglón
static SDL_FRect caja_seg(const Propias *p, int i, int s, int n)
{
    SDL_FRect f = caja_fila(p, i);
    float w = (float)(VAL_FIN - VAL_X) / (float)n;
    return (SDL_FRect){VAL_X + w * (float)s, f.y, w, f.h};
}

static int dentro(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

static PrZona zona(const Propias *p, float x, float y)
{
    // los de abajo, con un margen para el dedo
    for (int b = 0; b < n_botones(p); b++)
        if (dentro((SDL_FRect){PIE_X[b], PIE_Y - 8, PIE_W, PIE_H + 16}, x, y)) return (PrZona){PRZ_BOTON, b, 0};
    if (!dentro((SDL_FRect){PANEL_X, PANEL_Y, PANEL_W, PANEL_H}, x, y)) return (PrZona){0};
    if (des_max(p) > 0 && x >= BARRA_X) return (PrZona){PRZ_BARRA, 0, 0};
    int i = (int)((y - PANEL_Y + p->des) / ALTO_FILA);
    if (i < 0 || i >= n_renglones(p)) return (PrZona){0};
    if (p->vista == PRV_PAGINA) {
        const int *v;
        int n = segmentos(p->filas[i], &v);
        for (int s = 0; s < n; s++)
            if (dentro(caja_seg(p, i, s, n), x, y)) return (PrZona){PRZ_SEG, i, s};
    }
    return (PrZona){PRZ_FILA, i, 0};
}

static int misma(PrZona a, PrZona b) { return a.tipo == b.tipo && a.fila == b.fila && a.seg == b.seg; }

static void cambiar_mod(Propias *p, int i)
{
    if (mods_por_nombre(i)) { snd_sys_play(3); return; }   // el «-» del nombre: ver la descripción
    p->mod[i] = !p->mod[i];
    snd_sys_play(1);
}

// El valor siguiente (dir 1) o anterior; vuelta: del último al primero
static void mover_valor(Propias *p, int que, int dir, int vuelta)
{
    const int *v;
    int n = segmentos(que, &v), k = -1;
    if (que == PR_FILTRO) { n = escala_cuantos(); poner(p, que, (p->val[que] + dir + n) % n); return; }
    for (int i = 0; i < n; i++) if (v[i] == p->val[que]) k = i;
    if (k >= 0) k += dir;
    else if (dir > 0) for (k = 0; k < n - 1 && v[k] < p->val[que]; k++) {}   // uno puesto a mano en el ini
    else for (k = n - 1; k > 0 && v[k] > p->val[que]; k--) {}
    if (vuelta) k = (k + n) % n;
    if (k >= 0 && k < n) poner(p, que, v[k]);
}

// 1 = se cierra la página
static int apretar_boton(Propias *p, int b)
{
    if (p->vista != PRV_PAGINA) { volver(p); return 0; }
    if (b == 1) { deshacer(p); snd_sys_play(2); return 1; }
    snd_sys_play(1);
    return guardar(p);
}

static void elegir_fila(Propias *p, int i)
{
    if (p->vista == PRV_FILTROS) { poner(p, PR_FILTRO, i); return; }
    if (p->vista == PRV_MODS) { cambiar_mod(p, i); return; }
    int que = p->filas[i];
    if (que == PR_FILTRO) abrir_lista(p, PRV_FILTROS);
    else if (que == PR_MODS) abrir_lista(p, PRV_MODS);
    else mover_valor(p, que, 1, 1);
}

int propias_frame(Propias *p, const UiInput *in, int filtro, int f8)
{
    if (p->aviso[0][0]) return in->ok || in->cancel || in->click || in->rclick || f8;

    // un shader que no compila o no entra vuelve a lineal (escala_procesar)
    if (escala_actual() != p->val[PR_FILTRO]) {
        p->filtro_malo = 1 + p->val[PR_FILTRO];
        p->val[PR_FILTRO] = escala_actual();
    }
    if (filtro) mover_valor(p, PR_FILTRO, filtro, 1);

    int n = n_renglones(p);
    PrZona z = zona(p, in->mx, in->my);
    int movio = in->mx != p->mx || in->my != p->my;
    p->mx = in->mx;
    p->my = in->my;

    // Apretar, arrastrar la lista (o su barra) y soltar: el clic cuenta si se suelta donde se apretó
    int hubo_arrastre = p->arrastra;
    if (in->held && !p->apretado) {
        p->apretado = 1;
        p->apretada = z;
        p->px = in->mx;
        p->py = in->my;
        p->des_ini = p->des;
        p->arrastra = z.tipo == PRZ_BARRA ? 2 : 0;
        movio = 1;
    }
    if (in->held && des_max(p) > 0) {
        if (!p->arrastra && p->apretada.tipo == PRZ_FILA && fabsf(in->my - p->py) > 12) p->arrastra = 1;
        if (p->arrastra == 1) p->des = p->des_ini - (in->my - p->py);
        if (p->arrastra == 2) p->des = (in->my - PANEL_Y - 16) / (PANEL_H - 32) * des_max(p);
        p->des = fminf(fmaxf(p->des, 0), des_max(p));
    }
    int clic = in->click && !hubo_arrastre && !p->arrastra && (!p->apretado || misma(z, p->apretada));
    if (!in->held) { p->apretado = p->arrastra = 0; p->apretada = (PrZona){0}; }
    if (!p->arrastra) {   // la lista queda en un renglón entero
        float quiere = roundf(p->des / ALTO_FILA) * ALTO_FILA, d = quiere - p->des;
        p->des = fabsf(d) < 2 ? quiere : p->des + d / 4;
    }
    if (movio || hubo_arrastre) p->hover = p->arrastra ? (PrZona){0} : z;
    if (movio && !p->arrastra && (z.tipo == PRZ_FILA || z.tipo == PRZ_SEG || z.tipo == PRZ_BOTON)) {
        int sel = z.tipo == PRZ_BOTON ? n : z.fila;
        if (sel != p->sel || (sel == n && p->boton != z.fila)) snd_sys_play(4);
        p->sel = sel;
        if (sel == n) p->boton = z.fila;
    }
    if (clic) {
        if (z.tipo == PRZ_BOTON) return apretar_boton(p, z.fila);
        if (z.tipo == PRZ_FILA) elegir_fila(p, z.fila);
        if (z.tipo == PRZ_SEG) {
            const int *v;
            segmentos(p->filas[z.fila], &v);
            poner(p, p->filas[z.fila], v[z.seg]);
        }
        return 0;
    }

    if (in->wheel) {
        p->des = fminf(fmaxf(p->des - (float)(in->wheel * ALTO_FILA), 0), des_max(p));
        p->mx = -1e6f;   // el renglón bajo el puntero es otro
        return 0;
    }
    if (f8 && p->vista != PRV_PAGINA) p->vista = PRV_PAGINA;
    if (f8 || ((in->cancel || in->rclick) && p->vista == PRV_PAGINA)) return apretar_boton(p, 1);
    if (in->cancel || in->rclick) { volver(p); return 0; }

    int dy = in->down - in->up + (p->vista == PRV_PAGINA ? 0 : (in->pgdn - in->pgup) * FILAS_VISTA);
    if (dy) {
        int sel = p->sel + dy;
        if (abs(dy) > 1) sel = entre(sel, 0, n - 1);
        p->sel = n ? (sel + n + 1) % (n + 1) : 0;
        if (p->sel == n) p->boton = 0;
        p->hover = (PrZona){0};
        a_la_vista(p);
        snd_sys_play(4);
        return 0;
    }
    if (in->left || in->right) {
        if (p->sel == n) {
            int b = entre(p->boton + (in->right ? 1 : -1), 0, n_botones(p) - 1);
            if (b != p->boton) snd_sys_play(4);
            p->boton = b;
        } else if (p->vista == PRV_PAGINA && p->filas[p->sel] != PR_MODS) {
            mover_valor(p, p->filas[p->sel], in->right ? 1 : -1, 0);
        }
        return 0;
    }
    if (in->ok) {
        if (p->sel == n) return apretar_boton(p, p->boton);
        elegir_fila(p, p->sel);
    }
    return 0;
}

/* ---- dibujo ---- */

static void rect(float x, float y, float w, float h, uint32_t rgb, int a)
{
    if (!volcado) ui_rect_rgba(x, y, w, h, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, (uint8_t)a);
}

// Encendido: el celeste del juego; apagado: el gris. Como en OPTION, más claro con el puntero encima y dorado apretado
static void boton(Sheet *sh, int gris, const BotonCorte *c, SDL_FRect r, int prendido, int encima, int apretado)
{
    int id = apretado ? 20000 + gris + 1 : (encima ? 0 : 10000) + gris + (prendido != 0);
    if (!volcado) sheet_boton(sh, id, c, r.x, r.y, r.w, r.h);
}

void propias_boton(Sheet *hoja4, const char *s, float x, float y, int encima, int apretado)
{
    // los de abajo de OPTION: gris, o celeste con el puntero o el teclado encima
    boton(hoja4, 72, &CORTE, (SDL_FRect){x + 4, y + 4, PIE_W - 8, PIE_H - 8}, encima, 1, apretado);
    texto(s, (SDL_FRect){x + 24, y + 4, PIE_W - 48, PIE_H - 8}, 15, 1, BLANCO);
}

static void control(const Propias *p, const char *que, SDL_FRect r, int i, int s, int prendido)
{
    (void)p;
    if (volcado) fprintf(volcado, "control %s %d %d en %g %g %g %g %d\n", que, i, s, r.x, r.y, r.w, r.h, prendido);
}

static const char *const CLAVES[PR_N] = {"filtro", "texto_nitido", "tam_texto", "texthooker", "capturas_historial", "portapapeles", "mods"};
static const char *const ETIQUETAS[PR_N] = {"Image filter", "Sharp text", "Text size", "Texthooker", "Page pictures", "Clipboard", "Mods"};

static int prendidos(const Propias *p)
{
    int k = 0;
    for (int i = 0; i < mods_cuantos(); i++) k += p->mod[i];
    return k;
}

static void valor_lista(const Propias *p, int que, char *o, size_t cap)
{
    if (que == PR_FILTRO) a_sjis(escala_nombre(p->val[PR_FILTRO]), o, cap);
    else if (!mods_cuantos()) snprintf(o, cap, "none found");
    else snprintf(o, cap, "%d of %d on", prendidos(p), mods_cuantos());
}

static void etiqueta(const char *s, SDL_FRect r, int elegida)
{
    char b[304];
    snprintf(b, sizeof b, "%s%.299s", elegida ? "\x81\xf5" : "", s);   // la cruz de OPTION en el renglón elegido
    texto(b, r, 15, 0, elegida ? CELESTE : BLANCO);
}

static void fila_pagina(Propias *p, int i)
{
    int que = p->filas[i], elegida = p->sel == i;
    SDL_FRect f = caja_fila(p, i);
    etiqueta(ETIQUETAS[que], (SDL_FRect){ETIQ_X, f.y, VAL_X - ETIQ_X - 4, f.h}, elegida);
    const int *v;
    int n = segmentos(que, &v);
    char b[300];
    for (int s = 0; s < n; s++) {
        SDL_FRect r = caja_seg(p, i, s, n), d = {r.x + 3, r.y + (r.h - ALTO_BOTON) / 2, r.w - 6, ALTO_BOTON};
        PrZona z = {PRZ_SEG, i, s};
        int este = p->val[que] == v[s];
        boton(&p->sh, 72, &CORTE, d, este, misma(p->hover, z) || (elegida && este), misma(p->apretada, z));
        if (de_si_no(que)) snprintf(b, sizeof b, "%s", v[s] ? "ON" : "OFF");
        else if (que == PR_TAM) snprintf(b, sizeof b, "%d%%", v[s]);
        else snprintf(b, sizeof b, v[s] ? "%d" : "OFF", v[s]);
        texto(b, (SDL_FRect){d.x + 6, d.y, d.w - 12, d.h}, 15, 1, este ? BLANCO : GRIS);
        control(p, CLAVES[que], r, i, s, este);
    }
    if (n) return;
    SDL_FRect d = {VAL_X + 3, f.y + (f.h - ALTO_BOTON) / 2, VAL_FIN - VAL_X - 6, ALTO_BOTON};
    boton(&p->sh, 72, &CORTE, d, 1, elegida, p->apretada.tipo == PRZ_FILA && p->apretada.fila == i);
    valor_lista(p, que, b, sizeof b);
    texto(b, (SDL_FRect){d.x + 36, d.y, d.w - 72, d.h}, 15, 1, BLANCO);
    texto("\x81\x84", (SDL_FRect){d.x + d.w - 30, d.y, 22, d.h}, 11, 1, BLANCO);   // ＞: abre una lista
    control(p, CLAVES[que], f, i, 0, 0);
}

static void fila_lista(Propias *p, int i)
{
    SDL_FRect f = caja_fila(p, i);
    int elegida = p->sel == i, apretada = p->apretada.tipo == PRZ_FILA && p->apretada.fila == i && !p->arrastra;
    char b[300];
    float bw = 104, bx = f.x + f.w - bw - 12;
    SDL_FRect d = {bx, f.y + (f.h - ALTO_BOTON) / 2, bw, ALTO_BOTON}, dt = {d.x + 6, d.y, d.w - 12, d.h};
    if (p->vista == PRV_FILTROS) {
        int este = i == p->val[PR_FILTRO];
        a_sjis(escala_nombre(i), b, sizeof b);
        etiqueta(b, (SDL_FRect){ETIQ_X, f.y, bx - ETIQ_X - 12, f.h}, elegida);
        if (este || apretada) {
            boton(&p->sh, 72, &CORTE, d, este, elegida, apretada);
            texto(este ? "ON" : "", dt, 15, 1, BLANCO);
        }
        control(p, "lista_filtro", f, i, 0, este);
        return;
    }
    a_sjis(mods_nombre(i), b, sizeof b);
    etiqueta(b, (SDL_FRect){ETIQ_X, f.y + 4, bx - ETIQ_X - 12, 36}, elegida);
    int na = mods_num_archivos(i), fijo = mods_por_nombre(i);
    snprintf(b, sizeof b, "%d file%s%s", na, na == 1 ? "" : "s", fijo ? ", off by its name" : "");
    texto(b, (SDL_FRect){ETIQ_X + 30, f.y + 40, bx - ETIQ_X - 42, 24}, 10.5f, 0, GRIS);
    boton(&p->sh, 72, &CORTE, d, p->mod[i], elegida && !fijo, apretada && !fijo);
    texto(p->mod[i] ? "ON" : "OFF", dt, 15, 1, p->mod[i] ? BLANCO : GRIS);
    control(p, "lista_mod", f, i, fijo, p->mod[i]);
}

// Lo que explica el panel oscuro
static void descripcion(Propias *p)
{
    char t[300] = "", c[1600] = "", estado[200] = "";
    const char *cuando = "";
    int n = n_renglones(p);
    if (p->sel == n && p->vista != PRV_PAGINA) {
        snprintf(t, sizeof t, "Back");
        snprintf(c, sizeof c, "Returns to the ccrt options. Nothing is saved until you press OK there.");
        if (p->vista == PRV_MODS && !n) {
            snprintf(t, sizeof t, "No mods found");
            char u[1300];
            int j = snprintf(u, sizeof u, "Each mod is a folder. Put it in:\n");
            for (int i = 0; i < 2 && mods_carpeta(i); i++) j += snprintf(u + j, sizeof u - (size_t)j, "\n%.500s\n", mods_carpeta(i));
            // a_sjis saca los saltos: renglón por renglón
            size_t k = 0;
            for (char *s = u, *f; *s && k + 2 < sizeof c; s = f) {
                f = s + strcspn(s, "\n");
                if (*f) *f++ = 0;
                a_sjis(s, c + k, sizeof c - k - 1);
                k += strlen(c + k);
                c[k++] = '\n';
            }
            c[k] = 0;
        }
    } else if (p->sel == n) {
        snprintf(t, sizeof t, "%s", p->boton ? "Cancel" : "OK");
        snprintf(c, sizeof c, "%s", p->boton ? "Leaves everything as it was and goes back." : "Saves the changes and goes back.");
    } else if (p->vista == PRV_FILTROS) {
        const char *nom = escala_nombre(p->sel);
        a_sjis(nom, t, sizeof t);
        snprintf(c, sizeof c, "%s", !strcmp(nom, "linear") ? "Smooth. The one ccrt uses unless you change it."
                 : !strcmp(nom, "nearest") ? "Hard edges, no smoothing."
                 : !strcmp(nom, "bicubic") ? "Smooth, but sharper than linear."
                 : !strncmp(nom, "Anime4K", 7) ? "A neural network made for anime art. S is the lightest and VL the best looking, and the heaviest for the graphics card."
                 : "A shader from the shaders folder.");
        if (!strncmp(nom, "Anime4K", 7)) snprintf(estado, sizeof estado, "It only acts when the window is more than 1.2 times 1280x720.");
        if (p->filtro_malo == 1 + p->sel) snprintf(estado, sizeof estado, "It does not work on this computer.");
        cuando = "Shown as soon as you choose it.";
    } else if (p->vista == PRV_MODS) {
        a_sjis(mods_nombre(p->sel), t, sizeof t);
        if (mods_por_nombre(p->sel)) {
            snprintf(c, sizeof c, "Its folder name starts with \"-\", which keeps it off. To use it, rename the folder without the \"-\".");
        } else {
            snprintf(c, sizeof c, "If two mods change the same file, the one further down this list wins.");
            cuando = "Used the next time ccrt starts.";
        }
    } else {
        int que = p->filas[p->sel];
        snprintf(t, sizeof t, "%s", ETIQUETAS[que]);
        cuando = "Applied at once.";
        switch (que) {
        case PR_FILTRO:
#ifdef __ANDROID__
            snprintf(c, sizeof c, "How the picture is enlarged to fill the screen.");
#else
            snprintf(c, sizeof c, "How the picture is enlarged to fill the window. F9 also changes it, at any time.");
#endif
            if (p->filtro_malo) snprintf(estado, sizeof estado, "%s does not work on this computer.", escala_nombre(p->filtro_malo - 1));
            break;
        case PR_NITIDO:
            snprintf(c, sizeof c, "Draws the letters at the resolution of the window, without the image filter. It shows when the window is larger than 1280x720.");
            break;
        case PR_TAM:
            snprintf(c, sizeof c, "Size of the letters in the dialogue and the choices. 100%% is the original size.");
            if (p->val[PR_TAM] != 100 && p->val[PR_TAM] != 115 && p->val[PR_TAM] != 130 && p->val[PR_TAM] != 150)
                snprintf(estado, sizeof estado, "Now: %d%%, from ccrt.ini.", p->val[PR_TAM]);
            break;
        case PR_TX:
            snprintf(c, sizeof c, "Sends each line of text to Yomitan, yomiocr and similar programs, at ws://127.0.0.1:%d", puerto_ini());
            snprintf(estado, sizeof estado, "%s", texthooker_puerto() ? "It is open now." : p->antes[PR_TX] ? "It is not open: another program may be using the port." : "It is closed now.");
            cuando = "Applied when you press OK.";
            break;
        case PR_CAPT:
            snprintf(c, sizeof c, "How many past pages keep a picture, for making cards from the history with the texthooker. Each one takes 2.7 MB of memory.");
            if (p->val[que] && p->val[que] != 8 && p->val[que] != 16 && p->val[que] != 32 && p->val[que] != 64)
                snprintf(estado, sizeof estado, "Now: %d, from ccrt.ini.", p->val[que]);
            cuando = "Applied when you press OK.";
            break;
        case PR_PORTA:
            snprintf(c, sizeof c, "Copies each line of text to the clipboard as it appears.");
            cuando = "Applied when you press OK.";
            break;
        case PR_MODS:
            snprintf(c, sizeof c, "Turns each mod on or off without moving its folder.");
            cuando = "Used the next time ccrt starts.";
            break;
        }
    }
    float y = TXT_Y + 8;
    y = parrafo(t, y, CELESTE) + 14;
    y = parrafo(c, y, BLANCO) + 14;
    if (estado[0]) y = parrafo(estado, y, BLANCO) + 14;
    y = parrafo(cuando, y, GRIS) + 14;
    if (p->vista == PRV_PAGINA && p->sel < n && p->filas[p->sel] == PR_TAM && !volcado) {
        // una muestra del tamaño, contra el del original (escala 0,857 y 18 de avance)
        float k = (float)p->val[PR_TAM] / 100;
        rect(TXT_X, y, TXT_W, 1, 0x7ba5de, 160);
        draw_sjis_line("Sample 0123", TXT_X, y + 16, 0.85714287f * k, 18 * k, BLANCO);
    }
}

static void barra(Propias *p, Sheet *sys0)
{
    float max = des_max(p);
    if (max <= 0) return;
    rect(BARRA_X, PANEL_Y, PANEL_X + PANEL_W - BARRA_X, PANEL_H, 0xe4e0e4, 255);
    rect(BARRA_X + 13, PANEL_Y + 6, 2, PANEL_H - 12, 0x7b83a5, 255);
    float y = PANEL_Y + (PANEL_H - 32) * p->des / max;
    // la manija de las listas del juego: celeste, naranja con el puntero encima, roja al arrastrarla
    if (volcado) fprintf(volcado, "barra %g %g de %g\n", y, 32.0, max);
    else sheet_quad(sys0, p->arrastra == 2 ? 39 : p->hover.tipo == PRZ_BARRA ? 38 : 37, BARRA_X + 6, floorf(y), 1, 0, NULL);
}

static void pestana(Propias *p, float x, const char *s, int activa)
{
    boton(&p->sh, 1, &CORTE_PEST, (SDL_FRect){x + 4, 104, 200, 40}, activa, activa, 0);
    texto(s, (SDL_FRect){x + 20, 104, 168, 40}, 17, 1, activa ? BLANCO : GRIS);
}

void propias_draw(Propias *p, Sheet *sys0)
{
    if (!volcado) {
        const char *liso = getenv("CCRT_FONDO_LISO");   // pruebas: para mirar la página sin las imágenes del juego
        if (liso) {
            rect(0, 0, SW, SH, (uint32_t)strtoul(liso, NULL, 16), 255);
            rect(772, 61, 460, 600, 0x10104a, 255);
        } else sheet_quad(&p->sh, 0, 0, 0, 1, 0, NULL);
    }
    pestana(p, 88, "ccrt", p->vista == PRV_PAGINA);
    if (p->vista != PRV_PAGINA) pestana(p, 300, p->vista == PRV_FILTROS ? "Filter" : "Mods", 1);

    // El panel claro con sus rayas, a la medida de estos renglones
    rect(PANEL_X, PANEL_Y - 2, PANEL_W, PANEL_H + 4, 0xf6f2ee, 255);
    int n = n_renglones(p);
    if (!volcado) ui_clip(PANEL_X, PANEL_Y, PANEL_W, PANEL_H);
    for (int i = 0; i < n; i++) {
        SDL_FRect f = caja_fila(p, i);
        if (f.y + f.h <= PANEL_Y || f.y >= PANEL_Y + PANEL_H) continue;
        if (p->sel == i) rect(f.x, f.y, f.w, f.h, 0x5a9ae0, 40);
        if (i < FILAS_VISTA - 1 || des_max(p) > 0) rect(f.x + 8, f.y + f.h - 2, f.w - 16, 2, 0xbfa2c4, 255);
        if (p->vista == PRV_PAGINA) fila_pagina(p, i);
        else fila_lista(p, i);
    }
    barra(p, sys0);
    if (!volcado) ui_unclip();

    for (int b = 0; b < n_botones(p); b++) {
        const char *s = p->vista != PRV_PAGINA ? "BACK" : b ? "CANCEL" : "OK";
        int encima = (p->sel == n && p->boton == b) || (p->hover.tipo == PRZ_BOTON && p->hover.fila == b);
        propias_boton(&p->sh, s, PIE_X[b], PIE_Y, encima, p->apretada.tipo == PRZ_BOTON && p->apretada.fila == b);
        control(p, s, (SDL_FRect){PIE_X[b], PIE_Y - 8, PIE_W, PIE_H + 16}, b, 0, encima);
    }
    descripcion(p);
    if (p->aviso[0][0]) {
        if (volcado) fprintf(volcado, "aviso %s\n", p->aviso[0]);
        else ui_dialog_draw(sys0, p->aviso[0], p->aviso[1], p->aviso[2], 0, draw_sjis_line);
    }
}

void propias_volcar(Propias *p, Sheet *sys0, FILE *f)
{
    volcado = f;
    fprintf(f, "vista %d sel %d de %d boton %d des %g\n", p->vista, p->sel, n_renglones(p), p->boton, p->des);
    for (int i = 0; i < p->n_filas; i++) fprintf(f, "valor %s %d\n", CLAVES[p->filas[i]], p->val[p->filas[i]]);
    fprintf(f, "filtro_nombre %s\n", escala_nombre(p->val[PR_FILTRO]));
    for (int i = 0; i < mods_cuantos(); i++) fprintf(f, "mod %d %s\n", p->mod[i], mods_nombre(i));
    propias_draw(p, sys0);
    volcado = NULL;
}
