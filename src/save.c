#include "save.h"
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
    else clock_gettime(CLOCK_REALTIME, ts);
}

int sd_init(const char *gamedir)
{
    const char *env = getenv("CCRT_SAVE_DIR");
    char dir[1024];
    if (env) snprintf(dir, sizeof dir, "%s/", env);
    else {
        char *p = SDL_GetPrefPath("ccrt", "ccrt");
        snprintf(dir, sizeof dir, "%s", p ? p : "./");
        SDL_free(p);
    }
    SDL_CreateDirectory(dir);
    snprintf(path, sizeof path, "%ssavedata.bin", dir);
    defaults();
    if (!read_file(path)) return 0;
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
    return 0;
}

int sd_flush(void)
{
    // FUN_00422610 / FUN_004225d0: el original rechaza el archivo ("セーブデータが破損しています") si
    // los últimos 8 bytes no son 0x0fff0000 y ~(tiempo jugado * 0xb81d)
    sd_wr32(sd + 0x2e06c, 0x0fff0000);
    sd_wr32(sd + 0x2e070, ~(sd_rd32(sd + SD_PLAYTIME) * 0xb81du));
    char tmp[1110];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    int ok = fwrite(sd, sizeof sd, 1, f) == 1;
    ok &= fclose(f) == 0;
    if (!ok || rename(tmp, path)) { remove(tmp); return -1; }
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
