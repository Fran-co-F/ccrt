// CP932 (Shift-JIS de Microsoft, el del juego) <-> Unicode con tabla propia (src/cp932_tabla.h), para no
// depender de iconv, que no existe en Windows ni en todos los Android.
#pragma once
#include <stddef.h>
#include <stdint.h>

// El carácter que empieza en s (n bytes disponibles): su Unicode, y en *largo cuántos bytes usa (1 o 2).
// -1 si no es válido (como iconv: el que llama saltea un byte).
long cp932_a_unicode(const unsigned char *s, size_t n, int *largo);
// El código de dos bytes (alto << 8 | bajo) de ese carácter, o -1 si no tiene uno de dos bytes.
int cp932_desde_unicode(uint32_t cp);
// Gaiji de un mod (gaiji.txt, tools/ccscript.py): el código de usuario 0xF040-0xF9FC, o el de un byte
// 0xA1-0xDF (katakana de medio ancho que el guion no usa: caracteres angostos), es ese carácter.
// cp932_a_unicode lo devuelve en vez del de uso privado (U+E000...), así el historial y el texthooker lo
// muestran bien. u = 0 lo saca.
void cp932_gaiji(int codigo, uint32_t u);
uint32_t cp932_gaiji_de(int codigo);   // 0 si no hay
