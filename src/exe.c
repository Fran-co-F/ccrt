#include "exe.h"
#include "arc.h"
#include <stdlib.h>
#include <string.h>

static uint8_t *d;
static size_t n;
static uint32_t base;
static struct { uint32_t va, vs, raw, rs; } sec[32];
static int nsec;

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

int exe_open(const char *path)
{
    d = read_file(path, &n);
    if (!d || n < 0x40) return -1;
    uint32_t pe = le32(d + 0x3c);
    if ((size_t)pe + 0xf8 > n || memcmp(d + pe, "PE\0\0", 4)) return -1;
    nsec = d[pe + 6] | d[pe + 7] << 8;
    uint32_t opt = d[pe + 20] | d[pe + 21] << 8;
    base = le32(d + pe + 52);
    if (nsec > 32) nsec = 32;
    for (int i = 0; i < nsec; i++) {
        const uint8_t *s = d + pe + 24 + opt + i * 40;
        if ((size_t)(s - d) + 40 > n) { nsec = i; break; }
        sec[i].vs = le32(s + 8);
        sec[i].va = le32(s + 12);
        sec[i].rs = le32(s + 16);
        sec[i].raw = le32(s + 20);
    }
    return 0;
}

static const uint8_t *at(uint32_t va, size_t need)
{
    if (!d) return NULL;
    uint32_t r = va - base;
    for (int i = 0; i < nsec; i++)
        if (r >= sec[i].va && r < sec[i].va + sec[i].rs) {
            size_t o = r - sec[i].va + sec[i].raw;
            return o <= n && need <= n - o ? d + o : NULL;
        }
    return NULL;
}

const uint8_t *exe_ptr(uint32_t va, size_t need) { return at(va, need); }

const char *exe_str(uint32_t va)
{
    const uint8_t *s = at(va, 1);
    if (!s || !memchr(s, 0, (size_t)(d + n - s))) return NULL;
    return (const char *)s;
}

const char *exe_str_table(uint32_t table_va, int i)
{
    if (i < 0) return NULL;
    const uint8_t *p = at(table_va + 4 * (uint32_t)i, 4);
    if (!p) return NULL;
    uint32_t va = le32(p);
    return va ? exe_str(va) : NULL;
}

int exe_hitbox_at(uint32_t table_va, int idx, float mx, float my)
{
    if (idx < 0 || mx < 0 || my < 0) return 0;
    const uint8_t *p = at(table_va + (uint32_t)idx * 0x18 + 8, 16);
    if (!p) return 0;
    int32_t x = (int32_t)le32(p), y = (int32_t)le32(p + 4), w = (int32_t)le32(p + 8), h = (int32_t)le32(p + 12);
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

int exe_hitbox(uint32_t table_va, int count, float mx, float my)
{
    if (mx < 0 || my < 0) return -1;
    for (int i = 0; i < count; i++)
        if (exe_hitbox_at(table_va, i, mx, my)) return i;
    return -1;
}
