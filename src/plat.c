#include "plat.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef __ANDROID__
#include <jni.h>
#include "conf.h"
#endif

// Linux y los BSD siguen XDG; macOS, Windows, Android y el navegador usan la carpeta de datos de SDL
#if (defined(__unix__) || defined(__unix)) && !defined(__APPLE__) && !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
#define CON_XDG 1
#endif

const char *plat_dir_datos(void)
{
    static char d[1024];
    if (d[0]) return d;
#ifdef __EMSCRIPTEN__
    snprintf(d, sizeof d, "/ccrt/");   // IndexedDB, montada por web/ccrt.js antes de arrancar
#else
    char *p = SDL_GetPrefPath("ccrt", "ccrt");
    snprintf(d, sizeof d, "%s", p ? p : "./");
    SDL_free(p);
#endif
    SDL_CreateDirectory(d);
    return d;
}

#ifdef __EMSCRIPTEN__
EM_JS(void, web_persistir, (void), { if (Module.ccrtPersistir) Module.ccrtPersistir(); });
EM_JS(void, web_texto, (const char *t), { if (Module.ccrtTexto) Module.ccrtTexto(UTF8ToString(t)); });
// Tamaño en píxeles CSS que la página le da al canvas (web/index.html), empaquetado como ancho << 16 | alto
EM_JS(int, web_lienzo, (void), {
    var c = Module.canvas;
    if (!c) return 0;
    var r = c.getBoundingClientRect();
    return Math.round(r.width) * 65536 + Math.round(r.height);
});
#endif

void plat_persistir(void)
{
#ifdef __EMSCRIPTEN__
    web_persistir();
#endif
}

void plat_texto_linea(const char *utf8)
{
#ifdef __EMSCRIPTEN__
    web_texto(utf8);
#else
    (void)utf8;
#endif
}

static const char *pref(const char *sub, char *buf, size_t cap)
{
    snprintf(buf, cap, "%.1000s%s", plat_dir_datos(), sub);
    SDL_CreateDirectory(buf);
    return buf;
}

const char *plat_dir_config(void)
{
    static char d[1024];
    if (d[0]) return d;
#ifdef CON_XDG
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(d, sizeof d, "%s/ccrt/", x);
    else if (h && *h) snprintf(d, sizeof d, "%s/.config/ccrt/", h);
    if (d[0]) { SDL_CreateDirectory(d); return d; }
#endif
    return pref("", d, sizeof d);
}

#ifdef __ANDROID__
// Llama a un método estático sin argumentos de android.os.Environment; con una excepción pendiente, la limpia
static int jni_ok(JNIEnv *env)
{
    if (!(*env)->ExceptionCheck(env)) return 1;
    (*env)->ExceptionClear(env);
    return 0;
}

// Environment.getExternalStorageDirectory().getAbsolutePath(): la raíz del almacenamiento compartido
static int raiz_compartida(char *out, size_t cap)
{
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    if (!env) return 0;
    int ok = 0;
    jclass ec = (*env)->FindClass(env, "android/os/Environment");
    jmethodID m = ec ? (*env)->GetStaticMethodID(env, ec, "getExternalStorageDirectory", "()Ljava/io/File;") : NULL;
    jobject f = m ? (*env)->CallStaticObjectMethod(env, ec, m) : NULL;
    if (jni_ok(env) && f) {
        jclass fc = (*env)->GetObjectClass(env, f);
        jmethodID ap = (*env)->GetMethodID(env, fc, "getAbsolutePath", "()Ljava/lang/String;");
        jstring s = ap ? (jstring)(*env)->CallObjectMethod(env, f, ap) : NULL;
        if (jni_ok(env) && s) {
            const char *c = (*env)->GetStringUTFChars(env, s, NULL);
            if (c) { snprintf(out, cap, "%s", c); ok = 1; (*env)->ReleaseStringUTFChars(env, s, c); }
            (*env)->DeleteLocalRef(env, s);
        }
        (*env)->DeleteLocalRef(env, fc);
        (*env)->DeleteLocalRef(env, f);
    }
    if (ec) (*env)->DeleteLocalRef(env, ec);
    jni_ok(env);
    return ok;
}

// Android 11+: abre el ajuste «acceso a todos los archivos» de esta app
// (Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION con package:<paquete>)
static void abrir_ajuste_archivos(void)
{
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (!env || !act) return;
    jclass ac = (*env)->GetObjectClass(env, act);
    jmethodID gp = (*env)->GetMethodID(env, ac, "getPackageName", "()Ljava/lang/String;");
    jstring pkg = (jstring)(*env)->CallObjectMethod(env, act, gp);
    const char *c = jni_ok(env) && pkg ? (*env)->GetStringUTFChars(env, pkg, NULL) : NULL;
    char uri[300];
    snprintf(uri, sizeof uri, "package:%s", c ? c : "");
    if (c) (*env)->ReleaseStringUTFChars(env, pkg, c);
    jclass uc = (*env)->FindClass(env, "android/net/Uri");
    jmethodID parse = (*env)->GetStaticMethodID(env, uc, "parse", "(Ljava/lang/String;)Landroid/net/Uri;");
    jstring us = (*env)->NewStringUTF(env, uri);
    jobject u = (*env)->CallStaticObjectMethod(env, uc, parse, us);
    jclass ic = (*env)->FindClass(env, "android/content/Intent");
    jmethodID ctor = (*env)->GetMethodID(env, ic, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
    jstring accion = (*env)->NewStringUTF(env, "android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION");
    jobject it = jni_ok(env) ? (*env)->NewObject(env, ic, ctor, accion, u) : NULL;
    jmethodID sa = (*env)->GetMethodID(env, ac, "startActivity", "(Landroid/content/Intent;)V");
    if (it && jni_ok(env)) (*env)->CallVoidMethod(env, act, sa, it);
    jni_ok(env);
    jobject refs[] = {it, accion, ic, u, us, uc, pkg, ac, act};
    for (size_t i = 0; i < sizeof refs / sizeof refs[0]; i++)
        if (refs[i]) (*env)->DeleteLocalRef(env, refs[i]);
}

static void permiso_cb(void *ud, const char *permiso, bool dado) { (void)ud; (void)permiso; (void)dado; }
#endif

static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

void plat_juego_de_dialogo(const char *r, char *out, size_t cap)
{
    snprintf(out, cap, "%s", r);
#ifdef __ANDROID__
    const char *doc = strstr(r, "/document/");
    if (!strncmp(r, "content://com.android.externalstorage.documents/", 48) && doc) {
        char id[1100];   // "primary:ccrt/juego/cc.exe", sin %xx
        size_t n = 0;
        for (const char *s = doc + 10; *s && n + 1 < sizeof id; s++) {
            if (*s == '%' && hex(s[1]) >= 0 && hex(s[2]) >= 0) { id[n++] = (char)(hex(s[1]) * 16 + hex(s[2])); s += 2; }
            else id[n++] = *s;
        }
        id[n] = 0;
        char *dos = strchr(id, ':');
        if (dos) {
            *dos = 0;
            if (!strcmp(id, "primary")) snprintf(out, cap, "/storage/emulated/0/%s", dos + 1);
            else snprintf(out, cap, "/storage/%s/%s", id, dos + 1);   // tarjeta SD: el id es el del volumen
        }
    }
    char *b = strrchr(out, '/');   // el archivo elegido -> su carpeta
    if (b && b != out) *b = 0;
#else
    (void)hex;
#endif
    size_t n = strlen(out);
    while (n > 1 && (out[n - 1] == '/' || out[n - 1] == '\\')) out[--n] = 0;
    if (n >= 5 && (out[n - 5] == '/' || out[n - 5] == '\\') && !SDL_strcasecmp(out + n - 4, "data")) out[n - 5] = 0;
}

void plat_ruta_real(const char *ruta, char *out, size_t cap)
{
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
    char *r = realpath(ruta, NULL);
    snprintf(out, cap, "%s", r ? r : ruta);
    free(r);
#else
    snprintf(out, cap, "%s", ruta);
#endif
}

const char *plat_dir_compartida(void)
{
#ifdef __ANDROID__
    static char d[1100];
    static int hecho;
    if (hecho) return d[0] ? d : NULL;
    hecho = 1;
    char raiz[1024];
    if (!raiz_compartida(raiz, sizeof raiz)) return NULL;
    snprintf(d, sizeof d, "%s/ccrt/", raiz);
    // Con permiso se puede crear y escribir; sin permiso falla (es la forma de saberlo en cualquier versión)
    char prueba[1200];
    snprintf(prueba, sizeof prueba, "%s.prueba", d);
    SDL_CreateDirectory(d);
    FILE *f = fopen(prueba, "wb");
    if (!f) { d[0] = 0; return NULL; }
    fclose(f);
    remove(prueba);
    return d;
#else
    return NULL;
#endif
}

void plat_pedir_archivos(void)
{
#ifdef __ANDROID__
    if (plat_dir_compartida() || !strcmp(conf_get("archivos_compartidos", ""), "no")) return;
    static const SDL_MessageBoxButtonData b[2] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Allow"},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Not now"},
    };
    const SDL_MessageBoxData mb = {
        SDL_MESSAGEBOX_INFORMATION, NULL, "ccrt",
        "ccrt can keep the game and the saves in a shared folder, ccrt/, so they can be copied over USB and the "
        "saves synced with Syncthing. That needs access to all files.\n\n"
        "After allowing it, open ccrt again. \"Not now\" doesn't ask again (archivos_compartidos in ccrt.ini).",
        2, b, NULL};
    int r = 0;
    if (!SDL_ShowMessageBox(&mb, &r) || r != 1) { conf_set("archivos_compartidos", "no"); return; }
    if (SDL_GetAndroidSDKVersion() >= 30) abrir_ajuste_archivos();
    else SDL_RequestAndroidPermission("android.permission.WRITE_EXTERNAL_STORAGE", permiso_cb, NULL);
#endif
}

const char *plat_dir_juego(void)
{
#ifdef __ANDROID__
    static char d[1200];
    // Con la carpeta compartida, ccrt/juego si tiene el juego (se copia por USB, sin adb)
    const char *c = plat_dir_compartida();
    if (c) {
        char sn[1300];
        snprintf(d, sizeof d, "%sjuego", c);
        snprintf(sn, sizeof sn, "%s/data/sn.bin", d);
        SDL_CreateDirectory(d);
        FILE *f = fopen(sn, "rb");
        if (f) { fclose(f); return d; }
    }
    const char *ext = SDL_GetAndroidExternalStoragePath();   // no pide permisos
    if (!ext) return NULL;
    snprintf(d, sizeof d, "%s/juego", ext);
    // La carpeta la crea la app: adb (usuario shell) no puede crear carpetas dentro de Android/data/<paquete>
    // en Android 11+, pero sí copiar a una que ya existe
    SDL_CreateDirectory(d);
    return d;
#else
    // Escritorio: el ejecutable copiado en la carpeta del juego (al lado de cc.exe y data/)
    static char d[1100];
    const char *base = SDL_GetBasePath();
    if (!base) return NULL;
    char sn[1200];
    snprintf(sn, sizeof sn, "%sdata/sn.bin", base);
    FILE *f = fopen(sn, "rb");
    if (!f) return NULL;
    fclose(f);
    snprintf(d, sizeof d, "%s", base);
    size_t n = strlen(d);
    if (n > 1 && (d[n - 1] == '/' || d[n - 1] == '\\')) d[n - 1] = 0;
    return d;
#endif
}

int plat_args(char **out, int max)
{
    const char *j = plat_dir_juego();
    if (!j) return 0;
    static char buf[1024];
    char ruta[1100];
#ifdef __ANDROID__
    snprintf(ruta, sizeof ruta, "%.1000s/../args.txt", j);   // al lado de juego/
#else
    snprintf(ruta, sizeof ruta, "%.1000s/args.txt", j);      // en la carpeta del juego, al lado del ejecutable
#endif
    FILE *f = fopen(ruta, "rb");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    int k = 0;
    char *estado = NULL;
    for (char *t = SDL_strtok_r(buf, " \t\r\n", &estado); t && k < max; t = SDL_strtok_r(NULL, " \t\r\n", &estado))
        out[k++] = t;
    return k;
}

const char *plat_dir_temp(void)
{
    static char d[1024];
    if (d[0]) return d;
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && *rt) {
        snprintf(d, sizeof d, "%s/ccrt/", rt);
        SDL_CreateDirectory(d);
        return d;
    }
    return pref("tmp/", d, sizeof d);
}

void plat_hora_local(time_t t, struct tm *tm)
{
#ifdef _WIN32
    localtime_s(tm, &t);
#else
    localtime_r(&t, tm);
#endif
}

void plat_ahora(struct timespec *ts)
{
    SDL_Time t = 0;
    SDL_GetCurrentTime(&t);   // nanosegundos desde 1970 (UTC)
    ts->tv_sec = (time_t)(t / 1000000000);
    ts->tv_nsec = (long)(t % 1000000000);
}

/* ---- archivos del juego ---- */

struct PlatArchivo {
    FILE *f;
    int64_t tam;
#ifdef __EMSCRIPTEN__
    char *web;   // ruta en Module.ccrtArchivos (web/ccrt.js), o NULL si es del sistema de archivos
#endif
};

#ifdef __EMSCRIPTEN__
// Module.ccrtArchivos: Map de ruta -> {tam, leer(pos, n) -> Promise<Uint8Array>} (web/ccrt.js)
EM_JS(double, web_tam, (const char *ruta), {
    const a = Module.ccrtArchivos && Module.ccrtArchivos.get(UTF8ToString(ruta));
    return a ? a.tam : -1;
});
// Si la promesa se rechazara, Asyncify no volvería nunca y el juego quedaría congelado sin aviso: se
// reintenta y, si sigue fallando, se devuelve -1 como un fread fallido.
EM_ASYNC_JS(int, web_leer, (const char *ruta, double pos, void *buf, int n), {
    const r = UTF8ToString(ruta);
    const a = Module.ccrtArchivos.get(r);
    if (!a) return -1;
    for (let i = 1; i <= 3; i++) {
        try {
            const d = await a.leer(pos, n);
            HEAPU8.set(d, buf);
            return d.length;
        } catch (e) {
            console.error(`ccrt: no pude leer ${r} (${pos}+${n}), intento ${i}: ${e}`);
            await new Promise((ok) => setTimeout(ok, 100 * i));
        }
    }
    return -1;
});
#endif

static int buscar_pos(FILE *f, int64_t pos)
{
#ifdef _WIN32
    return _fseeki64(f, pos, SEEK_SET);
#else
    return fseeko(f, (off_t)pos, SEEK_SET);
#endif
}

PlatArchivo *plat_abrir(const char *ruta)
{
    PlatArchivo *a = calloc(1, sizeof *a);
    if (!a) return NULL;
#ifdef __EMSCRIPTEN__
    double t = web_tam(ruta);
    if (t >= 0) {
        a->tam = (int64_t)t;
        a->web = SDL_strdup(ruta);
        return a;
    }
#endif
    a->f = fopen(ruta, "rb");
    if (!a->f) { free(a); return NULL; }
#ifdef _WIN32
    _fseeki64(a->f, 0, SEEK_END);
    a->tam = _ftelli64(a->f);
#else
    fseeko(a->f, 0, SEEK_END);
    a->tam = (int64_t)ftello(a->f);
#endif
    return a;
}

int64_t plat_tam(const PlatArchivo *a) { return a->tam; }

size_t plat_leer(PlatArchivo *a, int64_t pos, void *buf, size_t n)
{
    if (pos < 0 || pos >= a->tam) return 0;
    if ((int64_t)n > a->tam - pos) n = (size_t)(a->tam - pos);
#ifdef __EMSCRIPTEN__
    if (a->web) {
        size_t hecho = 0;   // de a 64 MB, para no pedirle al navegador pedazos enormes
        while (hecho < n) {
            int k = (int)(n - hecho > (64u << 20) ? (64u << 20) : n - hecho);
            int r = web_leer(a->web, (double)(pos + (int64_t)hecho), (char *)buf + hecho, k);
            if (r <= 0) break;
            hecho += (size_t)r;
        }
        return hecho;
    }
#endif
    if (buscar_pos(a->f, pos)) return 0;
    return fread(buf, 1, n, a->f);
}

int plat_existe(const char *ruta)
{
#ifdef __EMSCRIPTEN__
    if (web_tam(ruta) >= 0) return 1;
#endif
    SDL_PathInfo pi;
    return SDL_GetPathInfo(ruta, &pi) && pi.type == SDL_PATHTYPE_FILE;
}

#ifdef __EMSCRIPTEN__
// Las claves de Module.ccrtArchivos que empiezan con dir/, sin ese prefijo, separadas por \n
EM_JS(char *, web_listar, (const char *dir), {
    let p = UTF8ToString(dir);
    while (p.endsWith("/")) p = p.slice(0, -1);
    p += "/";
    const l = [];
    if (Module.ccrtArchivos) for (const k of Module.ccrtArchivos.keys()) if (k.startsWith(p)) l.push(k.slice(p.length));
    if (!l.length) return 0;
    const s = l.join(String.fromCharCode(10));
    const n = lengthBytesUTF8(s) + 1, b = _malloc(n);
    stringToUTF8(s, b, n);
    return b;
});
#endif

char **plat_listar(const char *dir, int *n)
{
    *n = 0;
#ifdef __EMSCRIPTEN__
    char *s = web_listar(dir);
    if (s) {
        int k = 1;
        for (char *p = s; *p; p++) k += *p == '\n';
        size_t largo = strlen(s) + 1;
        // un solo bloque como SDL_GlobDirectory: punteros y después el texto
        char **v = SDL_malloc((size_t)(k + 1) * sizeof *v + largo);
        if (!v) { free(s); return NULL; }
        char *t = (char *)(v + k + 1);
        memcpy(t, s, largo);
        free(s);
        int i = 0;
        v[i++] = t;
        for (; *t; t++) if (*t == '\n') { *t = 0; v[i++] = t + 1; }
        v[i] = NULL;
        *n = k;
        return v;
    }
#endif
    int m = 0;
    char **todo = SDL_GlobDirectory(dir, NULL, 0, &m);   // recursivo, con las carpetas
    if (!todo) return NULL;
    int k = 0;
    for (int i = 0; i < m; i++) {
        char r[1600];
        snprintf(r, sizeof r, "%s/%s", dir, todo[i]);
        SDL_PathInfo pi;
        if (SDL_GetPathInfo(r, &pi) && pi.type == SDL_PATHTYPE_FILE) todo[k++] = todo[i];
    }
    todo[k] = NULL;
    *n = k;
    return todo;
}

void plat_cerrar(PlatArchivo *a)
{
    if (!a) return;
    if (a->f) fclose(a->f);
#ifdef __EMSCRIPTEN__
    SDL_free(a->web);
#endif
    free(a);
}

int plat_lienzo(int *w, int *h)
{
#ifdef __EMSCRIPTEN__
    int v = web_lienzo();
    *w = v >> 16;
    *h = v & 0xffff;
    return *w > 0 && *h > 0;
#else
    (void)w;
    (void)h;
    return 0;
#endif
}

const char *plat_fuentes(int i)
{
#ifdef __EMSCRIPTEN__
    (void)i;
    return NULL;
#else
    static char dir[4][1100];
    const char *casa = SDL_GetUserFolder(SDL_FOLDER_HOME);
    if (!casa) casa = "";
#if defined(_WIN32)
    const char *win = getenv("WINDIR");
    snprintf(dir[0], sizeof dir[0], "%s/Fonts", win ? win : "C:/Windows");
    snprintf(dir[1], sizeof dir[1], "%sAppData/Local/Microsoft/Windows/Fonts", casa);
    int n = 2;
#elif defined(__ANDROID__)
    snprintf(dir[0], sizeof dir[0], "/system/fonts");
    int n = 1;
#elif defined(__APPLE__)
    snprintf(dir[0], sizeof dir[0], "/System/Library/Fonts");
    snprintf(dir[1], sizeof dir[1], "/Library/Fonts");
    snprintf(dir[2], sizeof dir[2], "%sLibrary/Fonts", casa);
    int n = 3;
#else
    snprintf(dir[0], sizeof dir[0], "/usr/share/fonts");
    snprintf(dir[1], sizeof dir[1], "/usr/local/share/fonts");
    snprintf(dir[2], sizeof dir[2], "%s.local/share/fonts", casa);
    snprintf(dir[3], sizeof dir[3], "%s.fonts", casa);
    int n = 4;
#endif
    return i >= 0 && i < n ? dir[i] : NULL;
#endif
}
