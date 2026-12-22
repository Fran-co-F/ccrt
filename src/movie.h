// Videos de data/movie (FUN_00403880): CCOP.wmv, CCOP_B.wmv y ED.wmv (tabla 0x4cb298), WMV3 + WMA Pro en ASF.
#pragma once
#include <SDL3/SDL.h>

enum { MOVIE_DONE = 0, MOVIE_SKIPPED = 1, MOVIE_QUIT = 2, MOVIE_ERROR = -1 };

// Reproduce el video `index` (0 CCOP, 1 CCOP_B, 2 ED) hasta el final, bloqueando como el original.
// Dibuja cada cuadro en el destino actual del renderer y llama a present(). `skippable`: clic, clic derecho,
// Enter, Espacio o Esc lo cortan (FUN_004037b0). `fast`: sin esperar al reloj (pruebas sin ventana);
// max_frames > 0 corta después de esa cantidad de cuadros y, con shot, guarda ahí el último como BMP.
int movie_play(SDL_Renderer *ren, const char *datadir, int index, int skippable, void (*present)(void), int fast,
               int max_frames, const char *shot);
