/* Poner letras en renglones, para los textos en UTF-8 de los mods (cadena.h) y para el diálogo con la letra
 * agrandada (letras.h). El original corta por cantidad de bytes, en cualquier letra; acá cada una ocupa lo que
 * mide, se corta entre palabras (o entre ideogramas, con las reglas de puntuación del japonés) y las marcas
 * combinantes van sobre su letra. Los textos del original a tamaño normal no pasan por acá (op_text en vm.c). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int cod;               // índice en font48 o LETRA_LIBRE | Unicode (fuentes.h); -1 = no se ve
    float x, y;            // esquina de la celda, desde la pluma de origen
    float x0, y0, x1, y1;  // la tinta con su contorno
    int n;                 // qué letra es, para que aparezcan de a una (las marcas, junto con la suya)
} Puesta;

typedef struct {
    float ancho;           // dónde se corta; <= 0: nunca
    float e;               // píxeles por unidad de celda: la escala con la que se dibuja
    float alto, sep;       // de un renglón y entre dos
    float alto_vacio;      // de un renglón que solo tiene espacios (0: el mismo)
    bool cuelga;           // un 「（《 al principio va a la izquierda del margen, como en el op 45
} Caja;

typedef struct { float x, y, alto; int n; } Pluma;   // alto: del renglón empezado, 0 si está vacío

typedef void (*Poner)(void *u, const Puesta *p);
void componer(const char *s, const Caja *c, Pluma *p, Poner poner, void *u);

int componer_contar(const char *s);                  // letras que se ven aparecer (sin marcas ni saltos)
bool componer_vacio(const char *s);                  // solo espacios y saltos
float componer_ancho(const char *s, float e);        // lo que avanza todo el texto, sin contar los saltos
