#include "mods.h"
#include "plat.h"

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
        if ((*fin == 0 || *fin == '.') && id >= 0 && id < 1000000 && plat_existe(p)) {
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

// Todos los archivos de raiz/<mod>/..., en orden alfabético: así cada mod queda junto y en orden
// (plat_listar también sirve en el navegador, donde no hay carpetas)
static int cargar_raiz(const char *raiz, const char *datadir)
{
    int n = 0, usados = 0;
    char **arch = plat_listar(raiz, &n);
    if (!arch) return 0;
    for (int i = 0; i < n; i++)
        for (char *c = arch[i]; *c; c++) if (*c == '\\') *c = '/';
    qsort(arch, (size_t)n, sizeof *arch, por_nombre);
    char actual[256] = "";
    int cuantos = 0;
    for (int i = 0; i <= n; i++) {
        const char *barra = i < n ? strchr(arch[i], '/') : NULL;
        int largo = barra ? (int)(barra - arch[i]) : 0;
        if (i == n || !barra || (int)strlen(actual) != largo || strncmp(actual, arch[i], (size_t)largo)) {
            if (cuantos) { fprintf(stderr, "mods: %s (%d archivos)\n", actual, cuantos); usados++; }
            cuantos = 0;
            actual[0] = 0;
            if (i == n || !barra || largo >= (int)sizeof actual) continue;   // archivos sueltos en raiz: no son un mod
            snprintf(actual, sizeof actual, "%.*s", largo, arch[i]);
        }
        if (actual[0] == '-' || actual[0] == '.' || strlen(barra + 1) >= 250) continue;
        char ruta[1600];
        snprintf(ruta, sizeof ruta, "%s/%s", raiz, arch[i]);
        agregar(barra + 1, ruta, datadir);
        cuantos++;
    }
    SDL_free(arch);
    return usados;
}

void mods_init(const char *gamedir, const char *datadir)
{
    const char *env = getenv("CCRT_MODS");
    if (env) { cargar_raiz(env, datadir); return; }
    char p[1200];
    snprintf(p, sizeof p, "%s/mods", gamedir);
    cargar_raiz(p, datadir);
    snprintf(p, sizeof p, "%smods", plat_dir_datos());   // la misma carpeta que las partidas (save.c)
    cargar_raiz(p, datadir);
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
