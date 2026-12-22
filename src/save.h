// savedata.bin, con el formato del original (FUN_004229f0 / FUN_00422840: volcado de 0x2e074 bytes de
// 0x67ec530): configuración y banderas persistentes, 100 ranuras rápidas y 100 normales de 900 bytes.
// Cada ranura es el punto de guardado de FUN_0043b780; cargar = reejecutar el guion hasta su contador.
#pragma once
#include <stdint.h>

enum { SAVE_NORMAL, SAVE_QUICK, SAVE_SLOTS = 100 };
#define SD_SIZE 0x2e074
#define SLOT_SIZE 900

// Desplazamientos en el archivo (índice de palabra de 32 bits * 4, según FUN_0043aba0)
enum {
    SD_PLAYTIME = 0x00,       // DAT_00514aa4: cuadros jugados
    SD_TEXT_SPEED = 0x08,     // DAT_069822f8
    SD_OPACITY = 0x0c,        // DAT_06981bec
    SD_VOL_VOICE = 0x54,      // DAT_06981b9c: volumen de voces (0..128, def 0x80)
    SD_VOL_BGM = 0x58,        // DAT_06981b98: volumen de música (0..128, def 0x40)
    SD_VOL_SE = 0x5c,         // DAT_06981b90: volumen de efectos (0..128, def 0x5a)
    SD_VOL_SYS = 0x60,        // DAT_06981b80: volumen de sonidos de sistema (0..128, def 0x40)
    SD_SKIP_READ = 0x64,      // DAT_06981b20: el salto del menú para en lo no leído (1)
    SD_CTRL_READ = 0x68,      // DAT_06981b1c: el salto con Ctrl para en lo no leído (1)
    SD_READ = 0xd4,           // DAT_0697fd78..0x6981ac4 (FUN_0043aba0 in_EAX + 0x35): un bit por línea leída
    SD_MOVIE_SKIP = 0xbc,     // [0x2f] DAT_0681a5a4: los videos del guion se cortan con clic (1, FUN_004037b0)
    SD_SKIP_WAIT = 0x6c,      // DAT_06981b10: pausa en modo salto
    SD_AUTO_WAIT = 0x70,      // DAT_06981b08: espera en modo automático (0..10, def 5)
    SD_VOICE_SYNC = 0x74,     // DAT_06981afc: sincronizar velocidad de texto con la voz
    SD_VIBRATION = 0x7c,      // DAT_06981af8: vibración del mando (1 = sí, FUN_00429880)
    SD_CHOICE_COLOR = 0x80,   // DAT_06981af4: teñir opciones ya elegidas (1 = sí)
    SD_AUTOSAVE = 0x88,       // DAT_06981aec: bit 0 al empezar escena (op 3b), bit 1 en las elecciones
    SD_SCENE_NAME = 0x98,     // DAT_0681a804: mostrar el nombre de la escena (op 7b)
    SD_SL_DISP = 0xa4,        // DAT_067cfbdc: vista de lista Save/Load (0 fecha, 1 escena, 2 texto)
    SD_SCREEN = 0xc0,         // [0x30] DAT_06984ca0: modo de pantalla (0 ventana, 1 pantalla completa)
    SD_SL_CONFIRM = 0xc4,     // DAT_067d6214: pedir confirmación en Save/Load (1 = sí)
    SD_JUMP_CONFIRM = 0xc8,   // DAT_067d5e8c: pedir confirmación al saltar desde el backlog (1 = sí)
    SD_EXIT_CONFIRM = 0xcc,   // [0x33] DAT_067d53fc: pedir confirmación al salir (1 = sí, FUN_00415780)
    SD_CHOICE_STOP = 0xd0,    // DAT_067d5074: parar auto/salto en elecciones (1 = sí)
    SD_TEXT_SEEN = 0x00d4,    // DAT_0697fd78: líneas de texto leídas (0x1d4c bytes, FUN_0042a7a0 / FUN_00407b10)
    SD_CHOICES_SEEN = 0x1e20, // DAT_0697fd38: opciones ya elegidas (0x40 bytes = 512 bits)
    SD_EXTRA_CHOICES = 0x1e60,// DAT_0697fce8: opciones secundarias (0x50 bytes, FUN_00407b10)
    SD_SCENES_SEEN = 0x1eb0,  // DAT_0697fca8: escenas vistas (op 3b)
    SD_FLAGS = 0x1ef0,        // DAT_0697faf8: CGs vistas y banderas del op 39 (subcomandos 4, 5, 8)
    SD_CLEARED = 0x20a0,      // DAT_0697faf0: finales vistos (bits 0..9); bit 0 desbloquea EXTRA STORY / DIARY
    SD_FLAGS2 = 0x2128,       // DAT_0697fa64: música escuchada (0x0c bytes) y op 39 subcomandos 6, 9; DAT_0697fa60 en 0x2134
    SD_QUICK = 0x2144,        // 100 ranuras (en memoria en 0x67d6218)
    SD_NORMAL = 0x180dc,      // 100 ranuras (0x680460c)
};

// Ranura (FUN_0043b780, en memoria en 0x67d5e90)
enum {
    SL_USED = 0x000,          // 1; | 0x10 guardado automático de escena, | 0x20 de elección
    SL_TIME = 0x004,          // SYSTEMTIME
    SL_PLAYTIME = 0x014,
    SL_PC = 0x018,            // instrucción (desde el principio de sn.bin descomprimido)
    SL_LAYERS = 0x020,        // 8 capas de 0x30 bytes
    SL_COUNT = 0x1d0,         // DAT_0681a7f8: instrucciones ejecutadas
    SL_CHOICES = 0x1d4,       // DAT_0681a7b8: elecciones, 4 bits cada una
    SL_UNK6E8 = 0x214,        // DAT_0681a6e8
    SL_SYSREAD = 0x264,       // DAT_0681a690: valores que leyó el op 83 (16 de 2 shorts)
    SL_SCENE = 0x2a4,         // DAT_06981b38: nombre de la escena (short)
    SL_CHECKPOINT = 0x2b0,    // DAT_0681a5b4..: copia del op 39 subcomando 20
};

#include <time.h>

// Hora actual para las fechas de guardado; CCRT_FECHA=segundos desde 1970 la fija (pruebas deterministas)
void sd_now(struct timespec *ts);
int sd_init(const char *gamedir);         // carga (o importa la del original la primera vez)
uint8_t *sd_data(void);
int sd_flush(void);                       // escribir el archivo (0 = bien)
const char *sd_path(void);

uint8_t *sd_slot(int kind, int i);
int sd_used(int kind, int i);
int sd_any(int kind);
int sd_newest(int kind);                  // FUN_0041b590: la de fecha más nueva, -1 si no hay
// Extra (-c): la más nueva entre las normales y las rápidas (las automáticas son rápidas); -1 si no hay
int sd_newest_any(int *kind);
int sd_write_slot(int kind, int i, const uint8_t *slot, uint32_t flags);
// Guardado rápido / automático: la primera libre; si están las 100 llenas se corren y va en la 99
int sd_quick(const uint8_t *slot, uint32_t flags);

static inline uint32_t sd_rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static inline void sd_wr32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
