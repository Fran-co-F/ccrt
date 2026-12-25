// Servicios del sistema que SDL no da igual en todas partes (Linux, Windows, macOS, Android, navegador).
// El resto del código no usa nada de POSIX ni de Win32 directamente: pasa por acá, por red.h o por SDL.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <time.h>

// Archivos del juego, solo lectura y por posición (64 bits: bg.cpk pasa los 2 GB en Windows). En el
// navegador, las rutas bajo /juego/ son los archivos que eligió el usuario y se leen de a pedazos (con
// Asyncify, sin cargarlos enteros); lo demás, del sistema de archivos de Emscripten.
typedef struct PlatArchivo PlatArchivo;
PlatArchivo *plat_abrir(const char *ruta);   // NULL si no existe
int64_t plat_tam(const PlatArchivo *f);
size_t plat_leer(PlatArchivo *f, int64_t pos, void *buf, size_t n);   // bytes leídos
void plat_cerrar(PlatArchivo *a);
// ¿Existe ese archivo? (en el navegador, también los de la carpeta elegida)
int plat_existe(const char *ruta);
// Navegador: tamaño (píxeles CSS) que la página le da al canvas; 0 en las demás plataformas
int plat_lienzo(int *w, int *h);
// Los archivos debajo de dir, con rutas relativas a dir y «/», recursivo y sin las carpetas. En el
// navegador, los de Module.ccrtArchivos con ese prefijo, si los hay. Liberar con SDL_free. NULL si nada.
char **plat_listar(const char *dir, int *n);

// Carpetas con las fuentes del sistema, de 0 en adelante; NULL al final (y en el navegador, que no las da)
const char *plat_fuentes(int i);

// Carpeta de configuración (con «/» al final): $XDG_CONFIG_HOME/ccrt/ o ~/.config/ccrt/ en Linux; la de
// datos de SDL (SDL_GetPrefPath) en los demás. Se crea si falta.
const char *plat_dir_config(void);
// Carpeta de datos (partidas, mods del usuario), con «/» al final: la de SDL (SDL_GetPrefPath); en el
// navegador, /ccrt/, guardada en IndexedDB (web/ccrt.js). Se crea si falta.
const char *plat_dir_datos(void);
// Después de escribir partidas o configuración: en el navegador las pasa a IndexedDB; en el resto, nada.
void plat_persistir(void);
// Línea nueva del juego en UTF-8: en el navegador se agrega a un elemento del HTML para que Yomitan la
// lea, como en un texthooker (no hay servidor WebSocket); en el resto, nada.
void plat_texto_linea(const char *utf8);
// Carpeta para archivos de paso (capturas y voces para Anki), con «/» al final: $XDG_RUNTIME_DIR/ccrt/ si
// existe; si no, la de datos de SDL + tmp/. Se crea si falta.
const char *plat_dir_temp(void);
// Carpeta del juego cuando no se da en la línea de comandos ni en CCRT_GAME: en Android, «juego» dentro
// de la carpeta externa de la app (Android/data/<paquete>/files/juego, se copia ahí con adb o el
// explorador de archivos). NULL en las demás.
const char *plat_dir_juego(void);
// Android con acceso a todos los archivos: <almacenamiento compartido>/ccrt/ (juego/ y partidas/, visibles
// por USB y para Syncthing). En el resto, o sin permiso, NULL.
const char *plat_dir_compartida(void);
// La ruta con los symlinks resueltos (si existe; si no, la misma), para escribir a través de un link en vez
// de reemplazarlo al renombrar. En Windows y el navegador, la misma.
void plat_ruta_real(const char *ruta, char *out, size_t cap);
// La carpeta del juego a partir de lo que devolvió el diálogo de elegir_juego (main.c): en el escritorio
// la carpeta elegida; en Android un archivo (content://com.android.externalstorage.documents/document/
// primary%3A...) que se pasa a ruta (/storage/emulated/0/...) y se sube hasta la carpeta que tiene data/.
// Si eligieron data/ (o un archivo de data/), la de arriba.
void plat_juego_de_dialogo(const char *r, char *out, size_t cap);
// Android: si no hay acceso a la carpeta compartida, preguntar una vez si se lo pide (ccrt.ini:
// archivos_compartidos = no después de «Not now»)
void plat_pedir_archivos(void);
// Argumentos cuando el programa arranca sin ninguno: los de args.txt al lado de la carpeta del juego de
// plat_dir_juego en Android (Android/data/<paquete>/files/args.txt); en el escritorio, dentro de la carpeta
// del juego (al lado del ejecutable copiado ahí). Separados por espacios. Devuelve
// cuántos dejó en out (memoria propia, no liberar); 0 si no hay.
int plat_args(char **out, int max);
// Hora del sistema (UTC), como clock_gettime(CLOCK_REALTIME)
void plat_ahora(struct timespec *ts);
// Fecha y hora local de t, como localtime_r
void plat_hora_local(time_t t, struct tm *tm);
