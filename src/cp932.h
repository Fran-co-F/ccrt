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
