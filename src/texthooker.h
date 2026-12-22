/* Salida del texto del juego (no existe en el original). Un servidor WebSocket en 127.0.0.1:<puerto>
 * (6677 por defecto, el de los texthookers) con dos canales según la ruta del pedido:
 * - «/» (cualquier otra ruta): cada línea como texto UTF-8 plano. Es lo que espera texthooker-ui
 *   (Yomitan).
 * - «/ccrt»: eventos JSON con la línea, el hablante, la voz y la escena, y pedidos de captura de
 *   pantalla y de la voz como archivo (para yomiocr y Anki). Ver docs/protocolo.md.
 * Además, opcional, cada línea al portapapeles.
 * Configuración en ccrt.ini: texthooker=<puerto> (0 = apagado), portapapeles=1. */
#pragma once

typedef struct {
    const char *texto;     // UTF-8, sin saltos de línea
    const char *hablante;  // UTF-8, "" si no hay
    int voz;               // id en vo.cpk, -1 sin voz
    int escena;
} TxLinea;

void texthooker_init(void);
// Atiende conexiones y pedidos; una vez por cuadro. captura(ruta) guarda la pantalla actual en PNG.
void texthooker_poll(int (*captura)(const char *ruta));
void texthooker_linea(const TxLinea *l);
