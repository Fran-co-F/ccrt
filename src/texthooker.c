#include "texthooker.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "plat.h"
#include "red.h"
#include "snd.h"

#include <libavutil/base64.h>
#include <libavutil/mem.h>
#include <libavutil/sha.h>

#define MAX_CLIENTES 8
#define PROTOCOLO 2      // 2: «buscar» en el historial y capturas por página
#define MAX_CAPTURAS 64

typedef struct {
    long long fd;
    int listo;          // ya respondió el handshake
    int json;           // canal «/ccrt»
    uint8_t buf[8192];  // pedido HTTP o cuadros recibidos a medio llegar
    int n;
} Cliente;

static long long srv = -1;
static int puerto_abierto;       // 0 = apagado
static int portapapeles;
static Cliente cli[MAX_CLIENTES];
static char dir_archivos[512];   // capturas y voces para Anki
static int n_captura;
static char ultima[8192];        // último evento de línea (JSON), para «pedir: linea»
static long n_lineas;
static int (*historial)(int k, TxLinea *out);

// Una captura por página, al terminar de mostrarse, para minar desde el historial con la imagen de ese
// momento: en memoria (RGB, ~2,7 MB cada una), las últimas `n_capt` (ccrt.ini: capturas_historial).
typedef struct {
    char *pagina;
    SDL_Surface *sf;
} Captura;
static Captura capt[MAX_CAPTURAS];
static int n_capt, capt_sig;
static char *capt_pendiente;     // página cuya captura se toma en el próximo texthooker_poll

static void cerrar(Cliente *c)
{
    red_cerrar(c->fd);
    c->fd = -1;
    c->listo = c->json = c->n = 0;
}

static int leer_capturas(void)
{
    int n = conf_get_int("capturas_historial", 16);
    return n < 0 ? 0 : n > MAX_CAPTURAS ? MAX_CAPTURAS : n;
}

static int abrir(int puerto)
{
    if (puerto <= 0) return 0;
    n_capt = leer_capturas();
    srv = red_escuchar(puerto);   // solo 127.0.0.1
    if (srv < 0) {
        fprintf(stderr, "texthooker: no pude abrir 127.0.0.1:%d: %s\n", puerto, red_error());
        return -1;
    }
    puerto_abierto = puerto;
    snprintf(dir_archivos, sizeof dir_archivos, "%.500s", plat_dir_temp());
    size_t ld = strlen(dir_archivos);
    if (ld && dir_archivos[ld - 1] == '/') dir_archivos[ld - 1] = 0;
    fprintf(stderr, "texthooker: ws://127.0.0.1:%d (texto) y ws://127.0.0.1:%d/ccrt (JSON)\n", puerto, puerto);
    return 0;
}

// Pruebas sin ventana: apagado (no ocupar el puerto del que está jugando) salvo que se pida
static int sin_ventana(void)
{
    const char *vd = SDL_GetCurrentVideoDriver();
    return vd && !strcmp(vd, "offscreen");
}

void texthooker_init(void)
{
    for (int i = 0; i < MAX_CLIENTES; i++) cli[i].fd = -1;
    portapapeles = conf_get_int("portapapeles", 0);
    const char *env = getenv("CCRT_TEXTHOOKER");
    abrir(env ? atoi(env) : sin_ventana() ? 0 : conf_get_int("texthooker", TX_PUERTO));
}

// Las capturas más nuevas que entran en un anillo de n
static void cambiar_capturas(int n)
{
    if (n == n_capt) return;
    Captura queda[MAX_CAPTURAS] = {{0}};
    int k = 0;
    for (int i = 1; i <= n_capt; i++) {   // de la más nueva a la más vieja
        Captura *c = &capt[(capt_sig - i + n_capt) % n_capt];
        if (c->pagina && k < n) queda[k++] = *c;
        else { free(c->pagina); SDL_DestroySurface(c->sf); }
    }
    memset(capt, 0, sizeof capt);
    for (int i = 0; i < k; i++) capt[k - 1 - i] = queda[i];
    n_capt = n;
    capt_sig = n ? k % n : 0;
    if (!n) { free(capt_pendiente); capt_pendiente = NULL; }
}

int texthooker_aplicar(void)
{
    portapapeles = conf_get_int("portapapeles", 0);
    int puerto = conf_get_int("texthooker", TX_PUERTO);
    const char *env = getenv("CCRT_TEXTHOOKER");
    if (puerto > 0) puerto = env ? atoi(env) : sin_ventana() ? 0 : puerto;
    if (puerto < 0) puerto = 0;
    if (puerto == puerto_abierto) {
        if (puerto) cambiar_capturas(leer_capturas());
        return 0;
    }
    if (srv >= 0) {
        for (int i = 0; i < MAX_CLIENTES; i++) if (cli[i].fd >= 0) cerrar(&cli[i]);
        red_cerrar(srv);
        srv = -1;
        puerto_abierto = 0;
        cambiar_capturas(0);
        fprintf(stderr, "texthooker: cerrado\n");
    }
    return abrir(puerto);
}

int texthooker_puerto(void) { return puerto_abierto; }

static void enviar(Cliente *c, const char *s)
{
    size_t n = strlen(s);
    uint8_t h[10];
    size_t hn = 0;
    h[hn++] = 0x81;   // FIN + texto
    if (n < 126) h[hn++] = (uint8_t)n;
    else if (n < 65536) { h[hn++] = 126; h[hn++] = (uint8_t)(n >> 8); h[hn++] = (uint8_t)n; }
    else return;
    if (red_enviar(c->fd, h, hn) || red_enviar(c->fd, s, n)) cerrar(c);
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
    const char *k = SDL_strcasestr(req, "Sec-WebSocket-Key:");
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
    if (red_enviar(c->fd, r, (size_t)n)) return -1;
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

// Cadena que sigue a "clave": en un JSON simple, con los escapes resueltos (\uXXXX a UTF-8). 0 si está.
static int json_texto(const char *s, const char *clave, char *o, size_t cap)
{
    char k[64];
    snprintf(k, sizeof k, "\"%s\"", clave);
    const char *p = strstr(s, k);
    o[0] = 0;
    if (!p) return -1;
    p = strchr(p + strlen(k), ':');
    if (!p) return -1;
    while (*++p == ' ') {}
    if (*p++ != '"') return -1;
    size_t j = 0;
    for (; *p && *p != '"' && j + 5 < cap; p++) {
        if (*p != '\\') { o[j++] = *p; continue; }
        p++;
        if (*p == 'u') {
            unsigned u = (unsigned)strtoul((char[5]){p[1], p[2], p[3], p[4], 0}, NULL, 16);
            p += 4;
            if (u >= 0xd800 && u < 0xdc00 && p[1] == '\\' && p[2] == 'u') {   // par sustituto
                unsigned b = (unsigned)strtoul((char[5]){p[3], p[4], p[5], p[6], 0}, NULL, 16);
                u = 0x10000 + ((u - 0xd800) << 10) + (b - 0xdc00);
                p += 6;
            }
            if (u < 0x80) o[j++] = (char)u;
            else if (u < 0x800) { o[j++] = (char)(0xc0 | u >> 6); o[j++] = (char)(0x80 | (u & 0x3f)); }
            else if (u < 0x10000) {
                o[j++] = (char)(0xe0 | u >> 12); o[j++] = (char)(0x80 | (u >> 6 & 0x3f)); o[j++] = (char)(0x80 | (u & 0x3f));
            } else {
                o[j++] = (char)(0xf0 | u >> 18); o[j++] = (char)(0x80 | (u >> 12 & 0x3f));
                o[j++] = (char)(0x80 | (u >> 6 & 0x3f)); o[j++] = (char)(0x80 | (u & 0x3f));
            }
        } else o[j++] = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p;
        if (!*p) break;
    }
    o[j] = 0;
    return 0;
}

// Bytes iguales de a y b leyendo hacia atrás desde sus finales (a termina en a_fin, b en b_fin)
static size_t igual_atras(const char *a, const char *a_fin, const char *b, const char *b_fin)
{
    size_t n = 0;
    while (a_fin - n > a && b_fin - n > b && a_fin[-1 - (long)n] == b_fin[-1 - (long)n]) n++;
    return n;
}

static size_t igual_adelante(const char *a, const char *b)
{
    size_t n = 0;
    while (a[n] && a[n] == b[n]) n++;
    return n;
}

// La página (actual o del historial) que contiene `texto` con más de su contexto alrededor (lo que el
// OCR leyó antes y después), y de esas la más nueva. Devuelve k o -1; puntos = bytes que coinciden.
static int buscar(const char *antes, const char *texto, const char *despues, TxLinea *out, long *puntos)
{
    if (!historial || !texto[0]) return -1;
    int mejor = -1;
    long mejor_p = -1;
    size_t la = strlen(antes);
    TxLinea l;
    for (int k = 0; k < 4096 && historial(k, &l); k++) {
        for (const char *o = strstr(l.texto, texto); o; o = strstr(o + 1, texto)) {
            long p = (long)(igual_atras(antes, antes + la, l.texto, o) + igual_adelante(despues, o + strlen(texto)));
            if (p > mejor_p) {   // l.texto es de quien la da y cambia con la próxima entrada: copiarla
                static char copia[8192];
                snprintf(copia, sizeof copia, "%s", l.texto);
                mejor_p = p;
                mejor = k;
                *out = l;
                out->texto = out->pagina = copia;
            }
        }
    }
    *puntos = mejor_p;
    return mejor;
}

// La captura guardada de esa página (la misma, o la que la contiene / está contenida), o NULL
static SDL_Surface *captura_de(const char *pagina)
{
    for (int pasada = 0; pasada < 2; pasada++)
        for (int i = 1; i <= n_capt; i++) {
            Captura *c = &capt[(capt_sig - i + n_capt) % n_capt];
            if (!c->sf || !c->pagina) continue;
            if (pasada == 0 ? !strcmp(c->pagina, pagina) : (strstr(c->pagina, pagina) || strstr(pagina, c->pagina)))
                return c->sf;
        }
    return NULL;
}

static int guardar_png(SDL_Surface *sf, char *ruta, size_t cap)
{
    snprintf(ruta, cap, "%s/captura-%d.png", dir_archivos, n_captura++ % 8);
    return sf && SDL_SavePNG(sf, ruta) ? 0 : -1;
}

// Un pedido del canal JSON (docs/protocol.md): captura, voz, linea, buscar
static void atender(Cliente *c, const char *msg, SDL_Surface *(*leer)(void))
{
    static char r[16384];
    char ruta[1024], q[1100], pedir[32];
    long ref = json_num(msg, "ref", -1);   // eco opcional para emparejar respuestas
    char eco[32] = "";
    if (ref >= 0) snprintf(eco, sizeof eco, ",\"ref\":%ld", ref);
    json_texto(msg, "pedir", pedir, sizeof pedir);
    if (!strcmp(pedir, "captura")) {
        SDL_Surface *sf = leer ? leer() : NULL;
        if (!guardar_png(sf, ruta, sizeof ruta)) {
            json_str(q, sizeof q, ruta);
            snprintf(r, sizeof r, "{\"tipo\":\"captura\",\"ruta\":%s,\"ancho\":1280,\"alto\":720%s}", q, eco);
        } else snprintf(r, sizeof r, "{\"tipo\":\"error\",\"pedido\":\"captura\"%s}", eco);
        SDL_DestroySurface(sf);
    } else if (!strcmp(pedir, "voz")) {
        long id = json_num(msg, "id", -1);
        snprintf(ruta, sizeof ruta, "%s/voz-%ld.wav", dir_archivos, id);
        if (id >= 0 && !snd_voice_wav((int)id, ruta)) {
            json_str(q, sizeof q, ruta);
            snprintf(r, sizeof r, "{\"tipo\":\"voz\",\"id\":%ld,\"ruta\":%s%s}", id, q, eco);
        } else snprintf(r, sizeof r, "{\"tipo\":\"error\",\"pedido\":\"voz\",\"id\":%ld%s}", id, eco);
    } else if (!strcmp(pedir, "linea")) {
        if (ultima[0]) { enviar(c, ultima); return; }
        snprintf(r, sizeof r, "{\"tipo\":\"error\",\"pedido\":\"linea\"%s}", eco);
    } else if (!strcmp(pedir, "buscar")) {
        static char antes[2048], texto[1024], despues[2048], t[8192];
        json_texto(msg, "antes", antes, sizeof antes);
        json_texto(msg, "texto", texto, sizeof texto);
        json_texto(msg, "despues", despues, sizeof despues);
        TxLinea l = {0};
        long puntos;
        int k = buscar(antes, texto, despues, &l, &puntos);
        if (k < 0) snprintf(r, sizeof r, "{\"tipo\":\"error\",\"pedido\":\"buscar\"%s}", eco);
        else {
            char rv[1100] = "\"\"", rc[1100] = "\"\"";
            if (json_num(msg, "archivos", 0)) {   // la voz y la captura de esa página, ya en archivos
                snprintf(ruta, sizeof ruta, "%s/voz-%d.wav", dir_archivos, l.voz);
                if (l.voz >= 0 && !snd_voice_wav(l.voz, ruta)) json_str(rv, sizeof rv, ruta);
                SDL_Surface *sf = captura_de(l.pagina ? l.pagina : l.texto);
                if (sf && !guardar_png(sf, ruta, sizeof ruta)) json_str(rc, sizeof rc, ruta);
                else if (!sf && k == 0 && leer) {   // la página actual sin captura guardada: la pantalla
                    sf = leer();
                    if (!guardar_png(sf, ruta, sizeof ruta)) json_str(rc, sizeof rc, ruta);
                    SDL_DestroySurface(sf);
                }
            }
            json_str(t, sizeof t, l.texto);
            snprintf(r, sizeof r,
                     "{\"tipo\":\"encontrada\",\"texto\":%s,\"voz\":%d,\"atras\":%d,\"coincide\":%ld,"
                     "\"ruta_voz\":%s,\"ruta_captura\":%s%s}",
                     t, l.voz, k, puntos, rv, rc, eco);
        }
    } else snprintf(r, sizeof r, "{\"tipo\":\"error\",\"pedido\":\"desconocido\"%s}", eco);
    enviar(c, r);
}

// Procesa los cuadros completos del buffer (los del cliente vienen enmascarados, RFC 6455 §5.3)
static void leer_cuadros(Cliente *c, SDL_Surface *(*leer)(void))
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
            if (red_enviar(c->fd, h, 2) || red_enviar(c->fd, d, len)) { cerrar(c); return; }
        } else if (op == 0x1 && c->json) {
            static char msg[8192];
            snprintf(msg, sizeof msg, "%.*s", (int)(len < sizeof msg - 1 ? len : sizeof msg - 1), (char *)d);
            atender(c, msg, leer);
            if (c->fd < 0) return;
        }
        memmove(c->buf, c->buf + total, (size_t)c->n - total);
        c->n -= (int)total;
    }
}

void texthooker_historial(int (*entrada)(int k, TxLinea *out)) { historial = entrada; }

void texthooker_poll(SDL_Surface *(*leer)(void))
{
    if (srv < 0) return;
    if (capt_pendiente && leer) {   // la página que terminó de aparecer, ya dibujada en este cuadro
        SDL_Surface *sf = leer(), *rgb = sf ? SDL_ConvertSurface(sf, SDL_PIXELFORMAT_RGB24) : NULL;
        SDL_DestroySurface(sf);
        // la misma página que creció (otro clic): se pisa su captura; si no, la más vieja del anillo
        Captura *ult = &capt[(capt_sig - 1 + n_capt) % n_capt], *c = &capt[capt_sig];
        if (ult->pagina && !strncmp(capt_pendiente, ult->pagina, strlen(ult->pagina))) c = ult;
        else capt_sig = (capt_sig + 1) % n_capt;
        free(c->pagina);
        SDL_DestroySurface(c->sf);
        c->pagina = capt_pendiente;
        c->sf = rgb;
        capt_pendiente = NULL;
    }
    long long fd;
    while ((fd = red_aceptar(srv)) >= 0) {
        int i;
        for (i = 0; i < MAX_CLIENTES && cli[i].fd >= 0; i++) {}
        if (i == MAX_CLIENTES) { red_cerrar(fd); continue; }
        cli[i].fd = fd;
        cli[i].listo = cli[i].json = cli[i].n = 0;
    }
    for (int i = 0; i < MAX_CLIENTES; i++) {
        Cliente *c = &cli[i];
        if (c->fd < 0) continue;
        long r = red_recibir(c->fd, c->buf + c->n, sizeof c->buf - 1 - (size_t)c->n);
        if (r == 0 || r == -1) { cerrar(c); continue; }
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
        if (c->listo) leer_cuadros(c, leer);
        if (c->fd >= 0 && c->n >= (int)sizeof c->buf - 1) cerrar(c);
    }
}

void texthooker_linea(const TxLinea *l)
{
    if (!l || !l->texto || !*l->texto) return;
    plat_texto_linea(l->texto);
    if (portapapeles) SDL_SetClipboardText(l->texto);
    if (srv < 0) return;
    if (n_capt && l->pagina) {
        free(capt_pendiente);
        capt_pendiente = strdup(l->pagina);
    }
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

