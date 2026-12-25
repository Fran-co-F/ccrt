// Gráficos de interfaz: hojas de texturas de sys.cpk (cada archivo es un contenedor de xtx).
#pragma once
#include <SDL3/SDL.h>
#include <stdint.h>

// D3D9 pone los centros de los píxeles en coordenadas enteras: todo queda medio píxel más abajo/derecha
// que en SDL/OpenGL (y por eso el original se ve suavizado). Lo imitamos.
#define D3D_OFS 0.5f

typedef struct {
    int n;
    SDL_Texture **tex;
    int *w, *h;
    uint8_t **px;           // RGBA, para las variantes de color (PS 13)
    SDL_Texture **dim;      // id 10000+k: luz -0.2 (FUN_0043e190, constantes en 0x4c7ad0)
    SDL_Texture **hue;      // id 20000+k: tono -155° (FUN_0043e190, constantes en 0x4c7adc)
    SDL_Texture **gray;     // id 30000+k: saturación -1, luz -0.5 (0x4c7ae8)
} Sheet;

void ui_init(SDL_Renderer *r, const char *datadir);
int sheet_load(Sheet *s, int file);              // archivo de sys.cpk
int sheet_load_sub(Sheet *s, int file, int sub); // subcontenedor anidado dentro de sys.cpk #file[sub] (p. ej. #6[0])
void sheet_free(Sheet *s);
// FUN_0043d7b0/FUN_0043e190: quad con escala y giro alrededor del centro; argb con 255 = 1 (NULL = blanco).
// id como en cc.exe: k, 20000+k (resaltado con otro tono) o 30000+k (apagado).
void sheet_quad(Sheet *s, int id, float x, float y, float scale, float ang, const uint8_t *argb);
// Extra de ccrt: un botón de otro tamaño hecho con uno del juego, para escribirle encima. Del original se usan
// la punta derecha (la izquierda, que tiene un dibujo, es la misma en espejo) y una columna sin letras, `liso`,
// que se estira en el medio.
typedef struct { float x1, y0, alto, punta, liso; } BotonCorte;
void sheet_boton(Sheet *s, int id, const BotonCorte *c, float x, float y, float w, float h);
// Rectángulo de pantalla completa (FUN_0043c500) con color y alfa 0..255
void ui_fade_rgb(uint8_t r, uint8_t g, uint8_t b, int alpha);
void ui_fade(int alpha);
void ui_rect_rgba(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
// La misma textura con otro alto (h >= 16): los 8 px de cada borde quedan como son y se estira el medio
void sheet_quad_alto(Sheet *s, int id, float x, float y, float h);
// Antes de dibujar esos vértices: si caen sobre letras, el texto nítido tiene que saberlo (nitido.h)
void ui_sobre_letras(const SDL_Vertex *v, int n);
void ui_clip(int x, int y, int w, int h);
void ui_unclip(void);
