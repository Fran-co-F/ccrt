/* Letras de cualquier fuente TrueType/OpenType (stb_truetype) con el aspecto de las de font48.xtx: relleno blanco,
 * contorno negro, la misma altura. Son para los textos en UTF-8 de los mods (cadena.h): cada una con su ancho.
 *
 * Una letra se busca, en orden: en la fuente del mod (font.ttf); si es ancha, en la del juego; en respaldo.ttf del
 * mod y en `fuente_respaldo` de ccrt.ini; en las del sistema, que se abren recién cuando hace falta; en la del
 * juego aunque sea angosta; y si no está en ninguna sale un cuadro.
 *
 * Las medidas van en unidades de celda: la celda de font48 tiene 48 y a escala 0.857 (el diálogo) cada una son
 * 0.857 px. Un ideograma avanza 42 (36 px) y una letra del ASCII del juego, 21. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define LETRA_LIBRE 0x40000000   // código de una letra de estas: LETRA_LIBRE | Unicode. Si no, índice en font48

typedef struct {
    int cod;                     // para dibujarla (render.c); -1 = no se ve
    float ancho;                 // lo que avanza
    float x0, y0, x1, y1;        // la tinta sin el contorno, desde la pluma y el borde de arriba de la celda
} Letra;

bool fuentes_mod(const char *ruta);          // la del mod. Los mods van antes que todo
bool fuentes_respaldo(const char *ruta);
void fuentes_letra(uint32_t u, Letra *l);    // nunca falla: a lo sumo, un cuadro
int fuentes_faltan(void);                    // letras que salieron como cuadro (pruebas)

typedef struct {
    int w, h;
    int ox, oy;                  // de la esquina de la celda (en la pluma) a la de la imagen, en píxeles
    uint8_t *rgba;               // malloc
} LetraImagen;
// La letra dibujada a `e` píxeles por unidad. false si no tiene tinta.
bool fuentes_dibujar(uint32_t u, float e, LetraImagen *im);
