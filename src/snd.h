// Audio: HCA (bgm.cpk, se.cpk, vo.cpk) decodificado con libavcodec y reproducido con SDL3.
#pragma once
#include "arc.h"

enum { SND_SE_CH = 3 };

int snd_init(const char *datadir);
void snd_quit(void);
void snd_update(void);                    // llamar una vez por cuadro (loop de la música)

void snd_bgm_play(int id);                // -1 = parar
void snd_bgm_fade(int frames);            // bajar la música hasta 0 en N cuadros
void snd_bgm_set_scale(float scale);      // escala temporal 0..1 del volumen de BGM (reproductor MUSIC)
int snd_bgm_elapsed_frames(void);         // cuadros de 60 Hz desde que empezó la pista actual
int snd_bgm_current(void);
void snd_se_play(int ch, int id, int loop);
void snd_se_stop_all(void);
void snd_se_stop(int ch);
// pruebas: grabar la mezcla (float32 crudo) y cuántos cuadros de audio van (canales y frecuencia)
int snd_grabar(const char *path);
uint32_t snd_grabado(int *ch, int *rate);
// volumen del guion (0..100) de la música y de un canal de efectos (ops 74/75 y sus fundidos)
void snd_bgm_set_volume(int v);
void snd_se_set_volume(int ch, int v);
void snd_voice_play(int id);              // -1 = parar
int snd_voice_wav(int id, const char *path);   // la voz a un WAV (salida a yomiocr/Anki)
int snd_voice_playing(void);
float snd_voice_level(void);              // 0..1, para mover la boca
int snd_voice_frames(void);               // duración de la voz en cuadros (-1 = ninguna)
void snd_sys_play(int k);                 // sys.cpk #1: 1 confirmar, 2 cancelar, 4 mover el cursor
void snd_set_volumes(int voice, int bgm, int se, int sys);   // FUN_00422db0: valores 0..128 de savedata.bin
void snd_hold(int on);                    // 1: anotar sin sonar (carga); 0: arrancar música y bucles anotados
#include <SDL3/SDL.h>
SDL_AudioDeviceID snd_device(void);          // dispositivo abierto (0 si no hay audio)
float snd_bgm_volume(void);                  // volumen de música 0..1
