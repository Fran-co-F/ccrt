#include "mods.h"
#include "movie.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
#include <stdio.h>

#include "app.h"
#include "plat.h"
#include "snd.h"

// Tabla 0x4cb298 de cc.exe
static const char *const names[3] = {"CCOP.wmv", "CCOP_B.wmv", "ED.wmv"};

#define RATE 48000

static int open_dec(AVFormatContext *fc, int si, AVCodecContext **out)
{
    const AVCodec *c = avcodec_find_decoder(fc->streams[si]->codecpar->codec_id);
    if (!c) return -1;
    AVCodecContext *cc = avcodec_alloc_context3(c);
    if (!cc) return -1;
    if (avcodec_parameters_to_context(cc, fc->streams[si]->codecpar) < 0 || avcodec_open2(cc, c, NULL) < 0) {
        avcodec_free_context(&cc);
        return -1;
    }
    *out = cc;
    return 0;
}

// Pasa los cuadros de audio decodificados a float estéreo de 48 kHz y los encola en el stream de SDL.
static void push_audio(AVCodecContext *ac, SwrContext *swr, AVFrame *fr, SDL_AudioStream *st)
{
    while (avcodec_receive_frame(ac, fr) == 0) {
        int n = swr_get_out_samples(swr, fr->nb_samples);
        if (n > 0) {
            float *buf = av_malloc((size_t)n * 2 * sizeof(float));
            if (buf) {
                uint8_t *o = (uint8_t *)buf;
                int got = swr_convert(swr, &o, n, (const uint8_t **)fr->extended_data, fr->nb_samples);
                if (got > 0 && st) SDL_PutAudioStreamData(st, buf, got * 2 * (int)sizeof(float));
                av_free(buf);
            }
        }
        av_frame_unref(fr);
    }
}

// FUN_004037b0: con DAT_067ec52c = 1 (llamado desde el guion) se corta con confirmar/cancelar si DAT_0681a5a4.
static int poll_skip(int skippable)
{
    SDL_Event e;
    int skip = 0;
    while (entrada_sacar(&e)) {
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return 2;
        if (!skippable) continue;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) skip = 1;
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&
            (e.key.key == SDLK_RETURN || e.key.key == SDLK_SPACE || e.key.key == SDLK_KP_ENTER || e.key.key == SDLK_ESCAPE))
            skip = 1;
        // 0x4037b0.c:32: confirmar/cancelar en el mando corta el video
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
            (e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH || e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST ||
             e.gbutton.button == SDL_GAMEPAD_BUTTON_START))
            skip = 1;
    }
    return skip;
}

// El .wmv se lee con plat_leer (en el navegador, de a pedazos del archivo que eligió el usuario)
typedef struct {
    PlatArchivo *f;
    int64_t pos;
} Fuente;

static int io_leer(void *op, uint8_t *buf, int n)
{
    Fuente *fu = op;
    size_t r = plat_leer(fu->f, fu->pos, buf, (size_t)n);
    fu->pos += (int64_t)r;
    return r ? (int)r : AVERROR_EOF;
}

static int64_t io_buscar(void *op, int64_t off, int donde)
{
    Fuente *fu = op;
    if (donde == AVSEEK_SIZE) return plat_tam(fu->f);
    donde &= ~AVSEEK_FORCE;
    int64_t p = donde == SEEK_SET ? off : donde == SEEK_CUR ? fu->pos + off : donde == SEEK_END ? plat_tam(fu->f) + off : -1;
    if (p < 0) return -1;
    fu->pos = p;
    return p;
}

struct Movie {
    Fuente fuente;
    SDL_Texture *destino;   // donde se dibuja cada cuadro: present() deja el destino en la pantalla
    AVIOContext *io;
    SDL_Renderer *ren;
    void (*present)(void);
    int index, skippable, fast, max_frames;
    const char *shot;
    AVFormatContext *fc;
    AVCodecContext *vc, *ac;
    SwrContext *swr;
    SDL_AudioStream *st;
    SDL_Texture *tex;
    AVPacket *pkt;
    AVFrame *vf, *af;
    int vs, as, eof, have, nframes;
    double tb, pts;
    uint64_t t0;
};

static void cerrar(Movie *m)
{
    if (m->st) SDL_DestroyAudioStream(m->st);
    if (m->tex) SDL_DestroyTexture(m->tex);
    swr_free(&m->swr);
    avcodec_free_context(&m->vc);
    avcodec_free_context(&m->ac);
    av_frame_free(&m->vf);
    av_frame_free(&m->af);
    av_packet_free(&m->pkt);
    avformat_close_input(&m->fc);
    if (m->io) { av_freep(&m->io->buffer); avio_context_free(&m->io); }
    plat_cerrar(m->fuente.f);
    SDL_free(m);
}

Movie *movie_abrir(SDL_Renderer *ren, const char *datadir, int index, int skippable, void (*present)(void), int fast,
                   int max_frames, const char *shot)
{
    if (index < 0 || index > 2) return NULL;
    char path[1200];
    char rel[64];
    snprintf(rel, sizeof rel, "movie/%s", names[index]);
    mods_archivo(datadir, rel, path, sizeof path);   // un mod puede traer otro video (mods.h)
    Movie *m = SDL_calloc(1, sizeof *m);
    if (!m) return NULL;
    *m = (Movie){.ren = ren, .present = present, .index = index, .skippable = skippable, .fast = fast,
                 .max_frames = max_frames, .shot = shot, .destino = SDL_GetRenderTarget(ren)};
    m->fuente.f = plat_abrir(path);
    uint8_t *iobuf = m->fuente.f ? av_malloc(1 << 16) : NULL;
    if (iobuf) m->io = avio_alloc_context(iobuf, 1 << 16, 0, &m->fuente, io_leer, NULL, io_buscar);
    else av_free(iobuf);
    m->fc = m->io ? avformat_alloc_context() : NULL;
    if (m->fc) m->fc->pb = m->io;
    if (!m->fc || avformat_open_input(&m->fc, path, NULL, NULL) < 0) {   // con pb propio, path es solo el nombre
        fprintf(stderr, "no pude abrir %s\n", path);
        cerrar(m);
        return NULL;
    }
    m->pkt = av_packet_alloc();
    m->vf = av_frame_alloc();
    m->af = av_frame_alloc();
    if (!m->pkt || !m->vf || !m->af || avformat_find_stream_info(m->fc, NULL) < 0) { cerrar(m); return NULL; }
    m->vs = av_find_best_stream(m->fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    m->as = av_find_best_stream(m->fc, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (m->vs < 0 || open_dec(m->fc, m->vs, &m->vc)) {
        fprintf(stderr, "%s: sin video decodificable\n", path);
        cerrar(m);
        return NULL;
    }
    if (m->as >= 0 && !open_dec(m->fc, m->as, &m->ac)) {
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&m->swr, &stereo, AV_SAMPLE_FMT_FLT, RATE, &m->ac->ch_layout, m->ac->sample_fmt,
                                m->ac->sample_rate, 0, NULL) < 0 || swr_init(m->swr) < 0)
            swr_free(&m->swr);
        SDL_AudioDeviceID dev = snd_device();
        if (m->swr && dev) {
            SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, RATE};
            m->st = SDL_CreateAudioStream(&spec, NULL);
            if (m->st) {
                SDL_SetAudioStreamGain(m->st, snd_bgm_volume());   // FUN_00403880: volumen de DAT_06981b98
                SDL_BindAudioStream(dev, m->st);
            }
        }
    }
    m->tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, m->vc->width, m->vc->height);
    if (!m->tex) { fprintf(stderr, "movie: %s\n", SDL_GetError()); cerrar(m); return NULL; }
    m->tb = av_q2d(m->fc->streams[m->vs]->time_base);
    m->t0 = SDL_GetTicksNS();
    return m;
}

// Lo que hacía una vuelta del bucle de FUN_00403880, sin esperar: si todavía no es la hora del próximo
// cuadro (o queda audio encolado al final), vuelve MOVIE_SIGUE sin dibujar.
static int paso(Movie *m)
{
    int k = poll_skip(m->skippable);
    if (k == 2) return MOVIE_QUIT;
    if (k == 1) return MOVIE_SKIPPED;
    // Leer hasta tener el próximo cuadro de video; el audio se encola a medida que aparece.
    while (!m->have) {
        int r = avcodec_receive_frame(m->vc, m->vf);
        if (r == 0) {
            m->have = 1;
            int64_t p = m->vf->best_effort_timestamp;
            m->pts = p == AV_NOPTS_VALUE ? m->pts + 1.0 / 30 : p * m->tb;
            break;
        }
        // vaciado el decodificador después del fin del archivo: no hay más cuadros
        if (r == AVERROR_EOF || m->eof) break;
        if (av_read_frame(m->fc, m->pkt) < 0) {
            m->eof = 1;
            avcodec_send_packet(m->vc, NULL);
            if (m->ac) { avcodec_send_packet(m->ac, NULL); push_audio(m->ac, m->swr, m->af, m->st); }
            continue;
        }
        if (m->pkt->stream_index == m->vs) avcodec_send_packet(m->vc, m->pkt);
        else if (m->ac && m->pkt->stream_index == m->as && avcodec_send_packet(m->ac, m->pkt) >= 0)
            push_audio(m->ac, m->swr, m->af, m->st);
        av_packet_unref(m->pkt);
    }
    if (!m->have)   // fin del video: esperar a que termine el audio encolado
        return m->fast || !m->st || SDL_GetAudioStreamQueued(m->st) <= 0 ? MOVIE_DONE : MOVIE_SIGUE;
    double now = (SDL_GetTicksNS() - m->t0) / 1e9;
    if (!m->fast && now < m->pts) return MOVIE_SIGUE;
    AVFrame *vf = m->vf;
    if (vf->format != AV_PIX_FMT_YUV420P) {
        if (!m->nframes) fprintf(stderr, "movie: formato de cuadro %d, se esperaba YUV420P\n", vf->format);
    } else if (!SDL_UpdateYUVTexture(m->tex, NULL, vf->data[0], vf->linesize[0], vf->data[1], vf->linesize[1], vf->data[2],
                                     vf->linesize[2]) && !m->nframes)
        fprintf(stderr, "movie: %s\n", SDL_GetError());
    av_frame_unref(vf);
    m->have = 0;
    m->nframes++;
    // Antes se ponía el destino una sola vez: desde el segundo cuadro el video iba a la pantalla y
    // present() lo tapaba con frame_tex viejo (en negro). Medido con CCRT_VENTANA_SHOT.
    SDL_SetRenderTarget(m->ren, m->destino);
    SDL_SetRenderDrawColor(m->ren, 0, 0, 0, 255);
    SDL_RenderClear(m->ren);
    SDL_RenderTexture(m->ren, m->tex, NULL, NULL);
    int last = m->max_frames > 0 && m->nframes >= m->max_frames;
    if (last && m->shot) {
        SDL_Surface *sf = SDL_RenderReadPixels(m->ren, NULL);
        if (sf) { SDL_SaveBMP(sf, m->shot); SDL_DestroySurface(sf); }
    }
    m->present();
    return last ? MOVIE_DONE : MOVIE_SIGUE;
}

int movie_mostrados(const Movie *m) { return m->nframes; }

int movie_cuadro(Movie *m)
{
    int r = paso(m);
    if (r == MOVIE_SIGUE) return r;
    if (getenv("CCRT_DEBUG_AUDIO") || m->fast)
        fprintf(stderr, "video %s: %d cuadros%s\n", names[m->index], m->nframes,
                r == MOVIE_SKIPPED ? " (cortado)" : r == MOVIE_QUIT ? " (salir)" : "");
    cerrar(m);
    return r;
}
