#pragma once
// Dibujo: escena, texto, interfaz y presentación del cuadro (FUN_004375e0, FUN_0040e6f0, FUN_004303f0, ...)
#include <SDL3/SDL.h>
#include <stdint.h>

#include "arc.h"
#include "ui.h"
#include "vm.h"

#define SW 1280
#define SH 720

extern SDL_Renderer *ren;
extern Cpk bg_cpk;              // bg.cpk: fondos, personajes y CG
extern Sheet sys0;              // sys.cpk archivo 0: interfaz (texturas 0x67c25e0 + i*0x2c de cc.exe)
extern SDL_Texture *frame_tex;  // el cuadro se arma acá y present() lo copia a la ventana
extern float text_alpha;        // alfa de menu_text
extern int anim_clock;          // DAT_00514aa8

void pics_clear_cache(void);
void glyphs_clear_cache(void);

void draw_scene(Vm *vm);
void scene_anim_logic(Vm *vm);   // sin dibujo: solo el avance de las animaciones de las capas
void draw_frames(Vm *vm);
void draw_glyphs(Vm *vm);
void draw_cursor(Vm *vm);
void draw_slot_thumb(const uint8_t *slot, int x, int y, int w, int h);
void draw_sjis_line(const char *sjis, float x, float y, float scale, float adv, const uint8_t rgba[4]);
void draw_sjis_box(const char *sjis, float x, float y, float w, float h, float scale, float adv, float lh,
                   const uint8_t rgba[4]);
void menu_text(const char *sjis, float x, float y);

void xf_grab(void);    // capturar el cuadro para el fundido de 16 cuadros de OPTION / HELP
void present(void);

int choice_y0(int nopt);
void draw_choice(const Vm *vm, int i, int id, const uint8_t rgba[4]);   // la fila (textura id de sys0) y su texto
float choice_tam(const Choice *c);
int choice_hit(const Choice *c, float mx, float my);
