#include "red.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#if defined(__EMSCRIPTEN__)

long long red_escuchar(int puerto) { (void)puerto; return -1; }
long long red_aceptar(long long srv) { (void)srv; return -1; }
long red_recibir(long long s, void *buf, size_t cap) { (void)s; (void)buf; (void)cap; return -1; }
int red_enviar(long long s, const void *datos, size_t n) { (void)s; (void)datos; (void)n; return -1; }
void red_cerrar(long long s) { (void)s; }
const char *red_error(void) { return "el navegador no permite abrir un servidor"; }

#else

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET Sock;
#define NADA_TODAVIA() (WSAGetLastError() == WSAEWOULDBLOCK)
#define CERRAR closesocket
#define SIN_SIGPIPE 0
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int Sock;
#define NADA_TODAVIA() (errno == EAGAIN || errno == EWOULDBLOCK)
#define CERRAR close
#ifdef MSG_NOSIGNAL
#define SIN_SIGPIPE MSG_NOSIGNAL
#else
#define SIN_SIGPIPE 0   // macOS: SO_NOSIGPIPE en cada socket (abajo)
#endif
#endif

static char err[256];

static void sin_bloquear(Sock s)
{
#ifdef _WIN32
    u_long uno = 1;
    ioctlsocket(s, FIONBIO, &uno);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
    int uno = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &uno, sizeof uno);
#endif
#endif
}

static void anotar_error(const char *que)
{
#ifdef _WIN32
    snprintf(err, sizeof err, "%s (error %d)", que, WSAGetLastError());
#else
    snprintf(err, sizeof err, "%s (%s)", que, strerror(errno));
#endif
}

long long red_escuchar(int puerto)
{
#ifdef _WIN32
    static int iniciado;
    WSADATA w;
    if (!iniciado && WSAStartup(MAKEWORD(2, 2), &w)) { anotar_error("WSAStartup"); return -1; }
    iniciado = 1;
#endif
    Sock s = socket(AF_INET, SOCK_STREAM, 0);
#ifdef _WIN32
    if (s == INVALID_SOCKET) { anotar_error("socket"); return -1; }
#else
    if (s < 0) { anotar_error("socket"); return -1; }
#endif
    int uno = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&uno, sizeof uno);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)puerto);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // solo esta máquina
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 4)) {
        anotar_error("no pude escuchar");
        CERRAR(s);
        return -1;
    }
    sin_bloquear(s);
    return (long long)s;
}

long long red_aceptar(long long srv)
{
    Sock s = accept((Sock)srv, NULL, NULL);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return -1;
#else
    if (s < 0) return -1;
#endif
    sin_bloquear(s);
    return (long long)s;
}

long red_recibir(long long s, void *buf, size_t cap)
{
    long r = (long)recv((Sock)s, buf, (int)cap, 0);
    if (r < 0) return NADA_TODAVIA() ? -2 : -1;
    return r;
}

int red_enviar(long long s, const void *datos, size_t n)
{
    const char *p = datos;
    for (int intentos = 0; n && intentos < 200;) {
        long r = (long)send((Sock)s, p, (int)n, SIN_SIGPIPE);
        if (r > 0) { p += r; n -= (size_t)r; continue; }
        if (r < 0 && !NADA_TODAVIA()) return -1;
        SDL_Delay(1);   // búfer lleno: el cliente está leyendo
        intentos++;
    }
    return n ? -1 : 0;
}

void red_cerrar(long long s)
{
    if (s >= 0) CERRAR((Sock)s);
}

const char *red_error(void) { return err; }

#endif
