#!/usr/bin/env python3
"""Desensamblador y ensamblador del guion (data/sn.bin) de CROSS†CHANNEL ～FINAL COMPLETE～.

    tools/ccscript.py desensamblar data/sn.bin guion/     # sn.bin -> guion/escenas/NNN.txt + guion/lineas.txt
    tools/ccscript.py ensamblar guion/ mods/10-mio/       # -> mods/10-mio/sn.bin
    tools/ccscript.py probar data/sn.bin                  # desensamblar + ensamblar = el original, byte a byte

Formato de sn.bin (vm.c, vm_load): u32 tamaño descomprimido + LZSS (N=4096, F=18, r=0xFEE). Adentro, una
cabecera de 16 bytes por escena (desplazamiento, tamaño, 0, 0); la última «escena» es la tabla de líneas
(16 bytes por escena; el campo +0 es la cantidad de líneas, FUN_00423070). Cada escena empieza con una
tabla de entradas (u32, las nombran los opcodes 02/04) y sigue el código; los saltos son u32 relativos a la
escena. Los únicos operandos que apuntan dentro de la escena (vm.c: jump, cond_jump, op_choice, 0x19,
0x24, 0x3a) son los de los saltos (01 03 06-0d, el switch 0e), el salto de cada opción de los menús
(31 32 54) y las tablas de datos de 19 (tabla de valores), 24 (animación de una capa) y 3a (vibración), que
no tienen punteros adentro. Por eso el código se puede editar con etiquetas: al ensamblar se recalculan
todas las direcciones. Las partidas guardan direcciones del guion: no sirven entre guiones distintos.

Texto: Shift-JIS (CP932), como el original. Un texto con alguna letra que no entra ahí (á, ñ, ¿, 한...) va
entero en UTF-8 entre dos bytes 0xFF, que no existen en ninguna de las dos codificaciones; solo ccrt lo lee
(src/cadena.h). También los que tienen palabras en griego o cirílico, que en Shift-JIS son de ancho completo. En un guion con alguno de esos, o si la carpeta del mod tiene un font.ttf / .otf / .ttc,
van en UTF-8 también los que solo tienen letras latinas o cifras de medio ancho, para que todo se vea igual.
Un gaiji.txt («A1=á», «F040=…»: lo que se usaba antes) se sigue leyendo al desensamblar.
"""
import contextlib
import os
import re
import struct
import sys
import unicodedata

# Operandos de cada opcode: la misma tabla que SPEC en src/vm.c (tabla 0x4c7bc0 de cc.exe).
# V = 2 bytes (byte alto 0x80: variable), u = u32 (dirección en la escena), b = byte, s = cadena,
# L = número de línea (solo si el operando anterior es 10 o 0xffff), W = switch, M = menú: V variable,
# Vn cantidad, V banderas y cada opción V condición, h id de «vista», h reservado, u salto (0 = seguir), s
# texto (op_choice en vm.c, FUN_004260a0).
SPEC = {
    0x00: "", 0x01: "u", 0x02: "VV", 0x03: "u", 0x04: "VV", 0x05: "",
    0x06: "VVu", 0x07: "VVu", 0x08: "VVu", 0x09: "VVu", 0x0a: "VVu", 0x0b: "VVu",
    0x0c: "Vu", 0x0d: "Vu", 0x0e: "W",
    0x10: "VV", 0x11: "VV", 0x12: "VV", 0x13: "VV", 0x14: "VV", 0x15: "VV",
    0x16: "VV", 0x17: "VV", 0x18: "VV", 0x19: "VuV",
    0x1a: "VV", 0x1b: "", 0x1c: "", 0x1d: "VVV", 0x1e: "VVVVV", 0x1f: "VVVVVV",
    0x20: "VVV", 0x21: "VVV", 0x22: "VV", 0x23: "VVVV", 0x24: "Vu", 0x25: "VV",
    0x26: "Vs", 0x27: "VVs", 0x28: "Vs", 0x29: "VVs", 0x2a: "", 0x2b: "", 0x2c: "V",
    0x2d: "VV", 0x2e: "", 0x2f: "V", 0x30: "VVVVV", 0x31: "M", 0x32: "M", 0x33: "",
    0x34: "VVVVV", 0x35: "VV", 0x36: "Vb", 0x37: "", 0x38: "Vb", 0x39: "VV", 0x3a: "u",
    0x3b: "V", 0x3c: "V", 0x3d: "", 0x3e: "VV", 0x41: "s", 0x42: "VVVV", 0x43: "VV",
    0x44: "VV", 0x45: "VLs", 0x46: "VLs", 0x47: "VLs", 0x48: "V", 0x49: "VV",
    0x4a: "V", 0x4b: "VV", 0x4c: "VVV", 0x4d: "VVVVV", 0x4e: "VV", 0x4f: "VV",
    0x50: "VV", 0x51: "VVV", 0x52: "VVVVV", 0x53: "V", 0x54: "M", 0x55: "u",
    0x56: "V", 0x57: "", 0x58: "V", 0x59: "", 0x5a: "", 0x5b: "VVVVV", 0x5c: "VVV",
    0x5d: "V", 0x5e: "V", 0x5f: "", 0x60: "VVV", 0x61: "VVV", 0x62: "VV",
    0x63: "VVVVV", 0x64: "VVV", 0x65: "VV", 0x66: "V", 0x68: "VVVVV", 0x69: "V",
    0x6a: "VV", 0x6b: "V", 0x6c: "VVVVVVVV", 0x6d: "V", 0x6e: "VV", 0x6f: "VVV",
    0x70: "", 0x71: "VVV", 0x72: "VV", 0x73: "VVVVV", 0x74: "VVV", 0x75: "VV",
    0x77: "V", 0x78: "V", 0x79: "u", 0x7a: "VVVVV", 0x7b: "VV", 0x7c: "VV",
    0x7d: "V", 0x7e: "V", 0x7f: "VV", 0x80: "VV", 0x81: "V", 0x82: "V", 0x83: "VV",
    0x85: "VLs", 0x86: "VVs", 0x8a: "V", 0x8b: "VV", 0x8c: "VV", 0x8d: "", 0x90: "VLs",
}
SALTOS = {0x01, 0x03, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d}
NO_SIGUE = {0x01, 0x02, 0x05}   # salto, salto a escena, return
DESTINO = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x30, 0x31, 0x32, 0x54, 0x83}   # escriben en $NN
JAPONES = "[\u3041-\u30ff\u3400-\u9fff]"
# Shift-JIS tiene el griego y el cirílico básicos, pero de ancho completo: sueltos (en una carita) van así; una
# palabra es de una traducción
PALABRA = "[\u0370-\u03ff\u0400-\u052f]{2}"
CON_TEXTO = {0x45, 0x46, 0x47, 0x85, 0x86, 0x90}   # su cadena se ve en la pantalla
DATOS = {0x19, 0x24, 0x3a}      # u32 que apunta a una tabla de datos de la escena (0 = ninguna, en 3a)
MARCA = 0xFF                    # pasa un texto de CP932 a UTF-8 y al revés (src/cadena.h)
GAIJI_HI = range(0xF0, 0xFA)    # área de usuario de CP932 (Unicode U+E000-U+E757)
GAIJI_1 = range(0xA1, 0xE0)     # katakana de medio ancho (un byte)


class Error(Exception):
    pass


@contextlib.contextmanager
def en(donde):
    """Un valor mal escrito (un número que no es, un byte de más de 255...) se dice con el archivo y la línea."""
    try:
        yield
    except (ValueError, IndexError, struct.error) as e:
        raise Error("%s: valor mal escrito o fuera de rango (%s)" % (donde, e)) from None


# ---------------------------------------------------------------- LZSS

def lzss_descomprimir(d):
    total = struct.unpack_from("<I", d, 0)[0]
    N = 4096
    buf = bytearray(N)
    r = 0xFEE
    out = bytearray()
    i, n = 4, len(d)
    while i < n and len(out) < total:
        flags = d[i]
        i += 1
        for b in range(8):
            if i >= n:
                break
            if flags >> b & 1:
                c = d[i]
                i += 1
                out.append(c)
                buf[r] = c
                r = (r + 1) & (N - 1)
            else:
                lo, hi = d[i], d[i + 1]
                i += 2
                off = lo | (hi & 0xF0) << 4
                for k in range((hi & 0xF) + 3):
                    c = buf[(off + k) & (N - 1)]
                    out.append(c)
                    buf[r] = c
                    r = (r + 1) & (N - 1)
    if len(out) != total:
        raise Error("sn.bin: el LZSS no da el tamaño de la cabecera")
    return bytes(out)


def lzss_comprimir(d):
    """Codificador voraz: busca en las últimas posiciones con los mismos 3 bytes, dentro de la ventana de
    4096 (las posiciones de ventana son (0xFEE + i) & 0xFFF, como las escribe el descompresor)."""
    N, F = 4096, 18
    out = bytearray(struct.pack("<I", len(d)))
    cadenas = {}
    i, n = 0, len(d)
    while i < n:
        bandera_pos = len(out)
        out.append(0)
        flags = 0
        for b in range(8):
            if i >= n:
                break
            mejor, mejor_j = 0, 0
            if i + 3 <= n:
                clave = d[i:i + 3]
                lista = cadenas.get(clave)
                if lista:
                    lim = min(F, n - i)
                    for j in reversed(lista[-48:]):
                        if i - j >= N - F:
                            break
                        k = 3
                        while k < lim and d[j + k] == d[i + k]:
                            k += 1
                        if k > mejor:
                            mejor, mejor_j = k, j
                            if k == lim:
                                break
            if mejor >= 3:
                pos = (0xFEE + mejor_j) & (N - 1)
                out += bytes((pos & 0xFF, (pos >> 4) & 0xF0 | (mejor - 3)))
                paso = mejor
            else:
                flags |= 1 << b
                out.append(d[i])
                paso = 1
            for k in range(i, min(i + paso, n - 2)):
                cadenas.setdefault(d[k:k + 3], []).append(k)
            i += paso
        out[bandera_pos] = flags
    return bytes(out)


# ---------------------------------------------------------------- texto

def es_lead(c):
    return 0x81 <= c <= 0x9F or 0xE0 <= c <= 0xFC


def texto_a_fuente(b, letras=None):
    """Bytes CP932 -> texto para el archivo. Lo que no vuelve igual al codificarlo va como \\xHH.
    letras: los códigos de un gaiji.txt ({bytes: carácter})."""
    o = []
    for utf8, p in partes(b):
        if utf8:
            for ch in p.decode("utf-8", "surrogateescape"):
                if 0xDC80 <= ord(ch) <= 0xDCFF:   # un byte que no es UTF-8
                    o.append("\\x%02X" % (ord(ch) - 0xDC00))
                elif ch in '\\"':
                    o.append("\\" + ch)
                elif unicodedata.category(ch) in ("Cc", "Zl", "Zp"):
                    o.append(" ")                 # un renglón del archivo no puede tener otro adentro
                else:
                    o.append(ch)
        else:
            o.append(cp932_a_fuente(p, letras))
    return "".join(o)


def partes(b):
    """[(en UTF-8, bytes)] de un texto, sin las marcas."""
    r, utf8, i, ini = [], False, 0, 0
    while i < len(b):
        if b[i] == MARCA:
            if i > ini:
                r.append((utf8, b[ini:i]))
            utf8 = not utf8
            ini = i + 1
        i += 1 if utf8 or not es_lead(b[i]) or i + 1 >= len(b) else 2
    if len(b) > ini:
        r.append((utf8, b[ini:]))
    return r


def cp932_a_fuente(b, letras):
    o = []
    i = 0
    while i < len(b):
        n = 2 if es_lead(b[i]) and i + 1 < len(b) else 1
        trozo = b[i:i + n]
        if letras and trozo in letras:
            o.append(letras[trozo])
            i += n
            continue
        try:
            ch = trozo.decode("cp932")
            ok = ch.encode("cp932") == trozo and not (len(ch) == 1 and 0xE000 <= ord(ch) <= 0xF8FF)
        except UnicodeError:
            ok = False
        if ok and ch == "\\":
            o.append("\\\\")
        elif ok and ch == '"':
            o.append('\\"')
        elif ok and (ch.isprintable() or ch == "\u3000"):
            o.append(ch)
        else:
            o.append("".join("\\x%02X" % c for c in trozo))
        i += n
    return "".join(o)


def leer_gaiji(ruta):
    """El gaiji.txt de los mods de antes: {bytes: carácter}. Vacío si no está."""
    if not os.path.exists(ruta):
        return {}
    with open(ruta, encoding="utf-8") as f:
        return {bytes.fromhex(m.group(1)): m.group(2)
                for l in f for m in [re.match(r"((?:[0-9A-Fa-f]{2}){1,2})=(.)", l)] if m}


def trozos_de_texto(s, donde):
    """El texto entre comillas -> [(carácter, None) o (None, byte)]."""
    i = 0
    while i < len(s):
        ch = s[i]
        if ch == "\\":
            if s.startswith("\\x", i):
                yield None, int(s[i + 2:i + 4], 16)
                i += 4
                continue
            if i + 1 < len(s) and s[i + 1] in '\\"':
                ch = s[i + 1]
                i += 1
            else:
                raise Error("%s: escape desconocido en %r" % (donde, s[i:i + 4]))
        yield ch, None
        i += 1


def en_cp932(ch):
    try:
        return ch.encode("cp932")
    except UnicodeError:
        return None


class Letras:
    """En qué codificación va cada texto. Los que entran en CP932 quedan como en el original, que así los puede
    leer. Con una letra que no entra, el texto entero va en UTF-8 después de la marca 0xFF (src/cadena.h); y para
    que un guion no mezcle dos dibujos, en uno que tiene alguna (o que trae su fuente: propia) van así también
    los que tienen letras latinas de medio ancho y nada en japonés."""

    def __init__(self, textos=(), propia=False):
        self.afuera = set()     # letras fuera de CP932
        self.cod = set()        # códigos de usuario o de medio ancho escritos en CP932: los de un gaiji.txt
        for t in textos:
            self.afuera.update(c for c in t if ord(c) > 0x7F and en_cp932(c) is None)
            propia = propia or bool(re.search(PALABRA, t))
        self.libre = propia or bool(self.afuera)

    def codificar(self, s, donde, visible=True):
        # una letra con sus marcas sueltas, en una sola si existe (no se normaliza lo demás: cambiaría ideogramas)
        s = re.sub("[^\\W\\d_][\u0300-\u036f]+", lambda m: unicodedata.normalize("NFC", m.group(0)), s)
        tr = list(trozos_de_texto(s, donde))
        suelto = re.sub("%[Nn]", "", "".join(c for c, _ in tr if c))
        utf8 = any(en_cp932(c) is None for c in suelto) or bool(re.search(PALABRA, suelto)) or \
            self.libre and visible and bool(re.search("[0-9A-Za-z]", suelto)) and not re.search(JAPONES, suelto)
        o, dentro = bytearray(), False
        for ch, b in tr:
            if (ch is not None and utf8) != dentro:
                o.append(MARCA)
                dentro = not dentro
            o += bytes((b,)) if ch is None else ch.encode("utf-8", "surrogatepass") if utf8 else en_cp932(ch)
        if dentro:
            o.append(MARCA)
        if 0 in o:
            raise Error("%s: el texto no puede tener \\x00" % donde)
        self.anotar(bytes(o))
        return bytes(o)

    def anotar(self, b):
        for utf8, p in partes(b):
            i = 0
            while not utf8 and i < len(p):
                n = 2 if es_lead(p[i]) and i + 1 < len(p) else 1
                if p[i] in GAIJI_1 or p[i] in GAIJI_HI:
                    self.cod.add(p[i:i + n])
                i += n


def fuente_a_texto(s, letras, donde, visible=True):
    return letras.codificar(s, donde, visible)


# ---------------------------------------------------------------- desensamblar

def cabecera(dec):
    n = struct.unpack_from("<I", dec, 0)[0] // 16
    h = [struct.unpack_from("<4I", dec, k * 16) for k in range(n)]
    for k, (o, l, a, b) in enumerate(h):
        if a or b or o + l > len(dec):
            raise Error("cabecera rara en la escena %d" % k)
    return h


def operandos(s, i, op):
    """-> lista de (tipo, valor) y el fin. Tipos: V (int o ('var', n)), u, b, s (bytes), L, item (lista)."""
    sp = SPEC.get(op)
    if sp is None:
        raise Error("opcode %02X" % op)
    args = []

    def v(j):
        if j + 2 > len(s):
            raise IndexError
        x = s[j] | s[j + 1] << 8
        return (("var", s[j]) if s[j + 1] == 0x80 else x), j + 2

    def cad(j):
        k = s.index(b"\0", j)
        return s[j:k], k + 1

    j = i
    if sp == "M":   # V Vn V [V h h u s]
        a, j = v(j); args.append(("V", a))
        n, j = v(j)
        a, j = v(j); args.append(("V", a))
        if not isinstance(n, int) or n > 32:
            raise Error("menú con cantidad %r" % (n,))
        for _ in range(n):
            it = []
            a, j = v(j); it.append(("V", a))
            it.append(("h", s[j] | s[j + 1] << 8)); j += 2
            it.append(("h", s[j] | s[j + 1] << 8)); j += 2
            it.append(("u", struct.unpack_from("<I", s, j)[0])); j += 4
            t, j = cad(j); it.append(("s", t))
            args.append(("item", it))
        if j > len(s):
            raise IndexError
        return args, j
    if sp == "W":   # V Vn [V u]
        a, j = v(j); args.append(("V", a))
        n, j = v(j)
        if not isinstance(n, int) or n > 64:
            raise Error("switch con cantidad %r" % (n,))
        for _ in range(n):
            a, j = v(j)
            t = struct.unpack_from("<I", s, j)[0]
            j += 4
            args.append(("caso", [("V", a), ("u", t)]))
        return args, j
    prev = None
    for t in sp:
        if t == "V":
            a, j = v(j); args.append(("V", a)); prev = a
        elif t == "L":
            if isinstance(prev, tuple):
                raise Error("ventana en variable: no se sabe si lleva número de línea")
            if prev in (10, 0xFFFF):
                a, j = v(j); args.append(("L", a))
        elif t == "u":
            args.append(("u", struct.unpack_from("<I", s, j)[0])); j += 4
        elif t == "b":
            args.append(("b", s[j])); j += 1
        elif t == "s":
            a, j = cad(j); args.append(("s", a))
    if j > len(s):
        raise IndexError
    return args, j


def destinos(op, args):
    if op == 0x0E:
        return [c[1][1] for t, c in args if t == "caso"]
    if SPEC.get(op) == "M":
        return [it[3][1] for t, it in args if t == "item" and it[3][1]]
    if op in SALTOS:
        return [x for t, x in args if t == "u"]
    return []


def entradas(s):
    """Tabla de entradas al principio de la escena: u32 hasta el primer lugar al que apunta alguna."""
    e, fin = [], len(s)
    while 4 * len(e) + 4 <= min(fin, len(s)):
        x = struct.unpack_from("<I", s, 4 * len(e))[0]
        if x >= len(s) or x < 4:
            break
        e.append(x)
        fin = min(fin, x)
    return e


def recorrer(s, ents):
    inst = {}
    pend = list(ents)
    datos = set()
    while pend:
        i = pend.pop()
        while 0 <= i < len(s) and i not in inst:
            op = s[i]
            if op == 0xFF:   # relleno que el intérprete saltea
                inst[i] = (op, [], i + 1)
                i += 1
                continue
            try:
                args, fin = operandos(s, i + 1, op)
            except (Error, IndexError, ValueError):
                break   # no es código: queda como datos crudos
            inst[i] = (op, args, fin)
            for t in destinos(op, args):
                if t >= len(s):
                    raise Error("salto fuera de la escena en %X" % i)
                pend.append(t)
            if op in DATOS:
                datos.update(x for t, x in args if t == "u" and x)
            if op in NO_SIGUE:
                break
            i = fin
    return inst, datos


def fmt_v(a):
    return "$%02X" % a[1] if isinstance(a, tuple) else str(a)


def fmt_args(args, etq, letras=None):
    o = []
    for t, a in args:
        if t in ("V", "L"):
            o.append(fmt_v(a))
        elif t == "h":
            o.append("h%d" % a)
        elif t == "u":
            o.append(etq.get(a, str(a)))
        elif t == "b":
            o.append("b%d" % a)
        elif t == "s":
            o.append('"%s"' % texto_a_fuente(a, letras))
    return o


def desensamblar_escena(s, k, letras=None):
    ents = entradas(s)
    inst, datos = recorrer(s, ents)
    # que nada se pise
    fin_prev = 0
    for i in sorted(inst):
        if i < fin_prev:
            raise Error("escena %d: instrucciones superpuestas en %X" % (k, i))
        fin_prev = inst[i][2]
    refs = set(ents) | datos
    for op, args, _ in inst.values():
        refs.update(destinos(op, args))
    for r in refs:
        dentro = [i for i in inst if i < r < inst[i][2]]
        if dentro:
            raise Error("escena %d: una dirección (%X) cae en medio de una instrucción" % (k, r))
    etq = {r: "@%04X" % r for r in refs}
    L = ["; escena %d" % k]
    L.append(".entradas " + " ".join(etq[e] for e in ents))
    i = 4 * len(ents)
    crudo = []

    def volcar():
        for c in range(0, len(crudo), 16):
            L.append("  .bytes " + " ".join("%02X" % x for x in crudo[c:c + 16]))
        crudo.clear()

    while i < len(s):
        if i in etq:
            volcar()
            L.append("%s:" % etq[i])
        if i in inst:
            volcar()
            op, args, fin = inst[i]
            if op == 0xFF:
                L.append("  ff")
            else:
                simples = [a for a in args if a[0] not in ("item", "caso")]
                L.append(("  %02x %s" % (op, ", ".join(fmt_args(simples, etq, letras)))).rstrip())
                for t, a in args:
                    if t == "item":
                        L.append("    - " + ", ".join(fmt_args(a, etq, letras)))
                    elif t == "caso":
                        L.append("    = " + ", ".join(fmt_args(a, etq, letras)))
            i = fin
        else:
            crudo.append(s[i])
            i += 1
    volcar()
    return "\n".join(L) + "\n"


def desensamblar(snbin, carpeta):
    dec = lzss_descomprimir(open(snbin, "rb").read())
    letras = leer_gaiji(os.path.join(os.path.dirname(snbin), "gaiji.txt"))
    h = cabecera(dec)
    os.makedirs(os.path.join(carpeta, "escenas"), exist_ok=True)
    for k, (o, l, _, _) in enumerate(h[:-1]):
        with open(os.path.join(carpeta, "escenas", "%03d.txt" % k), "w", encoding="utf-8", newline="\n") as f:
            f.write(desensamblar_escena(dec[o:o + l], k, letras))
    o, l, _, _ = h[-1]
    with open(os.path.join(carpeta, "lineas.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("; tabla de líneas (FUN_00423070): por escena, la cantidad de líneas (los números de línea\n"
                "; de 45/46/47/85 van de 0 a cantidad - 1) y tres campos más que se conservan\n")
        for r in range(l // 16):
            f.write("%d %d %d %d\n" % tuple(x if x < 0x80000000 else x - (1 << 32)
                                             for x in struct.unpack_from("<4I", dec, o + r * 16)))
    return len(h) - 1


# ---------------------------------------------------------------- ensamblar

TOKEN = re.compile(r'\s*(?:"((?:[^"\\]|\\.)*)"|([^,\s]+))\s*(?:,|$)')


def partir(resto, donde):
    out, pos = [], 0
    resto = resto.strip()
    while pos < len(resto):
        m = TOKEN.match(resto, pos)
        if not m or m.end() == pos:
            raise Error("%s: no entiendo %r" % (donde, resto[pos:]))
        out.append(("s", m.group(1)) if m.group(1) is not None else ("x", m.group(2)))
        pos = m.end()
    return out


def leer_v(tok, donde):
    t, x = tok
    if t != "x":
        raise Error("%s: esperaba un número y hay un texto" % donde)
    if x.startswith("$"):
        return bytes((int(x[1:], 16), 0x80))
    n = int(x, 0)
    if n < 0:
        n += 0x10000
    if not 0 <= n <= 0xFFFF or 0x8000 <= n <= 0x80FF:
        raise Error("%s: %s no entra en un operando (0x8000-0x80FF son variables: $NN)" % (donde, x))
    return struct.pack("<H", n)


def valor_v(tok):
    t, x = tok
    if t == "x" and not x.startswith("$"):
        n = int(x, 0)
        return n + 0x10000 if n < 0 else n
    return None


class Escena:
    def __init__(self, texto, nombre, letras):
        self.nombre = nombre
        self.items = []   # (donde, tipo, datos)
        self.ents = None
        for nl, linea in enumerate(texto.splitlines(), 1):
            donde = "%s:%d" % (nombre, nl)
            with en(donde):
                self.leer(linea.strip(), donde)
        if self.ents is None:
            raise Error("%s: falta .entradas" % nombre)
        self.letras = letras

    def leer(self, sin, donde):
        """Una línea del archivo -> self.items / self.ents."""
        if not sin or sin.startswith(";"):
            return
        if sin.endswith(":") and sin.startswith("@") and " " not in sin:
            self.items.append((donde, "etq", sin[:-1]))
        elif sin.startswith("@"):
            raise Error("%s: una etiqueta va sola en su línea, sin espacios y con : al final" % donde)
        elif sin.startswith(".entradas"):
            self.ents = sin.split()[1:]
        elif sin.startswith(".bytes"):
            self.items.append((donde, "bytes", bytes(int(x, 16) for x in sin.split()[1:])))
        elif sin.startswith("- ") or sin.startswith("= "):
            if not self.items or self.items[-1][1] != "op":
                raise Error("%s: elemento de menú o caso sin instrucción" % donde)
            if SPEC.get(self.items[-1][2]["op"]) != ("M" if sin[0] == "-" else "W"):
                raise Error("%s: «%s» va después de %s" % (donde, sin[0], "un menú (31, 32, 54)" if sin[0] == "-"
                                                                else "un switch (0e)"))
            self.items[-1][2]["sub"].append((sin[0], partir(sin[2:], donde), donde))
        else:
            partes = sin.split(None, 1)
            op = int(partes[0], 16)
            if op != 0xFF and op not in SPEC:
                raise Error("%s: opcode %s desconocido" % (donde, partes[0]))
            args = partir(partes[1] if len(partes) > 1 else "", donde)
            if op == 0xFF and args:
                raise Error("%s: ff no lleva operandos" % donde)
            self.items.append((donde, "op", {"op": op, "args": args, "sub": []}))

    def codificar(self, etq):
        """Bytes de la escena; con etq=None las etiquetas valen 0 (primera pasada, para medir)."""
        o = bytearray()
        pos = {}

        def u(tok, donde):
            t, x = tok
            if t == "x" and x.startswith("@"):
                if etq is None:
                    return b"\0\0\0\0"
                if x not in etq:
                    raise Error("%s: etiqueta %s no definida" % (donde, x))
                return struct.pack("<I", etq[x])
            return struct.pack("<I", int(x, 0))

        for e in self.ents:
            o += u(("x", e), self.nombre)
        for donde, tipo, d in self.items:
            with en(donde):
                if tipo == "etq":
                    if d in pos:
                        raise Error("%s: etiqueta %s repetida" % (donde, d))
                    pos[d] = len(o)
                elif tipo == "bytes":
                    o += d
                else:
                    op, args = d["op"], d["args"]
                    o.append(op)
                    if op == 0xFF:
                        continue
                    sp = SPEC[op]
                    if op in DESTINO and args and not args[0][1].startswith("$"):
                        raise Error("%s: el primer operando de %02x es la variable donde escribe ($NN)" % (donde, op))
                    if sp in ("M", "W"):
                        esp = ["V", "V"] if sp == "M" else ["V"]
                        if len(args) != len(esp):
                            raise Error("%s: %02x lleva %d operandos y después las líneas - / =" % (donde, op, len(esp)))
                        o += leer_v(args[0], donde)
                        o += struct.pack("<H", len(d["sub"]))
                        if sp == "M":
                            o += leer_v(args[1], donde)
                        for marca, sub, dd in d["sub"]:
                            with en(dd):
                                if sp == "M":
                                    if marca != "-" or len(sub) != 5 or sub[4][0] != "s":
                                        raise Error("%s: una opción de menú es «- condición, hN, hN, @salto o 0, \"texto\"»" % dd)
                                    o += leer_v(sub[0], dd)
                                    for tok in sub[1:3]:
                                        o += struct.pack("<H", int(tok[1].lstrip("h"), 0))
                                    o += u(sub[3], dd)
                                    o += fuente_a_texto(sub[4][1], self.letras, dd) + b"\0"
                                else:
                                    if marca != "=" or len(sub) != 2:
                                        raise Error("%s: un caso es «= valor, @etiqueta»" % dd)
                                    o += leer_v(sub[0], dd) + u(sub[1], dd)
                        continue
                    k = 0
                    prev = None
                    for t in sp:
                        if t == "L":
                            if prev not in (10, 0xFFFF):
                                continue
                        if k >= len(args):
                            raise Error("%s: faltan operandos para %02x (%s)" % (donde, op, sp))
                        tok = args[k]
                        k += 1
                        if t in "VL":
                            o += leer_v(tok, donde)
                            prev = valor_v(tok)
                            if t == "V" and tok[1].startswith("$") and "L" in sp:
                                raise Error("%s: la ventana de un texto no puede ser una variable" % donde)
                        elif t == "u":
                            o += u(tok, donde)
                        elif t == "b":
                            o.append(int(tok[1].lstrip("b"), 0))
                        elif t == "s":
                            if tok[0] != "s":
                                raise Error("%s: esperaba un texto entre comillas" % donde)
                            o += fuente_a_texto(tok[1], self.letras, donde, op in CON_TEXTO) + b"\0"
                    if k != len(args):
                        raise Error("%s: sobran operandos en %02x (%s)" % (donde, op, sp))
        return bytes(o), pos


def con_fuente(salida):
    """¿El mod trae su fuente?"""
    return any(os.path.exists(os.path.join(salida, "font." + e)) for e in ("ttf", "otf", "ttc"))


def codificar_escenas(escenas):
    """Los bytes de cada escena, con los destinos de 02/04 comprobados."""
    for e in escenas:   # 02 / 04 con números fijos: que la escena y la entrada existan
        for donde, tipo, d in e.items:
            if tipo == "op" and d["op"] in (0x02, 0x04) and len(d["args"]) == 2:
                with en(donde):
                    k, n = (valor_v(t) for t in d["args"])
                    if k is not None and (k >= len(escenas) or n is not None and n >= len(escenas[k].ents)):
                        raise Error("%s: no existe la entrada %s de la escena %d" % (donde, n, k))
    datos = []
    for e in escenas:
        _, pos = e.codificar(None)
        b, pos2 = e.codificar(pos)
        if pos2 != pos:
            raise Error("%s: las etiquetas se movieron entre pasadas" % e.nombre)
        datos.append(b)
    return datos


def unir(datos):
    """Las escenas y, al final, la tabla de líneas -> el guion sin comprimir, con su cabecera."""
    off = 16 * len(datos)
    cab = bytearray()
    for b in datos:
        cab += struct.pack("<4I", off, len(b), 0, 0)
        off += len(b)
    return bytes(cab) + b"".join(datos)


def escribir(dec, letras, salida):
    """sn.bin. El gaiji.txt que haya quedado de un armado de antes se borra si ningún texto usa ya sus códigos."""
    os.makedirs(salida, exist_ok=True)
    with open(os.path.join(salida, "sn.bin"), "wb") as f:
        f.write(lzss_comprimir(dec))
    gpath = os.path.join(salida, "gaiji.txt")
    if os.path.exists(gpath) and not letras.cod & set(leer_gaiji(gpath)):
        os.remove(gpath)


def ensamblar(carpeta, salida):
    archivos = sorted(f for f in os.listdir(os.path.join(carpeta, "escenas")) if re.fullmatch(r"\d+\.txt", f))
    if [int(f[:-4]) for f in archivos] != list(range(len(archivos))):
        raise Error("escenas/ tiene que tener 000.txt, 001.txt... sin huecos")
    textos = []
    for f in archivos:
        with open(os.path.join(carpeta, "escenas", f), encoding="utf-8") as fh:
            textos.append(fh.read())
    letras = Letras((m for t in textos for m in re.findall(r'"((?:[^"\\]|\\.)*)"', t)), con_fuente(salida))
    escenas = [Escena(t, "escenas/" + f, letras) for t, f in zip(textos, archivos)]
    datos = codificar_escenas(escenas)
    filas = []
    with open(os.path.join(carpeta, "lineas.txt"), encoding="utf-8") as fh:
        for nl, linea in enumerate(fh, 1):
            linea = linea.split(";")[0].strip()
            if linea:
                with en("lineas.txt:%d" % nl):
                    x = [int(v) for v in linea.split()]
                    if len(x) != 4:
                        raise Error("lineas.txt:%d: van 4 números" % nl)
                    filas.append(struct.pack("<4i", *x))
    if len(filas) != len(escenas) + 2:   # dos más al final: los totales y una fila con -1
        raise Error("lineas.txt: hay %d filas para %d escenas; van una por escena y, al final, los totales y la de -1"
                    % (len(filas), len(escenas)))
    dec = unir(datos + [b"".join(filas)])
    escribir(dec, letras, salida)
    return dec, len(letras.afuera)


def main(a):
    try:
        if len(a) == 3 and a[0] == "desensamblar":
            n = desensamblar(a[1], a[2])
            print("%d escenas en %s" % (n, a[2]))
        elif len(a) == 3 and a[0] == "ensamblar":
            dec, ng = ensamblar(a[1], a[2])
            print("%s: %d bytes sin comprimir%s" % (os.path.join(a[2], "sn.bin"), len(dec),
                                                    ", %d letras fuera de Shift-JIS (en UTF-8: solo para ccrt)" % ng if ng else ""))
        elif len(a) == 2 and a[0] == "probar":
            import tempfile
            orig = lzss_descomprimir(open(a[1], "rb").read())
            with tempfile.TemporaryDirectory() as t:
                desensamblar(a[1], os.path.join(t, "g"))
                dec, _ = ensamblar(os.path.join(t, "g"), os.path.join(t, "s"))
                vuelta = lzss_descomprimir(open(os.path.join(t, "s", "sn.bin"), "rb").read())
            if dec != orig or vuelta != orig:
                d = next((i for i in range(min(len(dec), len(orig))) if dec[i] != orig[i]), min(len(dec), len(orig)))
                raise Error("distinto: primer byte distinto en %X (%d vs %d bytes)" % (d, len(dec), len(orig)))
            print("idéntico: %d bytes" % len(orig))
        else:
            print(__doc__.split("\n\n")[1])
            return 2
    except Error as e:
        print("ccscript: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
