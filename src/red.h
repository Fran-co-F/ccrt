// Sockets TCP para el servidor del texthooker: POSIX (Linux, macOS, Android), Winsock (Windows); en el
// navegador no hay servidores, así que red_escuchar falla y el texthooker queda apagado.
#pragma once
#include <stddef.h>

// Escucha en 127.0.0.1:puerto, sin bloquear. El socket, o -1 (el motivo en red_error()).
long long red_escuchar(int puerto);
// Una conexión pendiente (ya sin bloquear), o -1 si no hay.
long long red_aceptar(long long srv);
// Bytes recibidos; 0 si la otra punta cerró; -1 error; -2 si no llegó nada todavía.
long red_recibir(long long s, void *buf, size_t cap);
// Manda todo (reintenta un momento si el búfer del sistema está lleno). 0 si salió.
int red_enviar(long long s, const void *datos, size_t n);
void red_cerrar(long long s);
const char *red_error(void);
