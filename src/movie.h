// Videos de data/movie (FUN_00403880): CCOP.wmv, CCOP_B.wmv y ED.wmv (tabla 0x4cb298), WMV3 + WMA Pro en ASF.
#pragma once
#include <SDL3/SDL.h>

enum { MOVIE_DONE = 0, MOVIE_SKIPPED = 1, MOVIE_QUIT = 2, MOVIE_SIGUE = 3, MOVIE_ERROR = -1 };

typedef struct Movie Movie;

// Abre el video `index` (0 CCOP, 1 CCOP_B, 2 ED); NULL si no se puede. El original bloquea hasta que
// termina; acá se llama a movie_cuadro una vez por cuadro de la aplicación (main.c) hasta que deja de
// devolver MOVIE_SIGUE, y en ese momento lo cierra. Cada cuadro de video se dibuja en el destino actual del
// renderer y se muestra con present(). `skippable`: clic, Enter, Espacio, Esc o el mando lo cortan
// (FUN_004037b0). `fast`: sin esperar al reloj (pruebas sin ventana), un cuadro de video por llamada;
// max_frames > 0 corta después de esa cantidad de cuadros y, con shot, guarda ahí el último como BMP.
Movie *movie_abrir(SDL_Renderer *ren, const char *datadir, int index, int skippable, void (*present)(void), int fast,
                   int max_frames, const char *shot);
int movie_cuadro(Movie *m);
int movie_mostrados(const Movie *m);   // cuadros de video mostrados hasta ahora
