/* Texto nítido (no existe en el original). El juego se dibuja en texturas de 1280x720 que pasan por el filtro
 * de escalado a la ventana; acá las letras van aparte, al tamaño real de la ventana.
 *
 * Cada textura donde se dibuja un cuadro (un «lienzo»: la escena, el cuadro, la captura de una transición, la
 * del fundido de los menús) tiene al lado una hoja del tamaño de la ventana, con sus letras y con alfa
 * premultiplicado. En la ventana se ve
 *     filtro(imagen) * (1 - alfa de la hoja) + hoja
 * El orden de siempre se respeta: lo que se dibuja encima de una letra va primero a `sobre` (1280x720) y de
 * ahí a la hoja, solo donde hay letra, y a la imagen. Los fundidos mezclan también las hojas.
 *
 * Con la opción apagada, con la ventana en 1280x720 o menos, o con un renderer sin mezclas propias (el de
 * software), nada de esto actúa: todas las funciones vuelven sin hacer nada y el dibujo es el de siempre. */
#pragma once
#include <SDL3/SDL.h>

void nitido_init(SDL_Renderer *ren);

// Empezar un cuadro en esa textura de 1280x720: la pone de destino y la limpia a negro.
void nitido_lienzo(SDL_Texture *base);
// Terminar lo que falte del lienzo actual (antes de leerlo o copiarlo).
void nitido_cerrar(void);

// Antes de dibujar letras que caen en ese rectángulo de 1280x720: cuántas veces más grande hay que dibujarlas.
// Si no actúa, 1 y el destino sigue siendo el de siempre; si no, el destino pasa a ser la hoja (coordenadas
// multiplicadas por lo que devuelve) hasta nitido_texto_fin.
float nitido_texto(float x, float y, float w, float h);
void nitido_texto_fin(void);
// Antes de dibujar cualquier otra cosa en ese rectángulo. Si tapa letras, el destino pasa a ser `sobre`.
void nitido_imagen(float x, float y, float w, float h);
// El recorte (NULL = ninguno), en coordenadas de 1280x720.
void nitido_recorte(const SDL_Rect *r);

// Las letras acompañan a la imagen cuando se copia un lienzo en otro. `pasar` se queda con la hoja de `de`.
void nitido_copiar(SDL_Texture *a, SDL_Texture *de);
void nitido_pasar(SDL_Texture *a, SDL_Texture *de);
// Fundido: en `a`, las letras de `nuevo` con `viejo` encima con ese alfa (o el del canal alfa de `mascara`).
// Va antes de mezclar las imágenes si alguna es la misma textura.
void nitido_mezclar(SDL_Texture *a, SDL_Texture *nuevo, SDL_Texture *viejo, float alfa, SDL_Texture *mascara);

// La textura con sus letras puestas, en 1280x720: `base` misma si no tiene letras aparte.
SDL_Texture *nitido_completa(SDL_Texture *base);
SDL_Surface *nitido_leer(SDL_Texture *base);   // sus píxeles
// Con la imagen ya en la ventana (destino actual = NULL): las letras encima.
void nitido_presentar(SDL_Texture *base);
