#!/usr/bin/env python3
"""Prueba de la página de opciones de ccrt (src/propias.c): sin ventana, sin sonido y sin dispositivos de verdad.

Uso: tools/probar_opciones.py BINARIO CARPETA_DEL_JUEGO [carpeta de trabajo] [-k expresión regular]

Toca cada control con el mouse, el teclado, el dedo y el mando (los controles salen de la misma página, así que
uno nuevo se prueba solo), y mira que cambie solo eso, que ccrt.ini conserve lo ajeno, que cancelar deshaga, que
la partida quede igual y que ningún texto se salga de su recuadro.

Órdenes de CCRT_ENTRADAS (src/pruebas.c), una por línea; todo lo que está entre dos «espera» pasa en un cuadro:
  espera N | tecla NOMBRE | mueve/aprieta/suelta/derecho X Y | rueda N | dedo/desliza/levanta CUÁL X Y
  mando MÁSCARA | estado ARCHIVO | imagen ARCHIVO | pagina ARCHIVO     (lo del cuadro anterior)
"""
import itertools, os, re, shutil, socket, subprocess, sys, tempfile, concurrent.futures as cf

arg = [a for a in sys.argv[1:]]
SOLO = arg.pop(arg.index("-k") + 1) if "-k" in arg else ""
arg = [a for a in arg if a != "-k"]
if len(arg) < 2:
    sys.exit(__doc__)
BIN, JUEGO = os.path.realpath(arg[0]), arg[1]
BASE = tempfile.mkdtemp(prefix="ccrt-opciones-", dir=os.path.realpath(arg[2]) if len(arg) > 2 else None)
ENTRADAS = ("mouse", "teclado", "dedo", "mando")
A, B, ARR, ABA, IZQ, DER = 0x1000, 0x2000, 1, 2, 4, 8
INI = "# una nota\nfiltro=lineal\n  juego_ajeno = con = iguales\n\n# otra\ncosa=1\n"
cuenta = itertools.count()
hechas = 0


def verificar(si, *que):
    global hechas
    hechas += 1
    if not si:
        raise AssertionError(" ".join(str(q) for q in que))


class Corrida:
    """Arma un guion de entradas, lo corre y lee lo que dejó."""

    def __init__(self, ini=INI, mods=None, abrir="ccrt", args=("-s", "45"), **env):
        self.dir = os.path.join(BASE, f"c{next(cuenta):04d}")
        os.makedirs(self.dir + "/partidas")
        self.g, self.n, self.args = [], 0, list(args)
        self.ini = self.dir + "/ccrt.ini"
        if ini is not None:
            with open(self.ini, "wb") as f:
                f.write(ini if isinstance(ini, bytes) else ini.encode())
        if mods is None:
            mods = {"10-uno": 2, "20-dos": 1, "-30-tres": 1}
        self.mods = self.dir + "/mods"
        os.mkdir(self.mods)
        for m, k in mods.items():
            os.mkdir(f"{self.mods}/{m}")
            for i in range(k):
                open(f"{self.mods}/{m}/n{i}.txt", "w").close()
        self.env = {k: v for k, v in os.environ.items() if (not k.startswith("CCRT_") or k == "CCRT_RENDERER") and k not in ("DISPLAY", "WAYLAND_DISPLAY")}
        self.env.update(SDL_VIDEODRIVER="offscreen", SDL_VIDEO_DRIVER="offscreen", SDL_AUDIODRIVER="dummy", SDL_AUDIO_DRIVER="dummy",
                        CCRT_NO_IMPORT="1", CCRT_NOSOUND="1", CCRT_FECHA="1766400000", CCRT_SAVE_DIR=self.dir + "/partidas",
                        CCRT_CONF=self.ini, CCRT_MODS=self.mods, CCRT_TEXTHOOKER="0", CCRT_FONDO_LISO="587a9a")
        if abrir:
            self.env["CCRT_OPEN"] = abrir
        self.env.update(env)
        self.espera(3)

    def pon(self, s):
        self.g.append(s)
        return self

    def espera(self, n=2):
        return self.pon(f"espera {n}")

    def tecla(self, *t):
        for x in t:
            self.pon(f"tecla {x}").espera()
        return self

    def mando(self, *m):
        for x in m:
            self.pon(f"mando {x:x}").espera().pon("mando 0").espera()
        return self

    def clic(self, x, y):
        return self.pon(f"mueve {x} {y}").espera().pon(f"aprieta {x} {y}").espera().pon(f"suelta {x} {y}").espera()

    def toque(self, x, y):
        return self.pon(f"dedo 1 {x} {y}").espera().pon(f"levanta 1 {x} {y}").espera()

    def pagina(self):
        self.n += 1
        self.pon(f"pagina {self.dir}/p{self.n}.txt")
        return self.n - 1

    def imagen(self, nombre):
        self.pon(f"imagen {self.dir}/{nombre}.bmp")
        return f"{self.dir}/{nombre}.bmp"

    def correr(self, cuadros=None):
        self.espera(2)
        total = sum(int(l.split()[1]) for l in self.g if l.startswith("espera"))
        with open(self.dir + "/entradas", "w") as f:
            f.write("\n".join(self.g) + "\n")
        self.env["CCRT_ENTRADAS"] = self.dir + "/entradas"
        r = subprocess.run([BIN, *self.args, "-f", str(cuadros or total + 5), JUEGO], env=self.env, capture_output=True, timeout=300)
        self.salida = r.stderr.decode(errors="replace")
        verificar(r.returncode == 0 and "no entiendo" not in self.salida, self.dir, "salida", r.returncode, self.salida[-1500:])
        self.p = [Pagina(f"{self.dir}/p{i + 1}.txt") for i in range(self.n)]
        return self

    def ini_ahora(self):
        return open(self.ini, "rb").read().decode() if os.path.exists(self.ini) else None


class Pagina:
    def __init__(self, ruta):
        self.v, self.val, self.mods, self.ctl, self.txt, self.aviso, self.barra = {}, {}, {}, [], [], None, None
        for l in open(ruta, "rb").read().split(b"\n"):
            c, _, resto = l.partition(b" ")
            c, r = c.decode(), resto
            if c == "valor":
                k, v = r.decode().split()
                self.val[k] = int(v)
            elif c == "mod":
                on, _, m = r.decode().partition(" ")
                self.mods[m] = int(on)
            elif c == "control":
                p = r.decode().split()
                self.ctl.append((p[0], int(p[1]), int(p[2]), tuple(map(float, p[4:8])), int(p[8])))
            elif c == "texto":
                medidas, _, s = r.partition(b": ")
                m = medidas.decode().split()
                self.txt.append((tuple(map(float, m[:4])), tuple(map(float, m[5:9])), s))
            elif c == "aviso":
                self.aviso = r.decode()
            elif c == "barra":
                self.barra = r.decode()
            elif c:
                p = [c] + r.decode().split()
                self.v.update(zip(p[::2], p[1::2])) if c != "vista" else self.v.update(vista=int(p[1]), sel=int(p[3]), de=int(p[5]), boton=int(p[7]), des=float(p[9]))

    abierta = property(lambda s: s.v["abierta"] == "1")

    def donde(self, clave, seg=0, fila=None):
        for k, f, s, (x, y, w, h), _ in self.ctl:
            if k == clave and (fila == f if fila is not None else s == seg):
                return x + w / 2, y + h / 2
        raise KeyError(clave)


def activar(c, modo, pag, k, fila, seg, caja):
    """El control de la página con esa entrada; con el teclado y el mando, desde donde se abre (el primer renglón)."""
    x, y = caja[0] + caja[2] / 2, caja[1] + caja[3] / 2
    if modo == "mouse":
        return c.clic(x, y)
    if modo == "dedo":
        return c.toque(x, y)
    pulsar = c.tecla if modo == "teclado" else c.mando
    baja, izq, der, ok = ("Down", "Left", "Right", "Return") if modo == "teclado" else (ABA, IZQ, DER, A)
    if k in ("OK", "CANCEL", "BACK"):
        pulsar(*[baja] * (pag.v["de"] - pag.v["sel"]))
        if fila:
            pulsar(der)
        return pulsar(ok)
    pulsar(*[baja] * (fila - pag.v["sel"]))
    segs = [t for t in pag.ctl if t[0] == k]
    if len(segs) < 2 or k.startswith("lista"):
        return pulsar(ok)
    ahora = [s for _, _, s, _, si in segs if si][0]
    return pulsar(*[der if seg > ahora else izq] * abs(seg - ahora))


PRIMERA = Corrida()
PRIMERA.pagina()
PRIMERA.correr()
P0 = PRIMERA.p[0]
FILTROS = Corrida()
FILTROS.tecla("Return").espera(20).pagina()
F0 = FILTROS.correr().p[0]
FALTA = dict(filtro="lineal", texto_nitido="1", tam_texto="100", texthooker="6677", capturas_historial="16", portapapeles="0", mods_apagados="")
SEGMENTOS = [c for c in P0.ctl if len([1 for d in P0.ctl if d[0] == c[0]]) > 1]


def lineas(ini):
    return [l for l in ini.splitlines()]


def ini_con(clave, valor, base=INI):
    """Como tiene que quedar: esa línea en su lugar, o al final si no estaba."""
    l = lineas(base)
    for i, x in enumerate(l):
        if not x.startswith("#") and x.partition("=")[0].strip() == clave:
            l[i] = f"{clave}={valor}"
            return l
    return l + [f"{clave}={valor}"]


def valor_de(clave, seg):
    return {"tam_texto": (100, 115, 130, 150), "capturas_historial": (0, 8, 16, 32, 64)}.get(clave, (1, 0))[seg]


def t_control(modo, ctl):
    k, fila, seg, caja, era = ctl
    c = Corrida()
    activar(c, modo, P0, k, fila, seg, caja)
    c.pagina()
    if modo in ("teclado", "mando"):   # de ese renglón al OK
        (c.tecla if modo == "teclado" else c.mando)(*["Down" if modo == "teclado" else ABA] * (P0.v["de"] - fila), "Return" if modo == "teclado" else A)
    else:
        activar(c, modo, P0, "OK", 0, 0, [t for t in P0.ctl if t[0] == "OK"][0][3])
    c.pagina()
    c.espera(20)
    d, fin = c.correr().p
    quiere = dict(P0.val, **{k: valor_de(k, seg)})
    verificar(d.val == quiere, k, seg, d.val, quiere)
    verificar(d.mods == P0.mods and d.v["filtro_nombre"] == P0.v["filtro_nombre"], "cambió otra cosa")
    verificar([t[2] for t in d.ctl if t[0] == k and t[4]] == [seg], "el botón encendido no es ese")
    verificar(not fin.abierta, "no se cerró")
    v = valor_de(k, seg)
    if k == "texthooker":
        v = 6677 if v else -6677
    quiere = lineas(INI) if era else ini_con(k, v)
    verificar(lineas(c.ini_ahora()) == quiere, "ini", c.ini_ahora())


CANCELAR = {
    "Esc": lambda c: c.tecla("Escape"), "Retroceso": lambda c: c.tecla("Backspace"), "F8": lambda c: c.tecla("F8"),
    "Atrás de Android": lambda c: c.tecla("AC_Back"), "botón derecho": lambda c: c.pon("derecho 700 60").espera(),
    "mando B": lambda c: c.mando(B), "dos dedos": lambda c: c.pon("dedo 1 300 300").espera().pon("dedo 2 500 300").espera()
    .pon("levanta 2 500 300").pon("levanta 1 300 300").espera(),
    "CANCEL con el mouse": lambda c: c.clic(*P0.donde("CANCEL")), "CANCEL con el dedo": lambda c: c.toque(*P0.donde("CANCEL")),
}


def t_cancelar(como):
    # todo cambiado, cancelar y abrir otra vez, encima del título
    c = Corrida(abrir="", args=("-t",))
    c.espera(200).tecla("F8").espera(20)
    for k, fila, seg, caja, si in SEGMENTOS:
        if not si and (k in ("tam_texto", "capturas_historial") and seg == 3 or k not in ("tam_texto", "capturas_historial")):
            activar(c, "mouse", P0, k, fila, seg, caja)
    c.tecla("F9")
    c.clic(*P0.donde("mods")).espera(20).clic(300, 162 + 68 + 34).tecla("Backspace").espera(20)
    c.pagina()
    CANCELAR[como](c)
    c.espera(20).pagina()
    c.tecla("F8").espera(20).pagina()
    lleno, cerrada, otra = c.correr().p
    verificar(all(lleno.val[k] != P0.val[k] for k in P0.val if k != "mods") and lleno.mods != P0.mods, "no cambió todo", lleno.val)
    verificar(lleno.v["filtro_en_uso"] != "linear", "el filtro no se ve al elegirlo")
    verificar(not cerrada.abierta and cerrada.v["titulo"] == "1" and cerrada.v["corre"] == "1", "no volvió al título")
    verificar(cerrada.v["filtro_en_uso"] == "linear", "el filtro no volvió")
    verificar(otra.abierta and otra.val == P0.val and otra.mods == P0.mods, "quedó algo cambiado", otra.val)
    verificar(c.ini_ahora() == INI, "tocó el ini")


def t_filtros(modo):
    caja = [t for t in P0.ctl if t[0] == "filtro"][0]
    for k, fila, seg, cj, si in [t for t in F0.ctl if t[0] == "lista_filtro"]:
        c = Corrida()
        activar(c, modo, P0, *caja[:4]).espera(20)
        activar(c, modo, F0, k, fila, seg, cj).pagina()
        activar(c, modo, F0 if modo in ("mouse", "dedo") else type("X", (), dict(v=dict(F0.v, sel=fila), ctl=F0.ctl)), "BACK", 0, 0, [t for t in F0.ctl if t[0] == "BACK"][0][3])
        c.espera(20).pagina()
        d, vuelta = c.correr().p
        verificar(d.v["vista"] == 1 and d.val["filtro"] == fila and d.v["filtro_en_uso"] == d.v["filtro_nombre"], d.v)
        verificar(vuelta.v["vista"] == 0 and vuelta.abierta and vuelta.val == dict(P0.val, filtro=fila), vuelta.v)
        verificar(c.ini_ahora() == INI, "guardó antes de aceptar")


def t_filtro_guardar():
    c = Corrida(ini="# x\r\nfiltro = lineal\r\ncosa=1\r\n".encode())
    c.tecla("Right").pagina()
    c.tecla("Shift+F9").pagina()
    c.tecla("F9").clic(*P0.donde("OK")).espera(20).pagina()
    a, b, fin = c.correr().p
    verificar(a.val["filtro"] == 1 and b.val["filtro"] == 0 and fin.v["filtro_en_uso"] == "nearest", "flechas y F9")
    verificar(c.ini_ahora() == "# x\r\nfiltro=cercano\r\ncosa=1\r\n", repr(c.ini_ahora()))


def t_mods(modo):
    ms = {"10-uno": 2, "20-dos": 1, "-30-tres": 1, "40-ñandú 夜": 3}
    ini = INI + "mods_apagados=20-dos/de otro juego\n"
    abre = [t for t in P0.ctl if t[0] == "mods"][0]
    c = Corrida(ini=ini, mods=ms)
    activar(c, modo, P0, *abre[:4]).espera(20).pagina()
    m0 = c.correr().p[0]
    verificar(m0.mods == {"10-uno": 1, "20-dos": 0, "-30-tres": 0, "40-ñandú 夜": 1}, m0.mods)
    verificar("mods: 20-dos apagado" in c.salida and "mods: 10-uno (2" in c.salida and "mods: -30" not in c.salida, c.salida)
    orden = sorted(ms, key=lambda s: s.encode())
    for k, fila, fijo, cj, si in [t for t in m0.ctl if t[0] == "lista_mod"]:
        c = Corrida(ini=ini, mods=ms)
        activar(c, modo, P0, *abre[:4]).espera(20)
        activar(c, modo, m0, k, fila, 0, cj).pagina()
        c.tecla("Backspace").espera(20).clic(*P0.donde("OK")).espera(3).pagina()
        c.tecla("Return").espera(20).pagina()
        d, aviso, fin = c.correr().p
        nombre = orden[fila]
        quiere = dict(m0.mods) if fijo else dict(m0.mods, **{nombre: 1 - m0.mods[nombre]})
        verificar(d.mods == quiere and d.val == P0.val, nombre, d.mods)
        verificar(fijo or (aviso.aviso and "next time" in aviso.aviso), "no avisó", aviso.aviso)
        verificar(not fin.abierta, "no se cerró")
        off = ["de otro juego"] + [m for m in orden if not quiere[m] and m[0] != "-"]
        verificar(lineas(c.ini_ahora()) == lineas(ini_con_mods := ini if fijo else INI + "mods_apagados=" + "/".join(off) + "\n"), c.ini_ahora(), ini_con_mods)
        r = Corrida(ini=c.ini_ahora(), mods=ms).correr()   # y al abrir otra vez
        for m in ms:
            verificar((f"mods: {m} (" in r.salida) == bool(quiere[m]), m, r.salida)


def t_lista_larga():
    ms = {f"{i:02d}-mod": 1 for i in range(40)}
    formas = {
        "rueda": lambda c: c.pon("mueve 300 300").espera().pon("rueda -5").espera(3),
        "página": lambda c: c.tecla("PageDown", "PageDown"),
        "dedo": lambda c: c.pon("dedo 1 300 600").espera().pon("desliza 1 300 500").espera().pon("desliza 1 300 250").espera().pon("levanta 1 300 250").espera(20),
        "mouse": lambda c: c.pon("aprieta 300 600").espera().pon("mueve 300 260").espera().pon("suelta 300 260").espera(20),
        "barra": lambda c: c.pon("aprieta 730 400").espera().pon("mueve 730 600").espera(3).pon("suelta 730 600").espera(20),
        "mando": lambda c: c.mando(*[ABA] * 12),
        "mando RB": lambda c: c.mando(0x200, 0x200),
    }
    for f, hacer in formas.items():
        c = Corrida(mods=ms)
        c.clic(*P0.donde("mods")).espera(20)
        hacer(c)
        d = (c.pagina(), c.correr())[1].p[0]
        verificar(d.v["des"] > 0 and d.v["des"] % 68 == 0 and d.barra, f, d.v)
        verificar(all(d.mods.values()), f, "arrastrar no es elegir")
        filas = [t for t in d.ctl if t[0] == "lista_mod"]
        verificar(len(filas) == 7, f, len(filas))
        # el que está bajo el dedo es el que cambia
        c = Corrida(mods=ms)
        c.clic(*P0.donde("mods")).espera(20)
        hacer(c)
        x, y = filas[3][3][0] + 200, filas[3][3][1] + 34
        c.toque(x, y).pagina()
        e = c.correr().p[0]
        verificar([m for m, on in e.mods.items() if not on] == [f"{filas[3][1]:02d}-mod"], f, e.mods)
    c = Corrida(mods=ms)   # vuelta por arriba y hasta el final
    c.clic(*P0.donde("mods")).espera(20).tecla("Up", "Up").pagina()
    c.pon("\n".join(["rueda 1"] * 40)).espera().pagina()
    a, b = c.correr().p
    verificar(a.v["sel"] == 39 and a.v["des"] == 33 * 68 and b.v["des"] == 0, a.v, b.v)


def t_sin_mods():
    c = Corrida(mods={})
    c.pagina()
    c.clic(*P0.donde("mods")).espera(20).pagina()
    c.tecla("Down", "Up", "Left", "Right", "PageDown").clic(300, 300).pagina()
    c.tecla("Return").espera(20).pagina()
    a, b, d, e = c.correr().p
    verificar(any(b"none found" in t[2] for t in a.txt) and any(b"No mods found" in t[2] for t in b.txt), "no lo dice")
    verificar(d.v["vista"] == 2 and d.v["sel"] == 0 and e.v["vista"] == 0 and e.abierta, d.v, e.v)


def dentro(a, b, margen=0.51):
    return a[0] >= b[0] - margen and a[1] >= b[1] - margen and a[0] + a[2] <= b[0] + b[2] + margen and a[1] + a[3] <= b[1] + b[3] + margen


def cruzan(a, b):
    return a[0] < b[0] + b[2] - .5 and b[0] < a[0] + a[2] - .5 and a[1] < b[1] + b[3] - .5 and b[1] < a[1] + a[3] - .5


LISTA, PANEL, PESTANAS, PIE = (64, 162, 680, 476), (784, 141, 405, 494), (88, 100, 420, 48), (96, 664, 614, 56)


def revisar(p):
    for t, caja, s in p.txt:
        # la celda de la letra tiene aire arriba y abajo: la altura cuenta solo por encima de un par de píxeles
        verificar(t[0] >= caja[0] - .51 and t[0] + t[2] <= caja[0] + caja[2] + .51 and t[1] >= caja[1] - 2 and t[1] + t[3] <= caja[1] + caja[3] + 2, "se sale", t, caja, s)
        parcial = caja[1] < 162 or caja[1] + caja[3] > 638   # a medio desplazar: lo corta el recorte
        verificar(any(dentro(caja, z) for z in (LISTA, PANEL, PESTANAS, PIE)) or (parcial and caja[0] < 744), "fuera de los paneles", caja, s)
    def visible(c):   # lo que deja el recorte de un renglón a medio desplazar
        y0, y1 = (max(c[1], 162), min(c[1] + c[3], 638)) if c[1] < 162 < c[1] + c[3] or c[1] < 638 < c[1] + c[3] else (c[1], c[1] + c[3])
        return c[0], y0, c[2], y1 - y0
    for (a, s), (b, u) in itertools.combinations([(visible(c), s) for _, c, s in p.txt], 2):
        verificar(not cruzan(a, b), "se superponen", a, s, b, u)
    for a, b in itertools.combinations(p.ctl, 2):
        verificar(not cruzan(visible(a[3]), visible(b[3])), "controles superpuestos", a, b)
    for k, *_, (x, y, w, h), _ in p.ctl:
        verificar(h >= 56 and w >= 72 and x >= 0 and x + w <= 1280 and y + h <= 720 + 68, "chico para un dedo", k, w, h)


def t_dibujo():
    nombres = {"a" * n + "z": 1 for n in (1, 14, 30, 33, 34, 35, 47, 48, 49, 50, 90, 200)}
    nombres |= {"夜" * n: 12345 if n == 1 else 1 for n in (1, 12, 17, 24, 25, 70)}
    nombres |= {"mezcla 夜a" * 9: 1, "-" + "w" * 60: 3, "con espacios " * 12: 1, "ÁÉÍ ñü ß 😀 %N": 1, "é" * 40: 1}
    c = Corrida(mods=nombres, ini="tam_texto=123\ncapturas_historial=20\ntexthooker=65535\n")
    for _ in range(P0.v["de"] + 2):
        c.pagina()
        c.tecla("Down")
    c.clic(*P0.donde("filtro")).espera(20)
    for _ in range(len(FILAS_F) + 1):
        c.pagina()
        c.tecla("Down")
    c.tecla("Backspace").espera(20).clic(*P0.donde("mods")).espera(20)
    for _ in range(len(nombres) + 1):
        c.pagina()
        c.tecla("Down")
    c.pon("aprieta 300 600").espera().pon("mueve 300 571").espera().pagina()
    for p in c.correr().p:
        verificar(len(p.txt) > 6, "no hay textos")
        revisar(p)


FILAS_F = [t for t in F0.ctl if t[0] == "lista_filtro"]


def leer_bmp(ruta):
    b = open(ruta, "rb").read()
    ini, w, h, bpp = int.from_bytes(b[10:14], "little"), int.from_bytes(b[18:22], "little"), int.from_bytes(b[22:26], "little", signed=True), b[28] // 8
    paso = (w * bpp + 3) & ~3
    f = [b[ini + i * paso:ini + (i + 1) * paso] for i in range(abs(h))]
    return w, bpp, f if h < 0 else f[::-1]


def difieren(a, b):
    """Recuadro (x0, y0, x1, y1) de los píxeles distintos, o None."""
    (w, bpp, fa), (_, _, fb) = leer_bmp(a), leer_bmp(b)
    filas = [i for i in range(len(fa)) if fa[i] != fb[i]]
    if not filas:
        return None
    xs = [x // bpp for i in filas for x in range(w * bpp) if fa[i][x] != fb[i][x]]
    return min(xs), filas[0], max(xs) + 1, filas[-1] + 1


def t_pixeles():
    """Lo mismo en píxeles: con otro nombre de mod solo cambia el lugar del nombre."""
    fotos = []
    for n in ("a", "W" * 33, "夜" * 40, "un nombre con una cantidad absurda de palabras " * 4):
        c = Corrida(mods={"00": 1, n + "x": 1, "龠": 1})
        c.clic(*P0.donde("mods")).espera(20).tecla("Up", "Up")   # elegido el último: la descripción no cambia
        fotos.append(c.imagen("lista"))
        c.correr()
    for f in fotos[1:]:
        d = difieren(fotos[0], f)
        verificar(d and d[0] >= 80 and d[2] <= 620 and d[1] >= 162 + 68 and d[3] <= 162 + 2 * 68 - 20, d)


def t_partida(modo):
    """Abrir la página en medio del juego, cambiar todo y volver: la partida sigue igual, con lo aceptado o cancelado."""
    def corrida(abre, hacer):
        c = Corrida(abrir="", args=("-a", "-s", "45"), CCRT_BOTON="1", CCRT_STATE_DUMP="")
        c.env["CCRT_STATE_DUMP"] = c.dir + "/paginas.st"
        c.g.clear()
        c.espera(735)
        c.pon(f"estado {c.dir}/antes").imagen("antes")
        c.pagina()
        i = len(c.g)
        if abre:
            hacer(c)
        gastados = sum(int(l.split()[1]) for l in c.g[i:] if l.startswith("espera"))
        c.pagina()
        c.pon(f"estado {c.dir}/despues")
        c.espera(40).imagen("despues")
        c.correr(735 + 45 + 2600 + gastados)
        return c

    def hacer(c):
        abrir = {"teclado": lambda: c.tecla("F8"), "menú": lambda: c.tecla("M", "F8"), "OPTION": lambda: c.tecla("O").espera(20).clic(916, 692)}
        abrir[modo]()
        c.espera(20).pagina()
        for k, fila, seg, caja, si in SEGMENTOS:
            activar(c, "mouse", P0, k, fila, seg, caja)
        c.clic(*P0.donde("filtro")).espera(20).tecla("Down", "Return", "Up", "Return", "Backspace").espera(20)
        c.clic(*P0.donde("CANCEL" if modo == "menú" else "OK")).espera(3)
        if modo == "OPTION":
            c.tecla("Backspace").espera(3)

    sin, con = corrida(False, hacer), corrida(True, hacer)
    verificar(con.p[1].abierta, "no abrió")
    leer = lambda c, n: open(f"{c.dir}/{n}", "rb").read()
    verificar(con.p[0].v["corre"] == "1" and not con.p[-1].abierta and con.p[-1].v["opcion"] == "0" and con.p[-1].v["menu"] == "0", con.p[-1].v)
    verificar(leer(sin, "antes") == leer(con, "antes") == leer(con, "despues"), "el estado cambió")
    verificar(con.p[-1].v["bgm"] == con.p[0].v["bgm"] and con.p[-1].v["voz"] == con.p[0].v["voz"], "sonido")
    # -a sigue contando con la página abierta y anota dos veces la del momento: sin las repetidas. En 0x2a8, el
    # tiempo jugado de la ranura, que en el original también corre con las pantallas abiertas (0x4150c4)
    a, b = ([k for k, _ in itertools.groupby(d[i:i + 0x2a8] + d[i + 0x2ac:i + 0x618] for i in range(0, len(d), 0x618))] for d in (leer(sin, "paginas.st"), leer(con, "paginas.st")))
    n = min(len(a), len(b))
    verificar(n >= 15 and a[:n] == b[:n], "las páginas siguientes no son iguales", n)
    d = difieren(f"{sin.dir}/antes.bmp", f"{con.dir}/antes.bmp")
    verificar(d is None, "imagen de antes", d)
    # las partidas: igual salvo el tiempo jugado y su control de integridad
    sa, sb = leer(sin, "partidas/savedata.bin"), leer(con, "partidas/savedata.bin")
    dif = [i for i in range(len(sa)) if sa[i] != sb[i]]
    verificar(len(sa) == len(sb) and len(dif) <= 12, "savedata.bin", dif[:20])


def t_partida_imagen():
    """Al volver, el mismo cuadro: la página dura lo mismo que una vuelta entera del cursor de espera."""
    fotos = []
    for abre in (0, 1):
        c = Corrida(abrir="", args=("-s", "45"))
        c.espera(600).tecla(*["Return"] * 3).espera(300)
        if abre:
            c.pon("tecla F8").espera(30).pon("tecla Down").espera(5).pon("tecla Right").espera(5).pon("tecla Escape").espera(1)
        c.espera(24).pagina()
        # 8 cuadros del cursor: alguna de 64 fases seguidas tiene que ser la misma
        fotos.append([(c.espera(1), c.imagen(f"f{i}"))[1] for i in range(1 if abre else 64)])
        c.correr()
        verificar(not c.p[0].abierta, "abierta")
    datos = [open(f, "rb").read() for f in fotos[0]]
    verificar(open(fotos[1][0], "rb").read() in datos, "la imagen no volvió a ser la misma")


def conectar(puerto):
    s = socket.socket()
    s.settimeout(5)
    s.connect(("127.0.0.1", puerto))
    s.sendall(b"GET /ccrt HTTP/1.1\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n")
    r = s.recv(4096)
    return s, b"101" in r


def puerto_libre():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def t_texthooker():
    """Se apaga y se prende al aceptar, guarda el puerto, y no corta a nadie si no hace falta."""
    pto = puerto_libre()
    ini = f"texthooker={pto}\n"
    c = Corrida(ini=ini, abrir="", args=("-t",), CCRT_TEXTHOOKER=str(pto))
    c.espera(200)
    on, off = P0.donde("texthooker", 0), P0.donde("texthooker", 1)
    for que in (off, on):
        c.tecla("F8").espera(20).clic(*que).pagina()
        c.clic(*P0.donde("OK")).espera(3).pagina()
        c.espera(20)
    c.tecla("F8").espera(20).clic(*P0.donde("capturas_historial", 4)).clic(*P0.donde("portapapeles", 0)).clic(*P0.donde("OK")).espera(20).pagina()
    a, b, d, e, f = c.correr().p
    abiertos = [int(x.v["texthooker"]) for x in (a, b, d, e, f)]
    verificar(abiertos == [pto, 0, 0, pto, pto], abiertos)
    verificar(c.salida.count("texthooker: ws://") == 2 and c.salida.count("cerrado") == 1, "se reabrió de más", c.salida)
    verificar(c.ini_ahora() == f"texthooker={pto}\ncapturas_historial=64\nportapapeles=1\n", c.ini_ahora())
    c = Corrida(ini=ini, CCRT_TEXTHOOKER=str(pto))
    c.clic(*off).clic(*P0.donde("OK")).espera(5).correr()
    verificar(c.ini_ahora() == f"texthooker=-{pto}\n", c.ini_ahora())
    # ocupado: se guarda, lo dice y se cierra con una tecla
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        s.listen()
        pto = s.getsockname()[1]
        c = Corrida(ini=f"texthooker=-{pto}\n", CCRT_TEXTHOOKER=str(pto), abrir="", args=("-t",))
        c.env["CCRT_TEXTHOOKER"] = str(pto)
        c.espera(200).tecla("F8").espera(20).clic(*P0.donde("capturas_historial", 1)).clic(*on).pagina()
        c.clic(*P0.donde("OK")).espera(5).pagina()
        c.tecla("Return").espera(20).pagina()
        a, b, d = c.correr().p
        verificar(b.abierta and b.aviso and str(pto) in b.aviso and not d.abierta, b.aviso)
        verificar(c.ini_ahora() == f"texthooker={pto}\ncapturas_historial=8\n", c.ini_ahora())


def t_texthooker_red():
    """Con un cliente de verdad: cambiar las capturas no lo desconecta; apagarlo sí."""
    pto = puerto_libre()
    for apagar in (0, 1):
        c = Corrida(ini="", CCRT_TEXTHOOKER=str(pto), CCRT_PACE="1")
        c.espera(240).clic(*P0.donde("capturas_historial", 3)).clic(*P0.donde("texthooker", apagar)).clic(*P0.donde("OK")).espera(240)
        with cf.ThreadPoolExecutor(1) as h:
            f = h.submit(c.correr)
            for _ in range(100):
                try:
                    s, ok = conectar(pto)
                    break
                except OSError:
                    __import__("time").sleep(0.05)
            verificar(ok, "no contestó")
            s.settimeout(6.5)
            try:
                while s.recv(4096):
                    pass
                cortado = True
            except TimeoutError:
                cortado = False
            except ConnectionError:
                cortado = True
            f.result()
            s.close()
        verificar(("texthooker: cerrado" in c.salida) == bool(apagar), c.salida)
        verificar(cortado or not apagar, "siguió conectado")


def t_ini():
    ok = P0.donde("OK")
    si = P0.donde("portapapeles", 0)
    for antes, despues in ((None, "# opciones de ccrt que no están en el juego original\nportapapeles=1\n"),
                           ("a=1", "a=1\nportapapeles=1\n"), ("a=1\r\n#b\r\n", "a=1\r\n#b\r\nportapapeles=1\r\n"),
                           ("\ufeffportapapeles = 0\nportapapeles=0\n", "\ufeffportapapeles=1\nportapapeles=0\n"),
                           ("#portapapeles=0\n portapapeles =\t0 \nz=" + "y" * 700 + "\n", "#portapapeles=0\nportapapeles=1\nz=" + "y" * 700 + "\n"),
                           ("".join(f"k{i}=v{i}\n" for i in range(80)), "".join(f"k{i}=v{i}\n" for i in range(80)) + "portapapeles=1\n")):
        c = Corrida(ini=antes)
        c.clic(*si).clic(*ok).espera(5).correr()
        verificar(c.ini_ahora() == despues, repr(antes)[:80], repr(c.ini_ahora())[:300])
    real = tempfile.mkdtemp(dir=BASE) + "/de-verdad.ini"   # un enlace (dotfiles) sigue siendo un enlace
    open(real, "w").write("a=1\n")
    c = Corrida(ini=None)
    os.symlink(real, c.ini)
    c.clic(*si).clic(*ok).espera(5).correr()
    verificar(os.path.islink(c.ini) and open(real).read() == "a=1\nportapapeles=1\n", "enlace")
    c = Corrida(ini=None)   # no se puede escribir: lo dice
    c.env["CCRT_CONF"] = "/proc/no/ccrt.ini"
    c.clic(*si).clic(*ok).espera(5).pagina()
    c.tecla("Return").espera(5).pagina()
    a, b = c.correr().p
    verificar(a.aviso and "could not be saved" in a.aviso and not b.abierta, a.aviso)


def t_opcion():
    """El botón en OPTION: no está en las pruebas; si se pide, solo cambia ese lugar; y se llega con todo."""
    fotos = []
    for b in ("", "1"):
        c = Corrida(abrir="option", **({"CCRT_BOTON": b} if b else {}))
        c.espera(5)
        fotos.append(c.imagen("opcion"))
        c.clic(916, 692).espera(20).pagina()
        c.correr()
        verificar(c.p[0].abierta == bool(b), "con el botón", b)
    d = difieren(*fotos)
    verificar(d and d[0] >= 780 and d[1] >= 672 and d[2] <= 780 + 273 and d[3] <= 713, d)
    llegar = {"mouse": lambda c: c.clic(916, 692), "dedo": lambda c: c.toque(916, 692), "F8": lambda c: c.tecla("F8"),
              "teclado": lambda c: c.tecla(*["Down"] * 4, "Right", "Right", "Return"),
              "teclado, por la izquierda": lambda c: c.tecla(*["Down"] * 4, "Left", "Return"),
              "mando": lambda c: c.mando(*[ABA] * 4, DER, DER, A)}
    for como, f in llegar.items():
        c = Corrida(abrir="option", CCRT_BOTON="1")
        f(c)
        c.espera(20).pagina()
        c.tecla("Escape").espera(20).pagina()
        c.tecla("Backspace").espera(20).pagina()
        a, b, d = c.correr().p
        verificar(a.abierta and not b.abierta and b.v["opcion"] == "1" and d.v["opcion"] == "0", como, a.v, b.v, d.v)
    # cerrar con dos dedos sobre una barra de OPTION no la mueve
    c = Corrida(abrir="option", CCRT_BOTON="1")
    c.tecla("F8").espera(20).pon("dedo 1 500 204").espera().pon("dedo 2 600 204").espera(6).pon("levanta 2 600 204").pon("levanta 1 500 204").espera(10)
    fotos = [c.imagen("a")]
    d = Corrida(abrir="option", CCRT_BOTON="1")
    d.tecla("F8").espera(20).tecla("Escape").espera(14)
    fotos.append(d.imagen("b"))
    c.correr(), d.correr()
    sa, sb = (open(x.dir + "/partidas/savedata.bin", "rb").read() for x in (c, d))
    verificar(sum(i != j for i, j in zip(sa[8:0xd4], sb[8:0xd4])) == 0, "movió la barra de atrás")


def casos():
    for m in ENTRADAS:
        for s in SEGMENTOS:
            yield f"control {m} {s[0]} {valor_de(s[0], s[2])}", lambda m=m, s=s: t_control(m, s)
        yield f"filtros {m}", lambda m=m: t_filtros(m)
        yield f"mods {m}", lambda m=m: t_mods(m)
    for k in CANCELAR:
        yield f"cancelar {k}", lambda k=k: t_cancelar(k)
    for m in ("teclado", "menú", "OPTION"):
        yield f"partida {m}", lambda m=m: t_partida(m)
    for n, f in list(globals().items()):
        if n.startswith("t_") and f.__code__.co_argcount == 0:
            yield n[2:].replace("_", " "), f


mal = 0
# todos los controles de la página tienen su prueba
nombres = {c[0] for c in P0.ctl}
verificar(nombres == {s[0] for s in SEGMENTOS} | {"filtro", "mods", "OK", "CANCEL"}, "un control sin prueba:", nombres)
with cf.ThreadPoolExecutor(int(os.environ.get("HILOS", "5"))) as ex:
    fs = {n: ex.submit(f) for n, f in casos() if re.search(SOLO, n)}
    for n, f in fs.items():
        try:
            f.result()
            print(f"  {n}: bien")
        except Exception as e:
            mal += 1
            print(f"  {n}: MAL — {type(e).__name__} {str(e)[:900]}")
if not mal:
    shutil.rmtree(BASE)
print(f"{len(fs)} pruebas, {hechas} comprobaciones, {mal} mal")
sys.exit(mal != 0)
