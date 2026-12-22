#include "conf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define CONF_MAX 32

static struct { char k[32], v[256]; } ent[CONF_MAX];
static int n_ent;
static char ruta[1024];

static void armar_ruta(void)
{
    const char *e = getenv("CCRT_CONF");
    if (e && *e) { snprintf(ruta, sizeof ruta, "%s", e); return; }
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(ruta, sizeof ruta, "%s/ccrt/ccrt.ini", x);
    else if (h && *h) snprintf(ruta, sizeof ruta, "%s/.config/ccrt/ccrt.ini", h);
    else snprintf(ruta, sizeof ruta, "ccrt.ini");
}

void conf_load(void)
{
    armar_ruta();
    n_ent = 0;
    FILE *f = fopen(ruta, "r");
    if (!f) return;
    char l[512];
    while (n_ent < CONF_MAX && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        char *eq = strchr(l, '=');
        if (l[0] == '#' || !eq) continue;
        *eq = 0;
        snprintf(ent[n_ent].k, sizeof ent[n_ent].k, "%.31s", l);
        snprintf(ent[n_ent].v, sizeof ent[n_ent].v, "%.255s", eq + 1);
        n_ent++;
    }
    fclose(f);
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

// Crea los directorios que faltan de la ruta del archivo
static void crear_dirs(void)
{
    char d[1024];
    snprintf(d, sizeof d, "%s", ruta);
    for (char *p = d + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(d, 0755); *p = '/'; }
}

void conf_set(const char *key, const char *val)
{
    int i;
    for (i = 0; i < n_ent && strcmp(ent[i].k, key); i++) {}
    if (i == n_ent) {
        if (n_ent == CONF_MAX) return;
        snprintf(ent[n_ent++].k, sizeof ent[0].k, "%s", key);
    }
    snprintf(ent[i].v, sizeof ent[i].v, "%s", val);
    if (!ruta[0]) armar_ruta();
    crear_dirs();
    FILE *f = fopen(ruta, "w");
    if (!f) { fprintf(stderr, "no pude guardar %s\n", ruta); return; }
    fprintf(f, "# opciones de ccrt que no están en el juego original\n");
    for (int j = 0; j < n_ent; j++) fprintf(f, "%s=%s\n", ent[j].k, ent[j].v);
    fclose(f);
}
