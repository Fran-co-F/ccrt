#include "snd.h"

#include <SDL3/SDL.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 48000

typedef struct {
    SDL_AudioStream *st;
    float *pcm;          // estéreo intercalado
    size_t frames;       // cuadros de audio (pares L/R)
    size_t put;          // cuadros ya entregados a SDL
    int loop, id, owned;
    float gain, fade_step;
} Chan;

static SDL_AudioDeviceID dev;
static Cpk bgm_cpk, se_cpk, vo_cpk;
static Chan bgm, se[SND_SE_CH], voice;
// Volúmenes de configuración (FUN_00422db0: 0..128 / 128.0f; por defecto FUN_00423130)
static float vol_voice = 1.0f, vol_bgm = 64.0f / 128.0f, vol_se = 90.0f / 128.0f, vol_sys = 64.0f / 128.0f;
// Volumen del guion (ops 74/75, 0..100; DAT_06981b94 y b84..b8c) y de configuración entero (b98, b90):
// el original da a CRI ftol(guion * configuración / 100.0) * (1/128), 0x427f3b / 0x430508
static int cfg_bgm = 64, cfg_se = 90, sv_bgm = 100, sv_se[SND_SE_CH] = {100, 100, 100};
static float gain_bgm(void) { return (float)(int)(sv_bgm * cfg_bgm / 100.0) * 0.0078125f; }
static float gain_se(int ch) { return (float)(int)(sv_se[ch] * cfg_se / 100.0) * 0.0078125f; }
static float bgm_scale = 1.0f;
static int bgm_elapsed = 0;

typedef struct { const uint8_t *d; size_t n, pos; } Mem;

static int mem_read(void *o, uint8_t *buf, int sz)
{
    Mem *m = o;
    size_t left = m->n - m->pos;
    if (!left) return AVERROR_EOF;
    if ((size_t)sz > left) sz = (int)left;
    memcpy(buf, m->d + m->pos, sz);
    m->pos += sz;
    return sz;
}

static int64_t mem_seek(void *o, int64_t off, int whence)
{
    Mem *m = o;
    if (whence == AVSEEK_SIZE) return m->n;
    whence &= ~AVSEEK_FORCE;
    if (whence == SEEK_SET) m->pos = off;
    else if (whence == SEEK_CUR) m->pos += off;
    else if (whence == SEEK_END) m->pos = m->n + off;
    return m->pos;
}

// Largo real de un HCA según su encabezado (tamaño del encabezado + bloques * tamaño de bloque).
// Los clips dentro de los paquetes vienen rellenados a 16 bytes y libavformat toma el relleno como un
// paquete roto ("Packet corrupt"). Devuelve n si el encabezado no se entiende.
static size_t hca_len(const uint8_t *d, size_t n)
{
    if (n < 8 || (d[0] & 0x7f) != 'H' || (d[1] & 0x7f) != 'C' || (d[2] & 0x7f) != 'A') return n;
    size_t hs = (size_t)d[6] << 8 | d[7], blocks = 0, bsize = 0;
    if (hs > n) return n;
    for (size_t p = 8; p + 8 <= hs;) {
        char t[5] = {d[p] & 0x7f, d[p + 1] & 0x7f, d[p + 2] & 0x7f, d[p + 3] & 0x7f, 0};
        if (!strcmp(t, "fmt")) {
            blocks = (size_t)d[p + 8] << 24 | (size_t)d[p + 9] << 16 | (size_t)d[p + 10] << 8 | d[p + 11];
            p += 16;
        } else if (!strcmp(t, "comp")) { bsize = (size_t)d[p + 4] << 8 | d[p + 5]; break; }
        else if (!strcmp(t, "dec")) { bsize = (size_t)d[p + 4] << 8 | d[p + 5]; break; }
        else break;
    }
    size_t len = hs + blocks * bsize;
    return blocks && bsize && len <= n ? len : n;
}

// Decodifica un HCA completo (o el sonido de un mod, en otro formato) a float estéreo de 48 kHz.
static float *decode_hca(const uint8_t *d, size_t n, size_t *frames)
{
    n = hca_len(d, n);
    Mem m = {d, n, 0};
    *frames = 0;
    uint8_t *iobuf = av_malloc(65536);
    if (!iobuf) return NULL;
    AVIOContext *io = avio_alloc_context(iobuf, 65536, 0, &m, mem_read, NULL, mem_seek);
    if (!io) { av_free(iobuf); return NULL; }
    AVFormatContext *fc = avformat_alloc_context();
    if (!fc) { av_freep(&io->buffer); avio_context_free(&io); return NULL; }
    fc->pb = io;
    float *out = NULL;
    size_t cap = 0;
    AVCodecContext *cc = NULL;
    SwrContext *swr = NULL;
    AVPacket *pkt = av_packet_alloc();
    AVFrame *fr = av_frame_alloc();
    // Lo que no es HCA (un mod: OGG, WAV, FLAC...) lo reconoce libavformat solo
    int es_hca = n >= 4 && (d[0] & 0x7f) == 'H' && (d[1] & 0x7f) == 'C' && (d[2] & 0x7f) == 'A';
    if (avformat_open_input(&fc, NULL, es_hca ? av_find_input_format("hca") : NULL, NULL) < 0) goto done;
    if (avformat_find_stream_info(fc, NULL) < 0 || fc->nb_streams < 1) goto done;
    AVCodecParameters *par = fc->streams[0]->codecpar;
    const AVCodec *codec = avcodec_find_decoder(par->codec_id);
    if (!codec) goto done;
    cc = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(cc, par);
    if (avcodec_open2(cc, codec, NULL) < 0) goto done;
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_FLT, RATE, &cc->ch_layout, cc->sample_fmt,
                            cc->sample_rate, 0, NULL) < 0 || swr_init(swr) < 0)
        goto done;
    for (int flushing = 0;;) {
        if (!flushing) {
            int r = av_read_frame(fc, pkt);
            if (r < 0) { flushing = 1; avcodec_send_packet(cc, NULL); }
            else { avcodec_send_packet(cc, pkt); av_packet_unref(pkt); }
        }
        int got_any = 0;
        while (avcodec_receive_frame(cc, fr) == 0) {
            got_any = 1;
            int maxo = swr_get_out_samples(swr, fr->nb_samples);
            if (*frames + maxo > cap) { cap = (*frames + maxo) * 2; out = realloc(out, cap * 2 * sizeof(float)); }
            uint8_t *o = (uint8_t *)(out + *frames * 2);
            int got = swr_convert(swr, &o, maxo, (const uint8_t **)fr->extended_data, fr->nb_samples);
            if (got > 0) *frames += got;
        }
        if (flushing && !got_any) break;
    }
    int rem = swr_get_out_samples(swr, 0);
    if (rem > 0) {
        if (*frames + (size_t)rem > cap) { cap = (*frames + (size_t)rem) * 2; out = realloc(out, cap * 2 * sizeof(float)); }
        uint8_t *o = (uint8_t *)(out + *frames * 2);
        int got = swr_convert(swr, &o, rem, NULL, 0);
        if (got > 0) *frames += (size_t)got;
    }
done:
    av_frame_free(&fr);
    av_packet_free(&pkt);
    swr_free(&swr);
    avcodec_free_context(&cc);
    avformat_close_input(&fc);
    if (io) { av_freep(&io->buffer); avio_context_free(&io); }
    return out;
}

static void chan_stop(Chan *c)
{
    if (c->st) SDL_ClearAudioStream(c->st);
    if (c->owned) free(c->pcm);
    c->pcm = NULL;
    c->frames = c->put = 0;
    c->id = -1;
    c->owned = 0;
    c->fade_step = 0;
}

static void chan_feed(Chan *c)
{
    if (!c->pcm || !c->st) return;
    // mantener ~0,5 s en cola
    while (SDL_GetAudioStreamQueued(c->st) < RATE * 2 * (int)sizeof(float) / 2) {
        if (c->put >= c->frames) {
            if (!c->loop) return;
            c->put = 0;
        }
        size_t chunk = c->frames - c->put;
        if (chunk > RATE / 4) chunk = RATE / 4;
        SDL_PutAudioStreamData(c->st, c->pcm + c->put * 2, (int)(chunk * 2 * sizeof(float)));
        c->put += chunk;
    }
}

static int mute;   // pruebas (CCRT_NOSOUND): no decodificar audio (al saltar, la música se decodifica entera a cada cambio)

static int chan_play(Chan *c, Cpk *cpk, int id, int loop, float vol)
{
    chan_stop(c);
    if (id < 0) return 0;
    if (mute) { c->id = id; return 0; }
    size_t n;
    uint8_t *d = cpk_read(cpk, id, &n);
    if (!d) return -1;
    c->pcm = decode_hca(d, n, &c->frames);
    free(d);
    if (!c->pcm) { fprintf(stderr, "audio: no pude decodificar el clip %d\n", id); return -1; }
    if (getenv("CCRT_DEBUG_AUDIO")) fprintf(stderr, "audio: clip %d, %zu cuadros\n", id, c->frames);
    c->id = id;
    c->loop = loop;
    c->owned = 1;
    c->gain = 1.0f;
    if (c->st) SDL_SetAudioStreamGain(c->st, c->gain * vol);
    chan_feed(c);
    return 0;
}

static void chan_init(Chan *c)
{
    SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, RATE};
    c->st = SDL_CreateAudioStream(&spec, NULL);
    if (c->st) SDL_BindAudioStream(dev, c->st);
    c->id = -1;
}

static void chan_free(Chan *c)
{
    chan_stop(c);
    if (c->st) { SDL_DestroyAudioStream(c->st); c->st = NULL; }
}

/* ---- sonidos del sistema: sys.cpk #1, banco de 8 HCA (FUN_00402e10, 3 canales) ---- */
#define SYS_CLIPS 16
static uint8_t *sysbank;
static size_t sysbank_n;
static float *sys_pcm[SYS_CLIPS];
static size_t sys_frames[SYS_CLIPS];
static Chan sysch[3];

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

void snd_sys_play(int k)
{
    if (mute) return;
    if (!sysbank || k < 0 || k >= SYS_CLIPS || (size_t)(k + 1) * 16 > le32(sysbank)) return;
    if (!sys_pcm[k]) {
        uint32_t off = le32(sysbank + k * 16), n = le32(sysbank + k * 16 + 4);
        if ((size_t)off + n > sysbank_n) return;
        sys_pcm[k] = decode_hca(sysbank + off, n, &sys_frames[k]);
        if (!sys_pcm[k]) return;
    }
    Chan *c = &sysch[0];
    for (int i = 0; i < 3; i++)
        if (!sysch[i].pcm || (sysch[i].put >= sysch[i].frames && (!sysch[i].st || !SDL_GetAudioStreamQueued(sysch[i].st)))) {
            c = &sysch[i];
            break;
        }
    chan_stop(c);
    c->pcm = sys_pcm[k];
    c->frames = sys_frames[k];
    c->id = k;
    c->loop = 0;
    c->owned = 0;
    c->gain = 1.0f;
    if (c->st) SDL_SetAudioStreamGain(c->st, vol_sys);
    chan_feed(c);
}

static float clamp_vol(int v) { return v < 0 ? 0.0f : v > 128 ? 1.0f : v / 128.0f; }

// FUN_00422db0: aplicar volúmenes de configuración (0..128) a todos los canales activos
void snd_set_volumes(int v_voice, int v_bgm, int v_se, int v_sys)
{
    vol_voice = clamp_vol(v_voice);
    vol_bgm = clamp_vol(v_bgm);
    vol_se = clamp_vol(v_se);
    vol_sys = clamp_vol(v_sys);
    cfg_bgm = v_bgm < 0 ? 0 : v_bgm > 128 ? 128 : v_bgm;
    cfg_se = v_se < 0 ? 0 : v_se > 128 ? 128 : v_se;
    if (voice.st) SDL_SetAudioStreamGain(voice.st, voice.gain * vol_voice);
    if (bgm.st) SDL_SetAudioStreamGain(bgm.st, bgm.gain * gain_bgm() * bgm_scale);
    for (int i = 0; i < SND_SE_CH; i++)
        if (se[i].st) SDL_SetAudioStreamGain(se[i].st, se[i].gain * gain_se(i));
    for (int i = 0; i < 3; i++)
        if (sysch[i].st) SDL_SetAudioStreamGain(sysch[i].st, sysch[i].gain * vol_sys);
}

// Pruebas (CCRT_AUDIO): la mezcla que sale del dispositivo, cruda en float32, con los cuadros de audio
// contados para ubicar cada página en el tiempo
static FILE *grab;
static SDL_AtomicU32 grab_frames;
static int grab_ch = 2, grab_rate = RATE;

static void SDLCALL grab_cb(void *ud, const SDL_AudioSpec *spec, float *buf, int len)
{
    (void)ud;
    if (!grab) return;
    fwrite(buf, 1, (size_t)len, grab);
    SDL_AddAtomicU32(&grab_frames, (Uint32)(len / (int)sizeof(float) / spec->channels));
}

int snd_grabar(const char *path)
{
    if (!dev || !(grab = fopen(path, "wb"))) return -1;
    SDL_AudioSpec spec;
    if (SDL_GetAudioDeviceFormat(dev, &spec, NULL)) { grab_ch = spec.channels; grab_rate = spec.freq; }
    return SDL_SetAudioPostmixCallback(dev, grab_cb, NULL) ? 0 : -1;
}

uint32_t snd_grabado(int *ch, int *rate)
{
    if (ch) *ch = grab_ch;
    if (rate) *rate = grab_rate;
    return SDL_GetAtomicU32(&grab_frames);
}

int snd_init(const char *datadir)
{
    mute = getenv("CCRT_NOSOUND") != NULL;
    char p[1100];
    snprintf(p, sizeof p, "%s/bgm.cpk", datadir);
    if (cpk_open(&bgm_cpk, p)) fprintf(stderr, "no pude abrir %s\n", p);
    snprintf(p, sizeof p, "%s/se.cpk", datadir);
    if (cpk_open(&se_cpk, p)) fprintf(stderr, "no pude abrir %s\n", p);
    snprintf(p, sizeof p, "%s/vo.cpk", datadir);
    if (cpk_open(&vo_cpk, p)) fprintf(stderr, "no pude abrir %s\n", p);
    SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, RATE};
    dev = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if (!dev) { fprintf(stderr, "audio: %s\n", SDL_GetError()); return -1; }
    chan_init(&bgm);
    for (int i = 0; i < SND_SE_CH; i++) chan_init(&se[i]);
    chan_init(&voice);
    for (int i = 0; i < 3; i++) chan_init(&sysch[i]);
    snprintf(p, sizeof p, "%s/sys.cpk", datadir);
    Cpk sc;
    if (!cpk_open(&sc, p)) {
        sysbank = cpk_read(&sc, 1, &sysbank_n);
        cpk_close(&sc);
    }
    return 0;
}

void snd_quit(void)
{
    if (grab) { SDL_SetAudioPostmixCallback(dev, NULL, NULL); fclose(grab); grab = NULL; }
    chan_free(&bgm);
    for (int i = 0; i < SND_SE_CH; i++) chan_free(&se[i]);
    chan_free(&voice);
    for (int i = 0; i < 3; i++) chan_free(&sysch[i]);
    for (int i = 0; i < SYS_CLIPS; i++) { free(sys_pcm[i]); sys_pcm[i] = NULL; sys_frames[i] = 0; }
    free(sysbank);
    sysbank = NULL;
    cpk_close(&bgm_cpk);
    cpk_close(&se_cpk);
    cpk_close(&vo_cpk);
    if (dev) { SDL_CloseAudioDevice(dev); dev = 0; }
}

void snd_update(void)
{
    if (bgm.id >= 0) bgm_elapsed++;
    if (bgm.fade_step > 0) {
        bgm.gain -= bgm.fade_step;
        if (bgm.gain <= 0) chan_stop(&bgm);
        else if (bgm.st) SDL_SetAudioStreamGain(bgm.st, bgm.gain * gain_bgm() * bgm_scale);
    }
    chan_feed(&bgm);
    for (int i = 0; i < SND_SE_CH; i++) chan_feed(&se[i]);
    chan_feed(&voice);
    for (int i = 0; i < 3; i++) chan_feed(&sysch[i]);
}

// Durante la carga (reejecución del guion) no suena nada: se anota la música y los efectos en bucle y
// al terminar se arrancan (FUN_0043a750: DAT_06981b34 y DAT_06981b28..b30).
static int hold, hold_bgm = -1, hold_se[SND_SE_CH] = {-1, -1, -1};

void snd_hold(int on)
{
    if (on) {
        hold = 1;
        hold_bgm = -1;
        for (int i = 0; i < SND_SE_CH; i++) hold_se[i] = -1;
        chan_stop(&bgm);
        for (int i = 0; i < SND_SE_CH; i++) chan_stop(&se[i]);
        chan_stop(&voice);
        return;
    }
    if (!hold) return;
    hold = 0;
    if (hold_bgm >= 0) snd_bgm_play(hold_bgm);
    for (int i = 0; i < SND_SE_CH; i++)
        if (hold_se[i] >= 0) snd_se_play(i, hold_se[i], 1);
}

void snd_bgm_play(int id)
{
    if (hold) { hold_bgm = id; return; }
    if (id >= 0 && id == bgm.id && bgm.fade_step == 0 && bgm_scale == 1.0f) return;
    bgm_scale = 1.0f;
    bgm_elapsed = 0;
    chan_play(&bgm, &bgm_cpk, id, 1, gain_bgm());
}

void snd_bgm_fade(int frames)
{
    if (hold) { hold_bgm = -1; return; }
    if (frames <= 0) { chan_stop(&bgm); return; }
    bgm.fade_step = bgm.gain / frames;
}

void snd_bgm_set_scale(float scale)
{
    if (scale < 0.0f) scale = 0.0f;
    if (scale > 1.0f) scale = 1.0f;
    bgm_scale = scale;
    if (bgm.st) SDL_SetAudioStreamGain(bgm.st, bgm.gain * gain_bgm() * bgm_scale);
}

void snd_bgm_set_volume(int v)
{
    sv_bgm = v;
    if (bgm.st) SDL_SetAudioStreamGain(bgm.st, bgm.gain * gain_bgm() * bgm_scale);
}

void snd_se_set_volume(int ch, int v)
{
    if (ch < 0 || ch >= SND_SE_CH) return;
    sv_se[ch] = v;
    if (se[ch].st) SDL_SetAudioStreamGain(se[ch].st, se[ch].gain * gain_se(ch));
}

void snd_se_stop(int ch)
{
    if (ch < 0 || ch >= SND_SE_CH) return;
    if (hold) { hold_se[ch] = -1; return; }
    chan_stop(&se[ch]);
}

int snd_bgm_elapsed_frames(void) { return bgm.id >= 0 ? bgm_elapsed : 0; }

int snd_bgm_current(void) { return hold ? hold_bgm : bgm.id; }

void snd_se_play(int ch, int id, int loop)
{
    if (ch < 0 || ch >= SND_SE_CH) ch = 0;
    if (hold) { hold_se[ch] = loop ? id : -1; return; }
    chan_play(&se[ch], &se_cpk, id, loop, gain_se(ch));
}

void snd_se_stop_all(void)
{
    for (int i = 0; i < SND_SE_CH; i++) {
        hold_se[i] = -1;
        chan_stop(&se[i]);
    }
}

void snd_voice_play(int id) { if (!hold) chan_play(&voice, &vo_cpk, id, 0, vol_voice); }

int snd_voice_playing(void)
{
    return voice.pcm && voice.st && (voice.put < voice.frames || SDL_GetAudioStreamQueued(voice.st) > 0);
}

float snd_voice_level(void)
{
    if (!snd_voice_playing()) return 0;
    long queued = SDL_GetAudioStreamQueued(voice.st) / (2 * sizeof(float));
    long pos = (long)voice.put - queued;
    if (pos < 0) pos = 0;
    double acc = 0;
    int cnt = 0;
    for (long i = pos; i < pos + 1600 && i < (long)voice.frames; i++, cnt++) acc += voice.pcm[i * 2] * voice.pcm[i * 2];
    return cnt ? (float)sqrt(acc / cnt) : 0;
}

// Duración de la voz actual en cuadros de 60 Hz (FUN_0042a660: muestras * 60 / frecuencia)
int snd_voice_frames(void)
{
    if (!voice.pcm) return -1;
    return (int)((long long)voice.frames * 60 / 48000);
}

// Para movie.c: el mismo dispositivo y el volumen de música (FUN_00403880 usa DAT_06981b98 / 128)
SDL_AudioDeviceID snd_device(void) { return dev; }
float snd_bgm_volume(void) { return vol_bgm; }

// Para la salida a yomiocr/Anki (opción de ccrt): la voz id de vo.cpk a un WAV mono de 16 bits y 48 kHz
int snd_voice_wav(int id, const char *path)
{
    size_t n, frames;
    uint8_t *d = id >= 0 ? cpk_read(&vo_cpk, id, &n) : NULL;
    if (!d) return -1;
    float *pcm = decode_hca(d, n, &frames);
    free(d);
    if (!pcm) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) { free(pcm); return -1; }
    uint32_t datos = (uint32_t)(frames * 2), rate = 48000, brate = rate * 2;
    uint8_t h[44] = "RIFF....WAVEfmt ";
    uint32_t v32;
    uint16_t v16;
#define P32(o, x) (v32 = (x), memcpy(h + (o), &v32, 4))
#define P16(o, x) (v16 = (x), memcpy(h + (o), &v16, 2))
    P32(4, 36 + datos); P32(16, 16); P16(20, 1); P16(22, 1); P32(24, rate); P32(28, brate); P16(32, 2); P16(34, 16);
    memcpy(h + 36, "data", 4);
    P32(40, datos);
#undef P32
#undef P16
    fwrite(h, 1, 44, f);
    for (size_t i = 0; i < frames; i++) {
        float m = (pcm[i * 2] + pcm[i * 2 + 1]) * 0.5f * 32767.0f;
        int16_t s16 = (int16_t)(m > 32767.0f ? 32767 : m < -32768.0f ? -32768 : m);
        fwrite(&s16, 2, 1, f);
    }
    free(pcm);
    return fclose(f) ? -1 : 0;
}
