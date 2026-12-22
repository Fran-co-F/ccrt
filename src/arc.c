#include "arc.h"

#include "mods.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long n = ftell(f);
    if (n < 0) { fclose(f); return NULL; }
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(n ? (size_t)n : 1);
    if (!b) { fclose(f); return NULL; }
    if (n > 0 && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
    fclose(f);
    *len = (size_t)n;
    return b;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return p[0] << 8 | p[1]; }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* ---- tablas @UTF de CRI (big-endian) ---- */

enum { UTF_ZERO = 0x10, UTF_CONST = 0x30, UTF_ROW = 0x50 };

typedef struct {
    const uint8_t *t;     // comienzo de la tabla (después de "@UTF" + tamaño)
    uint32_t size, rows_off, str_off, data_off;
    uint16_t ncol, row_w;
    uint32_t nrows;
} Utf;

static int utf_open(Utf *u, const uint8_t *p, size_t avail)
{
    if (avail < 32 || memcmp(p, "@UTF", 4)) return -1;
    u->size = be32(p + 4);
    u->t = p + 8;
    if (u->size + 8 > avail) return -1;
    u->rows_off = be16(u->t + 2);
    u->str_off = be32(u->t + 4);
    u->data_off = be32(u->t + 8);
    u->ncol = be16(u->t + 16);
    u->row_w = be16(u->t + 18);
    u->nrows = be32(u->t + 20);
    return 0;
}

static int type_size(int ty)
{
    switch (ty) {
    case 0: case 1: return 1;
    case 2: case 3: return 2;
    case 4: case 5: case 8: case 0xa: return 4;
    case 6: case 7: case 0xb: return 8;
    }
    return 0;
}

static uint64_t read_val(const Utf *u, int ty, const uint8_t *p, const uint8_t **blob, uint32_t *blen)
{
    switch (ty) {
    case 0: case 1: return p[0];
    case 2: case 3: return be16(p);
    case 4: case 5: case 8: case 0xa: return be32(p);
    case 6: case 7: return (uint64_t)be32(p) << 32 | be32(p + 4);
    case 0xb:
        if (blob) { *blob = u->t + u->data_off + be32(p); *blen = be32(p + 4); }
        return 0;
    }
    return 0;
}

// Busca la columna `name` en la fila `row`. Devuelve 0 si la encontró.
static int utf_get(const Utf *u, uint32_t row, const char *name, uint64_t *val, const uint8_t **blob, uint32_t *blen)
{
    const uint8_t *c = u->t + 24;
    uint32_t roff = 0;
    for (int i = 0; i < u->ncol; i++) {
        int fl = c[0], st = fl & 0xf0, ty = fl & 0x0f;
        const char *nm = (const char *)u->t + u->str_off + be32(c + 1);
        c += 5;
        const uint8_t *vp = NULL;
        if (st == UTF_CONST) { vp = c; c += type_size(ty); }
        else if (st == UTF_ROW) { vp = u->t + u->rows_off + row * u->row_w + roff; roff += type_size(ty); }
        if (!strcmp(nm, name)) {
            if (!vp) { *val = 0; return 0; }
            *val = read_val(u, ty, vp, blob, blen);
            return 0;
        }
    }
    return -1;
}

static uint64_t utf_num(const Utf *u, uint32_t row, const char *name)
{
    uint64_t v = 0;
    utf_get(u, row, name, &v, NULL, NULL);
    return v;
}

/* ---- CPK ---- */

typedef struct { uint32_t id, size, usize; } ItocEnt;

static int cmp_itoc(const void *a, const void *b)
{
    const ItocEnt *x = a, *y = b;
    return (x->id > y->id) - (x->id < y->id);
}

static int itoc_add(const uint8_t *blob, uint32_t blen, ItocEnt **ents, int *n, int *cap)
{
    Utf u;
    if (utf_open(&u, blob, blen)) return -1;
    for (uint32_t r = 0; r < u.nrows; r++) {
        if (*n == *cap) { *cap = *cap ? *cap * 2 : 1024; *ents = realloc(*ents, *cap * sizeof **ents); }
        ItocEnt *e = &(*ents)[(*n)++];
        e->id = utf_num(&u, r, "ID");
        e->size = utf_num(&u, r, "FileSize");
        e->usize = utf_num(&u, r, "ExtractSize");
        if (!e->usize) e->usize = e->size;
    }
    return 0;
}

int cpk_open(Cpk *c, const char *path)
{
    memset(c, 0, sizeof *c);
    snprintf(c->path, sizeof c->path, "%s", path);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    uint8_t hdr[0x800];
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr || memcmp(hdr, "CPK ", 4)) { fclose(f); return -1; }
    Utf h;
    if (utf_open(&h, hdr + 0x10, sizeof hdr - 0x10)) { fclose(f); return -1; }
    uint64_t content = utf_num(&h, 0, "ContentOffset");
    uint64_t itoc_off = utf_num(&h, 0, "ItocOffset");
    uint64_t itoc_size = utf_num(&h, 0, "ItocSize");
    uint64_t align = utf_num(&h, 0, "Align");
    if (!itoc_off || itoc_size < 0x10) { fclose(f); fprintf(stderr, "%s: CPK sin ITOC\n", path); return -1; }
    uint8_t *it = malloc(itoc_size);
    if (!it) { fclose(f); return -1; }
    fseek(f, (long)itoc_off, SEEK_SET);
    if (fread(it, 1, itoc_size, f) != itoc_size) { free(it); fclose(f); return -1; }
    Utf iu;
    if (utf_open(&iu, it + 0x10, itoc_size - 0x10)) { free(it); fclose(f); return -1; }
    ItocEnt *ents = NULL;
    int n = 0, cap = 0;
    const char *keys[] = {"DataL", "DataH"};
    for (int k = 0; k < 2; k++) {
        uint64_t dummy;
        const uint8_t *blob = NULL;
        uint32_t blen = 0;
        if (!utf_get(&iu, 0, keys[k], &dummy, &blob, &blen) && blob && blen) itoc_add(blob, blen, &ents, &n, &cap);
    }
    free(it);
    qsort(ents, n, sizeof *ents, cmp_itoc);
    int maxid = n ? (int)ents[n - 1].id : -1;
    c->nfiles = maxid + 1;
    c->files = calloc(c->nfiles ? c->nfiles : 1, sizeof *c->files);
    uint64_t off = content;
    for (int i = 0; i < n; i++) {
        CpkFile *cf = &c->files[ents[i].id];
        cf->off = off;
        cf->size = ents[i].size;
        cf->usize = ents[i].usize;
        off += ents[i].size;
        if (align) off = (off + align - 1) / align * align;
    }
    free(ents);
    c->fp = f;
    return 0;
}

void cpk_close(Cpk *c)
{
    if (c->fp) { fclose(c->fp); c->fp = NULL; }
    free(c->files);
    c->files = NULL;
    c->nfiles = 0;
}

uint8_t *cpk_read(const Cpk *c, int id, size_t *len)
{
    // Un mod puede reemplazar el archivo (o agregar uno con un número que el CPK no tiene): mods.h
    const char *barra = strrchr(c->path, '/');
    char nombre[32];
    snprintf(nombre, sizeof nombre, "%.31s", barra ? barra + 1 : c->path);
    for (char *q = nombre; *q; q++) *q = (char)(*q >= 'A' && *q <= 'Z' ? *q + 32 : *q);
    char *ext = strstr(nombre, ".cpk");
    if (ext) *ext = 0;
    uint8_t *m = id >= 0 ? mods_cpk(nombre, id, len) : NULL;
    static int registro = -1;   // CCRT_MODS_LOG=1: qué archivo de qué CPK se lee (para saber qué reemplazar)
    if (registro < 0) registro = getenv("CCRT_MODS_LOG") != NULL;
    if (registro) fprintf(stderr, "cpk %s %d%s\n", nombre, id, m ? " (mod)" : "");
    if (m) return m;
    if (id < 0 || id >= c->nfiles || !c->files[id].size) return NULL;
    const CpkFile *cf = &c->files[id];
    FILE *f = c->fp;
    int close_f = 0;
    if (!f) {
        f = fopen(c->path, "rb");
        if (!f) return NULL;
        close_f = 1;
    }
    uint8_t *b = malloc(cf->size);
    if (!b) { if (close_f) fclose(f); return NULL; }
    fseek(f, (long)cf->off, SEEK_SET);
    size_t got = fread(b, 1, cf->size, f);
    if (close_f) fclose(f);
    if (got != cf->size) { free(b); return NULL; }
    if (cf->size >= 16 && !memcmp(b, "CRILAYLA", 8)) {
        uint8_t *d = crilayla_decompress(b, cf->size, len);
        free(b);
        return d;
    }
    *len = cf->size;
    return b;
}

/* ---- CRILAYLA: bits leídos desde el final hacia el principio ---- */

uint8_t *crilayla_decompress(const uint8_t *src, size_t n, size_t *out_len)
{
    if (n < 16 + 0x100) return NULL;
    uint32_t usize = le32(src + 8), hoff = le32(src + 12);
    if (0x10 + (size_t)hoff + 0x100 > n) return NULL;
    uint8_t *out = malloc((size_t)usize + 0x100);
    if (!out) return NULL;
    memcpy(out, src + 0x10 + hoff, 0x100);
    long pos = 0x10 + (long)hoff - 1;
    uint32_t pool = 0;
    int left = 0;
#define BITS(nb, dst) do { \
        uint32_t v_ = 0; int k_ = (nb); \
        while (k_) { \
            if (!left) { if (pos < 0) goto fail; pool = src[pos--]; left = 8; } \
            int t_ = left < k_ ? left : k_; \
            v_ = v_ << t_ | ((pool >> (left - t_)) & ((1u << t_) - 1)); \
            left -= t_; k_ -= t_; \
        } \
        (dst) = v_; } while (0)
    long end = 0x100 + (long)usize - 1, done = 0;
    static const int vle[4] = {2, 3, 5, 8};
    while (done < (long)usize) {
        uint32_t flag;
        BITS(1, flag);
        if (flag) {
            uint32_t d13;
            BITS(13, d13);
            long ref = end - done + d13 + 3;
            long len = 3;
            int l;
            for (l = 0; l < 4; l++) {
                uint32_t x;
                BITS(vle[l], x);
                len += x;
                if (x != (1u << vle[l]) - 1) break;
            }
            if (l == 4) {
                uint32_t x;
                do { BITS(8, x); len += x; } while (x == 255);
            }
            while (len-- && done < (long)usize) {
                if (ref > end) goto fail;
                out[end - done] = out[ref--];
                done++;
            }
        } else {
            uint32_t b;
            BITS(8, b);
            out[end - done] = b;
            done++;
        }
    }
#undef BITS
    *out_len = usize + 0x100;
    return out;
fail:
    free(out);
    return NULL;
}

/* ---- LZSS (sn.bin y sys.cpk) ---- */

uint8_t *lzss_decompress(const uint8_t *src, size_t n, size_t *out_len)
{
    if (n < 4) return NULL;
    uint32_t want = le32(src);
    uint8_t *out = malloc(want ? want : 1);
    if (!out) return NULL;
    uint8_t ring[4096] = {0};
    size_t i = 4, o = 0;
    int r = 0xFEE;
    while (i < n && o < want) {
        int flags = src[i++];
        for (int b = 0; b < 8 && i < n && o < want; b++) {
            if (flags >> b & 1) {
                uint8_t c = src[i++];
                out[o++] = c;
                ring[r] = c;
                r = (r + 1) & 4095;
            } else {
                if (i + 1 >= n) break;
                int lo = src[i], hi = src[i + 1];
                i += 2;
                int off = lo | (hi & 0xF0) << 4, len = (hi & 0xF) + 3;
                for (int k = 0; k < len && o < want; k++) {
                    uint8_t c = ring[(off + k) & 4095];
                    out[o++] = c;
                    ring[r] = c;
                    r = (r + 1) & 4095;
                }
            }
        }
    }
    *out_len = o;
    return out;
}
