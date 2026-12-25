#include "escala.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "plat.h"

#ifdef CCRT_SHADERC
#include <shaderc/shaderc.h>
#endif

/* ---- opciones ---- */

enum { F_LINEAL, F_CERCANO, F_BICUBICO, F_MPV };

#define MAX_OPC 48
typedef struct {
    char nombre[96];
    int tipo;
    char ruta[1024];   // F_MPV: archivo .glsl
} Opcion;

static Opcion opc[MAX_OPC];
static int n_opc, actual;
static int con_gpu;                  // renderer «gpu» con shaders SPIR-V
static SDL_GPUDevice *dev;
static SDL_GPUSampler *muestreo;     // para las texturas extra de cada pase (lineal, borde)
static uint64_t aviso_hasta;         // aviso del filtro elegido en pantalla
static char aviso[128];

/* ---- shaders de mpv ---- */

#define MAX_BIND 16   // el máximo de SDL por etapa; Anime4K VL usa 14
#define MAX_PASES 64

typedef struct {
    char hook[32];
    char bind[MAX_BIND][32];
    int n_bind;
    char save[32];
    char ancho[128], alto[128], cuando[128];   // expresiones RPN de mpv ("" = por defecto)
    SDL_GPUShader *sh;
} Pase;

typedef struct {
    Pase p[MAX_PASES];
    int n;
} Cadena;

// Lo que se ejecuta cada cuadro, armado para un tamaño de salida
typedef struct {
    int pase;                          // índice en la cadena
    SDL_Texture *dib;                  // textura que se dibuja (binding 0)
    SDL_Texture *out;
    SDL_GPURenderState *st;
} Paso;

static Cadena cad;                     // cadena cargada (la de la opción actual si es F_MPV)
static int cad_de = -1;                // opción a la que corresponde cad
static Paso pasos[MAX_PASES];
static int n_pasos, armado_w, armado_h, armado_de = -1;
static SDL_Texture *armado_src, *resultado;
static SDL_GPUShader *sh_bicubico;
static SDL_GPURenderState *st_final;   // bicúbico para la última copia a la ventana
static SDL_Texture *st_final_tex;

/* GLSL común: el vértice del renderer de SDL entrega color (location 0) y uv (location 1); las
 * texturas van en el set 2 (la que se dibuja primero, binding 0) y los uniforms en el set 3
 * (ver testgpurender_effects.c y SDL_render_gpu.c de SDL 3.4). */
static const char *PREAMBULO =
    "#version 450\n"
    "layout(location = 0) in vec4 ccrt_color;\n"
    "layout(location = 1) in vec2 ccrt_uv;\n"
    "layout(location = 0) out vec4 ccrt_out;\n"
    "layout(set = 3, binding = 0, std140) uniform ccrt_u { vec4 ccrt_tam[16]; vec4 ccrt_extra; };\n"
    "#define target_size (ccrt_extra.xy)\n"
    "#define frame int(ccrt_extra.z)\n"
    "#define random (ccrt_extra.w)\n";

// Catmull-Rom de 16 muestras sobre los centros de los texeles (lineal en el centro = valor exacto)
static const char *BICUBICO =
    "layout(set = 2, binding = 0) uniform sampler2D ccrt_t0;\n"
    "vec4 pesos(float t) {\n"
    "    float t2 = t * t, t3 = t2 * t;\n"
    "    return vec4(-0.5 * t3 + t2 - 0.5 * t, 1.5 * t3 - 2.5 * t2 + 1.0,\n"
    "                -1.5 * t3 + 2.0 * t2 + 0.5 * t, 0.5 * t3 - 0.5 * t2);\n"
    "}\n"
    "void main() {\n"
    "    vec2 tam = ccrt_tam[0].xy, pt = ccrt_tam[0].zw;\n"
    "    vec2 p = ccrt_uv * tam - 0.5, f = fract(p), b = floor(p) - 1.0;\n"
    "    vec4 wx = pesos(f.x), wy = pesos(f.y);\n"
    "    vec4 c = vec4(0.0);\n"
    "    for (int j = 0; j < 4; j++) {\n"
    "        vec4 fila = vec4(0.0);\n"
    "        for (int i = 0; i < 4; i++)\n"
    "            fila += wx[i] * texture(ccrt_t0, (b + vec2(float(i), float(j)) + 0.5) * pt);\n"
    "        c += wy[j] * fila;\n"
    "    }\n"
    "    ccrt_out = clamp(c, 0.0, 1.0);\n"
    "}\n";

static SDL_GPUShader *compilar(const char *src, int n_samplers, const char *nombre)
{
#ifdef CCRT_SHADERC
    static shaderc_compiler_t comp;
    if (!comp) comp = shaderc_compiler_initialize();
    shaderc_compile_options_t o = shaderc_compile_options_initialize();
    shaderc_compile_options_set_optimization_level(o, shaderc_optimization_level_performance);
    shaderc_compile_options_set_target_env(o, shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_0);
    shaderc_compilation_result_t r =
        shaderc_compile_into_spv(comp, src, strlen(src), shaderc_fragment_shader, nombre, "main", o);
    shaderc_compile_options_release(o);
    SDL_GPUShader *sh = NULL;
    if (shaderc_result_get_compilation_status(r) != shaderc_compilation_status_success) {
        fprintf(stderr, "escala: %s no compila:\n%s\n", nombre, shaderc_result_get_error_message(r));
    } else {
        SDL_GPUShaderCreateInfo ci;
        SDL_zero(ci);
        ci.code = (const Uint8 *)shaderc_result_get_bytes(r);
        ci.code_size = shaderc_result_get_length(r);
        ci.entrypoint = "main";
        ci.format = SDL_GPU_SHADERFORMAT_SPIRV;
        ci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        ci.num_samplers = (Uint32)n_samplers;
        ci.num_uniform_buffers = 1;
        sh = SDL_CreateGPUShader(dev, &ci);
        if (!sh) fprintf(stderr, "escala: %s: %s\n", nombre, SDL_GetError());
    }
    shaderc_result_release(r);
    return sh;
#else
    (void)src; (void)n_samplers; (void)nombre;
    return NULL;
#endif
}

static char *leer_archivo(const char *ruta)
{
    FILE *f = fopen(ruta, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    return b;
}

static void liberar_cadena(void)
{
    for (int i = 0; i < cad.n; i++)
        if (cad.p[i].sh) SDL_ReleaseGPUShader(dev, cad.p[i].sh);
    memset(&cad, 0, sizeof cad);
    cad_de = -1;
}

// Agrega «s» al buffer dinámico
static void cat(char **b, size_t *n, size_t *cap, const char *s)
{
    size_t l = strlen(s);
    if (*n + l + 1 > *cap) {
        *cap = (*n + l + 1) * 2;
        *b = realloc(*b, *cap);
    }
    memcpy(*b + *n, s, l + 1);
    *n += l;
}

// Arma el GLSL de un pase: un juego de macros de mpv por cada textura enlazada
static int compilar_pase(Pase *p, const char *codigo, int idx)
{
    char *b = NULL, l[1024];
    size_t n = 0, cap = 0;
    cat(&b, &n, &cap, PREAMBULO);
    for (int i = 0; i < p->n_bind; i++) {
        const char *nm = p->bind[i];
        snprintf(l, sizeof l, "layout(set = 2, binding = %d) uniform sampler2D ccrt_t%d;\n", i, i);
        cat(&b, &n, &cap, l);
        // HOOKED es la textura enganchada; si se la enlaza con su nombre también vale HOOKED_*
        const char *alias[2] = {nm, NULL};
        if (!strcmp(nm, "HOOKED")) alias[1] = p->hook;
        else if (!strcmp(nm, p->hook)) alias[1] = "HOOKED";
        for (int a = 0; a < 2 && alias[a]; a++) {
            const char *x = alias[a];
            snprintf(l, sizeof l,
                     "#define %s_raw ccrt_t%d\n#define %s_pos ccrt_uv\n#define %s_size (ccrt_tam[%d].xy)\n"
                     "#define %s_pt (ccrt_tam[%d].zw)\n#define %s_mul 1.0\n#define %s_off vec2(0.0)\n"
                     "#define %s_rot mat2(1.0, 0.0, 0.0, 1.0)\n#define %s_tex(p) texture(ccrt_t%d, (p))\n"
                     "#define %s_texOff(o) texture(ccrt_t%d, ccrt_uv + ccrt_tam[%d].zw * vec2(o))\n"
                     "#define %s_gather(p, c) textureGather(ccrt_t%d, (p), (c))\n",
                     x, i, x, x, i, x, i, x, x, x, x, i, x, i, i, x, i);
            cat(&b, &n, &cap, l);
        }
    }
    cat(&b, &n, &cap, codigo);
    cat(&b, &n, &cap, "\nvoid main() { ccrt_out = hook(); }\n");
    snprintf(l, sizeof l, "pase %d", idx);
    p->sh = compilar(b, p->n_bind, l);
    free(b);
    return p->sh ? 0 : -1;
}

// Lee un archivo de shaders de mpv. Solo pases de fragment sobre MAIN; rechaza COMPUTE, TEXTURE y LUMA.
static int cargar_mpv(const char *ruta)
{
    liberar_cadena();
    char *txt = leer_archivo(ruta);
    if (!txt) { fprintf(stderr, "escala: no pude leer %s\n", ruta); return -1; }
    char *codigo = NULL;
    size_t cn = 0, ccap = 0;
    int en_pase = 0, hay_codigo = 0, err = 0;
    Pase *p = NULL;
    char *s = txt;
    while (*s && !err) {
        char *fin = strchr(s, '\n');
        size_t len = fin ? (size_t)(fin - s) : strlen(s);
        char l[1024];
        snprintf(l, sizeof l, "%.*s", (int)(len < sizeof l - 1 ? len : sizeof l - 1), s);
        if (len >= sizeof l - 1 && !strncmp(s, "//!", 3)) err = 1;
        if (!strncmp(l, "//!", 3)) {
            if (!en_pase || hay_codigo) {   // empieza un pase nuevo
                if (en_pase && compilar_pase(p, codigo ? codigo : "", cad.n - 1)) err = 1;
                if (cad.n == MAX_PASES) { err = 1; break; }
                p = &cad.p[cad.n++];
                memset(p, 0, sizeof *p);
                cn = 0;
                if (codigo) codigo[0] = 0;
                en_pase = 1;
                hay_codigo = 0;
            }
            char dir[32] = "", arg[1000] = "";
            sscanf(l + 3, "%31s %999[^\n]", dir, arg);
            if (!strcmp(dir, "HOOK")) {
                if (!p->hook[0]) snprintf(p->hook, sizeof p->hook, "%.31s", arg);
                if (!strcmp(arg, "LUMA") || !strcmp(arg, "CHROMA") || !strcmp(arg, "ALPHA")) {
                    fprintf(stderr, "escala: %s engancha %s (ccrt solo tiene RGB)\n", ruta, arg);
                    err = 1;
                }
            } else if (!strcmp(dir, "BIND")) {
                if (p->n_bind == MAX_BIND) err = 1;
                else snprintf(p->bind[p->n_bind++], 32, "%.31s", arg);
            } else if (!strcmp(dir, "SAVE")) snprintf(p->save, sizeof p->save, "%.31s", arg);
            else if (!strcmp(dir, "WIDTH")) snprintf(p->ancho, sizeof p->ancho, "%.127s", arg);
            else if (!strcmp(dir, "HEIGHT")) snprintf(p->alto, sizeof p->alto, "%.127s", arg);
            else if (!strcmp(dir, "WHEN")) snprintf(p->cuando, sizeof p->cuando, "%.127s", arg);
            else if (!strcmp(dir, "COMPUTE") || !strcmp(dir, "TEXTURE") || !strcmp(dir, "BUFFER")) {
                fprintf(stderr, "escala: %s usa //!%s, no soportado\n", ruta, dir);
                err = 1;
            }
        } else if (en_pase) {
            cat(&codigo, &cn, &ccap, l);
            cat(&codigo, &cn, &ccap, "\n");
            for (const char *c = l; *c; c++)
                if (*c != ' ' && *c != '\t' && *c != '\r') { hay_codigo = 1; break; }
        }
        s = fin ? fin + 1 : s + len;
    }
    if (!err && en_pase && compilar_pase(p, codigo ? codigo : "", cad.n - 1)) err = 1;
    free(codigo);
    free(txt);
    if (err || !cad.n) { liberar_cadena(); return -1; }
    return 0;
}

/* ---- armado para un tamaño de salida ---- */

typedef struct { char nombre[32]; SDL_Texture *t; int w, h; } TexNom;
static TexNom texs[MAX_PASES + 2];
static int n_texs;

static TexNom *buscar(const char *n)
{
    for (int i = n_texs - 1; i >= 0; i--)
        if (!strcmp(texs[i].nombre, n)) return &texs[i];
    return NULL;
}

static void poner(const char *n, SDL_Texture *t, int w, int h)
{
    TexNom *x = buscar(n);
    if (!x && n_texs < (int)(sizeof texs / sizeof texs[0])) x = &texs[n_texs++];
    if (!x) return;
    snprintf(x->nombre, sizeof x->nombre, "%s", n);
    x->t = t;
    x->w = w;
    x->h = h;
}

// Expresión RPN de mpv: números, NOMBRE.w/.width/.h/.height y + - * / > < = !
static int rpn(const char *e, int out_w, int out_h, float *res)
{
    float pila[32];
    int n = 0;
    char tok[64];
    const char *s = e;
    int k;
    while (sscanf(s, "%63s%n", tok, &k) == 1) {
        s += k;
        char *pto = strrchr(tok, '.');
        if (strchr("+-*/><=", tok[0]) && !tok[1]) {
            if (n < 2) return -1;
            float b = pila[--n], a = pila[--n], r = 0;
            switch (tok[0]) {
            case '+': r = a + b; break;
            case '-': r = a - b; break;
            case '*': r = a * b; break;
            case '/': r = b != 0 ? a / b : 0; break;
            case '>': r = a > b; break;
            case '<': r = a < b; break;
            case '=': r = a == b; break;
            }
            pila[n++] = r;
        } else if (!strcmp(tok, "!")) {
            if (n < 1) return -1;
            pila[n - 1] = !pila[n - 1];
        } else if (pto && !(tok[0] >= '0' && tok[0] <= '9')) {
            *pto = 0;
            int w, h;
            if (!strcmp(tok, "OUTPUT")) { w = out_w; h = out_h; }
            else {
                TexNom *t = buscar(!strcmp(tok, "HOOKED") ? "MAIN" : tok);
                if (!t) t = buscar("MAIN");
                w = t->w;
                h = t->h;
            }
            if (n == 32) return -1;
            pila[n++] = (pto[1] == 'w') ? (float)w : (float)h;
        } else {
            if (n == 32) return -1;
            pila[n++] = strtof(tok, NULL);
        }
    }
    if (n != 1) return -1;
    *res = pila[0];
    return 0;
}

static SDL_GPUTexture *gpu_de(SDL_Texture *t)
{
    return SDL_GetPointerProperty(SDL_GetTextureProperties(t), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, NULL);
}

static void desarmar(void)
{
    for (int i = 0; i < n_pasos; i++) {
        if (pasos[i].st) SDL_DestroyGPURenderState(pasos[i].st);
        if (pasos[i].out) SDL_DestroyTexture(pasos[i].out);
    }
    n_pasos = 0;
    armado_de = -1;
    resultado = NULL;
}

typedef struct { float tam[MAX_BIND][4]; float extra[4]; } Uniformes;

static int armar(SDL_Renderer *ren, SDL_Texture *src, int out_w, int out_h)
{
    desarmar();
    n_texs = 0;
    float sw, sh;
    SDL_GetTextureSize(src, &sw, &sh);
    poner("MAIN", src, (int)sw, (int)sh);
    for (int i = 0; i < cad.n; i++) {
        Pase *p = &cad.p[i];
        float v;
        if (p->cuando[0] && (rpn(p->cuando, out_w, out_h, &v) || v == 0)) continue;
        TexNom *main_t = buscar("MAIN");
        int w = main_t->w, h = main_t->h;
        if (p->ancho[0] && !rpn(p->ancho, out_w, out_h, &v)) w = (int)lroundf(v);
        if (p->alto[0] && !rpn(p->alto, out_w, out_h, &v)) h = (int)lroundf(v);
        if (w < 1 || h < 1 || w > 16384 || h > 16384) return -1;
        Paso *ps = &pasos[n_pasos++];
        memset(ps, 0, sizeof *ps);
        ps->pase = i;
        ps->out = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA64_FLOAT, SDL_TEXTUREACCESS_TARGET, w, h);
        if (!ps->out) { fprintf(stderr, "escala: %s\n", SDL_GetError()); return -1; }
        SDL_SetTextureScaleMode(ps->out, SDL_SCALEMODE_LINEAR);
        SDL_SetTextureBlendMode(ps->out, SDL_BLENDMODE_NONE);
        Uniformes u;
        SDL_zero(u);
        SDL_GPUTextureSamplerBinding sb[MAX_BIND];
        for (int b = 0; b < p->n_bind; b++) {
            const char *nm = p->bind[b];
            TexNom *t = buscar(!strcmp(nm, "HOOKED") ? "MAIN" : nm);
            if (!t) { fprintf(stderr, "escala: el pase %d usa %s, que no existe\n", i, nm); return -1; }
            u.tam[b][0] = (float)t->w;
            u.tam[b][1] = (float)t->h;
            u.tam[b][2] = 1.0f / (float)t->w;
            u.tam[b][3] = 1.0f / (float)t->h;
            if (b == 0) ps->dib = t->t;
            else { sb[b - 1].texture = gpu_de(t->t); sb[b - 1].sampler = muestreo; }
        }
        if (!p->n_bind) ps->dib = buscar("MAIN")->t;
        u.extra[0] = (float)w;
        u.extra[1] = (float)h;
        SDL_GPURenderStateCreateInfo ci;
        SDL_zero(ci);
        ci.fragment_shader = p->sh;
        ci.num_sampler_bindings = p->n_bind > 1 ? p->n_bind - 1 : 0;
        ci.sampler_bindings = sb;
        ps->st = SDL_CreateGPURenderState(ren, &ci);
        if (!ps->st || !SDL_SetGPURenderStateFragmentUniforms(ps->st, 0, &u, sizeof u)) {
            fprintf(stderr, "escala: %s\n", SDL_GetError());
            return -1;
        }
        poner(p->save[0] ? p->save : "MAIN", ps->out, w, h);
    }
    resultado = buscar("MAIN")->t;
    armado_w = out_w;
    armado_h = out_h;
    armado_src = src;
    armado_de = actual;
    return 0;
}

/* ---- lista de filtros ---- */

static void agregar(const char *nombre, int tipo, const char *ruta)
{
    if (n_opc == MAX_OPC) return;
    for (int i = 0; i < n_opc; i++)
        if (!strcmp(opc[i].nombre, nombre)) return;   // el primero que aparece gana
    Opcion *o = &opc[n_opc++];
    snprintf(o->nombre, sizeof o->nombre, "%s", nombre);
    o->tipo = tipo;
    snprintf(o->ruta, sizeof o->ruta, "%s", ruta ? ruta : "");
}

static int cmp_nombre(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void buscar_shaders(const char *dir)
{
    int n = 0;
    char **nombres = SDL_GlobDirectory(dir, "*.glsl", 0, &n);
    if (!nombres) return;
    qsort(nombres, (size_t)n, sizeof nombres[0], cmp_nombre);
    for (int i = 0; i < n && i < MAX_OPC; i++) {
        char ruta[1024], nom[96];
        snprintf(ruta, sizeof ruta, "%s/%s", dir, nombres[i]);
        snprintf(nom, sizeof nom, "%.*s", (int)strlen(nombres[i]) - 5, nombres[i]);
        agregar(nom, F_MPV, ruta);
    }
    SDL_free(nombres);
}

SDL_Renderer *escala_crear_renderer(SDL_Window *win)
{
    SDL_Renderer *r = NULL;
#ifdef CCRT_SHADERC
    // Sin ventana (pruebas con SDL_VIDEODRIVER=offscreen) se queda el renderer de siempre salvo que se pida
    const char *pedido = getenv("CCRT_RENDERER"), *vd = SDL_GetCurrentVideoDriver();
    int sin_ventana = vd && !strcmp(vd, "offscreen");
    if ((!pedido && !sin_ventana) || (pedido && !strcmp(pedido, SDL_GPU_RENDERER))) {
        SDL_PropertiesID pr = SDL_CreateProperties();
        SDL_SetPointerProperty(pr, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, win);
        SDL_SetStringProperty(pr, SDL_PROP_RENDERER_CREATE_NAME_STRING, SDL_GPU_RENDERER);
        SDL_SetBooleanProperty(pr, SDL_PROP_RENDERER_CREATE_GPU_SHADERS_SPIRV_BOOLEAN, true);
        r = SDL_CreateRendererWithProperties(pr);
        SDL_DestroyProperties(pr);
    }
    if (!r) r = SDL_CreateRenderer(win, pedido && strcmp(pedido, SDL_GPU_RENDERER) ? pedido : NULL);
#else
    r = SDL_CreateRenderer(win, getenv("CCRT_RENDERER"));
#endif
    return r;
}

void escala_init(SDL_Renderer *ren)
{
    conf_load();
    n_opc = 0;
    agregar("lineal", F_LINEAL, NULL);
    agregar("cercano", F_CERCANO, NULL);
    const char *nombre = SDL_GetRendererName(ren);
    dev = (nombre && !strcmp(nombre, SDL_GPU_RENDERER)) ? SDL_GetGPURendererDevice(ren) : NULL;
    con_gpu = dev && (SDL_GetGPUShaderFormats(dev) & SDL_GPU_SHADERFORMAT_SPIRV);
#ifndef CCRT_SHADERC
    con_gpu = 0;
#endif
    if (con_gpu) {
        char src[8192];
        snprintf(src, sizeof src, "%s%s", PREAMBULO, BICUBICO);
        sh_bicubico = compilar(src, 1, "bicúbico");
        if (!sh_bicubico) con_gpu = 0;
    }
    if (con_gpu) {
        SDL_GPUSamplerCreateInfo si;
        SDL_zero(si);
        si.min_filter = si.mag_filter = SDL_GPU_FILTER_LINEAR;
        si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        muestreo = SDL_CreateGPUSampler(dev, &si);
        agregar("bicubico", F_BICUBICO, NULL);
        // Carpetas de shaders de mpv: CCRT_SHADERS, la de configuración y la que está al lado del ejecutable
        char d[1024];
        const char *e = getenv("CCRT_SHADERS");
        if (e && *e) buscar_shaders(e);
        snprintf(d, sizeof d, "%.1000sshaders", plat_dir_config());   // ~/.config/ccrt/shaders en Linux
        buscar_shaders(d);
        const char *base = SDL_GetBasePath();
        if (base) { snprintf(d, sizeof d, "%sshaders", base); buscar_shaders(d); }
    }
    const char *pref = getenv("CCRT_FILTRO");
    if (!pref) pref = conf_get("filtro", "lineal");
    actual = 0;
    for (int i = 0; i < n_opc; i++)
        if (!strcmp(opc[i].nombre, pref)) actual = i;
    const char *vd = SDL_GetCurrentVideoDriver();
    if (!(vd && !strcmp(vd, "offscreen")))
        fprintf(stderr, "escala: renderer %s, %d filtros, usando «%s»\n", nombre ? nombre : "?", n_opc, opc[actual].nombre);
}

// El nombre que se ve en pantalla (en inglés, como la documentación); en ccrt.ini queda el interno
static const char *nombre_visible(const char *n)
{
    if (!strcmp(n, "lineal")) return "linear";
    if (!strcmp(n, "cercano")) return "nearest";
    if (!strcmp(n, "bicubico")) return "bicubic";
    return n;
}

int escala_cuantos(void) { return n_opc; }
const char *escala_nombre(int i) { return nombre_visible(opc[i].nombre); }
int escala_es_shader(int i) { return opc[i].tipo == F_MPV; }
int escala_actual(void) { return actual; }
void escala_elegir(int i) { if (i >= 0 && i < n_opc) actual = i; }
int escala_guardar(void) { return conf_set("filtro", opc[actual].nombre); }

void escala_ciclar(int dir)
{
    if (n_opc < 2) return;
    actual = (actual + dir + n_opc) % n_opc;
    escala_guardar();
    snprintf(aviso, sizeof aviso, "Filter: %s", nombre_visible(opc[actual].nombre));
    aviso_hasta = SDL_GetTicks() + 2000;
}

// Tamaño en píxeles del área de 1280x720 dentro de la ventana (con franjas negras)
static void area_salida(SDL_Renderer *ren, int *w, int *h)
{
    SDL_Texture *prev = SDL_GetRenderTarget(ren);
    SDL_SetRenderTarget(ren, NULL);
    int ow = 1280, oh = 720;
    SDL_GetCurrentRenderOutputSize(ren, &ow, &oh);
    SDL_SetRenderTarget(ren, prev);
    float k = fminf((float)ow / 1280.0f, (float)oh / 720.0f);
    *w = (int)lroundf(1280.0f * k);
    *h = (int)lroundf(720.0f * k);
}

SDL_Texture *escala_procesar(SDL_Renderer *ren, SDL_Texture *src)
{
    Opcion *o = &opc[actual];
    if (o->tipo != F_MPV) return src;
    if (cad_de != actual) {
        desarmar();
        if (cargar_mpv(o->ruta)) {
            fprintf(stderr, "escala: no pude usar %s, vuelvo a lineal\n", o->ruta);
            actual = 0;
            return src;
        }
        cad_de = actual;
    }
    int w, h;
    area_salida(ren, &w, &h);
    if (armado_de != actual || armado_w != w || armado_h != h || armado_src != src) {
        if (armar(ren, src, w, h)) {
            desarmar();
            liberar_cadena();
            fprintf(stderr, "escala: no pude armar %s, vuelvo a lineal\n", o->nombre);
            actual = 0;
            return src;
        }
    }
    SDL_Texture *prev = SDL_GetRenderTarget(ren);
    SDL_BlendMode bm;
    for (int i = 0; i < n_pasos; i++) {
        Paso *ps = &pasos[i];
        SDL_SetRenderTarget(ren, ps->out);
        SDL_GetTextureBlendMode(ps->dib, &bm);
        SDL_SetTextureBlendMode(ps->dib, SDL_BLENDMODE_NONE);
        SDL_SetGPURenderState(ren, ps->st);
        SDL_RenderTexture(ren, ps->dib, NULL, NULL);
        SDL_SetGPURenderState(ren, NULL);
        SDL_SetTextureBlendMode(ps->dib, bm);
    }
    SDL_SetRenderTarget(ren, prev);
    return resultado ? resultado : src;
}

void escala_final(SDL_Renderer *ren, SDL_Texture *t)
{
    Opcion *o = &opc[actual];
    SDL_ScaleMode sm;
    SDL_GetTextureScaleMode(t, &sm);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
    if ((o->tipo == F_BICUBICO || o->tipo == F_MPV) && sh_bicubico) {
        if (st_final_tex != t) {   // los uniforms llevan el tamaño de la textura de origen
            if (st_final) SDL_DestroyGPURenderState(st_final);
            SDL_GPURenderStateCreateInfo ci;
            SDL_zero(ci);
            ci.fragment_shader = sh_bicubico;
            st_final = SDL_CreateGPURenderState(ren, &ci);
            Uniformes u;
            SDL_zero(u);
            float w, h;
            SDL_GetTextureSize(t, &w, &h);
            u.tam[0][0] = w;
            u.tam[0][1] = h;
            u.tam[0][2] = 1.0f / w;
            u.tam[0][3] = 1.0f / h;
            if (st_final) SDL_SetGPURenderStateFragmentUniforms(st_final, 0, &u, sizeof u);
            st_final_tex = st_final ? t : NULL;
        }
        SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
        SDL_SetGPURenderState(ren, st_final);
        SDL_RenderTexture(ren, t, NULL, NULL);
        SDL_SetGPURenderState(ren, NULL);
    } else {
        SDL_SetTextureScaleMode(t, o->tipo == F_CERCANO ? SDL_SCALEMODE_PIXELART : SDL_SCALEMODE_LINEAR);
        SDL_RenderTexture(ren, t, NULL, NULL);
    }
    SDL_SetTextureScaleMode(t, sm);
}

void escala_aviso(SDL_Renderer *ren)
{
    if (aviso_hasta && SDL_GetTicks() < aviso_hasta) {
        float sx, sy;
        SDL_GetRenderScale(ren, &sx, &sy);
        SDL_SetRenderScale(ren, 2.0f, 2.0f);
        float w = 8.0f * (float)SDL_strlen(aviso) + 16.0f;   // la fuente de depuración no tiene acentos
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 180);
        SDL_FRect r = {8, 8, w, 24};
        SDL_RenderFillRect(ren, &r);
        SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
        SDL_RenderDebugText(ren, 16, 16, aviso);
        SDL_SetRenderScale(ren, sx, sy);
    } else aviso_hasta = 0;
}
