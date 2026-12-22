#include "save.h"
#include "plat.h"
#include "conf.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t sd[SD_SIZE];
static char path[1100];

uint8_t *sd_data(void) { return sd; }
const char *sd_path(void) { return path; }

// FUN_00423130: valores por defecto de la configuración (índices según FUN_0043aba0)
static void defaults(void)
{
    memset(sd, 0, sizeof sd);
    static const struct { int at; uint32_t v; } d[] = {
        {0x08, 4}, {0x0c, 0x60}, {0x54, 0x80}, {0x58, 0x40}, {0x5c, 0x5a}, {0x60, 0x40}, {0x64, 1}, {0x68, 1},
        {0x70, 5}, {0x74, 1}, {0x78, 3}, {0x7c, 1}, {0x84, 1}, {0x88, 3}, {0x8c, 10}, {0x98, 1}, {0xa0, 1},
        {0xb0, 1}, {0xb4, 1}, {0xb8, 0x43b40000}, {0xbc, 1}, {0xc4, 1}, {0xc8, 1}, {0xcc, 1},
    };
    for (int i = 0x14; i < 0x54; i += 4) sd_wr32(sd + i, 1);
    for (size_t i = 0; i < sizeof d / sizeof d[0]; i++) sd_wr32(sd + d[i].at, d[i].v);
    // MEDIDO: el savedata.bin que crea el original de cero tiene los 17 valores por defecto de la tabla de
    // OPTION (0x4c8798, +0x20), que difieren de FUN_00423130 en dos: música 32 (no 0x40) y teñir opciones
    // elegidas 1 (no 0). No encontré en el código quién los aplica; el audio grabado del original confirma
    // la música a 32 (ccrt con 64 sonaba 6 dB más fuerte en las 60 páginas comparadas)
    sd_wr32(sd + SD_VOL_BGM, 32);
    sd_wr32(sd + SD_CHOICE_COLOR, 1);
}

static int read_file(const char *p)
{
    FILE *f = fopen(p, "rb");
    if (!f) return -1;
    static uint8_t tmp[SD_SIZE];
    size_t n = fread(tmp, 1, sizeof tmp, f);
    fclose(f);
    if (n != SD_SIZE) return -1;
    memcpy(sd, tmp, sizeof sd);
    return 0;
}

void sd_now(struct timespec *ts)
{
    const char *f = getenv("CCRT_FECHA");
    if (f) { ts->tv_sec = (time_t)atoll(f); ts->tv_nsec = 0; }
    else plat_ahora(ts);
}

static uint64_t time_key(const uint8_t *s);

// ---- Extra: sincronizar partidas (Syncthing u otro) ---------------------------------------------------
// Si dos dispositivos guardan sin llegar a sincronizar, Syncthing deja la versión del otro como
// savedata.sync-conflict-<fecha>-<hora>-<id>.bin. Al arrancar se fusiona con la propia:
//   - 0xd4..0x2144 (líneas leídas, elecciones vistas, escenas, CG y banderas del op 39, finales, música):
//     el original solo prende esos bits (gset en vm.c, nunca los apaga), así que se juntan con OR;
//   - tiempo jugado: el mayor; la configuración (0x04..0xd3) queda la de este dispositivo;
//   - ranuras normales: por número, la de fecha más nueva; la otra no se pierde, pasa a las rápidas;
//   - rápidas (y automáticas): todas las de los dos, sin repetir, en orden de fecha; si son más de 100
//     quedan las 100 más nuevas (como sd_quick, que corre las viejas).
// La copia fusionada se mueve a fusionados/ (no se borra).
static int fusionar(const uint8_t *o)
{
    if (sd_rd32(o + 0x2e06c) != 0x0fff0000u) return -1;   // FUN_00422610: no es un savedata válido
    for (int i = SD_TEXT_SEEN; i < SD_QUICK; i++) sd[i] |= o[i];
    if (sd_rd32(o + SD_PLAYTIME) > sd_rd32(sd + SD_PLAYTIME)) sd_wr32(sd + SD_PLAYTIME, sd_rd32(o + SD_PLAYTIME));
    static uint8_t pila[SAVE_SLOTS * 4][SLOT_SIZE];
    int n = 0;
    for (int i = 0; i < SAVE_SLOTS; i++) {   // normales
        uint8_t *a = sd + SD_NORMAL + i * SLOT_SIZE;
        const uint8_t *b = o + SD_NORMAL + i * SLOT_SIZE;
        int ua = sd_rd32(a + SL_USED) != 0, ub = sd_rd32(b + SL_USED) != 0;
        if (!ub || (ua && !memcmp(a, b, SLOT_SIZE))) continue;
        if (!ua) { memcpy(a, b, SLOT_SIZE); continue; }
        if (time_key(b) > time_key(a)) { memcpy(pila[n++], a, SLOT_SIZE); memcpy(a, b, SLOT_SIZE); }
        else memcpy(pila[n++], b, SLOT_SIZE);
    }
    for (int k = 0; k < 2; k++)   // rápidas de los dos
        for (int i = 0; i < SAVE_SLOTS; i++) {
            const uint8_t *s = (k ? o : sd) + SD_QUICK + i * SLOT_SIZE;
            if (!sd_rd32(s + SL_USED)) continue;
            int rep = 0;
            for (int j = 0; j < n && !rep; j++) rep = !memcmp(pila[j], s, SLOT_SIZE);
            if (!rep) memcpy(pila[n++], s, SLOT_SIZE);
        }
    // por fecha (inserción: son pocas); a igual fecha queda el orden en que entraron
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && time_key(pila[j - 1]) > time_key(pila[j]); j--) {
            uint8_t t[SLOT_SIZE];
            memcpy(t, pila[j], SLOT_SIZE); memcpy(pila[j], pila[j - 1], SLOT_SIZE); memcpy(pila[j - 1], t, SLOT_SIZE);
        }
    int desde = n > SAVE_SLOTS ? n - SAVE_SLOTS : 0;
    memset(sd + SD_QUICK, 0, SAVE_SLOTS * SLOT_SIZE);
    for (int i = desde; i < n; i++) memcpy(sd + SD_QUICK + (i - desde) * SLOT_SIZE, pila[i], SLOT_SIZE);
    return 0;
}

static void fusionar_conflictos(const char *dir)
{
    int n = 0, hechos = 0;
    char **v = SDL_GlobDirectory(dir, "savedata.sync-conflict-*.bin", 0, &n);
    for (int i = 0; v && i < n; i++) {
        char p[1400], dest[1500], fus[1200];
        snprintf(p, sizeof p, "%s%s", dir, v[i]);
        FILE *f = fopen(p, "rb");
        if (!f) continue;
        static uint8_t o[SD_SIZE];
        size_t r = fread(o, 1, sizeof o, f);
        fclose(f);
        if (r != SD_SIZE || fusionar(o)) { fprintf(stderr, "partidas: %s no es un savedata válido\n", v[i]); continue; }
        snprintf(fus, sizeof fus, "%sfusionados", dir);
        SDL_CreateDirectory(fus);
        snprintf(dest, sizeof dest, "%s/%s", fus, v[i]);
        SDL_RenamePath(p, dest);
        fprintf(stderr, "partidas: fusionada %s\n", v[i]);
        hechos++;
    }
    SDL_free(v);
    if (hechos) sd_flush();
}

// La carpeta de las partidas: CCRT_SAVE_DIR, «partidas» en ccrt.ini, la compartida de Android (con
// permiso) o la de datos de siempre. Si la elegida no tiene savedata.bin y la de siempre sí, se copia.
static void elegir_carpeta(char *dir, size_t cap)
{
    const char *env = getenv("CCRT_SAVE_DIR"), *ini = conf_get("partidas", NULL), *c = plat_dir_compartida();
    if (env) { snprintf(dir, cap, "%s/", env); return; }
    if (ini && *ini) snprintf(dir, cap, "%s%s", ini, ini[strlen(ini) - 1] == '/' ? "" : "/");
    else if (c) snprintf(dir, cap, "%spartidas/", c);
    else { snprintf(dir, cap, "%s", plat_dir_datos()); return; }
    SDL_CreateDirectory(dir);
    char nuevo[1100], viejo[1100];
    snprintf(nuevo, sizeof nuevo, "%ssavedata.bin", dir);
    snprintf(viejo, sizeof viejo, "%ssavedata.bin", plat_dir_datos());
    FILE *f = fopen(nuevo, "rb");
    if (f) { fclose(f); return; }
    if (SDL_CopyFile(viejo, nuevo)) fprintf(stderr, "partidas: copiadas de %s a %s\n", viejo, nuevo);
}

int sd_init(const char *gamedir)
{
    char dir[1024];
    elegir_carpeta(dir, sizeof dir);
    SDL_CreateDirectory(dir);
    snprintf(path, sizeof path, "%ssavedata.bin", dir);
    defaults();
    if (!read_file(path)) {
        fusionar_conflictos(dir);
        return 0;
    }
    if (getenv("CCRT_NO_IMPORT")) return 0;
    // Primera vez: copiar las partidas del juego original (prefijo de Wine: .../drive_c/users/*/AppData/...)
    const char *dc = gamedir ? strstr(gamedir, "/drive_c/") : NULL;
    if (dc) {
        char users[1100];
        snprintf(users, sizeof users, "%.*s/drive_c/users", (int)(dc - gamedir), gamedir);
        int n = 0;
        char **who = SDL_GlobDirectory(users, "*", 0, &n);
        for (int i = 0; who && i < n; i++) {
            char p[1400];
            snprintf(p, sizeof p, "%s/%s/AppData/Roaming/WillPlus/CrossChannel/VER_100/savedata.bin", users, who[i]);
            if (!read_file(p)) {
                fprintf(stderr, "partidas importadas de %s\n", p);
                sd_flush();
                break;
            }
        }
        SDL_free(who);
    }
    // En Windows: %APPDATA%\WillPlus\CrossChannel\VER_100\savedata.bin (la misma ruta que arriba, sin Wine)
    const char *ad = getenv("APPDATA");
    if (ad && !dc) {
        char p[1200];
        snprintf(p, sizeof p, "%s/WillPlus/CrossChannel/VER_100/savedata.bin", ad);
        if (!read_file(p)) {
            fprintf(stderr, "partidas importadas de %s\n", p);
            sd_flush();
        }
    }
    return 0;
}

int sd_flush(void)
{
    // FUN_00422610 / FUN_004225d0: el original rechaza el archivo ("セーブデータが破損しています") si
    // los últimos 8 bytes no son 0x0fff0000 y ~(tiempo jugado * 0xb81d)
    sd_wr32(sd + 0x2e06c, 0x0fff0000);
    sd_wr32(sd + 0x2e070, ~(sd_rd32(sd + SD_PLAYTIME) * 0xb81du));
    // Si savedata.bin es un symlink (p. ej. al del original en el prefijo de Wine), se escribe en el destino:
    // renombrar encima del link lo reemplazaría por un archivo común
    char real[1100], tmp[1110];
    plat_ruta_real(path, real, sizeof real);
    snprintf(tmp, sizeof tmp, "%s.tmp", real);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    int ok = fwrite(sd, sizeof sd, 1, f) == 1;
    ok &= fclose(f) == 0;
    if (!ok || !SDL_RenamePath(tmp, real)) { remove(tmp); return -1; }   // reemplaza también en Windows
    plat_persistir();
    return 0;
}

uint8_t *sd_slot(int kind, int i)
{
    if (i < 0 || i >= SAVE_SLOTS) return NULL;
    return sd + (kind == SAVE_QUICK ? SD_QUICK : SD_NORMAL) + i * SLOT_SIZE;
}

int sd_used(int kind, int i)
{
    const uint8_t *s = sd_slot(kind, i);
    return s && sd_rd32(s + SL_USED) != 0;
}

int sd_any(int kind)
{
    for (int i = 0; i < SAVE_SLOTS; i++)
        if (sd_used(kind, i)) return 1;
    return 0;
}

static uint64_t time_key(const uint8_t *s)
{
    const uint8_t *t = s + SL_TIME;
    uint64_t y = t[0] | t[1] << 8, mo = t[2] | t[3] << 8, d = t[6] | t[7] << 8, h = t[8] | t[9] << 8,
             mi = t[10] | t[11] << 8, se = t[12] | t[13] << 8, ms = t[14] | t[15] << 8;
    return (((((y * 13 + mo) * 32 + d) * 24 + h) * 60 + mi) * 60 + se) * 1000 + ms;
}

int sd_newest(int kind)
{
    int best = -1;
    uint64_t bk = 0;
    for (int i = 0; i < SAVE_SLOTS; i++) {
        if (!sd_used(kind, i)) continue;
        uint64_t k = time_key(sd_slot(kind, i));
        if (best < 0 || k > bk) { best = i; bk = k; }
    }
    return best;
}

int sd_newest_any(int *kind)
{
    int q = sd_newest(SAVE_QUICK), n = sd_newest(SAVE_NORMAL);
    if (q < 0 && n < 0) return -1;
    // a igual fecha gana la normal: es la que eligió el jugador
    if (n >= 0 && (q < 0 || time_key(sd_slot(SAVE_NORMAL, n)) >= time_key(sd_slot(SAVE_QUICK, q)))) {
        *kind = SAVE_NORMAL;
        return n;
    }
    *kind = SAVE_QUICK;
    return q;
}

int sd_write_slot(int kind, int i, const uint8_t *slot, uint32_t flags)
{
    uint8_t *d = sd_slot(kind, i);
    if (!d) return -1;
    memcpy(d, slot, SLOT_SIZE);
    sd_wr32(d + SL_USED, sd_rd32(d + SL_USED) | flags);
    return sd_flush();
}

// FUN_00430a30 (QUICK SAVE) y ops 31/3b/56/58: la primera libre; llenas, se corren una y va en la 99
int sd_quick(const uint8_t *slot, uint32_t flags)
{
    int i = 0;
    while (i < SAVE_SLOTS && sd_used(SAVE_QUICK, i)) i++;
    if (i == SAVE_SLOTS) {
        memmove(sd + SD_QUICK, sd + SD_QUICK + SLOT_SIZE, (SAVE_SLOTS - 1) * SLOT_SIZE);
        i = SAVE_SLOTS - 1;
    }
    if (sd_write_slot(SAVE_QUICK, i, slot, flags)) return -1;
    return i;
}
