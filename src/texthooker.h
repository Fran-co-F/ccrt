/* Salida del texto del juego (no existe en el original). Un servidor WebSocket en 127.0.0.1:<puerto>
 * (6677 por defecto, el de los texthookers) con dos canales según la ruta del pedido:
 * - «/» (cualquier otra ruta): cada línea como texto UTF-8 plano. Es lo que espera texthooker-ui
 *   (Yomitan).
 * - «/ccrt»: eventos JSON con la línea, el hablante, la voz y la escena, y pedidos de captura de
 *   pantalla y de la voz como archivo (para yomiocr y Anki). Ver docs/protocol.md.
 * Además, opcional, cada línea al portapapeles.
 * Configuración en ccrt.ini: texthooker=<puerto> (0 = apagado; con «-» adelante también, y queda guardado el
 * puerto para volver a prenderlo), portapapeles=1, capturas_historial=<cuántas>. */
#pragma once

#include <SDL3/SDL.h>

typedef struct {
    const char *texto;     // UTF-8, sin saltos de línea
    const char *hablante;  // UTF-8, "" si no hay
    int voz;               // id en vo.cpk, -1 sin voz
    int escena;
    const char *pagina;    // la página entera hasta acá (UTF-8, sin saltos), para la captura del historial
} TxLinea;

#define TX_PUERTO 6677

void texthooker_init(void);
// Lo mismo que init con el juego andando, después de cambiar ccrt.ini: abre, cierra o cambia de puerto (los
// conectados se cortan) y ajusta las capturas guardadas. -1 si no pudo abrir el puerto.
int texthooker_aplicar(void);
int texthooker_puerto(void);   // el que está abierto, 0 si está apagado
// Atiende conexiones y pedidos; una vez por cuadro, con el cuadro ya dibujado. leer() devuelve la
// pantalla actual (1280×720, sin el filtro de escalado; la libera texthooker).
void texthooker_poll(SDL_Surface *(*leer)(void));
void texthooker_linea(const TxLinea *l);
// Para minar desde el historial: entrada(k, out) da la página actual (k = 0) y las del historial (k = 1
// la anterior...), en UTF-8 sin saltos; devuelve 0 si no hay entrada k.
void texthooker_historial(int (*entrada)(int k, TxLinea *out));
