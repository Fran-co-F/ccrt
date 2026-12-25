#include "pruebas.h"

#include <stdlib.h>
#include <string.h>

#include "escala.h"
#include "render.h"
#include "snd.h"
#include "texthooker.h"

void pruebas_init(Pruebas *p, Vm *vm)
{
    // CCRT_COVER=archivo acumula qué instrucciones del guion se ejecutaron (se suma a lo que ya tenga el
    // archivo); CCRT_CHOICE_SEED=n hace que -a elija opciones al azar con esa semilla
    p->cover_path = getenv("CCRT_COVER");
    p->nodraw = getenv("CCRT_NODRAW") != NULL;
    if (p->cover_path) vm->cover = calloc(vm->dec_len, 1);
    p->choice_seed = getenv("CCRT_CHOICE_SEED");
    p->choice_rng = p->choice_seed ? (unsigned)atoi(p->choice_seed) * 2654435761u + 1 : 0;
    // CCRT_CHOICE_LOG=archivo: con -a, en cada elección toma la opción visible menos elegida en corridas
    // anteriores (líneas "offset opción veces"); recorre todas las ramas en pocas partidas
    p->choice_log = getenv("CCRT_CHOICE_LOG");
    // CCRT_STATE_DUMP=archivo: con -a, en cada página esperando clic (90 cuadros quieta, para que terminen
    // movimientos y fundidos) y antes de cada elección, agrega vm_dump_state; el clic llega a los 100
    p->state_dump = getenv("CCRT_STATE_DUMP") ? fopen(getenv("CCRT_STATE_DUMP"), "wb") : NULL;
    p->ruta = p->ruta_txt = NULL;
    if (getenv("CCRT_SALTO")) sscanf(getenv("CCRT_SALTO"), "%d:%d", &p->salto_at, &p->salto_modo);
    // CCRT_GUIA=archivo: agrega las elecciones (con su texto) y los finales marcados (op 39 subcomando 1)
    if (getenv("CCRT_GUIA")) vm->guia = fopen(getenv("CCRT_GUIA"), "a");
    p->audio_t = NULL;
    if (getenv("CCRT_RUTA")) {
        char n[4096];
        snprintf(n, sizeof n, "%s.st", getenv("CCRT_RUTA"));
        p->ruta = fopen(n, "wb");
        snprintf(n, sizeof n, "%s.txt", getenv("CCRT_RUTA"));
        p->ruta_txt = fopen(n, "w");
        p->ctrl = 1;
    }
    p->entradas = getenv("CCRT_ENTRADAS") ? fopen(getenv("CCRT_ENTRADAS"), "r") : NULL;
    p->espera = 0;
    p->held = 0;
    p->mando = 0;
    p->nclog = 0;
    if (p->choice_log) {
        FILE *f = fopen(p->choice_log, "r");
        unsigned at;
        int o, n;
        while (f && p->nclog < CLOG_MAX && fscanf(f, "%u %d %d", &at, &o, &n) == 3) {
            p->clog[p->nclog].at = at;
            p->clog[p->nclog].opt = o;
            p->clog[p->nclog].n = n;
            p->nclog++;
        }
        if (f) fclose(f);
    }
}

// CCRT_AUDIO, con el dispositivo de audio ya abierto (después de snd_init)
void pruebas_audio(Pruebas *p)
{
    if (getenv("CCRT_AUDIO")) {
        char n[4096];
        snprintf(n, sizeof n, "%s.f32", getenv("CCRT_AUDIO"));
        if (snd_grabar(n)) fprintf(stderr, "no pude grabar el audio en %s\n", n);
        snprintf(n, sizeof n, "%s.t", getenv("CCRT_AUDIO"));
        p->audio_t = fopen(n, "w");
    }
}

void pruebas_autoplay(Pruebas *p, App *a, Entrada *in)
{
    Vm *vm = &a->vm;
    if (p->state_dump && (vm->wait == W_CLICK || vm->wait == W_CHOICE) && !a->skip_mode) {
        if (++p->waited == 90) {
            uint8_t st[VM_STATE_SIZE];
            vm_dump_state(vm, st);
            fwrite(st, 1, sizeof st, p->state_dump);
            fflush(p->state_dump);
            if (p->audio_t) {
                int ch, rate;
                uint32_t n = snd_grabado(&ch, &rate);
                fprintf(p->audio_t, "%u %d %d\n", n, ch, rate);
                fflush(p->audio_t);
            }
        }
        if (p->waited <= 100) return;
        p->waited = 0;
    }
    if (p->ruta && vm->wait == W_CHOICE) {
        // como og_ruta.py: 90 cuadros quieta en la elección, registro, y la opción a los 100
        if (++p->waited == 90) pruebas_ruta_registro(p, vm);
        if (p->waited <= 100) return;
        p->waited = 0;
    }
    if (vm->wait == W_CLICK && !a->skip_mode && !p->ruta && (p->state_dump || ++p->waited > 20)) { in->click = 1; p->waited = 0; }
    if (vm->wait == W_CHOICE) {
        a->hover = 0;
        if (p->choice_log && vm->choice.nopt > 0) {
            uint32_t at = vm->scene_off[vm->scene] + vm->pc;   // la instrucción de la elección
            int best = 0, bestn = 1 << 30;
            for (int i = 0; i < vm->choice.nopt; i++) {
                int o = vm->choice.index[i], n = 0;
                for (int k = 0; k < p->nclog; k++)
                    if (p->clog[k].at == at && p->clog[k].opt == o) { n = p->clog[k].n; break; }
                if (n < bestn) { bestn = n; best = i; }
            }
            a->hover = best;
            int o = vm->choice.index[best], k;
            for (k = 0; k < p->nclog; k++) if (p->clog[k].at == at && p->clog[k].opt == o) break;
            if (k == p->nclog && p->nclog < CLOG_MAX) {
                p->clog[k].at = at;
                p->clog[k].opt = o;
                p->clog[k].n = 0;
                p->nclog++;
            }
            if (k < CLOG_MAX) p->clog[k].n++;
            if (p->verbose) fprintf(stderr, "elección: opción %d de %d\n", a->hover, vm->choice.nopt);
        } else if (p->choice_seed && vm->choice.nopt > 0) {
            p->choice_rng = p->choice_rng * 1103515245u + 12345u;
            a->hover = (int)((p->choice_rng >> 16) % (unsigned)vm->choice.nopt);
            if (p->verbose) fprintf(stderr, "elección: opción %d de %d\n", a->hover, vm->choice.nopt);
        }
        if (vm->guia && vm->choice.nopt > 0) {
            fprintf(vm->guia, "elección escena %d pc %u opción %d de %d: %s\n", vm->scene,
                    vm->scene_off[vm->scene] + vm->pc, a->hover, vm->choice.nopt, vm->choice.text[a->hover]);
            fflush(vm->guia);
        }
        if (p->ruta_txt) {
            fprintf(p->ruta_txt, "%u %d %d\n", vm->scene_off[vm->scene] + vm->pc, vm->choice.nopt, a->hover);
            fflush(p->ruta_txt);
        }
        in->click = 1;
    }
}

void pruebas_ruta_registro(Pruebas *p, Vm *vm)
{
    uint8_t st[VM_STATE_SIZE + VM_SOUND_SIZE];
    vm_dump_state(vm, st);
    vm_dump_sound(vm, st + VM_STATE_SIZE);
    fwrite(st, 1, sizeof st, p->ruta);
    fflush(p->ruta);
}

static void boton_raton(App *a, Uint32 tipo, SDL_MouseID which, int boton, float x, float y)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = tipo;
    if (tipo == SDL_EVENT_MOUSE_MOTION) {
        e.motion.windowID = SDL_GetWindowID(a->win);
        e.motion.which = which;
        e.motion.x = x;
        e.motion.y = y;
    } else {
        e.button.windowID = SDL_GetWindowID(a->win);
        e.button.which = which;
        e.button.button = (Uint8)boton;
        e.button.down = tipo == SDL_EVENT_MOUSE_BUTTON_DOWN;
        e.button.x = x;
        e.button.y = y;
    }
    entrada_evento(&e);
}

// Como lo manda SDL: el dedo, y el primero además como mouse (SDL_TOUCH_MOUSEID)
static void dedo(App *a, Uint32 tipo, int cual, float x, float y)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = tipo;
    e.tfinger.windowID = SDL_GetWindowID(a->win);
    e.tfinger.fingerID = (SDL_FingerID)cual;
    e.tfinger.x = x / SW;
    e.tfinger.y = y / SH;
    entrada_evento(&e);
    if (cual != 1) return;
    Uint32 m = tipo == SDL_EVENT_FINGER_DOWN ? SDL_EVENT_MOUSE_BUTTON_DOWN : tipo == SDL_EVENT_FINGER_UP ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_MOUSE_MOTION;
    boton_raton(a, m, SDL_TOUCH_MOUSEID, SDL_BUTTON_LEFT, x, y);
}

void pruebas_entradas(Pruebas *p, App *a)
{
    char l[1200], arg[1100];
    if (!p->entradas) return;
    if (p->espera > 0) { p->espera--; return; }
    while (fgets(l, sizeof l, p->entradas)) {
        float x = 0, y = 0;
        int n = 0;
        l[strcspn(l, "\n")] = 0;
        if (sscanf(l, "espera %d", &n) == 1) { p->espera = n - 1; return; }
        else if (sscanf(l, "tecla %1099s", arg) == 1) {
            SDL_Event e;
            SDL_zero(e);
            e.type = SDL_EVENT_KEY_DOWN;
            char *t = strncmp(arg, "Shift+", 6) ? arg : arg + 6;
            if (t != arg) e.key.mod = SDL_KMOD_LSHIFT;
            for (char *c = t; *c; c++) if (*c == '_') *c = ' ';
            e.key.key = SDL_GetKeyFromName(t);
            e.key.down = true;
            entrada_evento(&e);
        } else if (sscanf(l, "mueve %f %f", &x, &y) == 2) boton_raton(a, SDL_EVENT_MOUSE_MOTION, 0, 0, x, y);
        else if (sscanf(l, "aprieta %f %f", &x, &y) == 2) { boton_raton(a, SDL_EVENT_MOUSE_BUTTON_DOWN, 0, SDL_BUTTON_LEFT, x, y); p->held = 1; }
        else if (sscanf(l, "suelta %f %f", &x, &y) == 2) { boton_raton(a, SDL_EVENT_MOUSE_BUTTON_UP, 0, SDL_BUTTON_LEFT, x, y); p->held = 0; }
        else if (sscanf(l, "derecho %f %f", &x, &y) == 2) boton_raton(a, SDL_EVENT_MOUSE_BUTTON_DOWN, 0, SDL_BUTTON_RIGHT, x, y);
        else if (sscanf(l, "rueda %d", &n) == 1) {
            SDL_Event e;
            SDL_zero(e);
            e.type = SDL_EVENT_MOUSE_WHEEL;
            e.wheel.y = (float)n;
            entrada_evento(&e);
        } else if (sscanf(l, "dedo %d %f %f", &n, &x, &y) == 3) { dedo(a, SDL_EVENT_FINGER_DOWN, n, x, y); if (n == 1) p->held = 1; }
        else if (sscanf(l, "desliza %d %f %f", &n, &x, &y) == 3) dedo(a, SDL_EVENT_FINGER_MOTION, n, x, y);
        else if (sscanf(l, "levanta %d %f %f", &n, &x, &y) == 3) { dedo(a, SDL_EVENT_FINGER_UP, n, x, y); if (n == 1) p->held = 0; }
        else if (sscanf(l, "mando %x", (unsigned *)&n) == 1) p->mando = (uint32_t)n;
        else if (sscanf(l, "estado %1099s", arg) == 1) {   // la partida: para ver que una pantalla no la toque
            FILE *f = fopen(arg, "wb");
            uint8_t st[VM_STATE_SIZE + VM_SOUND_SIZE];
            vm_dump_state(&a->vm, st);
            vm_dump_sound(&a->vm, st + VM_STATE_SIZE);
            if (f) { fwrite(st, 1, sizeof st, f); fclose(f); }
        } else if (sscanf(l, "imagen %1099s", arg) == 1) {   // el cuadro anterior, sin el filtro
            SDL_Texture *t = SDL_GetRenderTarget(ren);
            SDL_SetRenderTarget(ren, frame_tex);
            SDL_Surface *sf = SDL_RenderReadPixels(ren, NULL);
            SDL_SetRenderTarget(ren, t);
            if (sf) SDL_SaveBMP(sf, arg);
            SDL_DestroySurface(sf);
        } else if (sscanf(l, "pagina %1099s", arg) == 1) {   // qué pantallas hay y, si está, la página de ccrt
            FILE *f = fopen(arg, "w");
            if (!f) continue;
            fprintf(f, "abierta %d\nopcion %d pestaña %d foco %d\ntitulo %d menu %d historial %d corre %d\n", a->in_prop, a->in_opt,
                    a->opt.tab, a->opt.focus, a->in_title, a->in_menu, a->in_bl, a->running);
            fprintf(f, "bgm %d voz %d\ntexthooker %d\nfiltro_en_uso %s\n", snd_bgm_current(), snd_voice_playing(),
                    texthooker_puerto(), escala_nombre(escala_actual()));
            if (a->in_prop) propias_volcar(&a->prop, &sys0, f);
            fclose(f);
        } else if (l[0] && l[0] != '#') fprintf(stderr, "CCRT_ENTRADAS: no entiendo «%s»\n", l);
    }
}

static void guardar_captura(Pruebas *p, const char *prefijo, int verbose_vm, Vm *vm)
{
    SDL_Surface *sf = SDL_RenderReadPixels(ren, NULL);
    if (!sf) return;
    char fn[1200];
    snprintf(fn, sizeof fn, "%s/%s%04d.bmp", p->shots, prefijo, p->nshot++);
    if (verbose_vm)
        for (int i = 0; i < VM_SLOTS; i++) {
            Slot *q = &vm->slot[i];
            if (q->mode || q->img >= 0)
                printf("  capa %d img %d modo %d z %d pos %d,%d esc %d,%d org %d,%d argb %d,%d,%d,%d anim %d,%d\n", i,
                       q->img, q->mode, q->z, q->x, q->y, q->sx, q->sy, q->ox, q->oy, q->rgba[0], q->rgba[1],
                       q->rgba[2], q->rgba[3], q->anim[0], q->anim[1]);
        }
    if (verbose_vm) printf("captura %s\n", fn);
    SDL_SaveBMP(sf, fn);
    SDL_DestroySurface(sf);
}

void pruebas_captura(Pruebas *p, int frame, const char *prefijo)
{
    if (p->shots && p->nshot < p->max_shots && p->shot_at && frame == p->shot_at) guardar_captura(p, prefijo, 0, NULL);
}

void pruebas_captura_juego(Pruebas *p, App *a)
{
    // con CCRT_STATE_DUMP, en el mismo cuadro del registro (90 quieta), para comparar con og_estado.py --capturas
    int en_registro = p->state_dump && (a->vm.wait == W_CLICK || a->vm.wait == W_CHOICE) && p->waited == 90;
    if (p->shots && p->nshot < p->max_shots &&
        ((p->shot_at && a->frame == p->shot_at) ||
         (!p->shot_at && (p->state_dump ? en_registro : a->vm.wait == W_CLICK && p->waited == 20))))
        guardar_captura(p, "", p->verbose, &a->vm);
}

void pruebas_fin(Pruebas *p, Vm *vm)
{
    if (p->choice_log) {
        FILE *f = fopen(p->choice_log, "w");
        for (int k = 0; f && k < p->nclog; k++) fprintf(f, "%u %d %d\n", p->clog[k].at, p->clog[k].opt, p->clog[k].n);
        if (f) fclose(f);
    }
    if (vm->cover) {   // sumar a la cobertura anterior (mismo tamaño = mismo sn.bin)
        uint8_t *old = calloc(vm->dec_len, 1);
        FILE *cf = fopen(p->cover_path, "rb");
        if (cf) {
            if (fread(old, 1, vm->dec_len, cf) == vm->dec_len)
                for (size_t i = 0; i < vm->dec_len; i++) vm->cover[i] |= old[i];
            fclose(cf);
        }
        if ((cf = fopen(p->cover_path, "wb"))) { fwrite(vm->cover, 1, vm->dec_len, cf); fclose(cf); }
        free(old);
        free(vm->cover);
    }
}
