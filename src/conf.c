#include "conf.h"
#include "plat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

static struct Ent { char *k, *v; } *ent;
static int n_ent;
static char ruta[1024];

static void armar_ruta(void)
{
    const char *e = getenv("CCRT_CONF");
    if (e && *e) { snprintf(ruta, sizeof ruta, "%s", e); return; }
    snprintf(ruta, sizeof ruta, "%.1000sccrt.ini", plat_dir_config());   // ~/.config/ccrt/ en Linux
}

// Copia de s[0..n) sin espacios en las puntas
static char *recortada(const char *s, size_t n)
{
    while (n && (*s == ' ' || *s == '\t')) { s++; n--; }
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) n--;
    char *o = malloc(n + 1);
    if (!o) abort();
    memcpy(o, s, n);
    o[n] = 0;
    return o;
}

// Largo de la línea que empieza en s, con su salto
static size_t largo_linea(const char *s)
{
    const char *f = strchr(s, '\n');
    return f ? (size_t)(f - s) + 1 : strlen(s);
}

// Si la línea es «clave = valor», 1 y la clave y el valor (malloc)
static int partir(const char *l, size_t n, char **k, char **v)
{
    while (n && (l[n - 1] == '\n' || l[n - 1] == '\r')) n--;
    const char *eq = memchr(l, '=', n);
    if (!n || l[0] == '#' || !eq) return 0;
    *k = recortada(l, (size_t)(eq - l));
    *v = recortada(eq + 1, n - (size_t)(eq + 1 - l));
    return 1;
}

static char *leer(void)
{
    if (!ruta[0]) armar_ruta();
    return SDL_LoadFile(ruta, NULL);   // termina en 0
}

static const char *sin_bom(const char *t) { return strncmp(t, "\xef\xbb\xbf", 3) ? t : t + 3; }   // Bloc de notas

void conf_load(void)
{
    armar_ruta();
    for (int i = 0; i < n_ent; i++) { free(ent[i].k); free(ent[i].v); }
    n_ent = 0;
    char *t = leer();
    for (const char *l = t ? sin_bom(t) : ""; *l; l += largo_linea(l)) {
        char *k, *v;
        if (!partir(l, largo_linea(l), &k, &v)) continue;
        ent = realloc(ent, (size_t)(n_ent + 1) * sizeof *ent);
        if (!ent) abort();
        ent[n_ent].k = k;
        ent[n_ent++].v = v;
    }
    SDL_free(t);
}

const char *conf_get(const char *key, const char *def)
{
    for (int i = 0; i < n_ent; i++)
        if (!strcmp(ent[i].k, key)) return ent[i].v;
    return def;
}

int conf_get_int(const char *key, int def)
{
    const char *v = conf_get(key, NULL);
    return v && *v ? atoi(v) : def;
}

// Crea los directorios que faltan de la ruta del archivo (con CCRT_CONF puede ser cualquiera)
static void crear_dirs(void)
{
    char d[1024];
    snprintf(d, sizeof d, "%s", ruta);
    char *b = strrchr(d, '/');
    if (b && b != d) { *b = 0; SDL_CreateDirectory(d); }
}

int conf_set(const char *key, const char *val)
{
    int i;
    for (i = 0; i < n_ent && strcmp(ent[i].k, key); i++) {}
    if (i == n_ent) {
        ent = realloc(ent, (size_t)(n_ent + 1) * sizeof *ent);
        if (!ent) abort();
        ent[n_ent].k = recortada(key, strlen(key));
        ent[n_ent++].v = NULL;
    }
    char *nuevo = recortada(val, strlen(val));   // val puede ser el valor de antes
    free(ent[i].v);
    ent[i].v = nuevo;

    // El archivo se vuelve a leer y solo cambia esa línea: comentarios, orden y claves ajenas quedan igual
    char *t = leer();
    const char *fin = t && strstr(t, "\r\n") ? "\r\n" : "\n";
    size_t cap = (t ? strlen(t) : 0) + strlen(key) + strlen(nuevo) + 128, j = 0;
    char *o = malloc(cap);
    if (!o) abort();
    o[0] = 0;
    if (!t || !*t) j += (size_t)snprintf(o, cap, "# opciones de ccrt que no están en el juego original\n");
    int puesta = 0;
    if (t) j += (size_t)snprintf(o + j, cap - j, "%.*s", (int)(sin_bom(t) - t), t);
    for (const char *l = t ? sin_bom(t) : ""; *l; l += largo_linea(l)) {
        size_t n = largo_linea(l);
        char *k, *v;
        int es = 0;
        if (!puesta && partir(l, n, &k, &v)) { es = !strcmp(k, key); free(k); free(v); }
        if (es) {   // la primera es la que vale (conf_get)
            j += (size_t)snprintf(o + j, cap - j, "%s=%s%s", key, nuevo, fin);
            puesta = 1;
        } else {
            memcpy(o + j, l, n);
            j += n;
        }
    }
    if (!puesta) {
        if (j && o[j - 1] != '\n') j += (size_t)snprintf(o + j, cap - j, "%s", fin);
        j += (size_t)snprintf(o + j, cap - j, "%s=%s%s", key, nuevo, fin);
    }
    SDL_free(t);
    crear_dirs();
    // En un archivo aparte y renombrado, para no perder el de antes si se corta a la mitad
    char real[1024], tmp[1100];
    plat_ruta_real(ruta, real, sizeof real);
    snprintf(tmp, sizeof tmp, "%s.tmp", real);
    int mal = !SDL_SaveFile(tmp, o, j) || !SDL_RenamePath(tmp, real);
    free(o);
    if (mal) {
        fprintf(stderr, "no pude guardar %s: %s\n", ruta, SDL_GetError());
        SDL_RemovePath(tmp);
        return -1;
    }
    plat_persistir();
    return 0;
}

int conf_set_int(const char *key, int val)
{
    char s[24];
    snprintf(s, sizeof s, "%d", val);
    return conf_set(key, s);
}
