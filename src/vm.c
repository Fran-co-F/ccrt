#include "vm.h"
#include "azar.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "arc.h"
#include "cadena.h"
#include "componer.h"
#include "cp932.h"
#include "exe.h"
#include "fx.h"
#include "pagina.h"
#include "plat.h"
#include "save.h"
#include "snd.h"

/* Operandos de cada opcode, igual que ops.py de cc-tools:
 * V = 2 bytes (variable o inmediato), u = u32, b = byte, s = cadena C,
 * L = número de línea (solo si el operando anterior es 10 o -1),
 * M = menú de elecciones, W = switch. NULL = hueco en la tabla de cc.exe. */
static const char *const SPEC[256] = {
    [0x00] = "", [0x01] = "u", [0x02] = "VV", [0x03] = "u", [0x04] = "VV", [0x05] = "",
    [0x06] = "VVu", [0x07] = "VVu", [0x08] = "VVu", [0x09] = "VVu", [0x0a] = "VVu", [0x0b] = "VVu",
    [0x0c] = "Vu", [0x0d] = "Vu", [0x0e] = "W",
    [0x10] = "VV", [0x11] = "VV", [0x12] = "VV", [0x13] = "VV", [0x14] = "VV", [0x15] = "VV",
    [0x16] = "VV", [0x17] = "VV", [0x18] = "VV", [0x19] = "VuV",
    [0x1a] = "VV", [0x1b] = "", [0x1c] = "", [0x1d] = "VVV", [0x1e] = "VVVVV", [0x1f] = "VVVVVV",
    [0x20] = "VVV", [0x21] = "VVV", [0x22] = "VV", [0x23] = "VVVV", [0x24] = "Vu", [0x25] = "VV",
    [0x26] = "Vs", [0x27] = "VVs", [0x28] = "Vs", [0x29] = "VVs", [0x2a] = "", [0x2b] = "", [0x2c] = "V",
    [0x2d] = "VV", [0x2e] = "", [0x2f] = "V", [0x30] = "VVVVV", [0x31] = "M", [0x32] = "M", [0x33] = "",
    [0x34] = "VVVVV", [0x35] = "VV", [0x36] = "Vb", [0x37] = "", [0x38] = "Vb", [0x39] = "VV", [0x3a] = "u",
    [0x3b] = "V", [0x3c] = "V", [0x3d] = "", [0x3e] = "VV", [0x41] = "s", [0x42] = "VVVV", [0x43] = "VV",
    [0x44] = "VV", [0x45] = "VLs", [0x46] = "VLs", [0x47] = "VLs", [0x48] = "V", [0x49] = "VV",
    [0x4a] = "V", [0x4b] = "VV", [0x4c] = "VVV", [0x4d] = "VVVVV", [0x4e] = "VV", [0x4f] = "VV",
    [0x50] = "VV", [0x51] = "VVV", [0x52] = "VVVVV", [0x53] = "V", [0x54] = "M", [0x55] = "u",
    [0x56] = "V", [0x57] = "", [0x58] = "V", [0x59] = "", [0x5a] = "", [0x5b] = "VVVVV", [0x5c] = "VVV",
    [0x5d] = "V", [0x5e] = "V", [0x5f] = "", [0x60] = "VVV", [0x61] = "VVV", [0x62] = "VV",
    [0x63] = "VVVVV", [0x64] = "VVV", [0x65] = "VV", [0x66] = "V", [0x68] = "VVVVV", [0x69] = "V",
    [0x6a] = "VV", [0x6b] = "V", [0x6c] = "VVVVVVVV", [0x6d] = "V", [0x6e] = "VV", [0x6f] = "VVV",
    [0x70] = "", [0x71] = "VVV", [0x72] = "VV", [0x73] = "VVVVV", [0x74] = "VVV", [0x75] = "VV",
    [0x77] = "V", [0x78] = "V", [0x79] = "u", [0x7a] = "VVVVV", [0x7b] = "VV", [0x7c] = "VV",
    [0x7d] = "V", [0x7e] = "V", [0x7f] = "VV", [0x80] = "VV", [0x81] = "V", [0x82] = "V", [0x83] = "VV",
    [0x85] = "VLs", [0x86] = "VVs", [0x8a] = "V", [0x8b] = "VV", [0x8c] = "VV", [0x8d] = "", [0x90] = "VLs",
};

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }

int16_t vm_get(Vm *vm, int var)
{
    var &= 0xff;
    if (var < 0x80) return vm->flags[var >> 5] >> (var & 31) & 1;
    return vm->words[var];
}

void vm_set(Vm *vm, int var, int16_t v)
{
    var &= 0xff;
    if (var < 0x80) {
        if (v) vm->flags[var >> 5] |= 1u << (var & 31);
        else vm->flags[var >> 5] &= ~(1u << (var & 31));
    } else {
        vm->words[var] = v;
    }
}

/* ---- lectura de operandos ---- */

static const uint8_t *base(Vm *vm) { return vm->dec + vm->scene_off[vm->scene]; }
static uint8_t *ip(Vm *vm) { return vm->dec + vm->scene_off[vm->scene] + vm->pc; }

// FUN_00423920: operando de 2 bytes; byte alto 0x80 = variable.
static int16_t opnd(Vm *vm)
{
    const uint8_t *p = ip(vm);
    vm->pc += 2;
    if (p[1] == 0x80) return vm_get(vm, p[0]);
    return (int16_t)rd16(p);
}

// Operando que nombra una variable (destino): devuelve su índice.
static int opvar(Vm *vm)
{
    const uint8_t *p = ip(vm);
    vm->pc += 2;
    return p[0];
}

static uint32_t opu32(Vm *vm)
{
    uint32_t v = rd32(ip(vm));
    vm->pc += 4;
    return v;
}

static const char *opstr(Vm *vm)
{
    const char *s = (const char *)ip(vm);
    vm->pc += strlen(s) + 1;
    return s;
}

/* ---- texto: Shift-JIS -> UTF-8 ---- */

void vm_sjis_to_utf8(const char *in, char *out, size_t outsz)
{
    if (cad_libre(in)) {   // un texto de un mod
        Cadena c = cad_abrir(in);
        CadLetra l;
        size_t n = 0;
        while (cad_letra(&c, &l)) {
            char b[4];
            size_t k = cad_poner(b, l.u);
            if (n + k >= outsz) break;
            memcpy(out + n, b, k);
            n += k;
        }
        if (outsz) out[n] = 0;
        return;
    }
    char tmp[VM_TEXT_MAX];
    // %N = salto de línea
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 2 < sizeof tmp; i++) {
        unsigned char c = in[i];
        if ((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc)) {
            tmp[j++] = in[i];
            if (in[i + 1]) tmp[j++] = in[++i];
        } else if (c == '%' && in[i + 1] == 'N') {
            tmp[j++] = '\n';
            i++;
        } else {
            tmp[j++] = in[i];
        }
    }
    tmp[j] = 0;
    // CP932 -> UTF-8 (cp932.c). Igual que iconv antes: lo inválido, o lo que ya no entra, es «?» y se
    // saltea un byte
    const unsigned char *ib = (const unsigned char *)tmp;
    size_t il = j, ol = outsz - 1;
    char *ob = out;
    while (il) {
        int largo = 1;
        long u = cp932_a_unicode(ib, il, &largo);
        char b[4];
        int nb = u < 0 ? 0 : u < 0x80 ? 1 : u < 0x800 ? 2 : 3;
        if (nb == 1) b[0] = (char)u;
        else if (nb == 2) { b[0] = (char)(0xc0 | u >> 6); b[1] = (char)(0x80 | (u & 0x3f)); }
        else if (nb == 3) { b[0] = (char)(0xe0 | u >> 12); b[1] = (char)(0x80 | (u >> 6 & 0x3f)); b[2] = (char)(0x80 | (u & 0x3f)); }
        if (nb && (size_t)nb <= ol) {
            memcpy(ob, b, (size_t)nb);
            ob += nb;
            ol -= (size_t)nb;
            ib += largo;
            il -= (size_t)largo;
            continue;
        }
        if (!ol) break;
        *ob++ = '?';  // carácter inválido
        ol--;
        ib++;
        il--;
    }
    *ob = 0;
}

static int win_index(int w)
{
    switch (w) {
    case 13: return 1;
    case 0x46: return 2;
    case 0x47: return 3;
    }
    return 0;
}

/* ---- carga ---- */

int vm_load(Vm *vm, const char *path)
{
    memset(vm, 0, sizeof *vm);
    size_t n;
    uint8_t *raw = read_file(path, &n);
    if (!raw) { fprintf(stderr, "no pude leer %s\n", path); return -1; }
    vm->dec = lzss_decompress(raw, n, &vm->dec_len);
    free(raw);
    if (!vm->dec || vm->dec_len < 16) return -1;
    vm->nscenes = rd32(vm->dec) / 16;
    vm->scene_off = calloc(vm->nscenes, sizeof *vm->scene_off);
    vm->scene_len = calloc(vm->nscenes, sizeof *vm->scene_len);
    for (int k = 0; k < vm->nscenes; k++) {
        vm->scene_off[k] = rd32(vm->dec + k * 16);
        vm->scene_len[k] = rd32(vm->dec + k * 16 + 4);
    }
    vm->log = calloc(VM_LOG, sizeof *vm->log);
    // FUN_00423070: la última entrada de la cabecera apunta a una tabla de 16 bytes por escena; el campo +0
    // es la cantidad de líneas. line_base[k] = suma de las escenas anteriores.
    vm->line_base = calloc(vm->nscenes + 1, sizeof *vm->line_base);
    uint32_t lt = vm->scene_off[vm->nscenes - 1];
    for (int k = 0; k < vm->nscenes; k++)
        vm->line_base[k + 1] = vm->line_base[k] +
            (lt + (uint32_t)(k + 1) * 16 <= vm->dec_len ? (int)rd32(vm->dec + lt + k * 16) : 0);
    vm->text_speed = 4;
    vm->win_opacity = 0x60;
    vm->voice_sync = 1;
    vm_sound_defaults(vm);   // FUN_00423130
    vm_reset(vm);
    return 0;
}

void vm_sound_defaults(Vm *vm)
{
    vm->son.bgm_vol = 100;
    for (int i = 0; i < 3; i++) vm->son.se_vol[i] = 100;
    snd_bgm_set_volume(100);   // FUN_00422db0
    for (int i = 0; i < 3; i++) snd_se_set_volume(i, 100);
}

// FUN_004304a0 / FUN_00430570, al empezar cada cuadro del juego (0x430a30.c:162): fundidos de volumen
// de la música y de los 3 canales de efectos; hasta -1 corta al terminar
static void sound_frame(Vm *vm)
{
    if (vm->son.bgm_left) {
        int to = vm->son.bgm_to;
        if (--vm->son.bgm_left == 0 && to == -1) { snd_bgm_play(-1); vm->son.bgm = -1; }
        if (to == -1) to = 0;
        vm->son.bgm_vol = (vm->son.bgm_from - to) * vm->son.bgm_left / vm->son.bgm_total + to;
        snd_bgm_set_volume(vm->son.bgm_vol);
    }
    for (int ch = 0; ch < 3; ch++) {
        if (!vm->son.se_left[ch]) continue;
        int to = vm->son.se_to[ch];
        if (--vm->son.se_left[ch] == 0 && to == -1) { snd_se_stop(ch); vm->son.se_loop[ch] = -1; }
        if (to == -1) to = 0;
        vm->son.se_vol[ch] = (vm->son.se_from[ch] - to) * vm->son.se_left[ch] / vm->son.se_total[ch] + to;
        snd_se_set_volume(ch, vm->son.se_vol[ch]);
    }
}

// FUN_004237c0: capas sin imagen, modo 0, animaciones 0 (y +0x2c en -1, que ccrt escribe fijo), el orden
// de dibujo en 0..7, contadores de animación y movimientos cortados, voz no terminada
static void layers_reset(Vm *vm)
{
    for (int i = 0; i < 8; i++) {   // las 8 capas de 0x69827f8
        Slot *s = &vm->slot[i];
        s->img = -1; s->mode = 0; s->anim[0] = s->anim[1] = 0;
        s->moving = s->fading = s->anim6c = 0; s->anim_tab = 0;
        vm->order[i] = (uint8_t)i;
    }
    vm->voice_done = 0;
}

void vm_reset(Vm *vm)
{
    Vm keep = *vm;
    memset(vm, 0, sizeof *vm);
    vm->dec = keep.dec; vm->dec_len = keep.dec_len; vm->nscenes = keep.nscenes;
    vm->scene_off = keep.scene_off; vm->scene_len = keep.scene_len; vm->line_base = keep.line_base;
    vm->log = keep.log;   // FUN_0042f990: borra el historial (DAT_0697c898 = 0)
    vm->sd = keep.sd; vm->verbose = keep.verbose; vm->playtime = keep.playtime; vm->guia = keep.guia;
    vm->text_speed = keep.text_speed; vm->win_opacity = keep.win_opacity; vm->voice_sync = keep.voice_sync;
    vm->start_mode = keep.start_mode;
    vm->cover = keep.cover;
    // FUN_0042f990: pista y bucles en -1, fundidos cortados (b40..b48, b70); los volúmenes quedan
    vm->son.bgm_vol = keep.son.bgm_vol;
    vm->son.bgm = -1;
    for (int i = 0; i < 3; i++) { vm->son.se_vol[i] = keep.son.se_vol[i]; vm->son.se_loop[i] = -1; }
    // Las capas (0x69827f8) son memoria estática: arrancan en 0 al abrir el programa y ni FUN_0042f990
    // ni FUN_004237c0 tocan posición, escala, origen, paralaje, rotación, color, prioridad ni mezcla; solo
    // el guion (ops 1d..22, 72). Se conservan entre partidas y cargas
    for (int i = 0; i < VM_SLOTS; i++) {
        Slot *s = &vm->slot[i];
        const Slot *k = &keep.slot[i];
        s->z = k->z;
        memcpy(s->rot, k->rot, sizeof s->rot);
        s->x = k->x; s->y = k->y; s->sx = k->sx; s->sy = k->sy;
        s->ox = k->ox; s->oy = k->oy; s->px = k->px; s->py = k->py;
        memcpy(s->anim_stop, k->anim_stop, sizeof s->anim_stop);
        memcpy(s->rgba, k->rgba, sizeof s->rgba);
        s->blend = k->blend;
        if (i >= 8) {   // fuera de las 8 capas del original: como antes
            s->img = -1;
            s->sx = s->sy = s->px = s->py = 256;
            s->rgba[0] = s->rgba[1] = s->rgba[2] = s->rgba[3] = 128;
        }
    }
    layers_reset(vm);
    vm->voice_id = -1;
    // FUN_0042f990: ventanas por defecto
    static const struct { uint8_t style; int16_t layer, x, y, rx, ry, rw, rh; } def[4] = {
        {0, 0, 0, 543, 100, 17, 1080, 114},   // principal (10 / -1)
        {1, 0, 32, 495, 20, 4, 216, 36},      // nombre (13)
        {0, 2, 96, 172, 8, 10, 276, 78},      // 0x46
        {1, 2, 32, 32, 0, 0, 600, 384},       // 0x47
    };
    for (int i = 0; i < 4; i++) {
        Window *w = &vm->win[i];
        w->style = def[i].style;
        w->layer = def[i].layer;
        w->x = def[i].x; w->y = def[i].y;
        w->rx = def[i].rx; w->ry = def[i].ry; w->rw = def[i].rw; w->rh = def[i].rh;
        w->argb[0] = 0x40; w->argb[1] = w->argb[2] = w->argb[3] = 0x80;
        w->sx = w->sy = 1.0f;
    }
    vm->scene_title = -1;
    vm->voice_frames = -1;
    vm->cursor_mode = 1;
    // FUN_0042f990 / FUN_004237c0
    vm->voice_done = 0;
    for (int i = 0; i < 10; i++) vm->unk6e8[i * 2 + 1] = 0xff0000;
    for (int i = 0; i < 8; i++) vm->order[i] = (uint8_t)i;
    for (int i = 0; i < 4; i++) vm->fx[i][0] = -1;
}

static int goto_entry(Vm *vm, int scene, int entry)
{
    if (scene < 0 || scene >= vm->nscenes || entry < 0 || (uint32_t)entry * 4 + 4 > vm->scene_len[scene]) {
        fprintf(stderr, "escena/entrada inválida %d:%d\n", scene, entry);
        return -1;
    }
    vm->scene = scene;
    vm->pc = rd32(base(vm) + entry * 4);
    return 0;
}

void vm_start(Vm *vm, int scene, int entry)
{
    vm->sp = 0;
    vm->wait = W_NONE;
    goto_entry(vm, scene, entry);
}

/* ---- capas ---- */

// Con número de capa >= 100 la instrucción lee la capa (n-100) a variables en vez de escribirla.
static Slot *slot_arg(Vm *vm, int16_t n, int *read)
{
    *read = n >= 100;
    if (*read) n -= 100;
    if (n < 0 || n >= VM_SLOTS) n = 0;
    return &vm->slot[n];
}

static void op_slot(Vm *vm, int op)
{
    int rd;
    Slot *s = slot_arg(vm, opnd(vm), &rd);
    int16_t *f[6];
    int nf = 0;
    switch (op) {
    case 0x1d: f[0] = &s->x; f[1] = &s->y; nf = 2; break;
    case 0x1f: f[0] = &s->rot[0]; f[1] = &s->rot[1]; f[2] = &s->rot[2]; f[3] = &s->sx; f[4] = &s->sy; nf = 5; break;
    case 0x20: f[0] = &s->ox; f[1] = &s->oy; nf = 2; break;
    case 0x21: f[0] = &s->px; f[1] = &s->py; nf = 2; break;
    case 0x22: f[0] = &s->z; nf = 1; break;
    case 0x25: f[0] = &s->mode; nf = 1; break;
    case 0x72: f[0] = &s->blend; nf = 1; break;
    case 0x1e: {
        if (rd) { for (int i = 0; i < 4; i++) vm_set(vm, opvar(vm), s->rgba[i]); return; }
        for (int i = 0; i < 4; i++) s->rgba[i] = (uint8_t)opnd(vm);   // a, r, g, b
        return;
    }
    }
    for (int i = 0; i < nf; i++) {
        if (rd) vm_set(vm, opvar(vm), *f[i]);
        else *f[i] = opnd(vm);
    }
    if (op == 0x25 && !rd && s->mode == 0) s->moving = 0;
}

/* ---- elecciones (31/32/54) ---- */

// FUN_004230d0: cantidad acumulada de elecciones en las escenas anteriores a la actual
// (tabla de metadatos al final de sn.bin: vm->dec + vm->scene_off[vm->nscenes - 1]).
static int choice_bit_base(const Vm *vm)
{
    if (!vm->dec || vm->nscenes < 1) return 0;
    uint32_t meta_off = vm->scene_off[vm->nscenes - 1];
    int sum = 0;
    for (int i = 0; i < vm->scene; i++) {
        uint32_t off = meta_off + (uint32_t)i * 16 + 4;
        if (off + 4 <= vm->dec_len) sum += (int)rd32(vm->dec + off);
    }
    return sum;
}

static void gset(Vm *vm, int off, int max_bits, int bit);
static int gget(const Vm *vm, int off, int max_bits, int bit);

int vm_choice_seen(const Vm *vm, int option)
{
    if (option < 0 || option >= vm->choice.nopt) return 0;
    uint16_t id = vm->choice.seen_id[option];
    if (id == 0xffff) return 0;
    return gget(vm, 0x1e20, 0x40 * 8, choice_bit_base(vm) + (int)id);
}

static void log_push(Vm *vm, int type, int voice, const char *sjis);

static void op_choice(Vm *vm)
{
    Choice *c = &vm->choice;
    c->result_var = opvar(vm);
    int n = opnd(vm);
    c->flags = opnd(vm);   // banderas (cancelable, etc.: DAT_06981dd4)
    c->nopt = 0;
    c->selected = 0;
    for (int i = 0; i < n; i++) {
        int16_t cond = opnd(vm);
        // FUN_004260a0: tras cond vienen 8 bytes (+0..1 id vista, +2..3 reserva, +4..7 salto opcional)
        uint16_t seen_id = rd16(ip(vm));
        uint32_t jump_off = rd32(ip(vm) + 4);
        vm->pc += 8;
        const char *s = opstr(vm);
        if (cond && c->nopt < 16) {
            c->index[c->nopt] = i;
            c->seen_id[c->nopt] = seen_id;
            c->jump_off[c->nopt] = jump_off;
            if (cad_libre(s)) cad_copiar(c->sjis[c->nopt], sizeof c->sjis[0], s);
            else snprintf(c->sjis[c->nopt], 256, "%s", s);
            vm_sjis_to_utf8(s, c->text[c->nopt], sizeof c->text[0]);
            c->nopt++;
        }
    }
    if (!c->nopt) return;
    if (vm->skip_jump) { vm->skip_jump_stop = 1; return; }   // 0x426500 / 0x426ac0 / 0x426ea0: corta salto rápido
    if (vm->replay) {   // FUN_004268b0: la elección anotada (4 bits; >= 0xc = ninguna)
        uint32_t k = vm->chist_n++;
        int nib = vm->chist[k >> 3 & 15] >> (k & 7) * 4 & 15;
        if (nib < 0xc && nib < c->nopt) {
            vm_set(vm, c->result_var, c->index[nib]);
            log_push(vm, 10, -1, c->sjis[nib]);
            if (c->jump_off[nib]) vm->pc = c->jump_off[nib];
        }
        return;
    }
    vm->wait = W_CHOICE;
}

void vm_choose(Vm *vm, int option)
{
    if (vm->wait != W_CHOICE || option < 0 || option >= vm->choice.nopt) return;
    vm_set(vm, vm->choice.result_var, vm->choice.index[option]);
    // 0x432a18: marcar la opción como elegida en savedata.bin + 0x1e20 (DAT_0697fd38)
    uint16_t sid = vm->choice.seen_id[option];
    if (sid != 0xffff) gset(vm, 0x1e20, 0x40 * 8, choice_bit_base(vm) + (int)sid);
    // 0x432a90: si la entrada tiene destino de salto propio, saltar ahí
    if (vm->choice.jump_off[option]) vm->pc = vm->choice.jump_off[option];
    // 0x432e51: anotar la opción (índice entre las visibles) para la carga
    uint32_t k = vm->chist_n++;
    uint32_t *w = &vm->chist[k >> 3 & 15];
    int sh = (k & 7) * 4;
    *w = (*w & ~(0xfu << sh)) | (uint32_t)(option & 15) << sh;
    log_push(vm, 10, -1, vm->choice.sjis[option]);
    vm->wait = W_NONE;
}

void vm_click(Vm *vm)
{
    if (vm->wait == W_CLICK) vm->wait = W_NONE;
    // FUN_0042f5c0:46-50: DAT_06982a1c--; si quedan > 2 cuadros y se pulsa aceptar, corta a 0
    else if ((vm->wait == W_FRAMES || vm->wait == W_FRAMES_NOSKIP) && vm->wait_frames > 3) {
        vm->wait_frames = 0;
        vm->wait = W_NONE;
    }
}

/* ---- texto ---- */

static int is_lead(uint8_t c) { return (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc); }

// Índice del carácter en font48.xtx (FUN_0040d3a0): JIS fila*94+columna, o 0x2cf+c / 0x2ad+c para un byte.
static uint16_t glyph_code(const uint8_t *p, int *len);
uint16_t vm_glyph_code(const uint8_t *p, int *len) { return glyph_code(p, len); }

static uint16_t glyph_code(const uint8_t *p, int *len)
{
    uint8_t c = p[0];
    if (!is_lead(c) || !p[1]) {
        *len = 1;
        return c < 0x80 ? c + 0x2cf : c + 0x2ad;
    }
    *len = 2;
    int hi = c >= 0xe0 ? c - 0xc1 : c - 0x81, lo = p[1];   // FUN_0040d960: SJIS -> JIS
    int j1 = hi * 2 + 0x21, j2;
    if (lo >= 0x9f) { j1++; j2 = lo - 0x7e; }
    else j2 = lo - 0x1f - (lo >= 0x80);
    return (j1 - 0x21) * 0x5e + j2 - 0x21;
}

// Caracteres que nunca provocan el salto de línea (cuelgan al final): 、 。 」 』 》 ） y el espacio
static int kinsoku(const uint8_t *p)
{
    static const char *const k[] = {"\x81\x41", "\x81\x42", "\x81\x76", "\x81\x78", "\x81\x74", "\x81\x6a", "\x81\x40"};
    for (int i = 0; i < 7; i++) if (!memcmp(p, k[i], 2)) return 1;
    return 0;
}

typedef struct { Vm *vm; int wi; } EnVentana;

static void add_glyph(void *u, const uint8_t *p, int x, int y, int delay, int fade)
{
    Vm *vm = ((EnVentana *)u)->vm;
    int wi = ((EnVentana *)u)->wi;
    if (vm->nglyph >= VM_GLYPHS) return;
    int len;
    VmGlyph *g = &vm->glyph[vm->nglyph++];
    g->code = glyph_code(p, &len);
    g->x = x; g->y = y;
    g->delay = delay;
    g->state = fade ? 1 : 0;
    g->alpha = fade ? 0 : 128;
    g->win = wi;
    g->scale = vm->win[wi].sx * 0.85714287f;
}

static void log_cat(Window *w, const char *p, int n)
{
    size_t l = strlen(w->log);
    if (l + n < sizeof w->log) { memcpy(w->log + l, p, n); w->log[l + n] = 0; }
}

static void gset(Vm *vm, int off, int max_bits, int bit);

void vm_salto(Window *win)   // FUN_0042ced0
{
    if (!win->line_h) win->line_h = 0x24;
    win->pen_y += win->line_h + 2;
    win->pen_x = win->line_h = 0;
}

// Ops 45, 85 y 47 (FUN_0042a7a0, FUN_0042c650, FUN_0042bcc0). La pluma sigue desde donde quedó.
//   45: cada carácter aparece con retardo (velocidad o duración de la voz) y fundido de 32 cuadros;
//       un 「（《 al principio cuelga en el margen.
//   85: igual pero todo de una.
//   47: centrado en el rectángulo y de una (nombres, líneas del modo NVL).
int vm_renglones(Window *win, const uint8_t *s, int op, int per, VmPonerCelda poner, void *u)
{
    int typed = op == 0x45;
    int delay = 0, first = 1;
    if (op == 0x47) {
        int bytes = 0;
        for (const uint8_t *q = s; *q;) {
            if (q[0] == '%' && (q[1] == 'N' || q[1] == 'n')) { q += 2; continue; }
            int l = is_lead(*q) && q[1] ? 2 : 1;
            bytes += l;
            q += l;
        }
        win->pen_x = (int)((float)(win->rw / 2) - bytes * win->sx * 18.0f * 0.5f);
    }
    const uint8_t *p = s;
    while (*p) {
        if (p[0] == '%' && p[1] == 'N') {
            p += 2;
            win->pen_y += win->line_h + 2;
            win->pen_x = win->line_h = 0;
            if (typed) first = 1;
            continue;
        }
        int bytes = is_lead(*p) && p[1] ? 2 : 1;
        if (typed && first && bytes == 2 &&
            (!memcmp(p, "\x81\x75", 2) || !memcmp(p, "\x81\x69", 2) || !memcmp(p, "\x81\x73", 2))) {
            // 「 （ 《 al principio: se dibuja un carácter a la izquierda y no avanza la pluma
            if (win->line_h < (int)(win->sy * 36.0f)) win->line_h = (int)(win->sy * 36.0f);
            if (poner)
                poner(u, p, win->x + win->rx + win->pen_x - (int)(win->sx * 2 * 18.0f),
                      win->y + win->ry + win->pen_y + win->line_h - (int)(win->sy * 36.0f), delay, 1);
            delay += per;
            p += 2;
            first = 0;
            continue;
        }
        int wrap_w = bytes == 2 && kinsoku(p) ? 0 : bytes;
        if ((float)(win->rw) < wrap_w * win->sx * 18.0f + win->pen_x) {
            win->pen_y += win->line_h + 2;
            win->pen_x = win->line_h = 0;
        }
        if (win->line_h < (int)(win->sy * 36.0f)) win->line_h = (int)(win->sy * 36.0f);
        if (poner)
            poner(u, p, win->x + win->rx + win->pen_x,
                  win->y + win->ry + win->pen_y + win->line_h - (int)(win->sy * 36.0f), typed ? delay : 0, typed);
        if (typed) delay += per;
        win->pen_x += (int)(bytes * win->sx * 18.0f);
        p += bytes;
        first = 0;
    }
    return delay;
}

static void op_text(Vm *vm, int op)
{
    int16_t w = opnd(vm);
    if (w == 10 || w == -1) {   // FUN_0042a7a0: número de línea (relativo a la escena)
        int16_t ln = opnd(vm);
        if (ln != -1 && vm->sd && !vm->replay) {
            int id = vm->line_base[vm->scene] + ln;
            uint8_t *bm = vm->sd + SD_READ;
            if (id >= 0 && id < (0x6981ac4 - 0x697fd78) * 8 && !(bm[id >> 3] >> (id & 7) & 1)) {
                if (vm->skip_jump) {
                    // 0x42ae80 / 0x42b8b0 / 0x42c210 / 0x42cb20 (tabla 0x4c7e08): no marca leída;
                    // si _DAT_067d05e4 & 2 (siguiente no leído), pone DAT_06982a18 = 1 y detiene el salto
                    if (vm->skip_jump & 2) vm->skip_jump_stop = 1;
                } else {
                    // 0x42a8xx: no leída y el salto actual es "solo lo leído" -> DAT_06981b24 = 0
                    if (vm->skip_ro) { vm->skip = 0; vm->stop_skip = 1; }
                    bm[id >> 3] |= 1 << (id & 7);   // LAB_0042ae12: queda leída
                    vm->sd_dirty = 1;
                }
            }
        }
    }
    const uint8_t *s = (const uint8_t *)opstr(vm);
    int wi = win_index(w);
    Window *win = &vm->win[wi];
    int typed = op == 0x45;
    int nchars = 0;
    if (cad_libre((const char *)s)) nchars = componer_contar((const char *)s);
    else for (const uint8_t *q = s; *q;) {
        if (q[0] == '%' && (q[1] == 'N' || q[1] == 'n')) { q += 2; continue; }
        q += is_lead(*q) && q[1] ? 2 : 1;
        nchars++;
    }
    int per = vm->text_speed;
    if (vm->voice_sync && vm->voice_frames != -1 && nchars) per = vm->voice_frames / nchars;
    if (vm->skip) per = 0;   // al saltear, todas de una
    int delay = nchars * per;
    pagina_agregar(vm, wi, op, (const char *)s, per);
    if (pagina_propia(vm, wi)) pagina_componer(vm, wi);
    else delay = vm_renglones(win, s, op, per, vm->skip_jump ? NULL : add_glyph, &(EnVentana){vm, wi});
    log_cat(win, (const char *)s, (int)strlen((const char *)s));
    cad_cerrar(win->log, sizeof win->log);
    if (vm->skip_jump) return;   // tabla 0x4c7e08: no entra en estado de texto ni imprime log
    if (vm->verbose && (wi == 0)) {
        char u[VM_TEXT_MAX], nm[256];
        vm_sjis_to_utf8((const char *)s, u, sizeof u);
        vm_sjis_to_utf8(vm->win[1].log, nm, sizeof nm);
        printf("[%d:%x] %s%s%s\n", vm->scene, vm->pc, nm, nm[0] ? " " : "", u);
    }
    if (wi == 1) return;   // el nombre no cambia el estado
    // estado 0x1f6: esperar a que termine de aparecer (más 32 cuadros del último fundido)
    vm->text_frames = typed && delay > 0 ? delay + 0x20 : 0;
    vm->cursor_t = 0;
    vm->wait = W_TEXT;
}

static void update_slots_finish(Vm *vm);

static void wr16(uint8_t *p, int v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

// Capa en el formato de 0x30 bytes de 0x69827f8 (FUN_0043b780: con animaciones 42/51/6c activas guarda el destino)
static void put_layer(uint8_t *d, const Slot *s)
{
    int16_t x = s->moving ? s->mv_tx : s->x;
    int16_t y = s->moving ? s->mv_ty : s->y;
    int16_t r2 = s->rot[2], sx = s->sx, sy = s->sy;
    uint8_t rgba[4];
    memcpy(rgba, s->rgba, 4);
    if (s->fading) rgba[0] = s->fd_to;
    if (s->anim6c) {
        x = s->a6_tx; y = s->a6_ty;
        r2 = s->a6_trot & 0xfff;
        sx = sy = s->a6_ts;
        rgba[0] = (uint8_t)s->a6_ta;
    }
    wr16(d + 0x00, s->img);
    wr16(d + 0x02, s->mode);
    wr16(d + 0x04, s->z);
    wr16(d + 0x06, s->rot[0]); wr16(d + 0x08, s->rot[1]); wr16(d + 0x0a, r2);
    wr16(d + 0x0c, x);
    wr16(d + 0x0e, y);
    wr16(d + 0x10, sx); wr16(d + 0x12, sy);
    wr16(d + 0x14, s->ox); wr16(d + 0x16, s->oy);
    wr16(d + 0x18, s->px); wr16(d + 0x1a, s->py);
    wr16(d + 0x1c, s->anim[0]); wr16(d + 0x1e, s->anim[1]);
    wr16(d + 0x20, s->anim_stop[0]); wr16(d + 0x22, s->anim_stop[1]);
    memcpy(d + 0x28, rgba, 4);
    wr16(d + 0x2c, -1);   // FUN_004237c0 lo deja en -1 y ninguna instrucción lo cambia
    wr16(d + 0x2e, s->blend);
}

// FUN_0043b780: punto de guardado (al empezar cada página y en el op 3b). Ranura de 900 bytes igual
// a la del original; at = la instrucción que se está ejecutando (DAT_06982a24).
static void make_slot(Vm *vm, uint32_t at)
{
    uint8_t *d = vm->slot900;
    memset(d, 0, VM_SLOT_SIZE);
    wr32(d, 1);
    struct timespec ts;
    sd_now(&ts);
    struct tm tm;
    plat_hora_local(ts.tv_sec, &tm);
    int st[8] = {tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_wday, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
                 (int)(ts.tv_nsec / 1000000)};
    for (int i = 0; i < 8; i++) wr16(d + 4 + i * 2, st[i]);
    wr32(d + 0x14, vm->playtime);
    wr32(d + 0x18, vm->scene_off[vm->scene] + at);
    for (int i = 0; i < 8; i++) put_layer(d + 0x20 + i * 0x30, &vm->slot[i]);
    memcpy(d + 0x1a0, vm->order, 8);
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++) wr16(d + 0x1a8 + i * 8 + k * 2, vm->fx[i][k]);
    wr32(d + 0x1d0, vm->count);
    for (int i = 0; i < 16; i++) wr32(d + 0x1d4 + i * 4, vm->chist[i]);
    for (int i = 0; i < 20; i++) wr32(d + 0x214 + i * 4, vm->unk6e8[i]);
    for (int i = 0; i < 16; i++) { wr16(d + 0x264 + i * 4, vm->shist[i][0]); wr16(d + 0x266 + i * 4, vm->shist[i][1]); }
    wr16(d + 0x2a4, vm->scene_title);
    for (int i = 0; i < 53; i++) wr32(d + 0x2b0 + i * 4, vm->checkpoint[i]);
    vm->slot_ok = 1;
}

// Las instrucciones de texto toman el punto de guardado si la página está vacía
void vm_dump_sound(Vm *vm, uint8_t *out)
{
    // 0x6981b28: b28..b30 bucles, b34 música, b38/b3c sin modelar (0), b40 cuadros que quedan, b4c total,
    // b58 hasta, b64 desde (3 canales), b70..b7c lo mismo de la música, b80 configuración de sistema,
    // b84..b8c volumen de efectos, b90 configuración de efectos, b94 volumen de música, b98 configuración
    // de música, b9c configuración de voz
    memset(out, 0, VM_SOUND_SIZE);
    for (int i = 0; i < 3; i++) {
        wr32(out + 0x00 + i * 4, (uint32_t)vm->son.se_loop[i]);
        wr32(out + 0x18 + i * 4, (uint32_t)vm->son.se_left[i]);
        wr32(out + 0x24 + i * 4, (uint32_t)vm->son.se_total[i]);
        wr32(out + 0x30 + i * 4, (uint32_t)vm->son.se_to[i]);
        wr32(out + 0x3c + i * 4, (uint32_t)vm->son.se_from[i]);
        wr32(out + 0x5c + i * 4, (uint32_t)vm->son.se_vol[i]);
    }
    wr32(out + 0x0c, (uint32_t)vm->son.bgm);
    wr32(out + 0x48, (uint32_t)vm->son.bgm_left);
    wr32(out + 0x4c, (uint32_t)vm->son.bgm_total);
    wr32(out + 0x50, (uint32_t)vm->son.bgm_to);
    wr32(out + 0x54, (uint32_t)vm->son.bgm_from);
    wr32(out + 0x6c, (uint32_t)vm->son.bgm_vol);
    if (vm->sd) {
        wr32(out + 0x58, sd_rd32(vm->sd + SD_VOL_SYS));
        wr32(out + 0x68, sd_rd32(vm->sd + SD_VOL_SE));
        wr32(out + 0x70, sd_rd32(vm->sd + SD_VOL_BGM));
        wr32(out + 0x74, sd_rd32(vm->sd + SD_VOL_VOICE));
    }
}

void vm_dump_state(Vm *vm, uint8_t *out)
{
    memset(out, 0, VM_STATE_SIZE);
    wr32(out, vm->scene_off[vm->scene] + vm->pc);
    for (int i = 0; i < 8; i++) put_layer(out + 4 + i * 0x30, &vm->slot[i]);
    for (int i = 0; i < 4; i++) wr32(out + 0x184 + i * 4, vm->flags[i]);
    for (int i = 0; i < 128; i++) wr16(out + 0x194 + i * 2, (uint16_t)vm->words[0x80 + i]);
    memcpy(out + 0x294, vm->slot900, VM_SLOT_SIZE);
}

static void snapshot(Vm *vm, uint32_t at)
{
    for (int k = 0; k < 4; k++)
        if (vm->win[k].log[0]) return;
    make_slot(vm, at);
}

static void autosave(Vm *vm, int flag)
{
    // DAT_06981aec: bit 0 escenas, bit 1 elecciones; DAT_0681a6d0 & 0x20 lo desactiva
    // En tabla de salto (0x429ac0 / 0x426500) y carga no hace guardado automático
    if (vm->replay || vm->skip_jump || !vm->sd || !vm->slot_ok || (vm->sysflags & 0x20)) return;
    uint32_t aec = rd32(vm->sd + 0x88);
    if (!(aec & (flag >> 4))) return;
    vm->autosave = flag;
    memcpy(vm->autosave_slot, vm->slot900, VM_SLOT_SIZE);
}

int vm_replay(Vm *vm, const uint8_t *slot)
{
    vm_reset(vm);
    for (int i = 0; i < 16; i++) vm->chist[i] = rd32(slot + 0x1d4 + i * 4);
    for (int i = 0; i < 20; i++) vm->unk6e8[i] = rd32(slot + 0x214 + i * 4);
    for (int i = 0; i < 16; i++) {
        vm->shist[i][0] = (int16_t)rd16(slot + 0x264 + i * 4);
        vm->shist[i][1] = (int16_t)rd16(slot + 0x266 + i * 4);
    }
    vm->replay_target = rd32(slot + 0x1d0);
    vm->replay = vm->replay_target != 0;
    vm->skip = 1;
    vm_start(vm, 0, 0);
    for (long guard = 0; vm->replay && guard < 10000000; guard++) {
        if (!vm_run_frame(vm)) break;
        update_slots_finish(vm);
    }
    int ok = !vm->replay;
    vm->replay = 0;
    vm->skip = 0;
    // FUN_0043a750 / estado 0x3c: seguir desde la instrucción siguiente sin esperas pendientes
    if (vm->wait != W_END) vm->wait = W_NONE;
    vm->wait_frames = vm->text_frames = 0;
    vm->trans_cmd = vm->trans_active = vm->trans_t = vm->trans_n = 0;
    vm->voice_frames = -1;
    vm->name_t = vm->name_n = 0;
    update_slots_finish(vm);
    uint32_t want = rd32(slot + 0x18), got = vm->scene_off[vm->scene] + vm->pc;
    if (!ok || (want != 0xffffffffu && want != got)) {
        fprintf(stderr, "carga: contador %u/%u, instrucción %x (la ranura dice %x)\n", vm->count,
                vm->replay_target, got, want);
        return -1;
    }
    return 0;
}

// FUN_0040d570: mostrar los glifos de una ventana ya; FUN_0040d5c0: ocultar (sin borrar).
// win < 0 aplica a todas las ventanas.
static void glyphs_show(Vm *vm, int win, int show)
{
    for (int i = 0; i < vm->nglyph; i++) {
        if (win >= 0 && vm->glyph[i].win != win) continue;
        vm->glyph[i].delay = 0;
        vm->glyph[i].state = show ? 0 : 3;
        if (show) vm->glyph[i].alpha = 128;
    }
}

void vm_text_complete(Vm *vm)
{
    if (vm->wait != W_TEXT) return;
    if (vm->text_frames) vm->cursor_t = 128;
    glyphs_show(vm, -1, 1);
    vm->text_frames = 0;
}

// FUN_0040d2f0 + FUN_0040cc80: un cuadro de los caracteres
void vm_update_glyphs(Vm *vm)
{
    for (int i = 0; i < vm->nglyph; i++) {
        VmGlyph *g = &vm->glyph[i];
        if (g->delay) { g->delay--; continue; }
        if (g->state == 1) {
            if (g->alpha >= 128) { g->alpha = 128; g->state = 0; }
            else g->alpha += 4;
        }
    }
}

// FUN_0042cf60: quitar los "%N" iniciales antes de pasar al historial
static const char *strip_leading_nl(const char *s)
{
    while (s[0] == '%' && (s[1] == 'N' || s[1] == 'n')) s += 2;
    return s;
}

// Verificar si la cadena solo tiene espacios / saltos (p. ej. "　%N　%N" de relleno NVL)
static int only_blank_sjis(const char *s)
{
    const uint8_t *p = (const uint8_t *)s;
    while (*p) {
        if (p[0] == '%' && (p[1] == 'N' || p[1] == 'n')) { p += 2; continue; }
        if (p[0] == ' ' || p[0] == '\t' || p[0] == '\r' || p[0] == '\n') { p++; continue; }
        if (p[0] == 0x81 && p[1] == 0x40) { p += 2; continue; }   // espacio ideográfico 　
        if (*p == CAD_MARCA) return componer_vacio((const char *)p);
        return 0;
    }
    return 1;
}

static void log_push(Vm *vm, int type, int voice, const char *sjis)
{
    if (!vm->log || !sjis || !sjis[0]) return;
    const char *t = strip_leading_nl(sjis);
    if (!t[0] || only_blank_sjis(t)) return;
    int i = (vm->log_head + vm->log_n) % VM_LOG;
    if (vm->log_n == VM_LOG) vm->log_head = (vm->log_head + 1) % VM_LOG;
    else vm->log_n++;
    VmLog *e = &vm->log[i];
    e->type = type;
    e->voice = voice;
    e->scene_title = vm->scene_title;
    e->has_slot = vm->slot_ok;
    if (cad_libre(t)) cad_copiar(e->sjis, sizeof e->sjis, t);
    else snprintf(e->sjis, 512, "%s", t);
    if (vm->slot_ok) memcpy(e->slot900, vm->slot900, VM_SLOT_SIZE);
    else memset(e->slot900, 0, VM_SLOT_SIZE);
}

// FUN_0042cfc0: pasar lo que hay en las ventanas al historial (nombre, luego texto principal)
static void log_commit(Vm *vm)
{
    Window *m = &vm->win[0], *n = &vm->win[1];
    if (n->log[0]) log_push(vm, 1, -1, n->log);
    if (m->log[0]) log_push(vm, vm->voice_id >= 0 ? 2 : 1, vm->voice_id, m->log);
    for (int k = 0; k < 4; k++) vm->win[k].log[0] = 0;
    vm->voice_id = -1;
    vm->voice_frames = -1;
}

/* ---- bucle ---- */

static void unknown(Vm *vm, int op, uint32_t at)
{
    if (vm->unknown_seen[op]) return;
    vm->unknown_seen[op] = 1;
    if (vm->verbose) fprintf(stderr, "op %02x sin implementar (escena %d @%x)\n", op, vm->scene, at);
}

// Saltea los operandos según SPEC.
static int skip_args(Vm *vm, int op)
{
    const char *sp = SPEC[op];
    if (!sp) return -1;
    int16_t prev = 0;
    for (; *sp; sp++) {
        switch (*sp) {
        case 'V': prev = opnd(vm); break;
        case 'u': vm->pc += 4; break;
        case 'b': vm->pc += 1; break;
        case 's': opstr(vm); break;
        case 'L': if (prev == 10 || prev == -1) opnd(vm); break;
        }
    }
    return 0;
}

static void jump(Vm *vm, uint32_t to) { vm->pc = to; }

// Un camino del guion desde vm->pc, agregando lo suyo a c. Donde se abre (elección, condición) sigue cada rama.
#define ADELANTE_CAMINOS 32
typedef struct { Vm *vm; int wi, caminos, pasos; VmCamino fin; void *u; VmTexto t[128]; } Adelante;

static void adelante(Adelante *a, int n, int hondo)
{
    Vm *vm = a->vm;
    const uint32_t fin = vm->scene_len[vm->scene];
    while (vm->pc < fin && n < 128 && a->pasos++ < 20000) {
        int op = *ip(vm);
        vm->pc++;
        if (op == 0xff) continue;
        if (op == 0x01) { vm->pc = rd32(ip(vm)); continue; }
        if (op >= 0x06 && op <= 0x0d) {
            vm->pc += op <= 0x0b ? 4 : 2;
            uint32_t otro = rd32(ip(vm)), sigue = vm->pc + 4;
            if (a->caminos < ADELANTE_CAMINOS && hondo < 24) { vm->pc = otro; adelante(a, n, hondo + 1); }
            vm->pc = sigue;
            continue;
        }
        if (op == 0x31 || op == 0x32 || op == 0x54) {
            opnd(vm);
            int cuantas = opnd(vm);
            opnd(vm);
            for (int i = 0; i < cuantas && vm->pc < fin; i++) {
                uint32_t a_donde = rd32(ip(vm) + 6);
                vm->pc += 10;
                opstr(vm);
                uint32_t era = vm->pc;
                if (a_donde && a->caminos < ADELANTE_CAMINOS && hondo < 24) { vm->pc = a_donde; adelante(a, n, hondo + 1); }
                vm->pc = era;
            }
            continue;
        }
        if (op <= 0x0e || op == 0x49 || op == 0x4b || op == 0x4c || op == 0x68 || op == 0x6e) break;
        if (op == 0x45 || op == 0x46 || op == 0x47 || op == 0x85) {
            int16_t w = opnd(vm);
            if (w == 10 || w == -1) opnd(vm);
            const char *s = opstr(vm);
            if (win_index(w) == a->wi) a->t[n++] = (VmTexto){op == 0x46 ? 0x45 : op, s};
        } else if (op == 0x48) {
            if (win_index(opnd(vm)) == a->wi) a->t[n++] = (VmTexto){op, ""};
        } else if (skip_args(vm, op)) break;
    }
    a->caminos++;
    a->fin(a->u, a->t, n);
}

void vm_adelante(Vm *vm, int wi, VmCamino camino, void *u)
{
    static Adelante a;
    const uint32_t era = vm->pc;
    a = (Adelante){.vm = vm, .wi = wi, .fin = camino, .u = u};
    adelante(&a, 0, 0);
    vm->pc = era;
}

static int cond_jump(Vm *vm, int op)
{
    int16_t a = opnd(vm), b = 0;
    if (op <= 0x0b) b = opnd(vm);
    uint32_t to = opu32(vm);
    int t = 0;
    switch (op) {
    case 0x06: t = a == b; break;
    case 0x07: t = a != b; break;
    case 0x08: t = a > b; break;
    case 0x09: t = a >= b; break;
    case 0x0a: t = a < b; break;
    case 0x0b: t = a <= b; break;
    case 0x0c: t = a == 0; break;
    case 0x0d: t = a != 0; break;
    }
    if (t) jump(vm, to);
    return 0;
}

// Duración de cada efecto de transición (tabla PTR_LAB_004c9fe8 en cc.exe).
// 0..4: fundido (FUN_0040bb70), 5..7: fragmentos (FUN_0040b6c0),
// 41..60: barrido por máscara (FUN_0040bcd0: 2 * ecx cuadros), resto: instantáneo (0x40c9e0).
static int trans_frames(int effect)
{
    static const int fade[] = {0x80, 0x40, 0x20, 0x10, 0x08, 0xff, 0x80, 0x40};
    if (effect >= 0 && effect < 8) return fade[effect];
    if (effect >= 41 && effect <= 60) {
        static const int wipe[] = {0x100, 0x80, 0x40, 0x20, 0x10};
        return wipe[(effect - 41) % 5];
    }
    return 1;
}

// Banderas persistentes en savedata.bin (off = desplazamiento en el archivo, max_bits = tamaño de la tabla)
static void gset(Vm *vm, int off, int max_bits, int bit)
{
    if (!vm->sd || bit < 0 || bit >= max_bits) return;
    uint8_t *p = vm->sd + off + (bit >> 5) * 4;
    wr32(p, rd32(p) | 1u << (bit & 31));
    vm->sd_dirty = 1;
}

static int gget(const Vm *vm, int off, int max_bits, int bit)
{
    if (!vm->sd || bit < 0 || bit >= max_bits) return 0;
    return rd32(vm->sd + off + (bit >> 5) * 4) >> (bit & 31) & 1;
}

// FUN_004280a0: comandos de sistema (subcomandos según la tabla de bytes de 0x428870)
static int op_sys(Vm *vm)
{
    int16_t a = opnd(vm), b = opnd(vm);
    switch (a) {
    case 1:   // DAT_0697faf0: finales vistos (EXTRA)
        gset(vm, 0x20a0, 0x88 * 8, b);
        if (vm->guia && !vm->replay) { fprintf(vm->guia, "final %d escena %d\n", b, vm->scene); fflush(vm->guia); }
        break;
    case 2:   // 0x4280ff: video b de data/movie (FUN_00403880; 0 CCOP, 1 CCOP_B, 2 ED) y el guion sigue
        // FUN_00410340 + FUN_004237c0: capas vacías; FUN_00402c10 / 402b70: música (b34) y efectos (b28..b30) cortados
        layers_reset(vm);
        snd_bgm_play(-1);
        snd_se_stop_all();
        vm->son.bgm = vm->son.se_loop[0] = vm->son.se_loop[1] = vm->son.se_loop[2] = -1;   // 0x4288f0:50-55
        // 0x428151: b 0 -> DAT_0697fa64 bit 26 y DAT_0697fb44 bit 29; b 2 -> bits 25 y 28 (vistos, para EXTRA)
        if (b == 0) { gset(vm, 0x2128, 0x1c * 8, 26); gset(vm, 0x1ef0, 0x1b0 * 8, 19 * 32 + 29); }
        else if (b == 2) { gset(vm, 0x2128, 0x1c * 8, 25); gset(vm, 0x1ef0, 0x1b0 * 8, 19 * 32 + 28); }
        vm->name_t = 0;   // DAT_06981f80
        if (!vm->replay && !vm->skip_jump) { vm->movie = 1 + b; return 1; }   // 0x4288f0 / 0x429150: sin video
        break;
    case 3: case 26: vm->stop_skip = !vm->replay && !vm->skip_jump; break;   // DAT_06981b0c/b24 = 0: parar auto y salto
    case 4: vm_set(vm, 0x7e, gget(vm, 0x1ef0, 0x1b0 * 8, b)); break;
    case 5: case 10: case 8: gset(vm, 0x1ef0, 0x1b0 * 8, b); break;
    case 6: case 11: case 9: gset(vm, 0x2128, 0x1c * 8, b); break;
    case 7: if (vm->skip_jump) { vm->skip_jump_stop = 1; return 1; } break;   // 0x4288f0.c:75
    case 30: gset(vm, 0x2134, 32, b); break;
    case 20:   // 0x4288f0 caso 0x14: checkpoint (DAT_0681a5b4..): contador, elecciones (a7b8..), a6e8.. y
               // op 83 (a690..). Se guarda en el orden en que FUN_0043b780:172-224 lo copia a la ranura (+0x2b0)
        vm->checkpoint[0] = vm->count;
        memcpy(vm->checkpoint + 1, vm->chist, sizeof vm->chist);
        memcpy(vm->checkpoint + 17, vm->unk6e8, sizeof vm->unk6e8);
        for (int i = 0; i < 16; i++)
            vm->checkpoint[37 + i] = (uint16_t)vm->shist[i][0] | (uint32_t)(uint16_t)vm->shist[i][1] << 16;
        break;
    case 21: {   // 0x4288f0 caso 0x15: volver al checkpoint (el bucle de la semana)
        // En el salto (0x429150 caso 0x15, 0x4294c5) arma la ranura en 0x67ec1a8 y pide cargarla, pero al
        // terminar el salto 0x430a30.c:3174-3186 copia ahí el punto de guardado: queda sin efecto
        if (vm->skip_jump) return 0;
        // Corta voz, música y efectos; arma una ranura con el punto de guardado actual y lo guardado por
        // el 0x14 (contador +0x1d0, elecciones +0x1d4, a6e8 +0x214, op 83 +0x264), reinicia (FUN_0042f990),
        // reejecuta el guion hasta ese contador (FUN_0042f6d0) y sigue (FUN_0043a750). FUN_0043c500 pinta
        // un cuadro negro (sin modelar) y queda en el estado 0, sin fundido. La variante de carga del op 39
        // es la misma función: dentro de una carga, esto la termina en el checkpoint, como en el original
        static uint8_t slot[VM_SLOT_SIZE];
        memcpy(slot, vm->slot900, sizeof slot);
        wr32(slot + 0x1d0, vm->checkpoint[0]);
        wr32(slot + 0x18, 0xffffffffu);   // la posición del punto de guardado no es la del checkpoint
        for (int i = 0; i < 16; i++) wr32(slot + 0x1d4 + i * 4, vm->checkpoint[1 + i]);
        for (int i = 0; i < 20; i++) wr32(slot + 0x214 + i * 4, vm->checkpoint[17 + i]);
        for (int i = 0; i < 16; i++) wr32(slot + 0x264 + i * 4, vm->checkpoint[37 + i]);
        int fuera = !vm->replay;
        snd_voice_play(-1);
        snd_bgm_play(-1);
        snd_se_stop_all();
        if (fuera) { snd_hold(1); fx_reset(); }
        if (vm_replay(vm, slot)) fprintf(stderr, "op 39 subcomando 21: la vuelta al checkpoint no coincide\n");
        if (fuera) snd_hold(0);
        // MEDIDO (og_ruta.py, ruta 1, registro 46), no visto en el código: después de esto el original
        // queda en el contador del checkpoint, sin sumar este op (0x42f5c0.c:38 lo sumaría; quizá la tabla
        // de carga cuenta una instrucción más que la normal en algún op)
        vm->nocount_once = 1;
        return 1;
    }
    case 25: vm->sysflags = (uint16_t)b; break;
    case 99:   // FUN_00410340 + FUN_004237c0: liberar texturas y vaciar las capas
        layers_reset(vm);
        break;
    default: break;   // 0, 12 (contadores sin uso visible), 100
    }
    // estado 0x98 (FUN_004204c0 con EAX = 2: configuración) y 0x39 (fundido y modo 10 / 11): lo hace main;
    // el guion no sigue (vuelve a empezar desde el menú del capítulo)
    if (a == 26 && !vm->replay && !vm->skip_jump) { vm->chapter_end = 1; return 1; }
    if (vm->skip_jump && (a == 3 || a == 26)) vm->skip_jump_stop = 1;   // 0x4288f0:60,243
    return a == 3 || a == 26;
}

static void anim_finish(Vm *vm, Slot *s);

// Ejecuta una instrucción. Devuelve 1 si hay que ceder el cuadro.
static int step(Vm *vm)
{
    if (vm->pc >= vm->scene_len[vm->scene]) {
        fprintf(stderr, "pc fuera de la escena %d (%x)\n", vm->scene, vm->pc);
        vm->wait = W_END;
        return 1;
    }
    uint32_t at = vm->pc;
    if (vm->cover) vm->cover[vm->scene_off[vm->scene] + at] = 1;
    int op = *ip(vm);
    vm->pc++;
    switch (op) {
    case 0x00:   // FUN_00423980: fin de la partida. Corta salto (b0c) y auto (b24), estado 0x97 y cede;
                 // 0x430a30.c:3293 guarda (FUN_004204c0) y pasa a 0x38: fundido y título (también en las tablas 1 y 2)
        // En el salto (tabla 2, la misma función) corta el salto; después la recarga del punto de guardado
        // (modo 0xd submodo 10) deja el estado en 0, así que no termina la partida (INFERIDO, no medido)
        if (vm->skip_jump) return 1;
        vm->skip = 0;
        vm->game_end = 1;
        return 1;
    case 0x01: jump(vm, opu32(vm)); return 0;
    case 0x02: { int s = opnd(vm), e = opnd(vm); goto_entry(vm, s, e); return 0; }
    case 0x03: {
        uint32_t to = opu32(vm);
        if (vm->sp < 64) { vm->stack[vm->sp].scene = vm->scene; vm->stack[vm->sp++].pc = vm->pc; }
        jump(vm, to);
        return 0;
    }
    case 0x04: {
        int s = opnd(vm), e = opnd(vm);
        if (vm->sp < 64) { vm->stack[vm->sp].scene = vm->scene; vm->stack[vm->sp++].pc = vm->pc; }
        goto_entry(vm, s, e);
        return 0;
    }
    case 0x05:
        if (!vm->sp) { vm->wait = W_END; return 1; }
        vm->sp--;
        vm->scene = vm->stack[vm->sp].scene;
        vm->pc = vm->stack[vm->sp].pc;
        return 0;
    case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d:
        return cond_jump(vm, op);
    case 0x0e: {
        int16_t v = opnd(vm);
        int n = opnd(vm);
        uint32_t to = 0;
        int hit = 0;
        for (int i = 0; i < n; i++) {
            int16_t k = opnd(vm);
            uint32_t t = opu32(vm);
            if (k == v) { to = t; hit = 1; }
        }
        if (hit) jump(vm, to);
        return 0;
    }
    case 0x10: { int d = opvar(vm); vm_set(vm, d, opnd(vm)); return 0; }
    case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17: {
        int d = *ip(vm);
        int a = opnd(vm), b = opnd(vm), r = 0;
        switch (op) {
        case 0x11: r = a + b; break;
        case 0x12: r = a - b; break;
        case 0x13: r = a * b; break;
        case 0x14: r = b ? a / b : 0; break;
        case 0x15: r = b ? a % b : 0; break;
        case 0x16: r = a & b; break;
        case 0x17: r = a | b; break;
        }
        vm_set(vm, d, (int16_t)r);
        return 0;
    }
    case 0x18: { int d = opvar(vm); int m = opnd(vm); vm_set(vm, d, m > 0 ? azar() % m : 0); return 0; }
    case 0x19: {
        int d = opvar(vm);
        uint32_t tab = opu32(vm);
        int16_t i = opnd(vm);
        vm_set(vm, d, (int16_t)rd16(base(vm) + tab + i * 2));
        return 0;
    }
    case 0x1a: {   // FUN_00424210: imagen de la capa; la marca como vista (galería) y la pone primera
        int16_t n = opnd(vm), id = opnd(vm);
        if (id > 0xd6c) id = 0;
        if (n >= 0 && n < VM_SLOTS) { vm->slot[n].img = id; vm->slot[n].anim[0] = vm->slot[n].anim[1] = 0; }
        if (!vm->replay && !vm->skip_jump) gset(vm, 0x1ef0, 0x1b0 * 8, id);   // 0x4242f0 no marca galería
        // FUN_00424210:39: al ponerla primera en el orden, DAT_06982a18 = 1: el guion sigue en el cuadro
        // siguiente (en la carga y en el salto, 0x4242f0, no cede)
        for (int i = 0; i < 8; i++)
            if (vm->order[i] == n) {
                for (; i > 0; i--) vm->order[i] = vm->order[i - 1];
                vm->order[0] = (uint8_t)n;
                return !vm->replay && !vm->skip_jump;
            }
        return 0;
    }
    // 0x424370: esperar la carga asíncrona de la textura (pc - 1 y cede mientras FUN_00403520 dé 0):
    // depende del disco, como el 5a; acá el render carga solo y no hay espera
    case 0x1b: return 0;
    // 0x4243e0: subir la textura (FUN_00424140) y ceder el cuadro (DAT_06982a18 = 1); en la carga
    // (0x425fe0) no hace nada
    case 0x1c: return !vm->replay && !vm->skip_jump;   // 0x425fe0 en las tablas 1 y 2: no cede
    case 0x30: {   // interpolación: dest = a + (b - a) * t / n
        int d = opvar(vm);
        int a = opnd(vm), b = opnd(vm), n = opnd(vm), t = opnd(vm);
        if (!n) n = 1;
        vm_set(vm, d, (int16_t)(a + (b - a) * t / n));
        return 0;
    }
    case 0x24: {   // tabla de animación de la capa (se recorre por cuadro en modo 2)
        int16_t n = opnd(vm);
        uint32_t off = opu32(vm);
        if (n >= 0 && n < VM_SLOTS) {
            Slot *s = &vm->slot[n];
            s->anim_tab = vm->scene_off[vm->scene] + off;
            s->anim_idx = s->anim_cnt = 0;
            s->frame = 0;
            // 0x424a50 (tabla 0x4c7e08): en salto rápido corre la tabla de animación completa (0x424890)
            if (vm->skip_jump) anim_finish(vm, s);
        }
        return 0;
    }
    case 0x1d: case 0x1e: case 0x1f: case 0x20: case 0x21: case 0x22: case 0x25: case 0x72:
        op_slot(vm, op);
        return 0;
    case 0x23: {
        int rd;
        Slot *s = slot_arg(vm, opnd(vm), &rd);
        int16_t k = opnd(vm) & 1;
        if (rd) { vm_set(vm, opvar(vm), s->anim[k]); vm_set(vm, opvar(vm), s->anim_stop[k]); return 0; }
        s->anim[k] = opnd(vm);
        s->anim_stop[k] = opnd(vm);
        s->blink[k] = 0;
        vm->voice_done = 0;   // FUN_004247e0: DAT_069825a4 = 0
        return 0;
    }
    case 0x2d: {   // 0x425f10 + FUN_0040c9f0 (salto 0x425f90 no cede)
        int16_t mode = opnd(vm), arg = opnd(vm);
        if (vm->skip_jump) return 0;
        if (mode == 8) {
            int eff = vm->skip ? 37 : arg;
            vm->trans_active = 1;
            vm->trans_t = 0;
            vm->trans_effect = eff;
            vm->trans_n = vm->skip ? 1 : trans_frames(eff);
        } else if (mode == 0) {
            vm->trans_cmd = -1;
        } else if (mode >= 2 && mode <= 7) {
            vm->trans_cmd = mode;
        }
        return 1;
    }
    case 0x2e:
        if (vm->skip_jump) return 0;   // 0x425fe0 en tabla 0x4c7e08
        if (vm->trans_active) { vm->pc = at; vm->wait = W_TRANS; return 1; }
        return 1;
    case 0x2f: {   // FUN_00426000: esperar N cuadros (salto 0x42e560 no espera ni cede)
        int16_t n = opnd(vm);
        if (vm->skip_jump) return 0;
        if (!vm->replay && n > 0) { vm->wait = W_FRAMES_NOSKIP; vm->wait_frames = n; }
        return 1;
    }
    case 0x31: case 0x32: case 0x54:
        op_choice(vm);
        if (op == 0x31 && vm->choice.nopt) autosave(vm, 0x20);   // FUN_004260a0: DAT_06981aec & 2
        return vm->wait == W_CHOICE || vm->skip_jump_stop;
    case 0x36: {
        // 0x427b10: -1 corta; una pista distinta de la que suena (b34) corta el fundido, marca la pista
        // como escuchada (DAT_0697fa64), aplica el volumen y arranca; la misma no hace nada. En la carga
        // (0x427c20) solo se anota. Siempre se salta el byte que sigue
        int16_t id = opnd(vm);
        vm->pc++;
        int prev = vm->son.bgm;
        vm->son.bgm = id;
        if (id == -1) { snd_bgm_play(-1); return 0; }
        // carga y salto (0x427c20 en las tablas 1 y 2): solo se anota; la carga después la hace sonar
        if (vm->replay || vm->skip_jump || id == prev) { if (vm->replay) snd_bgm_play(id); return 0; }
        vm->son.bgm_left = 0;
        gset(vm, 0x2128, 0x0c * 8, id);   // FUN_00402ba0: marcar pista escuchada (DAT_0697fa64)
        snd_bgm_set_volume(vm->son.bgm_vol);
        snd_bgm_play(id);
        return 1;   // DAT_06982a18 = 1: el guion sigue en el cuadro siguiente
    }
    case 0x3b: {   // FUN_00429920 / salto 0x429ac0: escena nueva (DAT_06981b38): vista, punto de guardado, historial y guardado automático
        vm->scene_title = opnd(vm);
        if (vm->scene_title == -1) return 0;
        gset(vm, 0x1eb0, 0x40 * 8, vm->scene_title);
        make_slot(vm, at);
        const char *nm = exe_str_table(0x4c82c8, vm->scene_title);
        if (vm->guia && !vm->replay && !vm->skip_jump) {
            char u[256] = "";
            if (nm) vm_sjis_to_utf8(nm, u, sizeof u);
            fprintf(vm->guia, "escena %d título %d: %s\n", vm->scene, vm->scene_title, u);
            fflush(vm->guia);
        }
        if (nm) log_push(vm, 0x14, -1, nm);
        autosave(vm, 0x10);
        // 0x429bb1: en salto rápido (tabla 0x4c7e08), si _DAT_067d05e4 & 1, pone DAT_06982a18 = 1
        if (vm->skip_jump & 1) { vm->skip_jump_stop = 1; return 1; }
        return 0;
    }
    case 0x39: return op_sys(vm);
    case 0x3a: {   // FUN_00429880: tabla de vibración (0x413ed0 -> motores 0x67cf900/01; salto/carga 0x429910 no hace nada)
        uint32_t off = opu32(vm);
        if (vm->replay || vm->skip_jump) return 0;
        if (off == 0) {
            vm->rumble_tab = 0;
            vm->rumble_total = 0;
        } else if (!vm->skip && vm->sd && rd32(vm->sd + SD_VIBRATION) == 1) {
            uint32_t abs = vm->scene_off[vm->scene] + off;
            if (abs + 6 <= vm->dec_len) {
                vm->rumble_tab = abs;
                vm->rumble_idx = 0;
                vm->rumble_cnt = 0;
                vm->rumble_total = 0;
            }
        }
        return 0;
    }
    case 0x33:   // 0x427680: esperar 1 cuadro (DAT_06982a1c = 1, cede); en carga/salto (0x4276a0) no cede
        return !vm->replay && !vm->skip_jump;
    case 0x34: {   // FUN_004276b0: efecto de partículas en un canal (tipo, capa, parámetro, cantidad)
        int16_t ch = opnd(vm), v[4];
        for (int i = 0; i < 4; i++) v[i] = opnd(vm);
        if (ch >= 0 && ch < 4) {
            memcpy(vm->fx[ch], v, sizeof v);
            vm->fx_new |= 1 << ch;
        }
        return 0;
    }
    case 0x7b: {   // FUN_0042ec60: mostrar el nombre de la escena arriba a la izquierda b cuadros (+ fundidos)
        opnd(vm);
        int16_t n = opnd(vm);
        vm->name_t = vm->name_n = n ? n + 0x100 : 0;
        return 0;
    }
    case 0x82: vm->nocount = opnd(vm); return 0;   // FUN_0042edd0
    case 0x3c: {
        int16_t n = opnd(vm);
        if (vm->skip_jump) return 0;   // 0x42e560 en tabla 0x4c7e08
        if (!vm->skip && n > 0) { vm->wait = W_FRAMES; vm->wait_frames = n; }
        return 1;
    }
    case 0x42: {
        int rd;
        Slot *s = slot_arg(vm, opnd(vm), &rd);
        int16_t ms = opnd(vm), x = opnd(vm), y = opnd(vm);
        int n = (ms < 0 ? -ms : ms) * 60 / 1000;
        if (n <= 0 || vm->skip || vm->replay) { s->x = x; s->y = y; s->moving = 0; return 0; }
        s->mv_fx = s->x; s->mv_fy = s->y; s->mv_tx = x; s->mv_ty = y;
        s->mv_t = 0; s->mv_n = n; s->moving = 1;
        return 0;
    }
    case 0x51: {   // FUN_0042a040 / replay FUN_0042a0c0: fundido de opacidad (rgba[0]) en ms
        int rd;
        Slot *s = slot_arg(vm, opnd(vm), &rd);
        int16_t ms = opnd(vm), alpha = opnd(vm);
        int abs_ms = ms < 0 ? -ms : ms;
        int n = abs_ms * 60 / 1000;
        if (abs_ms == 0 || n <= 0 || vm->skip || vm->replay) {
            s->rgba[0] = (uint8_t)alpha;
            s->fading = 0;
            return 0;
        }
        s->fd_from = s->rgba[0];
        s->fd_to = (uint8_t)alpha;
        s->fd_t = 0;
        s->fd_n = n;
        s->fading = 1;
        return 0;
    }
    case 0x6c: {   // FUN_0042a130 / replay FUN_0042a290: animación de pos, rot z, escala y alfa con curva
        int rd;
        Slot *s = slot_arg(vm, opnd(vm), &rd);
        int16_t ms = opnd(vm), x = opnd(vm), y = opnd(vm), rot = opnd(vm);
        int16_t sc = opnd(vm), alpha = opnd(vm), curve = opnd(vm);
        int abs_ms = ms < 0 ? -ms : ms;
        if (abs_ms == 0 || vm->skip || vm->replay) {
            s->anim6c = 0;
            s->x = x; s->y = y;
            s->rot[2] = rot & 0xfff;
            s->sx = s->sy = sc;
            s->rgba[0] = (uint8_t)alpha;
            return 0;
        }
        s->a6_fx = s->x; s->a6_fy = s->y; s->a6_tx = x; s->a6_ty = y;
        s->a6_frot = s->rot[2]; s->a6_trot = rot;
        s->a6_fs = s->sx; s->a6_ts = sc;
        s->a6_fa = s->rgba[0]; s->a6_ta = alpha;
        s->a6_curve = curve; s->a6_ms = abs_ms; s->a6_t = 0; s->anim6c = 1;
        return 0;
    }
    case 0x43: {   // 0x42a3e0 / salto 0x42a480: esperar o cortar las tres animaciones de la capa (ops 42, 51 y 6c)
        int rd;
        Slot *s = slot_arg(vm, opnd(vm), &rd);
        int16_t wait = opnd(vm);
        if (vm->skip_jump) return 0;   // 0x42a480 en tabla 0x4c7e08: no espera ni cede
        if (!s->moving && !s->fading && !s->anim6c) return 1;
        if (!wait) {   // 0x42a43b: apaga las tres sin aplicar destino
            s->moving = s->fading = s->anim6c = 0;
            return 1;
        }
        if (vm->skip) {
            if (s->moving) { s->x = s->mv_tx; s->y = s->mv_ty; s->moving = 0; }
            if (s->fading) { s->rgba[0] = s->fd_to; s->fading = 0; }
            if (s->anim6c) {
                s->x = s->a6_tx; s->y = s->a6_ty;
                s->rot[2] = s->a6_trot & 0xfff;
                s->sx = s->sy = s->a6_ts;
                s->rgba[0] = (uint8_t)s->a6_ta;
                s->anim6c = 0;
            }
            return 1;
        }
        vm->pc = at;
        vm->wait = W_MOVE;
        return 1;
    }
    case 0x44: {
        opnd(vm);
        int16_t id = opnd(vm);
        vm->voice_id = id;
        if (id == -1) { snd_voice_play(-1); vm->pc++; return 0; }   // salta el 59 que sigue
        if (!vm->skip) snd_voice_play(id);
        return 0;
    }
    case 0x45: case 0x46: case 0x47: case 0x85: {
        // 45/46/47 (FUN_0042a7a0, 0x42b380, 0x42bcc0 y sus variantes 0x42ae80, 0x42b8b0, 0x42c210 de las
        // tablas 1 y 2) toman el punto de guardado si la página está vacía; el 85 (FUN_0042c650 / 0x42cb20)
        // no llama a FUN_0043b780 en ninguna tabla (verificado comparando con el original en memoria)
        if (op != 0x85) snapshot(vm, at);
        op_text(vm, op == 0x46 ? 0x45 : op);
        return vm->skip_jump ? vm->skip_jump_stop : (vm->wait == W_TEXT);
    }
    case 0x48: {   // FUN_0042ced0: salto de línea
        Window *w = &vm->win[win_index(opnd(vm))];
        log_cat(w, "%N", 2);
        vm_salto(w);
        pagina_agregar(vm, (int)(w - vm->win), 0x48, "", 0);
        return 0;
    }
    case 0x4c: {   // FUN_0042d9a0: posición de la ventana
        Window *w = &vm->win[win_index(opnd(vm))];
        w->x = opnd(vm); w->y = opnd(vm);
        return 0;
    }
    case 0x68: {   // FUN_0042e570: rectángulo del texto
        Window *w = &vm->win[win_index(opnd(vm))];
        w->rx = opnd(vm); w->ry = opnd(vm); w->rw = opnd(vm); w->rh = opnd(vm);
        return 0;
    }
    case 0x6e: {   // FUN_0042dad0: estilo del marco
        Window *w = &vm->win[win_index(opnd(vm))];
        w->style = opnd(vm);
        return 0;
    }
    case 0x69: vm->cursor_mode = opnd(vm); return 0;
    case 0x49: {   // FUN_0042cfc0: al historial, borrar los caracteres y reiniciar las plumas
        opnd(vm); opnd(vm);
        for (int k = 0; k < 4; k++) vm->win[k].pen_x = vm->win[k].pen_y = vm->win[k].line_h = 0;
        vm->nglyph = 0;
        pagina_vaciar(vm);
        log_commit(vm);
        return 0;
    }
    case 0x6a: opnd(vm); opnd(vm); log_commit(vm); return 0;   // FUN_0042d2c0: al historial sin borrar
    case 0x4a:
        opnd(vm);
        if (vm->skip_jump) return 0;   // 0x42d820 en tabla 0x4c7e08: no espera clic ni corta el salto
        vm->wait = W_CLICK;
        return 1;
    case 0x4b: { // FUN_0042d890: escala de fuente de una ventana de texto (0xd, 0x46, 0x47 u otra)
        Window *w = &vm->win[win_index(opnd(vm))];
        int16_t m = opnd(vm);
        float sc = 1.0f;
        switch (m) {
        case 0: sc = 11.0f / 12.0f; break;   // 0x3f6aaaab
        case 2: sc = 2.0f; break;            // 0x40000000
        case 3: sc = 0.25f; break;           // 0x3e800000
        case 4: sc = 4.0f / 3.0f; break;     // 0x3faaaaab
        case 5: sc = 5.0f / 6.0f; break;     // 0x3f555556
        case 9: sc = 0.66666698f; break;     // 0x3f2aaab0
        default: sc = 1.0f; break;           // 0x3f800000
        }
        w->sx = w->sy = sc;
        return 0;
    }
    case 0x4f: {   // FUN_0042db20
        int16_t w = opnd(vm);
        if (w > 99) { vm_set(vm, opvar(vm), vm->win[win_index(w - 100)].visible); return 0; }
        int wi = win_index(w);
        vm->win[wi].visible = opnd(vm) != 0;
        glyphs_show(vm, wi, vm->win[wi].visible);
        return 0;
    }
    case 0x83: {   // FUN_0042ede0: leer estado del sistema; se anota para la carga (FUN_0042ef10)
        int d = opvar(vm);
        int16_t sel = opnd(vm), v = 0;
        int k = vm->shist_n < 16 ? vm->shist_n : 15;
        if (vm->replay) v = vm->shist[k][1];
        else {
            uint32_t f0 = vm->sd ? rd32(vm->sd + 0x20a0) : 0, f4 = vm->sd ? rd32(vm->sd + 0x20a4) : 0;
            switch (sel) {
            case 0: v = (int16_t)f0; break;
            case 1: v = vm->sd ? (int16_t)rd32(vm->sd + 0xb0) : 1; break;
            case 2: v = vm->sd ? (int16_t)rd32(vm->sd + 0xb4) : 1; break;
            case 3: v = vm->start_mode; break;
            case 4: v = f0 & 0x7fff; break;
            case 5: v = f0 >> 15 & 0x7fff; break;
            case 6: v = (int16_t)((f4 & 0x1fff) << 2 | f0 >> 30); break;
            case 7: v = f4 >> 13 & 0x7fff; break;
            case 8: {
                int all = 1;
                for (int i = 0; i < 29; i++) all &= gget(vm, 0x2138, 0x0c * 8, i);
                v = all;
                break;
            }
            }
            vm->shist[k][0] = sel;
            vm->shist[k][1] = v;
        }
        if (vm->shist_n < 16) vm->shist_n++;
        vm_set(vm, d, v);
        return 0;
    }
    case 0x57:   // 0x42dd20: sacar un nivel de la pila de llamadas y ceder el cuadro
        if (!vm->sp) { vm->wait = W_END; return 1; }
        vm->sp--;
        vm->scene = vm->stack[vm->sp].scene;
        vm->pc = vm->stack[vm->sp].pc;
        return 1;
    case 0x5f:   // 0x42e080: punto de guardado (FUN_0043b780 con DAT_06982a24 = pc - 1)
        make_slot(vm, at);
        return 0;
    case 0x86: { // 0x42efb0: agregar entrada con voz al historial (copiando slot900)
        int16_t type = opnd(vm), voice = opnd(vm);
        const char *s = opstr(vm);
        log_push(vm, type, voice, s);
        return 0;
    }
    case 0x59:   // FUN_0042a660: voz lista; su duración reparte los caracteres
        vm->voice_frames = vm->skip ? 1 : snd_voice_frames();
        return 0;
    // 0x428040: mientras el canal de efectos no esté sonando (FUN_00448b07 != 2) repite el op en el cuadro
    // siguiente. CRI carga en segundo plano, así que el original espera unos cuadros que dependen de la carga
    // (comparado en memoria: 5 cuadros entre dos esperas en la escena 46 @30a7/@30b6); acá el efecto ya suena
    // al volver de snd_se_play, así que no hay espera.
    case 0x5a: return 0;
    case 0x71: {
        // 0x427eb0: canal ch (0..2); -1 corta y salta el 5a que sigue. Si no, corta el fundido del canal,
        // anota el id si es en bucle (b28) y suena con el volumen del canal. El salto no lo evita
        int16_t ch = opnd(vm), id = opnd(vm), loop = opnd(vm);
        if (ch < 0 || ch > 2) ch = 0;
        vm->son.se_loop[ch] = -1;
        if (id == -1) { snd_se_stop(ch); vm->pc++; return 0; }
        vm->son.se_left[ch] = 0;
        if (loop == 1) vm->son.se_loop[ch] = id;
        snd_se_set_volume(ch, vm->son.se_vol[ch]);
        snd_se_play(ch, id, loop == 1);
        return 0;
    }
    case 0x74: {
        // 0x42e990 (carga: 0x42ea80, siempre de una): volumen del canal ch hasta vol en fr cuadros;
        // con fr 0, ya; -1 corta el canal (y a fr cuadros, al terminar el fundido)
        int16_t ch = opnd(vm), vol = opnd(vm), fr = opnd(vm);
        if (ch < 0 || ch > 2) ch = 0;
        vm->son.se_from[ch] = vm->son.se_vol[ch];
        vm->son.se_to[ch] = vol;
        vm->son.se_left[ch] = vm->son.se_total[ch] = fr;
        if (fr == 0 || vm->replay) {
            if (vol == -1) { vm->son.se_vol[ch] = 0; snd_se_stop(ch); vm->son.se_loop[ch] = -1; }
            else vm->son.se_vol[ch] = vol;
            snd_se_set_volume(ch, vm->son.se_vol[ch]);
            vm->son.se_left[ch] = 0;
        }
        return 0;
    }
    case 0x75: {
        // 0x42e7d0 (carga: 0x42e8b0): lo mismo para la música
        int16_t vol = opnd(vm), fr = opnd(vm);
        vm->son.bgm_from = vm->son.bgm_vol;
        vm->son.bgm_to = vol;
        vm->son.bgm_left = vm->son.bgm_total = fr;
        if (fr == 0 || vm->replay) {
            if (vol == -1) { vm->son.bgm_vol = 0; snd_bgm_play(-1); vm->son.bgm = -1; }
            else vm->son.bgm_vol = vol;
            snd_bgm_set_volume(vm->son.bgm_vol);
            vm->son.bgm_left = 0;
        }
        return 0;
    }
    default:
        vm->pc = at + 1;
        if (skip_args(vm, op)) {
            fprintf(stderr, "opcode inválido %02x en escena %d @%x\n", op, vm->scene, at);
            vm->wait = W_END;
            return 1;
        }
        unknown(vm, op, at);
        return 0;
    }
}

// 0x424890 (llamada por op 24 en salto rápido 0x424a50): recorre toda la tabla de animación en el acto
static void anim_finish(Vm *vm, Slot *s)
{
    if (!s->anim_tab) return;
    for (int guard = 0; guard < 4096; guard++) {
        const uint8_t *e = vm->dec + s->anim_tab + s->anim_idx * 4;
        if (s->anim_tab + s->anim_idx * 4 + 4 > vm->dec_len) return;
        uint16_t a = rd16(e);
        int16_t b = (int16_t)rd16(e + 2);
        if ((a & 0xff00) == 0x8000) {
            vm_set(vm, a & 0xff, b);
            s->anim_cnt = 0;
            s->anim_idx++;
            continue;
        }
        s->frame = a;
        if (b == -2) return;
        if (b == -1) { s->anim_cnt = 0; s->anim_idx = 0; return; }
        if (b == 0) { s->mode = 0; return; }
        s->anim_cnt = 0;
        s->anim_idx++;
    }
}

// FUN_00424ad0: un paso por cuadro de la tabla de animación de una capa en modo 2.
// Entradas (u16 a, s16 b): a = 0x80xx asigna variable xx = b; si no, a = subimagen y b = duración
// (-1 vuelve al principio, -2 se queda, 0 oculta la capa).
static void anim_step(Vm *vm, Slot *s)
{
    if (!s->anim_tab) return;
    int stepped = 0;
    for (int guard = 0; guard < 4096; guard++) {
        const uint8_t *e = vm->dec + s->anim_tab + s->anim_idx * 4;
        if (s->anim_tab + s->anim_idx * 4 + 4 > vm->dec_len) return;
        uint16_t a = rd16(e);
        int16_t b = (int16_t)rd16(e + 2);
        if ((a & 0xff00) == 0x8000) {
            vm_set(vm, a & 0xff, b);
            s->anim_cnt = 0;
            s->anim_idx++;
            continue;
        }
        s->frame = a;
        if (b == -2) return;
        if (b == -1) {
            s->anim_cnt = 0;
            s->anim_idx = 0;
            if (stepped) return;
            continue;
        }
        if (b == 0) { s->mode = 0; return; }
        if (stepped) return;
        stepped = 1;
        if (++s->anim_cnt < b && !vm->skip) return;
        s->anim_cnt = 0;
        s->anim_idx++;
    }
}

// Terminar las animaciones en curso (cargando no se dibuja nada)
static void update_slots_finish(Vm *vm)
{
    for (int i = 0; i < VM_SLOTS; i++) {
        Slot *s = &vm->slot[i];
        if (s->moving) { s->x = s->mv_tx; s->y = s->mv_ty; s->moving = 0; }
        if (s->fading) { s->rgba[0] = s->fd_to; s->fading = 0; }
        if (s->anim6c) {
            s->x = s->a6_tx; s->y = s->a6_ty;
            s->rot[2] = s->a6_trot & 0xfff;
            s->sx = s->sy = s->a6_ts;
            s->rgba[0] = (uint8_t)s->a6_ta;
            s->anim6c = 0;
        }
    }
}

static void update_slots(Vm *vm)
{
    for (int i = 0; i < VM_SLOTS; i++) {
        Slot *s = &vm->slot[i];
        if (s->mode == 2) anim_step(vm, s);
        if (s->moving) {
            s->mv_t++;
            s->x = s->mv_fx + (s->mv_tx - s->mv_fx) * s->mv_t / s->mv_n;
            s->y = s->mv_fy + (s->mv_ty - s->mv_fy) * s->mv_t / s->mv_n;
            if (s->mv_t >= s->mv_n) s->moving = 0;
        }
        // FUN_00437240: avance por cuadro del op 51
        if (s->fading) {
            s->fd_t++;
            s->rgba[0] = (uint8_t)((int)s->fd_from + ((int)s->fd_to - (int)s->fd_from) * s->fd_t / s->fd_n);
            if (s->fd_t >= s->fd_n) s->fading = 0;
        }
        // FUN_004373c0: avance por cuadro del op 6c (0x437519 fija truncamiento x87 0xc00 también para alfa)
        if (s->anim6c) {
            s->a6_t++;
            double t = ((double)(s->a6_t * 1000) / 60.0) / (double)s->a6_ms;
            double f;
            if (t >= 1.0) {
                f = 1.0;
                s->anim6c = 0;
            } else if (s->a6_curve < 0) {
                f = 1.0 - pow(1.0 - t, (double)(-s->a6_curve));
            } else if (s->a6_curve > 0) {
                f = pow(t, (double)s->a6_curve);
            } else {
                f = t;
            }
            s->rot[2] = (int16_t)((int)(s->a6_frot + (s->a6_trot - s->a6_frot) * f) & 0xfff);
            int16_t sc = (int16_t)(int)(s->a6_fs + (s->a6_ts - s->a6_fs) * f);
            s->sx = s->sy = sc;
            s->x = (int16_t)(int)(s->a6_fx + (s->a6_tx - s->a6_fx) * f);
            s->y = (int16_t)(int)(s->a6_fy + (s->a6_ty - s->a6_fy) * f);
            s->rgba[0] = (uint8_t)(int)(s->a6_fa + (s->a6_ta - s->a6_fa) * f);
        }
    }
}

// 0x42f5c0 / 0x42f660 / 0x42f6d0: los tres intérpretes saltean el byte 0xff (relleno) antes de cada
// instrucción, sin contarlo. sn.bin no tiene ninguno; un guion editado puede tenerlo
static void saltar_relleno(Vm *vm)
{
    while (vm->pc < vm->scene_len[vm->scene] && *ip(vm) == 0xff) vm->pc++;
}

int vm_run_frame(Vm *vm)
{
    if (!vm->replay) sound_frame(vm);
    update_slots(vm);
    // 0x430a30.c:224-239: DAT_06981f80 (nombre de escena del op 7b) baja todos los cuadros aunque espere clic/texto
    if (!vm->replay && vm->name_t > 0) vm->name_t--;
    if (vm->trans_active && ++vm->trans_t >= vm->trans_n) vm->trans_active = 0;
    switch (vm->wait) {
    case W_END: return 0;
    case W_FRAMES:
        if (--vm->wait_frames > 0 && !vm->skip) return 1;
        vm->wait = W_NONE;
        break;
    case W_FRAMES_NOSKIP:   // op 2f (FUN_00426000 / FUN_0042f5c0): el salto no corta la espera
        if (--vm->wait_frames > 0) return 1;
        vm->wait = W_NONE;
        break;
    case W_CLICK:
        if (!snd_voice_playing()) vm->voice_done = 1;   // 0x430a30.c:559-562 (estado 1, FUN_00402a90)
        if (vm->skip) { vm->wait = W_NONE; break; }
        return 1;
    case W_TEXT:   // estado 0x1f6
        if (!snd_voice_playing()) vm->voice_done = 1;   // 0x430a30.c:494-497
        if (vm->skip) vm_text_complete(vm);
        if (vm->text_frames > 0) { vm->text_frames--; return 1; }
        vm->wait = W_NONE;
        break;
    case W_CHOICE: return 1;
    case W_TRANS:
    case W_MOVE:
        vm->wait = W_NONE;   // la instrucción vuelve a evaluarse
        break;
    case W_NONE: break;
    }
    for (int guard = 0; guard < 200000; guard++) {
        saltar_relleno(vm);
        // FUN_0042f6d0: la carga termina cuando el contador llega al de la ranura
        if (vm->replay && vm->count == vm->replay_target) { vm->replay = 0; return 1; }
        int sc = vm->scene;
        uint32_t at = vm->pc;
        int y = step(vm);
        if (vm->guia && vm->scene != sc && !vm->replay && vm->scene >= 0 && vm->scene < 4096) {
            static uint8_t entrada[4096];   // pruebas (CCRT_GUIA): cada escena del guion, la primera vez
            if (!entrada[vm->scene]) { entrada[vm->scene] = 1; fprintf(vm->guia, "entra %d\n", vm->scene); }
        }
        // DAT_0681a7f8 cuenta cada instrucción terminada (las que se reevalúan, una vez), salvo con op 82
        if ((vm->pc != at || vm->scene != sc) && !vm->nocount && !vm->nocount_once) vm->count++;
        vm->nocount_once = 0;
        if (y) return vm->wait != W_END;
        if (vm->wait != W_NONE) return vm->wait != W_END;
    }
    fprintf(stderr, "demasiadas instrucciones sin ceder (escena %d @%x)\n", vm->scene, vm->pc);
    return 1;
}

// FUN_0042f660 (tabla 0x4c7e08): avanza el guion sin esperas ni sonido hasta la escena siguiente
// (mode = 1, op 3b en 0x429ac0), la primera línea no leída (mode = 2, ops 45/46/47/85 en
// 0x42ae80/0x42b8b0/0x42c210/0x42cb20), elección, fin de capítulo o fin del guion. Deja el punto
// de guardado en vm->slot900 (DAT_067d5e90) para que el estado 0x46 lo cargue con vm_replay.
void vm_skip_jump(Vm *vm, int mode)
{
    vm->skip_jump = mode;
    vm->skip_jump_stop = 0;
    vm->skip = 1;
    vm->wait = W_NONE;
    vm->wait_frames = vm->text_frames = 0;
    vm->trans_cmd = vm->trans_active = vm->trans_t = vm->trans_n = 0;
    update_slots_finish(vm);
    for (long guard = 0; guard < 10000000; guard++) {
        saltar_relleno(vm);
        int sc = vm->scene;
        uint32_t at = vm->pc;
        int stop = step(vm);
        if ((vm->pc != at || vm->scene != sc) && !vm->nocount) vm->count++;
        if (stop || vm->skip_jump_stop || vm->wait == W_END) break;
    }
    vm->skip_jump = 0;
    vm->skip_jump_stop = 0;
    vm->skip = 0;
}

void vm_rumble_stop(Vm *vm)
{
    vm->rumble_tab = 0;
    vm->rumble_total = 0;
    vm->rumble_lo = vm->rumble_hi = 0;
}

// FUN_00413ed0 (0x413ed0.c:23-45): avanza la tabla de vibración del op 3a (entradas de 6 bytes:
// +0 = DAT_067cf900 [motor derecho/alta frec], +2 = DAT_067cf901 [motor izquierdo/baja frec],
// +4 = s16 cuadros [-1 reinicia al índice 0, 0 termina]; tope 0x384 = 900 cuadros).
void vm_rumble_step(Vm *vm)
{
    vm->rumble_hi = vm->rumble_lo = 0;
    if (!vm->rumble_tab) return;
    if (vm->sd && rd32(vm->sd + SD_VIBRATION) != 1) { vm_rumble_stop(vm); return; }
    uint32_t off = vm->rumble_tab + (uint32_t)vm->rumble_idx * 6;
    if (off + 6 > vm->dec_len) { vm_rumble_stop(vm); return; }
    const uint8_t *e = vm->dec + off;
    int16_t dur = (int16_t)rd16(e + 4);
    if (dur == -1) {
        vm->rumble_idx = 0;
        vm->rumble_cnt = 0;
    } else if (dur == 0) {
        vm->rumble_tab = 0;
    } else {
        vm->rumble_hi = e[0];   // DAT_067cf900
        vm->rumble_lo = e[2];   // DAT_067cf901
        if (++vm->rumble_cnt >= dur) {
            vm->rumble_idx++;
            vm->rumble_cnt = 0;
        }
    }
    if (++vm->rumble_total > 899) vm->rumble_tab = 0;   // 0x384 = 900 cuadros
}
