// Máquina virtual del guion (sn.bin) de CROSS†CHANNEL FINAL COMPLETE.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>

#define VM_SLOTS 100
#define VM_TEXT_MAX 4096
#define VM_LOG 1024

// Capa de imagen: espejo de la estructura de 0x30 bytes en 0x69827f8 de cc.exe.
typedef struct {
    int16_t img;          // +0x00 imagen (ID en bg.cpk) cargada con 1a/1c
    int16_t mode;         // +0x02 0 oculta, 1 normal, 2 animada
    int16_t z;            // +0x04 prioridad: mayor = más atrás
    int16_t rot[3];       // +0x06 rotación x, y, z (4096 = vuelta, FUN_004375e0)
    int16_t x, y;         // +0x0c posición
    int16_t sx, sy;       // +0x10 escala (256 = 1)
    int16_t ox, oy;       // +0x14 origen de la rotación/escala
    int16_t px, py;       // +0x18 factor de paralaje para el temblor (256 = 1)
    int16_t anim[2];      // +0x1c animación de subimágenes: 1/2 boca, 3 parpadeo
    int16_t anim_stop[2]; // +0x20 parar la animación cuando termina la voz
    uint8_t rgba[4];      // +0x28 color (128 = 1)
    int16_t blend;        // +0x2e 1 = aditivo
    // estado del motor (no está en el guion)
    int blink[2];         // contador de parpadeo
    int moving, mv_t, mv_n;
    int fading, fd_t, fd_n;                 // op 51 (0x6982688): fundido de opacidad
    uint8_t fd_from, fd_to;
    int anim6c, a6_t, a6_ms;                // op 6c (0x69825a8): posición, rotación z, escala y alfa
    int16_t a6_fx, a6_fy, a6_tx, a6_ty;
    int16_t a6_frot, a6_trot, a6_fs, a6_ts;
    int16_t a6_fa, a6_ta, a6_curve;
    uint32_t anim_tab;    // op 24: tabla de animación (offset absoluto en el guion), 0 = ninguna
    int anim_idx, anim_cnt;
    int16_t frame;        // subimagen actual (capas en modo 2)
    int16_t mv_fx, mv_fy, mv_tx, mv_ty;
} Slot;

enum VmWait {
    W_NONE,
    W_FRAMES,         // op 3c (0x426020): el salto la corta
    W_FRAMES_NOSKIP,  // op 2f (FUN_00426000): el salto no la corta; clic corta si quedan > 2
    W_CLICK,          // op 4a: esperar clic después del texto
    W_TEXT,        // estado 0x1f6: el texto está apareciendo
    W_TRANS,       // op 2e: esperar la transición
    W_CHOICE,      // ops 31/32/54
    W_MOVE,        // op 43
    W_END,
};

typedef struct {
    int nopt;
    int flags;              // DAT_06981dd4 (banderas de cancelación)
    int index[16];          // índice original de cada opción visible
    uint16_t seen_id[16];   // +0..1 de la entrada (0xffff = sin bit de vista)
    uint32_t jump_off[16];  // +4..7 de la entrada (0 = seguir tras el op)
    char sjis[16][1024];    // Shift-JIS original para dibujar y guardar en log (255 bytes, como el original), o con UTF-8
    char text[16][1024];    // UTF-8
    int result_var;
    int selected;
} Choice;

// Ventana de texto: espejo de los bloques de 12 bytes en 0x6982230 (principal), 0x6982218 (13, nombre),
// 0x6982224 (0x46) y 0x698220c (0x47), más el rectángulo de texto (op 68) y la pluma (0x69822d0...).
typedef struct {
    uint8_t visible;         // op 4f
    uint8_t style;           // op 6e: marco 0 caja ADV (69+70), 1 placa de nombre (71+72), 2 (73), 3 (83)
    int16_t layer;
    int16_t x, y;            // op 4c
    uint8_t argb[4];         // color del marco (128 = 1)
    int16_t rx, ry, rw, rh;  // op 68: rectángulo del texto, relativo a x, y
    int pen_x, pen_y, line_h;
    float sx, sy;            // tamaño de letra (1 = normal)
    char log[VM_TEXT_MAX];   // texto en Shift-JIS para el historial (%N = salto), o con UTF-8 (cadena.h)
} Window;

// Los textos de la página de una ventana, para volver a componerla (pagina.h)
#define PAG_BYTES 8192
#define PAG_TEXTOS 128
typedef struct {
    char txt[PAG_BYTES];
    int n;
    struct { uint16_t ini; uint8_t op; int16_t por_letra; } t[PAG_TEXTOS];
    int nt;
    int utf8;                // alguno tiene letras en UTF-8
    int sucia;               // falta componerla
    int pedido;              // letras_tam() con el que está compuesta
    float tam;               // el tamaño que le tocó (1 = el del original)
    int dy;                  // cuánto se corrió para arriba, en píxeles
    int hecha;               // ya se eligió tam: a mitad de página no vuelve a crecer
} Pagina;

// Carácter en pantalla (FUN_0040d3a0: lista de 0x28 bytes en 0x500a58).
typedef struct {
    int32_t code;            // índice en font48.xtx, o LETRA_LIBRE | Unicode (fuentes.h)
    float x, y;              // enteros en los textos del original
    int16_t delay;           // cuadros antes de aparecer
    int16_t alpha;           // 0..128, sube 4 por cuadro
    uint8_t state;           // 0 visible, 1 apareciendo, 3 oculto
    uint8_t win;
    float scale;
} VmGlyph;
#define VM_GLYPHS 2048

// Entrada del historial de texto (0x681b880 en cc.exe, stride 0x584)
typedef struct {
    int type;                       // 1 normal/nombre, 2 con voz, 10 elección, 0x14 escena (op 3b)
    int voice;                      // ID de voz en voice.cpk, -1 ninguna
    int scene_title;                // índice de escena (0x4c82c8), -1 ninguno
    int has_slot;                   // 1 = slot900 válido para salto/miniatura
    char sjis[2048];                // texto original en Shift-JIS (%N = salto; 511 bytes), o con UTF-8 (cadena.h)
    uint8_t slot900[900];           // punto de guardado de esta línea (FUN_0042cfc0)
} VmLog;

#define VM_SLOT_SIZE 900   // ranura de savedata.bin (FUN_0043b780)

typedef struct {
    // guion
    uint8_t *dec;
    size_t dec_len;
    int nscenes;
    uint32_t *scene_off, *scene_len;
    int scene;
    uint32_t pc;
    uint8_t *cover;          // pruebas (CCRT_COVER): 1 por cada byte de sn.bin donde empezó una instrucción
    struct { int scene; uint32_t pc; } stack[64];
    int sp;
    // variables: bits 0..127 y palabras 128..255
    uint32_t flags[4];
    int16_t words[256];

    Slot slot[VM_SLOTS];
    Window win[4];           // 0 = principal, 1 = nombre (13), 2 = 0x46, 3 = 0x47
    Pagina pag[4];           // extra: lo escrito en cada una
    VmGlyph glyph[VM_GLYPHS];
    int nglyph;
    int text_frames;         // DAT_06982518: cuadros que faltan para que termine de aparecer el texto
    int text_speed;          // DAT_069822f8: cuadros por carácter (4)
    int win_opacity;         // DAT_06981bec: alfa de los marcos de ventana (0x60 de 0x80)
    int voice_sync;          // DAT_06981afc: repartir los caracteres a lo largo de la voz (1)
    int voice_frames;        // DAT_06981b00: duración de la voz en cuadros, -1 sin voz
    int cursor_mode;         // op 69 (DAT_06981ad0): 1 abajo a la derecha, 2 después del texto principal
    int cursor_t;            // DAT_069822ec: animación de aparición del cursor (0..128)
    // historial (FUN_0042cf60 / op 6a / op 49 / op 3b)
    VmLog *log;
    int log_n, log_head;

    enum VmWait wait;
    int wait_frames;
    Choice choice;

    // transición de pantalla (ops 2d/2e, FUN_0040c9f0)
    int trans_cmd;           // 0 nada, -1 descongelar (modo 0), 2..7 modo de op 2d pendiente
    int trans_active, trans_t, trans_n, trans_effect;

    int start_mode;          // op 83 selector 3: 0 = partida nueva
    int scene_title;         // op 3b (DAT_06981b38): nombre de la escena para el menú, -1 ninguno

    // Lo que guarda una ranura y permite cargarla reejecutando el guion (FUN_0042f6d0)
    uint8_t *sd;             // savedata.bin: configuración y banderas persistentes
    uint32_t count;          // DAT_0681a7f8: instrucciones terminadas
    int nocount;             // DAT_0681a7fc: op 82 (no contar)
    int nocount_once;        // no contar la instrucción actual (op 39 subcomando 21)
    uint32_t chist[16];      // DAT_0681a7b8: elecciones (4 bits cada una)
    uint32_t chist_n;        // DAT_0681a7b4
    uint32_t unk6e8[20];     // DAT_0681a6e8 (se guarda y se restaura tal cual)
    int16_t shist[16][2];    // DAT_0681a690: (selector, valor) de cada op 83
    int shist_n;             // DAT_0681a688
    uint32_t checkpoint[1 + 16 + 20 + 16];   // DAT_0681a5b4..: op 39 subcomandos 20/21
    uint8_t order[8];        // DAT_06982748: capas por orden de carga (op 1a, la última primero)
    int16_t fx[4][4];        // DAT_0698256c: efectos de partículas del op 34 (tipo, capa, parámetro, cantidad)
    int fx_new;              // canales que el op 34 acaba de poner (los de un solo disparo actúan ahí)
    uint32_t sysflags;       // DAT_0681a6d0: op 39 subcomando 25 (0x20 = sin guardado automático)
    uint8_t slot900[VM_SLOT_SIZE];   // DAT_067d5e90: último punto de guardado
    int slot_ok;
    int replay;              // cargando: reejecutar hasta count == replay_target
    uint32_t replay_target;
    int skip_jump;           // FUN_0042f660 (tabla 0x4c7e08): _DAT_067d05e4 (1 escena, 2 no leído)
    int skip_jump_stop;      // DAT_06982a18 dentro de FUN_0042f660
    uint32_t playtime;       // DAT_00514aa4 (cuadros)
    int autosave;            // banderas de un guardado automático pendiente (0x10 escena, 0x20 elección)
    uint8_t autosave_slot[VM_SLOT_SIZE];   // la ranura de ese momento (el original la copia ahí mismo)
    int name_t, name_n;      // op 7b (DAT_06981f80/f84): nombre de la escena arriba a la izquierda
    int chapter_end;         // op 39 subcomando 26: fin de capítulo de EXTRA STORY / DIARY (estados 0x98 y 0x39)
    int game_end;            // op 00 (FUN_00423980): estado 0x97, fin de la partida
    int movie;               // op 39 subcomando 2: 1 + video pedido (FUN_00403880), lo reproduce main
    int stop_skip;           // op 39 subcomandos 3/26: apagar auto y salto
    int sd_dirty;            // cambió una bandera persistente: escribir savedata.bin
    int skip;                // Ctrl: saltear
    int voice_id;
    int voice_done;   // DAT_069825a4: la voz terminó (apaga las animaciones de boca con anim_stop 1)
    // Sonido del guion (0x6981b28..0x6981b98): pista e id en bucle, volumen del guion 0..100 y su fundido
    // (desde, hasta, cuadros que quedan, total). FUN_0042f990 corta pistas y fundidos pero no los volúmenes;
    // los vuelve a 100 FUN_00423130 (al arrancar) y FUN_0040eeb0 / 40f540 (al salir del juego)
    struct {
        int bgm, bgm_vol, bgm_from, bgm_to, bgm_left, bgm_total;           // b34, b94, b7c, b78, b70, b74
        int se_loop[3], se_vol[3], se_from[3], se_to[3], se_left[3], se_total[3];   // b28, b84, b64, b58, b40, b4c
    } son;
    // líneas leídas (DAT_0697fd78 = savedata.bin + SD_READ, FUN_0042a7a0)
    int *line_base;          // FUN_00423070: primera línea de cada escena (campo +0 de la tabla al final de sn.bin)
    int skip_ro;             // lo pone main: el salto actual para en lo no leído (DAT_06981b20 / b1c)
    // vibración de joystick (op 3a = FUN_00429880, reproducción por cuadro = FUN_00413ed0)
    uint32_t rumble_tab;     // DAT_067cf428: offset absoluto en dec (0 = apagada)
    int rumble_idx;          // DAT_067cf408: entrada actual (6 bytes por entrada)
    int rumble_cnt;          // DAT_067cf418: cuadros en la entrada actual
    int rumble_total;        // DAT_067cf3f8: cuadros transcurridos (máximo 0x384 = 900)
    uint8_t rumble_hi;       // DAT_067cf900: motor de alta frecuencia / derecho
    uint8_t rumble_lo;       // DAT_067cf901: motor de baja frecuencia / izquierdo
    int verbose;
    FILE *guia;              // pruebas (CCRT_GUIA): elecciones con su texto y finales marcados
    uint8_t unknown_seen[256];
} Vm;

int vm_load(Vm *vm, const char *sn_bin_path);
void vm_start(Vm *vm, int scene, int entry);
// Ejecuta hasta ceder el cuadro. Devuelve 0 si el guion terminó.
int vm_run_frame(Vm *vm);
void vm_click(Vm *vm);                 // avanzar texto
void vm_text_complete(Vm *vm);         // clic mientras aparece el texto
void vm_update_glyphs(Vm *vm);         // un cuadro de la aparición de los caracteres
void vm_choose(Vm *vm, int option);
// Pruebas (comparación con el original): estado en el formato de la memoria de cc.exe, VM_STATE_SIZE bytes:
//   +0x000 posición en sn.bin (DAT_06982b78 - 0xc14b20)      +0x004 capas 0..7 (0x69827f8, 8 x 0x30)
//   +0x184 banderas $00..$7f (0x6982b28, 16 bytes)           +0x194 palabras $80..$ff (0x6982a28, 256 bytes)
//   +0x294 punto de guardado (0x67d5e90, 900 bytes)
#define VM_STATE_SIZE 0x618
// Sonido en el formato de 0x6981b28..0x6981ba0 de cc.exe (0x78 bytes; los volúmenes de configuración
// b80/b90/b98/b9c salen de savedata.bin)
#define VM_SOUND_SIZE 0x78
void vm_dump_state(Vm *vm, uint8_t *out);
void vm_dump_sound(Vm *vm, uint8_t *out);
// FUN_0040eeb0 / 40f540 / 423130: volúmenes del guion en 100
void vm_sound_defaults(Vm *vm);
int vm_choice_seen(const Vm *vm, int option);   // 1 si esa opción ya fue elegida antes (DAT_0697fd38)
int16_t vm_get(Vm *vm, int var);
// Índice en font48.xtx del carácter Shift-JIS en p (len = 1 o 2 bytes)
uint16_t vm_glyph_code(const uint8_t *p, int *len);
// FUN_0042f990: estado de partida nueva (conserva el guion, el historial y savedata)
void vm_reset(Vm *vm);
// FUN_0042f6d0: cargar una ranura reejecutando el guion desde el principio. 0 = bien.
int vm_replay(Vm *vm, const uint8_t *slot);
// FUN_0042f660 (tabla 0x4c7e08): avanzar hasta la escena siguiente (1) o primera línea no leída (2)
void vm_skip_jump(Vm *vm, int mode);
// FUN_00413ed0: un cuadro de la tabla de vibración del op 3a; vm_rumble_stop corta la vibración
void vm_rumble_step(Vm *vm);
void vm_rumble_stop(Vm *vm);
void vm_set(Vm *vm, int var, int16_t v);

// Para pagina.c: el renglonado del original (ops 45, 85 y 47) de un texto en Shift-JIS; mueve la pluma de win y
// devuelve los cuadros que tarda en aparecer (`per` por letra).
typedef void (*VmPonerCelda)(void *u, const uint8_t *p, int x, int y, int delay, int fade);
int vm_renglones(Window *win, const uint8_t *s, int op, int per, VmPonerCelda poner, void *u);
void vm_salto(Window *win);   // op 48
// Lo que el guion todavía va a escribir en la ventana wi antes de borrarla, leído desde acá sin ejecutarlo.
// En una elección o una condición sigue todas las ramas, y llama a `camino` con los textos de cada una (s = "" con
// op 48). Para donde se borra la página o cambia la ventana.
typedef struct { int op; const char *s; } VmTexto;
typedef void (*VmCamino)(void *u, const VmTexto *t, int n);
void vm_adelante(Vm *vm, int wi, VmCamino camino, void *u);

// Shift-JIS del guion -> UTF-8 (%N = salto de línea)
void vm_sjis_to_utf8(const char *in, char *out, size_t outsz);
