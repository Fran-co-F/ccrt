#include "mods.h"

#include "arc.h"

#include <SDL3/SDL.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Un archivo de un mod. cpk/id si es «<carpeta>/<número>[.ext]» y existe data/<carpeta>.cpk; si no,
// id = -1 y rel es la ruta relativa (en minúsculas, con «/»).
typedef struct {
    char rel[256];
    char cpk[32];
    int id;
    char *ruta;
} Entrada;

static Entrada *ent;
static int nent, cap_ent;

static void minusculas(char *s)
{
    for (; *s; s++) {
        if (*s == '\\') *s = '/';
        *s = (char)tolower((unsigned char)*s);
    }
}

static int es_carpeta(const char *ruta)
{
    SDL_PathInfo pi;
    return SDL_GetPathInfo(ruta, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY;
}

// Si dos mods traen el mismo archivo, el último pisa al anterior
static void agregar(const char *rel, const char *ruta, const char *datadir)
{
    Entrada e = {0};
    snprintf(e.rel, sizeof e.rel, "%s", rel);
    minusculas(e.rel);
    e.id = -1;
    const char *barra = strchr(e.rel, '/');
    if (barra && !strchr(barra + 1, '/') && isdigit((unsigned char)barra[1])) {
        char *fin;
        long id = strtol(barra + 1, &fin, 10);
        char cpk[32], p[1200];
        snprintf(cpk, sizeof cpk, "%.*s", (int)(barra - e.rel), e.rel);
        snprintf(p, sizeof p, "%s/%s.cpk", datadir, cpk);
        if ((*fin == 0 || *fin == '.') && id >= 0 && id < 1000000 && SDL_GetPathInfo(p, NULL)) {
            snprintf(e.cpk, sizeof e.cpk, "%s", cpk);
            e.id = (int)id;
        }
    }
    for (int i = 0; i < nent; i++)
        if (e.id >= 0 ? (ent[i].id == e.id && !strcmp(ent[i].cpk, e.cpk)) : !strcmp(ent[i].rel, e.rel)) {
            free(ent[i].ruta);
            ent[i].ruta = strdup(ruta);
            return;
        }
    if (nent == cap_ent) {
        cap_ent = cap_ent ? cap_ent * 2 : 64;
        ent = realloc(ent, (size_t)cap_ent * sizeof *ent);
    }
    e.ruta = strdup(ruta);
    ent[nent++] = e;
}

static int por_nombre(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int cargar_raiz(const char *raiz, const char *datadir)
{
    if (!es_carpeta(raiz)) return 0;
    int n = 0, usados = 0;
    char **mods = SDL_GlobDirectory(raiz, "*", 0, &n);
    if (!mods) return 0;
    qsort(mods, (size_t)n, sizeof *mods, por_nombre);
    for (int i = 0; i < n; i++) {
        char dir[1200];
        snprintf(dir, sizeof dir, "%s/%s", raiz, mods[i]);
        if (mods[i][0] == '-' || mods[i][0] == '.' || !es_carpeta(dir)) continue;
        int m = 0, cuantos = 0;
        char **arch = SDL_GlobDirectory(dir, NULL, 0, &m);   // recursivo, rutas relativas a dir
        for (int k = 0; arch && k < m; k++) {
            char ruta[1600];
            snprintf(ruta, sizeof ruta, "%s/%s", dir, arch[k]);
            if (!es_carpeta(ruta) && strlen(arch[k]) < 250) { agregar(arch[k], ruta, datadir); cuantos++; }
        }
        SDL_free(arch);
        fprintf(stderr, "mods: %s (%d archivos)\n", mods[i], cuantos);
        usados++;
    }
    SDL_free(mods);
    return usados;
}

void mods_init(const char *gamedir, const char *datadir)
{
    const char *env = getenv("CCRT_MODS");
    if (env) { cargar_raiz(env, datadir); return; }
    char p[1200];
    snprintf(p, sizeof p, "%s/mods", gamedir);
    cargar_raiz(p, datadir);
    char *pref = SDL_GetPrefPath("ccrt", "ccrt");   // la misma carpeta que las partidas (save.c)
    if (pref) {
        snprintf(p, sizeof p, "%smods", pref);
        SDL_free(pref);
        cargar_raiz(p, datadir);
    }
}

const char *mods_archivo(const char *datadir, const char *rel, char *buf, size_t cap)
{
    char r[256];
    snprintf(r, sizeof r, "%s", rel);
    minusculas(r);
    for (int i = 0; i < nent; i++)
        if (ent[i].id < 0 && !strcmp(ent[i].rel, r)) {
            snprintf(buf, cap, "%s", ent[i].ruta);
            return buf;
        }
    snprintf(buf, cap, "%s/%s", datadir, rel);
    return buf;
}

uint8_t *mods_cpk(const char *cpk, int id, size_t *len)
{
    for (int i = 0; i < nent; i++)
        if (ent[i].id == id && !strcmp(ent[i].cpk, cpk)) return read_file(ent[i].ruta, len);
    return NULL;
}
