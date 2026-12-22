#include "mods.h"
#include "movie.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
#include <stdio.h>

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
    while (SDL_PollEvent(&e)) {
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

int movie_play(SDL_Renderer *ren, const char *datadir, int index, int skippable, void (*present)(void), int fast,
               int max_frames, const char *shot)
{
    if (index < 0 || index > 2) return MOVIE_ERROR;
    char path[1200];
    char rel[64];
    snprintf(rel, sizeof rel, "movie/%s", names[index]);
    mods_archivo(datadir, rel, path, sizeof path);   // un mod puede traer otro video (mods.h)
    AVFormatContext *fc = NULL;
    if (avformat_open_input(&fc, path, NULL, NULL) < 0) {
        fprintf(stderr, "no pude abrir %s\n", path);
        return MOVIE_ERROR;
    }
    int ret = MOVIE_ERROR;
    AVCodecContext *vc = NULL, *ac = NULL;
    SwrContext *swr = NULL;
    SDL_AudioStream *st = NULL;
    SDL_Texture *tex = NULL;
    AVPacket *pkt = av_packet_alloc();
    AVFrame *vf = av_frame_alloc(), *af = av_frame_alloc();
    if (!pkt || !vf || !af || avformat_find_stream_info(fc, NULL) < 0) goto out;
    int vs = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    int as = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (vs < 0 || open_dec(fc, vs, &vc)) { fprintf(stderr, "%s: sin video decodificable\n", path); goto out; }
    if (as >= 0 && !open_dec(fc, as, &ac)) {
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_FLT, RATE, &ac->ch_layout, ac->sample_fmt,
                                ac->sample_rate, 0, NULL) < 0 || swr_init(swr) < 0)
            swr_free(&swr);
        SDL_AudioDeviceID dev = snd_device();
        if (swr && dev) {
            SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, RATE};
            st = SDL_CreateAudioStream(&spec, NULL);
            if (st) {
                SDL_SetAudioStreamGain(st, snd_bgm_volume());   // FUN_00403880: volumen de DAT_06981b98
                SDL_BindAudioStream(dev, st);
            }
        }
    }
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, vc->width, vc->height);
    if (!tex) { fprintf(stderr, "movie: %s\n", SDL_GetError()); goto out; }

    double tb = av_q2d(fc->streams[vs]->time_base);
    uint64_t t0 = SDL_GetTicksNS();
    int eof = 0, have = 0, nframes = 0;
    double pts = 0;
    ret = MOVIE_DONE;
    for (;;) {
        int k = poll_skip(skippable);
        if (k == 2) { ret = MOVIE_QUIT; break; }
        if (k == 1) { ret = MOVIE_SKIPPED; break; }
        // Leer hasta tener el próximo cuadro de video; el audio se encola a medida que aparece.
        while (!have) {
            int r = avcodec_receive_frame(vc, vf);
            if (r == 0) {
                have = 1;
                int64_t p = vf->best_effort_timestamp;
                pts = p == AV_NOPTS_VALUE ? pts + 1.0 / 30 : p * tb;
                break;
            }
            // vaciado el decodificador después del fin del archivo: no hay más cuadros
            if (r == AVERROR_EOF || eof) break;
            if (av_read_frame(fc, pkt) < 0) {
                eof = 1;
                avcodec_send_packet(vc, NULL);
                if (ac) { avcodec_send_packet(ac, NULL); push_audio(ac, swr, af, st); }
                continue;
            }
            if (pkt->stream_index == vs) avcodec_send_packet(vc, pkt);
            else if (ac && pkt->stream_index == as && avcodec_send_packet(ac, pkt) >= 0) push_audio(ac, swr, af, st);
            av_packet_unref(pkt);
        }
        if (!have) {   // fin del video: esperar a que termine el audio encolado
            if (fast || !st || SDL_GetAudioStreamQueued(st) <= 0) break;
            SDL_Delay(5);
            continue;
        }
        double now = (SDL_GetTicksNS() - t0) / 1e9;
        if (!fast && now < pts) { SDL_Delay(1); continue; }
        if (vf->format == AV_PIX_FMT_YUV420P)
            SDL_UpdateYUVTexture(tex, NULL, vf->data[0], vf->linesize[0], vf->data[1], vf->linesize[1], vf->data[2],
                                 vf->linesize[2]);
        av_frame_unref(vf);
        have = 0;
        nframes++;
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_RenderTexture(ren, tex, NULL, NULL);
        int last = max_frames > 0 && nframes >= max_frames;
        if (last && shot) {
            SDL_Surface *sf = SDL_RenderReadPixels(ren, NULL);
            if (sf) { SDL_SaveBMP(sf, shot); SDL_DestroySurface(sf); }
        }
        present();
        if (last) break;
    }
    if (getenv("CCRT_DEBUG_AUDIO") || fast) fprintf(stderr, "video %s: %d cuadros\n", names[index], nframes);
out:
    if (st) SDL_DestroyAudioStream(st);
    if (tex) SDL_DestroyTexture(tex);
    swr_free(&swr);
    avcodec_free_context(&vc);
    avcodec_free_context(&ac);
    av_frame_free(&vf);
    av_frame_free(&af);
    av_packet_free(&pkt);
    avformat_close_input(&fc);
    return ret;
}
