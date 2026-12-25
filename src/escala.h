/* Escalado del cuadro final (1280x720) a la ventana. No existe en el original: es una opción de ccrt.
 * Filtros: lineal (el de siempre), cercano, bicúbico (Catmull-Rom) y cualquier shader de mpv de tipo
 * fragment (formato //!HOOK, p. ej. Anime4K) que esté en una carpeta de shaders. Los que usan shaders
 * necesitan el renderer «gpu» de SDL 3.4 y libshaderc; sin eso solo hay lineal y cercano. */
#pragma once
#include <SDL3/SDL.h>

// Renderer para la ventana: prueba el «gpu» (shaders propios) y si no, el que elija SDL.
SDL_Renderer *escala_crear_renderer(SDL_Window *win);
void escala_init(SDL_Renderer *ren);
// Corre los pases del filtro sobre src (antes de pasar a la ventana) y devuelve la textura a mostrar.
SDL_Texture *escala_procesar(SDL_Renderer *ren, SDL_Texture *src);
// Dibuja lo que devolvió escala_procesar en la ventana (destino actual = NULL).
void escala_final(SDL_Renderer *ren, SDL_Texture *t);
// El aviso del cambio de filtro, si hay, encima de todo.
void escala_aviso(SDL_Renderer *ren);
// Pasa al filtro siguiente (dir 1) o anterior (-1), lo guarda en la configuración y muestra un aviso.
void escala_ciclar(int dir);

// Para la página de opciones de ccrt (propias.c): la lista, elegir sin guardar y guardar el que está en uso.
// Un shader que no se puede usar vuelve a lineal en el cuadro siguiente: mirar escala_actual().
int escala_cuantos(void);
const char *escala_nombre(int i);   // como se ve en pantalla
int escala_es_shader(int i);
int escala_actual(void);
void escala_elegir(int i);
int escala_guardar(void);           // -1 si no pudo
