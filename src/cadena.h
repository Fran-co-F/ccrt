/* Los textos, letra por letra. El guion del original está en CP932 (Shift-JIS de Microsoft) y nada más; un mod
 * puede traer además cualquier letra de Unicode: el byte 0xFF, que no existe en CP932 ni en UTF-8, pasa de una
 * codificación a la otra (docs/mods.md). Todo texto empieza en CP932, así que los del juego quedan como estaban, y
 * los de un mod son 0xFF y después UTF-8. La marca viaja con el texto: guion, elecciones, historial, partidas.
 * Lo que recorre un texto que puede tenerla usa cad_letra; nadie más mira cuántos bytes ocupa una letra. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { CAD_MARCA = 0xff, CAD_MALA = 0xfffd };

typedef struct {
    const uint8_t *p;
    bool utf8;             // en qué codificación está p
} Cadena;

typedef struct {
    uint32_t u;            // Unicode; '\n' para %N
    const uint8_t *b;      // sus bytes
    uint8_t n;
    bool utf8;             // vino en UTF-8: se dibuja con su ancho (letras.h)
} CadLetra;

static inline Cadena cad_abrir(const char *s) { return (Cadena){(const uint8_t *)s, false}; }
bool cad_letra(Cadena *c, CadLetra *l);      // la letra siguiente; false al final
bool cad_libre(const char *s);               // ¿tiene la marca? Si no, es un texto como los del original
bool cad_salto(const uint8_t *p);            // %N o %n: cambio de renglón
size_t cad_cerrar(char *s, size_t cap);      // deja s terminado en CP932 (agrega la marca si hace falta) -> su largo
// Copia s sin partir una letra y lo deja terminado en CP932. Devuelve los bytes.
size_t cad_copiar(char *dst, size_t cap, const char *s);
size_t cad_poner(char o[4], uint32_t u);     // una letra en UTF-8

// Qué clase de letra es
bool cad_marca(uint32_t u);                  // combinante: va encima de la de antes y no avanza
bool cad_invisible(uint32_t u);              // controles y uniones: ni se dibujan ni avanzan
bool cad_ancha(uint32_t u);                  // ocupa una celda entera: ideogramas, kana, coreano
bool cad_espacio(uint32_t u);
bool cad_con_espacios(uint32_t u);           // de una escritura que separa las palabras con espacios
// ¿Se puede cortar el renglón entre a y b? (antes: la anterior a `a`, o 0). En espacios y guiones, y entre
// ideogramas y kana salvo que quede una puntuación de cierre al principio o una de apertura al final.
bool cad_corta(uint32_t antes, uint32_t a, uint32_t b);
