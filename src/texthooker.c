#define _GNU_SOURCE   // strcasestr
#include "texthooker.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "snd.h"

#ifndef _WIN32
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <libavutil/base64.h>
#include <libavutil/mem.h>
#include <libavutil/sha.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_CLIENTES 8
#define PROTOCOLO 1

typedef struct {
    int fd;
    int listo;          // ya respondió el handshake
    int json;           // canal «/ccrt»
    uint8_t buf[8192];  // pedido HTTP o cuadros recibidos a medio llegar
    int n;
} Cliente;

static int srv = -1, portapapeles;
static Cliente cli[MAX_CLIENTES];
static char dir_archivos[512];   // capturas y voces para Anki
static int n_captura;
static char ultima[8192];        // último evento de línea (JSON), para «pedir: linea»
static long n_lineas;

static void cerrar(Cliente *c)
{
    if (c->fd >= 0) close(c->fd);
    c->fd = -1;
    c->listo = c->json = c->n = 0;
}

void texthooker_init(void)
{
    for (int i = 0; i < MAX_CLIENTES; i++) cli[i].fd = -1;
    portapapeles = conf_get_int("portapapeles", 0);
    int puerto = conf_get_int("texthooker", 6677);
    // Pruebas sin ventana: apagado (no ocupar el puerto del que está jugando) salvo que se pida
    const char *vd = SDL_GetCurrentVideoDriver();
    if (vd && !strcmp(vd, "offscreen")) puerto = 0;
    if (getenv("CCRT_TEXTHOOKER")) puerto = atoi(getenv("CCRT_TEXTHOOKER"));
    if (puerto <= 0) return;
    srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) return;
    int uno = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &uno, sizeof uno);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)puerto);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // solo esta máquina
    if (bind(srv, (struct sockaddr *)&a, sizeof a) || listen(srv, 4)) {
        fprintf(stderr, "texthooker: no pude abrir 127.0.0.1:%d (%s)\n", puerto, strerror(errno));
        close(srv);
        srv = -1;
        return;
    }
    fcntl(srv, F_SETFL, O_NONBLOCK);
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && *rt) snprintf(dir_archivos, sizeof dir_archivos, "%s/ccrt", rt);
    else snprintf(dir_archivos, sizeof dir_archivos, "/tmp/ccrt-%d", (int)getuid());
    mkdir(dir_archivos, 0700);
    fprintf(stderr, "texthooker: ws://127.0.0.1:%d (texto) y ws://127.0.0.1:%d/ccrt (JSON)\n", puerto, puerto);
}

static void enviar(Cliente *c, const char *s)
{
    size_t n = strlen(s);
    uint8_t h[10];
    size_t hn = 0;
    h[hn++] = 0x81;   // FIN + texto
    if (n < 126) h[hn++] = (uint8_t)n;
    else if (n < 65536) { h[hn++] = 126; h[hn++] = (uint8_t)(n >> 8); h[hn++] = (uint8_t)n; }
    else return;
    if (send(c->fd, h, hn, MSG_NOSIGNAL) != (ssize_t)hn || send(c->fd, s, n, MSG_NOSIGNAL) != (ssize_t)n)
        cerrar(c);
}

// Cadena JSON con comillas y escapes
static void json_str(char *o, size_t cap, const char *s)
{
    size_t j = 0;
    if (cap < 3) return;
    o[j++] = '"';
    for (; s && *s && j + 8 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { o[j++] = '\\'; o[j++] = (char)c; }
        else if (c < 0x20) j += (size_t)snprintf(o + j, cap - j, "\\u%04x", c);
        else o[j++] = (char)c;
    }
    o[j++] = '"';
    o[j] = 0;
}

// RFC 6455 §4.2.2: Sec-WebSocket-Accept = base64(SHA-1(clave + GUID))
static int responder(Cliente *c)
{
    char *req = (char *)c->buf;
    req[c->n] = 0;
    const char *k = strcasestr(req, "Sec-WebSocket-Key:");
    if (!k) return -1;
    k += 18;
    while (*k == ' ') k++;
    char clave[160];
    int l = 0;
    while (k[l] && k[l] != '\r' && k[l] != '\n' && l < 100) { clave[l] = k[l]; l++; }
    clave[l] = 0;
    strcat(clave, "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
    struct AVSHA *sha = av_sha_alloc();
    if (!sha) return -1;
    uint8_t dig[20];
    av_sha_init(sha, 160);
    av_sha_update(sha, (const uint8_t *)clave, (unsigned)strlen(clave));
    av_sha_final(sha, dig);
    av_free(sha);
    char acc[64], r[256];
    av_base64_encode(acc, sizeof acc, dig, sizeof dig);
    int n = snprintf(r, sizeof r,
                     "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Accept: %s\r\n\r\n", acc);
    if (send(c->fd, r, (size_t)n, MSG_NOSIGNAL) != n) return -1;
    c->json = !strncmp(req, "GET /ccrt", 9) && (req[9] == ' ' || req[9] == '?' || req[9] == '/');
    if (c->json) {
        char hola[160];
        snprintf(hola, sizeof hola, "{\"tipo\":\"hola\",\"protocolo\":%d,\"juego\":\"CROSS CHANNEL\"}", PROTOCOLO);
        enviar(c, hola);
        if (ultima[0] && c->fd >= 0) enviar(c, ultima);
    }
    return c->fd >= 0 ? 0 : -1;
}

// Número que sigue a "clave": en un JSON simple (sin anidar); def si no está
static long json_num(const char *s, const char *clave, long def)
{
    char k[64];
    snprintf(k, sizeof k, "\"%s\"", clave);
    const char *p = strstr(s, k);
    if (!p) return def;
    p = strchr(p + strlen(k), ':');
    return p ? strtol(p + 1, NULL, 10) : def;
}

// Un pedido del canal JSON: {"pedir":"captura"}, {"pedir":"voz","id":N}, {"pedir":"linea"}
static void atender(Cliente *c, const char *msg, int (*captura)(const char *))
{
    char r[1400], ruta[1024], q[1100];
    long ref = json_num(msg, "ref", -1);   // eco opcional para emparejar respuestas
    char eco[32] = "";
    if (ref >= 0) snprintf(eco, sizeof eco, ",\"ref\":%ld", ref);
    if (strstr(msg, "\"captura\"")) {
        snprintf(ruta, sizeof ruta, "%s/captura-%d.png", dir_archivos, n_captura++ % 8);
        if (captura && !captura(ruta)) {
            json_str(q, sizeof q, ruta);
            snprintf(r, sizeof r, "{\"tipo\":\"captura\",\"ruta\":%s,\"ancho\":1280,\"alto\":720%s}", q, eco);
        } else snprintf(r, sizeof r, "{\"tipo\":\"error\",\"pedido\":\"captura\"%s}", eco);
    } else if (strstr(msg, "\"voz\"")) {
        long id = json_num(msg, "id", -1);
        snprintf(ruta, sizeof ruta, "%s/voz-%ld.wav", dir_archivos, id);
        if (id >= 0 && !snd_voice_wav((int)id, ruta)) {
            json_str(q, sizeof q, ruta);
            snprintf(r, sizeof r, "{\"tipo\":\"voz\",\"id\":%ld,\"ruta\":%s%s}", id, q, eco);
        } else snprintf(r, sizeof r, "{\"tipo\":\"error\",\"pedido\":\"voz\",\"id\":%ld%s}", id, eco);
    } else if (strstr(msg, "\"linea\"")) {
        if (ultima[0]) { enviar(c, ultima); return; }
        snprintf(r, sizeof r, "{\"tipo\":\"error\",\"pedido\":\"linea\"%s}", eco);
    } else snprintf(r, sizeof r, "{\"tipo\":\"error\",\"pedido\":\"desconocido\"%s}", eco);
    enviar(c, r);
}

// Procesa los cuadros completos del buffer (los del cliente vienen enmascarados, RFC 6455 §5.3)
static void leer_cuadros(Cliente *c, int (*captura)(const char *))
{
    for (;;) {
        if (c->n < 2) return;
        uint8_t *b = c->buf;
        int op = b[0] & 0x0f, enm = b[1] & 0x80;
        size_t len = b[1] & 0x7f, o = 2;
        if (len == 126) {
            if (c->n < 4) return;
            len = (size_t)b[2] << 8 | b[3];
            o = 4;
        } else if (len == 127) { cerrar(c); return; }   // nadie manda pedidos tan largos
        size_t total = o + (enm ? 4 : 0) + len;
        if (total > sizeof c->buf - 1) { cerrar(c); return; }
        if ((size_t)c->n < total) return;
        uint8_t *m = b + o, *d = m + (enm ? 4 : 0);
        if (enm)
            for (size_t i = 0; i < len; i++) d[i] ^= m[i & 3];
        if (op == 0x8) { cerrar(c); return; }
        if (op == 0x9 && len < 126) {   // ping -> pong con lo mismo
            uint8_t h[2] = {0x8a, (uint8_t)len};
            send(c->fd, h, 2, MSG_NOSIGNAL);
            send(c->fd, d, len, MSG_NOSIGNAL);
        } else if (op == 0x1 && c->json) {
            char msg[2048];
            snprintf(msg, sizeof msg, "%.*s", (int)(len < sizeof msg - 1 ? len : sizeof msg - 1), (char *)d);
            atender(c, msg, captura);
            if (c->fd < 0) return;
        }
        memmove(c->buf, c->buf + total, (size_t)c->n - total);
        c->n -= (int)total;
    }
}

void texthooker_poll(int (*captura)(const char *ruta))
{
    if (srv < 0) return;
    int fd;
    while ((fd = accept(srv, NULL, NULL)) >= 0) {
        fcntl(fd, F_SETFL, O_NONBLOCK);
        int i;
        for (i = 0; i < MAX_CLIENTES && cli[i].fd >= 0; i++) {}
        if (i == MAX_CLIENTES) { close(fd); continue; }
        cli[i].fd = fd;
        cli[i].listo = cli[i].json = cli[i].n = 0;
    }
    for (int i = 0; i < MAX_CLIENTES; i++) {
        Cliente *c = &cli[i];
        if (c->fd < 0) continue;
        ssize_t r = recv(c->fd, c->buf + c->n, sizeof c->buf - 1 - (size_t)c->n, 0);
        if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) { cerrar(c); continue; }
        if (r > 0) c->n += (int)r;
        if (!c->listo) {
            c->buf[c->n] = 0;
            char *fin = strstr((char *)c->buf, "\r\n\r\n");
            if (fin) {
                int usado = (int)(fin + 4 - (char *)c->buf);
                if (responder(c)) { cerrar(c); continue; }
                c->listo = 1;
                memmove(c->buf, c->buf + usado, (size_t)(c->n - usado));
                c->n -= usado;
            } else if (c->n >= (int)sizeof c->buf - 1) { cerrar(c); continue; }
        }
        if (c->listo) leer_cuadros(c, captura);
        if (c->fd >= 0 && c->n >= (int)sizeof c->buf - 1) cerrar(c);
    }
}

void texthooker_linea(const TxLinea *l)
{
    if (!l || !l->texto || !*l->texto) return;
    if (portapapeles) SDL_SetClipboardText(l->texto);
    if (srv < 0) return;
    char t[4096], h[512];
    json_str(t, sizeof t, l->texto);
    json_str(h, sizeof h, l->hablante ? l->hablante : "");
    snprintf(ultima, sizeof ultima, "{\"tipo\":\"linea\",\"n\":%ld,\"texto\":%s,\"hablante\":%s,\"voz\":%d,\"escena\":%d}",
             ++n_lineas, t, h, l->voz, l->escena);
    for (int i = 0; i < MAX_CLIENTES; i++) {
        Cliente *c = &cli[i];
        if (c->fd >= 0 && c->listo) enviar(c, c->json ? ultima : l->texto);
    }
}

#else
void texthooker_init(void) {}
void texthooker_poll(int (*captura)(const char *ruta)) { (void)captura; }
void texthooker_linea(const TxLinea *l) { (void)l; }
#endif
