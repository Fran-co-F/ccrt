/* Salida del texto del juego (no existe en el original). Un servidor WebSocket en 127.0.0.1:<puerto>
 * (6677 por defecto, el de los texthookers) con dos canales según la ruta del pedido:
 * - «/» (cualquier otra ruta): cada línea como texto UTF-8 plano. Es lo que espera texthooker-ui
 *   (Yomitan).
 * - «/ccrt»: eventos JSON con la línea, el hablante, la voz y la escena, y pedidos de captura de
 *   pantalla y de la voz como archivo (para yomiocr y Anki). Ver docs/protocol.md.
 * Además, opcional, cada línea al portapapeles.
 * Configuración en ccrt.ini: texthooker=<puerto> (0 = apagado), portapapeles=1. */
#pragma once

#include <SDL3/SDL.h>

typedef struct {
    const char *texto;     // UTF-8, sin saltos de línea
    const char *hablante;  // UTF-8, "" si no hay
    int voz;               // id en vo.cpk, -1 sin voz
    int escena;
    const char *pagina;    // la página entera hasta acá (UTF-8, sin saltos), para la captura del historial
} TxLinea;

void texthooker_init(void);
// Atiende conexiones y pedidos; una vez por cuadro, con el cuadro ya dibujado. leer() devuelve la
// pantalla actual (1280×720, sin el filtro de escalado; la libera texthooker).
void texthooker_poll(SDL_Surface *(*leer)(void));
void texthooker_linea(const TxLinea *l);
// Para minar desde el historial: entrada(k, out) da la página actual (k = 0) y las del historial (k = 1
// la anterior...), en UTF-8 sin saltos; devuelve 0 si no hay entrada k.
void texthooker_historial(int (*entrada)(int k, TxLinea *out));
