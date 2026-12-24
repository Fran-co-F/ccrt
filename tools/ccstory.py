#!/usr/bin/env python3
"""El guion de CROSS†CHANNEL como un libreto: un lenguaje de escenas que se edita y se vuelve a armar (docs/script.md).

    tools/ccstory.py desarmar JUEGO carpeta/              # sn.bin -> carpeta/NNN.scene, una por escena, y names.txt
    tools/ccstory.py armar carpeta/ JUEGO mods/10-mio/    # -> mods/10-mio/sn.bin (+ gaiji.txt si hace falta)
    tools/ccstory.py probar JUEGO                         # desarmar + armar = los mismos bytes; solo imprime números

JUEGO es la carpeta del juego (la que tiene data/sn.bin) o un sn.bin. Para ver cada instrucción por separado está
tools/ccscript.py, que es también la capa de abajo: de ahí salen la lectura, la codificación y el LZSS.

Cómo funciona. Una escena es una lista de instrucciones (Ins) y tablas (Tabla), y los destinos son posiciones de esa
lista. El guion original se compiló con macros: «cambiar el fondo» son siempre las mismas 29 instrucciones. ORDENES
tiene esas macros y las instrucciones sueltas en una sola tabla que sirve para los dos lados: `Escritor` busca la
más larga que coincida y escribe su renglón, y `Lector` hace lo contrario. Los textos, las transiciones, los «if» y
los bucles, que tienen partes variables, se arman aparte.

No se escribe nada que se pueda calcular: los números de línea y de elección van siempre de 0 en adelante, el final
de cada archivo es un 05 y una copia de su fila de la tabla de líneas. Al armar se toma el sn.bin del juego como base
(`heredar`): cada texto que sigue estando conserva su número, y con él su marca de leído; los nuevos toman números que
el juego no usa.
"""
import collections
import difflib
import os
import re
import struct
import sys
import tempfile
import unicodedata
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ccscript as cc  # noqa: E402

Error = cc.Error
PRINCIPAL = 0xFFFF                      # la ventana del texto (también vale 10); 13 es la del nombre
MAX_LINEAS, MAX_ELECCIONES = 60000, 512  # bits de savedata.bin (SD_READ y SD_CHOICES_SEEN)
PERSONAJES = 12                         # $D0-$DB: en qué capa está cada personaje
PROFUNDIDAD = [0, 6, 5, 4, 3, 1, 2, 9]  # la de cada capa en las escenas del juego
OPUESTO = {0x06: 0x07, 0x07: 0x06, 0x08: 0x0B, 0x0B: 0x08, 0x09: 0x0A, 0x0A: 0x09, 0x0C: 0x0D, 0x0D: 0x0C}
COMPARA = {0x06: "==", 0x07: "!=", 0x08: ">", 0x09: ">=", 0x0A: "<", 0x0B: "<="}
CORTAN = {0x00, 0x01, 0x02, 0x05}       # después de estas no se sigue con la de abajo
ASIGNA = {0x10: "=", 0x11: "+=", 0x12: "-=", 0x13: "*=", 0x14: "/=", 0x15: "%=", 0x16: "&=", 0x17: "|="}
EFECTOS = {**{i: "fade%d" % (128 >> i) for i in range(5)}, 5: "shatter255", 6: "shatter128", 7: "shatter64", 37: "cut",
           **{41 + 5 * g + i: "wipe%s%d" % (n, 256 >> i) for g, n in enumerate(("", "_inverse", "_hard", "_hard_inverse"))
              for i in range(5)}}
CLASES = {                              # valores que se escriben con una palabra
    "blend": {0: "normal", 1: "add"},
    "part": {0: "0", 1: "1"},
    "sepia": {0: "grey", 1: "sepia"},
    "blur": {0: "both", 1: "horizontal", 2: "vertical"},
    "window": {13: "name", 10: "main", PRINCIPAL: "text"},
}
TIEMPOS = {"fade": "cuadros", "frames": "cuadros", "ms": "ms"}   # argumentos que son tiempos, y en qué los guarda el motor


class Ins:
    """Una instrucción. args: los operandos en orden; un número, ("var", n), bytes (texto) o un destino: Pos (una
    posición de la lista), str (una etiqueta) o 0 (ninguno). Los menús llevan [(cond, id, res, destino, texto)] al
    final y el switch [(valor, destino)]."""
    __slots__ = "op args donde".split()

    def __init__(self, op, args, donde=None):
        self.op, self.args, self.donde = op, args, donde


class Tabla:
    """Datos entre el código: tipo 24 (cuadros de una capa), 3a (vibración) o 0 (bytes sueltos)."""
    __slots__ = "op datos nombre donde".split()

    def __init__(self, tipo, datos, nombre=None, donde=None):
        self.op, self.datos, self.nombre, self.donde = -1 - tipo, datos, nombre, donde

    @property
    def tipo(self):
        return -1 - self.op


class Pos(int):
    """Un destino como posición de la lista de la escena."""


class ConLetras(bytes):
    """Un texto de un sn.bin que tiene al lado un gaiji.txt, con los caracteres de sus códigos."""


class Txt(str):
    """Un texto como lo escribe ccscript (con %N y \\xHH)."""


def es_destino(a):
    return isinstance(a, (Pos, str)) and not isinstance(a, Txt)


def destinos(x):
    if x.op < 0:
        return []
    r = [a for a in x.args if es_destino(a)]
    if x.args and isinstance(x.args[-1], list):
        r += [d for it in x.args[-1] for d in it if es_destino(d)]
    return r


# ---------------------------------------------------------------- de bytes a instrucciones

def leer_escena(s, k, fila):
    """-> (lista, entradas como posiciones). Todo el código, también el que no se alcanza, menos el 05 que cierra cada
    escena: un destino puede ser la posición que sigue a la última."""
    ents = cc.entradas(s)
    if not ents:
        raise Error("escena %d: sin entradas" % k)
    inst, _ = cc.recorrer(s, ents)
    cola = b"\x05" + struct.pack("<4i", *fila)
    fin = next((p for p in range(max(0, len(s) - 32), len(s)) if s[p:p + 17] == cola and not any(s[p + 17:])), len(s))
    if fin == len(s) and inst.get(fin - 1, (0,))[0] == 0x05:   # una escena hecha con ccscript, sin su cola
        fin -= 1
    codigo_suelto(s, ents, inst, fin)
    tipo = tablas_de(inst)
    lista, lugar = [], {}
    i = 4 * len(ents)
    while i < fin:
        lugar[i] = len(lista)
        if i in inst:
            op, args, sig = inst[i]
            lista.append(Ins(op, args))
        else:
            sig = min(x for x in [*inst, *tipo, fin] if x > i)
            d = s[i:sig]
            t = tipo.get(i) or (0x24 if separar_tabla(0x24, d) else 0)   # sin uso: las que hay en el juego son 24
            lista.append(Tabla(t if separar_tabla(t, d) else 0, d))
        i = sig
    lugar[fin] = len(lista)

    def f(t, a):
        if t == "u" and a:
            if a not in lugar:
                raise Error("escena %d: un destino cae fuera del código" % k)
            return Pos(lugar[a])
        return a
    for x in lista:
        if x.op >= 0:
            sub = [tuple(f(*a) for a in it) for t, it in x.args if t in ("item", "caso")]
            x.args = [f(*a) for a in x.args if a[0] not in ("item", "caso")]
            if cc.SPEC.get(x.op) in ("M", "W"):
                x.args.append(sub)
    return lista, [lugar[e] for e in ents]


def tablas_de(inst):
    return {x: op for op, args, _ in inst.values() if op in (0x24, 0x3A) for t, x in args if t == "u" and x}


def codigo_suelto(s, ents, inst, fin):
    """Agrega a inst el código al que no llega nadie: los tramos después de la primera instrucción que se leen enteros
    como instrucciones, con destinos que existen."""
    i = min(inst)
    while i < fin:
        if i in inst:
            i = inst[i][2]
            continue
        tablas = tablas_de(inst)
        sig = min(x for x in [*inst, *tablas, fin] if x > i)
        nuevas, j = {}, i
        try:
            while j < sig and i not in tablas:
                nuevas[j] = (s[j], *cc.operandos(s, j + 1, s[j])) if s[j] != 0xFF else (0xFF, [], j + 1)
                j = nuevas[j][2]
        except (Error, IndexError, ValueError, struct.error):
            j = -1
        if j == sig and all(d in inst or d in nuevas or d == fin for op, args, _ in nuevas.values() for d in cc.destinos(op, args)):
            inst.update(nuevas)
        i = sig


def cola_de(largo, fila):
    """Lo que cierra cada escena: un 05, su fila de la tabla de líneas y ceros hasta un múltiplo de 16."""
    b = b"\x05" + struct.pack("<4i", *fila)
    return b + bytes(-(largo + len(b)) % 16)


PASOS = {0x24: ("<hh", 2), 0x3A: ("<HHh", 3)}


def separar_tabla(tipo, d):
    """[(números)] de una tabla, o None si no tiene esa forma."""
    if tipo not in PASOS:
        return None
    fmt = PASOS[tipo][0]
    n = struct.calcsize(fmt)
    return [struct.unpack_from(fmt, d, i) for i in range(0, len(d), n)] if d and len(d) % n == 0 else None


# ---------------------------------------------------------------- las órdenes

class Hueco:
    """El lugar de un argumento en una plantilla; `mas` se le suma al valor (las lecturas de capa usan capa + 100)."""
    __slots__ = "nombre mas".split()

    def __init__(self, txt):
        self.nombre, _, m = txt.partition("+")
        self.mas = int(m or 0)


class Salto(int):
    """Destino relativo al principio de la macro."""


class Arg:
    """«nombre!» va en su lugar, sin nombre; «nombre=a,b:0,0» con nombre y valor por defecto; «palabra?1:0» vale 1 si
    está la palabra. Con «{clase}» al final, los valores tienen nombre."""

    def __init__(self, txt):
        m = re.fullmatch(r"(\w+)(?:=([\w,]+))?(!)?(?::([^?{]+))?(?:\?(-?\d+):(-?\d+))?(?:\{(\w+)\})?", txt)
        self.nombre, huecos, lugar, defecto, si, no, self.clase = m.groups()
        self.lugar = bool(lugar)
        self.huecos = (huecos or self.nombre).split(",")
        self.palabra = (num(si), num(no)) if si is not None else None
        self.defecto = None
        if defecto == "depth":
            self.defecto = "depth"
        elif defecto is not None:
            self.defecto = [num(x) for x in defecto.split(",")]

    def por_defecto(self, val):
        if self.defecto == "depth":
            c = val.get("layer")
            return [PROFUNDIDAD[c]] if isinstance(c, int) and c < 8 else None
        return self.defecto


def num(t):
    return int(t) & 0xFFFF


class Orden:
    def __init__(self, cabeza, args, plantilla, congelar=0):
        self.cabeza, self.args = cabeza, [Arg(a) for a in args.split()]
        self.congelar = congelar        # el segundo operando del 2d 6 con el que la usa el juego
        self.ins = []
        for l in plantilla.replace(";", "\n").splitlines():
            if not l.strip():
                continue
            op, _, resto = l.strip().partition(" ")
            a = []
            for x in resto.split(","):
                x = x.strip()
                if x:
                    a.append(Hueco(x[1:-1]) if x[0] == "{" else Salto(int(x[1:])) if x[0] == "@" else
                             ("var", int(x[1:], 16)) if x[0] == "$" else num(x.lstrip("b")))
            self.ins.append((int(op, 16), a))

    def coincide(self, lista, i):
        """Los valores de los huecos si las instrucciones desde i son las de la plantilla, o None."""
        if i + len(self.ins) > len(lista):
            return None
        val = {}
        for k, (op, args) in enumerate(self.ins):
            x = lista[i + k]
            if x.op != op or len(x.args) != len(args):
                return None
            for a, b in zip(args, x.args):
                if isinstance(a, Hueco):
                    if a.mas:
                        if not isinstance(b, int) or not a.mas <= b < a.mas + 8:
                            return None
                        b -= a.mas
                    elif a.nombre == "layer" and isinstance(b, int) and b > 7:
                        return None     # una lectura
                    if val.setdefault(a.nombre, b) != b:
                        return None
                elif isinstance(a, Salto):
                    if not isinstance(b, Pos) or b != i + a:
                        return None
                elif a != b or isinstance(b, Pos):
                    return None
        return val

    def armar(self, val, donde):
        r = []
        for op, args in self.ins:
            v = []
            for a in args:
                if isinstance(a, Hueco):
                    b = val[a.nombre]
                    if a.mas:
                        if not isinstance(b, int) or b > 7:
                            raise Error("la capa va de 0 a 7")
                        b += a.mas
                    a = b
                v.append(a)
            r.append(Ins(op, v, donde))
        return r


SIN_PERSONAJES = "".join("10 $%02X,-1;" % (0xD0 + k) for k in range(PERSONAJES))
OCULTAR = "".join("25 %d,0;" % k for k in (1, 2, 3, 4, 6, 7))
OCULTAR_TODO = "".join("25 %d,0;" % k for k in range(8))
BORRAR = OCULTAR_TODO + "1a 7,{};1b;1c;1d 7,0,0;1e 7,{};1f 7,0,0,0,256,256;20 7,{};21 7,256,256;22 7,0;25 7,1"
GEOMETRIA = "1f {n},{rx},{ry},{rz},{sx},{sy};20 {n},{ox},{oy};21 {n},{px},{py};"
A_GEO = "scale=sx,sy:256,256 rotate=rx,ry,rz:0,0,0 origin=ox,oy:640,360 parallax=px,py:256,256"
A_COLOR = "alpha:128 tint=r,g,b:128,128,128"


def geo(n):
    return GEOMETRIA.replace("{n}", n)


FONDO = OCULTAR + SIN_PERSONAJES + "1a 7,{image};1b;1c;1d 7,{x},{y};1e 7,{alpha},{r},{g},{b};" + geo("7") + \
    "23 7,0,0,0;22 7,{depth};25 7,1"
IMAGEN = "1a {layer},{image};1b;1c;1e {layer},{alpha},{r},{g},{b};1d {layer},{x},{y};" + geo("{layer}") + \
    "23 {layer},0,0,0;22 {layer},{depth};25 {layer},1;"
A_IMAGEN = "image! layer:3 at=x,y:0,0 " + A_COLOR + " " + A_GEO + " depth:depth"

CAJA = {"normal": "4c 10,0,543;6e 10,0;68 10,100,17,1080,114;69 1", "full": "4c 10,0,0;6e 10,2;68 10,85,85,1109,554;69 2"}
# el cambio de formato con un fundido, que el juego saltea si acaba de poner $5B en 1
CAMBIO = "0d $5B,@3;2d 6,3;25 5,0;%s;0d $5B,@10;2d 8,2;2e;10 $5B,0"
# las macros que siguen guardan sus cuentas en $94-$9F, como el juego
SACUDIR = ("10 $A8,{layer};11 $A8,100;1d $A8,$9C,$9D;10 $94,-1;10 $95,{step};10 $96,{step};10 $9A,{limit};13 $9A,$9A;"
           "10 $97,{times};10 $98,$97;14 $98,2;11 $98,$9C;1d {layer},$98,{y};3c 1;13 $94,-1;12 $97,1;11 $95,$96;"
           "10 $98,$97;13 $98,$94;10 $99,$95;13 $99,$99;0b $99,$9A,@23;13 $96,-1;10 $9E,$9C;10 $9F,$9D;11 $9E,$98;"
           "11 $9F,$95;1d {layer},$9E,$9F;3c 1;07 $97,0,@14;1d {layer},$9C,$9D")


def tapar(color):
    return "10 $9C,0;1a 0,3435;1b;1c;1d 0,0,0;1f 0,0,0,0,256,256;20 0,640,360;21 0,256,256;1e 0,$9C,%s;25 0,1;" \
        "11 $9C,{step};1e 0,$9C,%s;3c 1;07 $9C,128,@10" % (color, color)


ORDENES = [Orden(*q) for q in [
    # -- macros
    ("bg", "image! at=x,y:0,0 " + A_COLOR + " " + A_GEO + " depth:9", FONDO),
    ("show", A_IMAGEN, IMAGEN + "10 $CE,{layer};10 $CF,{image};04 0,7"),
    ("picture", A_IMAGEN, IMAGEN),
    ("layer set", "layer! image! at=x,y:0,0 " + A_COLOR + " blend:0{blend} " + A_GEO,
     "1a {layer},{image};1b;1c;1d {layer},{x},{y};1e {layer},{alpha},{r},{g},{b};72 {layer},{blend};" + geo("{layer}") +
     "23 {layer},0,0,0"),
    ("hide", "layer!", "25 {layer},0;" + "".join("07 $%02X,{layer},@%d;10 $%02X,-1;" % (0xD0 + k, 3 + 2 * k, 0xD0 + k)
                                                 for k in range(PERSONAJES))),
    ("clear black", "", BORRAR.format(3435, "128,0,0,0", "320,224"), 3),
    ("clear white", "", BORRAR.format(3435, "128,128,128,128", "640,360"), 3),
    ("clear screen", "image:3435 " + A_COLOR + " origin=ox,oy:640,360",
     BORRAR.format("{image}", "{alpha},{r},{g},{b}", "{ox},{oy}"), 3),
    ("fadeout black", "step:8", tapar("0,0,0")),
    ("fadeout white", "step:8", tapar("128,128,128")),
    ("fadein", "step:8", "1e 100,$9C,$9D,$9E,$9F;10 $9C,128;12 $9C,{step};1e 0,$9C,$9D,$9E,$9F;3c 1;07 $9C,0,@2;25 0,0"),
    ("shake", "layer! times:30 step:4 limit:8 y:0", SACUDIR),
    ("hide all", "", OCULTAR_TODO),
    ("layers default", "", "".join("22 %d,%d;" % p for p in enumerate(PROFUNDIDAD))),
    ("sound", "number! channel:0 loop?1:0 volume:100 fade:0",
     "71 {channel},-1,0;5a;74 {channel},0,0;71 {channel},{number},{loop};5a;74 {channel},{volume},{fade}"),
    ("music", "track! volume:100 fade:0", "36 -1,b55;75 0,0;36 {track},b55;75 {volume},{fade}"),
    ("textbox normal fade", "", CAMBIO % CAJA["normal"]),
    ("textbox full fade", "", CAMBIO % CAJA["full"]),
    ("textbox full dim", "image:232 alpha:80", "1a 5,{image};1b;1c;1d 5,0,0;1e 5,{alpha},128,128,128;" + geo("5").format(
        rx=0, ry=0, rz=0, sx=256, sy=256, ox=640, oy=360, px=256, py=256) + "22 5,0;25 5,1;10 $5B,0;4f 10,0;4f 13,0;" +
        CAJA["full"], 3),
    ("textbox normal", "", CAJA["normal"]),
    ("textbox full", "", CAJA["full"]),
    ("textbox show", "", "4f 10,1"),
    ("textbox hide", "", "4f 10,0;4f 13,0"),
    ("next scene", "scene!", "0d $5A,@2;02 {scene},0;05"),
    # -- capas
    ("layer image", "layer! image!", "1a {layer},{image};1b;1c"),
    ("layer at", "layer! at=x,y!", "1d {layer},{x},{y}"),
    ("layer alpha", "layer! alpha! tint=r,g,b:128,128,128", "1e {layer},{alpha},{r},{g},{b}"),
    ("layer scale", "layer! scale=sx,sy! rotate=rx,ry,rz:0,0,0", "1f {layer},{rx},{ry},{rz},{sx},{sy}"),
    ("layer origin", "layer! origin=ox,oy!", "20 {layer},{ox},{oy}"),
    ("layer parallax", "layer! parallax=px,py!", "21 {layer},{px},{py}"),
    ("layer depth", "layer! depth!", "22 {layer},{depth}"),
    ("layer mouth", "layer! part:0{part} anim:2 stop:1", "23 {layer},{part},{anim},{stop}"),
    ("layer frames", "layer! table!", "24 {layer},{table}"),
    ("layer hide", "layer!", "25 {layer},0"),
    ("layer show", "layer!", "25 {layer},1"),
    ("layer animated", "layer!", "25 {layer},2"),
    ("layer blend", "layer! blend!{blend}", "72 {layer},{blend}"),
    ("layer still", "layer!", "23 {layer},0,0,0"),
    ("read at", "layer! x! y!", "1d {layer+100},{x},{y}"),
    ("read alpha", "layer! alpha! r! g! b!", "1e {layer+100},{alpha},{r},{g},{b}"),
    ("read scale", "layer! sx! sy! rx! ry! rz!", "1f {layer+100},{rx},{ry},{rz},{sx},{sy}"),
    ("move", "layer! to=x,y! ms!", "42 {layer},{ms},{x},{y}"),
    ("fade", "layer! alpha! ms!", "51 {layer},{ms},{alpha}"),
    ("animate", "layer! to=x,y! ms! rotate:0 scale:256 alpha:128 curve:0",
     "6c {layer},{ms},{x},{y},{rotate},{scale},{alpha},{curve}"),
    ("wait animation", "layer!", "43 {layer},1"),
    ("stop animation", "layer!", "43 {layer},0"),
    # -- pantalla
    ("freeze", "mode:0", "2d 6,{mode}"),
    ("wait transition", "", "2e"),
    ("effect off", "channel:0", "34 {channel},-1,0,0,0"),
    ("effect clear", "channel:0", "34 {channel},-2,0,0,0"),
    ("effect sparks", "channel:0 depth:0", "34 {channel},2,{depth},0,0"),
    ("effect rays", "channel:0 depth:0", "34 {channel},3,{depth},0,0"),
    ("effect grey", "strength! channel:0 depth:0 sepia?1:0", "34 {channel},10,{depth},{strength},{sepia}"),
    ("effect blur", "strength! channel:0 depth:0 direction:0{blur}", "34 {channel},11,{depth},{strength},{direction}"),
    ("effect haze", "strength! ripples! channel:0 depth:0", "34 {channel},14,{depth},{strength},{ripples}"),
    ("vibrate", "table!", "3a {table}"),
    ("vibrate off", "", "3a 0"),
    # -- sonido
    ("voice stop", "", "44 10,-1;59"),
    ("voice", "number!", "44 10,{number};59"),
    ("music stop", "fade:0", "75 -1,{fade}"),
    ("music volume", "volume! fade:0", "75 {volume},{fade}"),
    ("music start", "track!", "36 {track},b55"),
    ("sound stop", "channel:0 fade:0", "74 {channel},-1,{fade}"),
    ("sound volume", "volume! channel:0 fade:0", "74 {channel},{volume},{fade}"),
    ("sound start", "number! channel:0 loop?1:0", "71 {channel},{number},{loop};5a"),
    # -- texto
    ("page", "", "4a -1;6a -1,-1;49 -1,-1"),
    ("pause", "", "4a -1;6a -1,-1;48 -1"),
    ("hold", "", "4a -1;6a -1,-1"),
    ("nowait", "", "6a -1,-1;48 -1"),
    ("wait click", "", "4a -1"),
    ("log", "", "6a -1,-1"),
    ("clear text", "", "49 -1,-1"),
    ("newline", "", "48 -1"),
    ("window show", "window!{window}", "4f {window},1"),
    ("window hide", "window!{window}", "4f {window},0"),
    ("window at", "window!{window} at=x,y!", "4c {window},{x},{y}"),
    ("window area", "window!{window} area=x,y,w,h!", "68 {window},{x},{y},{w},{h}"),
    ("window frame", "window!{window} frame!", "6e {window},{frame}"),
    ("window font", "window!{window} size!", "4b {window},{size}"),
    ("cursor", "style!", "69 {style}"),
    # -- flujo y sistema
    ("return", "", "05"),
    ("end game", "", "00"),
    ("wait", "frames!", "3c {frames}"),
    ("wait noskip", "frames!", "2f {frames}"),
    ("wait frame", "", "33"),
    ("title", "number!", "3b {number}"),
    ("show title", "frames! arg:0", "7b {arg},{frames}"),
    ("savepoint", "", "5f"),
    ("counter off", "", "82 1"),
    ("counter on", "", "82 0"),
    ("ending", "number!", "39 1,{number}"),
    ("movie", "number!", "39 2,{number}"),
    ("unlock image", "image!", "39 5,{image}"),
    ("unlock music", "track!", "39 6,{track}"),
    ("controls", "bits!", "39 25,{bits}"),
    ("system", "function! value:0", "39 {function},{value}"),
]]
POR_OP = collections.defaultdict(list)
for _o in sorted(ORDENES, key=lambda o: -len(o.ins)):
    POR_OP[_o.ins[0][0]].append(_o)
POR_CABEZA = {tuple(o.cabeza.split()): o for o in ORDENES}
FINALES = [("page", 3), ("pause", 3), ("hold", 2), ("nowait", 2)]   # cómo termina un texto; sin ninguno, «open»
RESERVADAS = {c[0] for c in POR_CABEZA} | set(
    "scene start entry goto call if elif else not repeat until choice switch transition line center blank history lips name "
    "from to random frames vibration data raw var speaker flag number into".split())

SUELTO = r"(?:[^\W\d]|_)\w*"
CADENA = r'"(?:[^"\\]|\\.)*"'
R_PALABRA = re.compile(r'(?:[^\s"]|%s)+' % CADENA)
R_TEXTO = re.compile(r"(?:(%s|%s)\s*:\s*|(line)\s+)?(%s)\s*(.*)" % (SUELTO, CADENA, CADENA))
R_ETIQUETA = re.compile(r"(?:(entry)\s+)?(%s)\s*:" % SUELTO)
R_SI = re.compile(r"(?:(not)\s+)?(\S+)(?:\s*(==|!=|<=|>=|<|>)\s*(\S+))?")
R_ASIGNA = re.compile(r"(%s)\s*(=|\+=|-=|\*=|/=|%%=|&=|\|=)\s*(.+)" % SUELTO)
R_OPCION = re.compile(r"(%s)\s*(?:if\s+(\S+?)\s*)?(?:->\s*(.+)|(:))?" % CADENA)


def partir_linea(l):
    """(sangría, lo que dice) sin comentario: # al principio o después de un espacio, fuera de las comillas."""
    r = l.expandtabs(4)
    q = r.lstrip()
    m = re.match(r'(?:[^"#]|%s|(?<!\s)#(?!^))*' % CADENA, q)
    if q[:1] == "#":
        return len(r) - len(q), ""
    return len(r) - len(q), (q[:m.end()] if q[m.end():m.end() + 1] == "#" else q).rstrip()


class Nombres:
    """names.txt: las variables y los personajes, y las entradas de cada escena."""

    def __init__(self):
        self.var, self.de_var = {}, {}
        self.voz, self.de_voz = {}, {}   # id -> (texto como en el archivo, labios); texto -> id
        self.entradas = {}               # escena -> [nombre de la entrada 1, 2...]

    # variables
    def variable(self, n):
        return self.de_var.get(n) or ("flag%d" % n if n < 0x80 else "number%d" % n)

    def numero(self, t):
        if t in self.var:
            return self.var[t]
        m = re.fullmatch(r"(flag|number)(\d+)", t)
        if not m:
            raise Error("no hay ninguna variable %s (se agregan en names.txt)" % t)
        return self.comprobar(m.group(1), int(m.group(2)))

    @staticmethod
    def comprobar(clase, n):
        if not (0 <= n < 0x80 if clase == "flag" else 0x80 <= n < 0x100):
            raise Error("%s %d: los flag van de 0 a 127 y los number de 128 a 255" % (clase, n))
        return n

    def valor(self, a):
        if isinstance(a, tuple):
            return self.variable(a[1])
        return str(a - 0x10000 if a >= 0x8000 else a)

    def tiempo(self, a, clase):
        """En segundos si da justo; si no, en cuadros (sin unidad) o en ms, según lo que guarde la instrucción."""
        if not isinstance(a, int) or a >= 0x8000:
            return self.valor(a)
        n, resto = divmod(a, 6 if clase == "cuadros" else 100)
        return ("%d.%d" % divmod(n, 10)).replace(".0", "") + "s" if a and not resto else \
            "%d%s" % (a, "" if clase == "cuadros" else "ms")

    def leer_tiempo(self, t, clase):
        m = re.fullmatch(r"(\d+(?:\.\d+)?)(ms|s)", t)
        if m:
            t = str(round(float(m.group(1)) * (1 if m.group(2) == "ms" else 1000) * (0.06 if clase == "cuadros" else 1)))
        elif clase == "ms" and re.fullmatch(r"\d+", t):
            raise Error("falta la unidad de %s: %sms, o en segundos, 1.5s" % (t, t))
        return self.leer_valor(t)

    def leer_valor(self, t):
        if re.fullmatch(r"-?\d+", t):
            n = int(t)
            if not -0x7F01 < n <= 0xFFFF or 0x8000 <= n <= 0x80FF:
                raise Error("%s no entra: los números van de -32512 a 32767" % t)
            return n & 0xFFFF
        if re.fullmatch(SUELTO, t):
            return ("var", self.numero(t))
        raise Error("se esperaba un número o una variable, no %s" % t)

    # personajes
    def personaje(self, b):
        """El nombre con el que se escribe un personaje y sus labios."""
        t = de_bytes(b)
        q = self.de_voz.get(t)
        if q is not None:
            return q, self.voz[q][1]
        return ('"%s"' % t if not es_nombre(t) or t in self.voz else t), None

    def leer_personaje(self, t):
        if t in self.voz:
            return self.voz[t]
        return (t[1:-1] if t[0] == '"' else t), None


def es_nombre(t):
    return bool(re.fullmatch(SUELTO, t)) and t not in RESERVADAS


def de_bytes(b):
    """El texto de una cadena como va entre comillas: %N, el cambio de renglón del motor, es \\n."""
    return cc.texto_a_fuente(b, getattr(b, "letras", None)).replace("%N", "\\n")


def labios_texto(v):
    if v is None:
        return "none"
    return str(v[1] - 0xD0) if isinstance(v, tuple) else "layer%d" % v


def leer_labios(t):
    m = re.fullmatch(r"(layer)?(\d+)", t)
    if t == "none":
        return None
    if not m or int(m.group(2)) >= (8 if m.group(1) else PERSONAJES):
        raise Error("lips lleva el número de un personaje (0 a %d), layerN o none" % (PERSONAJES - 1))
    return int(m.group(2)) if m.group(1) else ("var", 0xD0 + int(m.group(2)))


# ---------------------------------------------------------------- de instrucciones a texto

class Escritor:
    def __init__(self, nombres):
        self.n = nombres
        self.cuenta = collections.Counter()

    def escena(self, k, lista, ents):
        self.k, self.l = k, lista
        self.refs = collections.defaultdict(list)
        for i, x in enumerate(lista):
            for d in destinos(x):
                self.refs[d].append(i)
        self.entradas = set(ents)
        self.nombre, self.hecho = {}, set()
        for n, e in enumerate(ents[1:]):
            self.nombre[e] = self.n.entradas[k][n]
        self.empieza = ents[0]
        self.nombre[ents[0]] = "start"
        cuentas = collections.Counter()
        for i, x in enumerate(lista):    # las etiquetas se llaman por lo que son
            if x.op < 0:
                cuentas[x.op] += 1
                self.nombre[i] = "%s%d" % ({0x24: "frames", 0x3A: "buzz"}.get(x.tipo, "data"), cuentas[x.op])
            elif cc.SPEC.get(x.op) == "M":
                cuentas["choice"] += 1
                for n, it in enumerate(x.args[-1]):
                    if isinstance(it[3], Pos):
                        self.nombre.setdefault(it[3], "choice%d_%s" % (cuentas["choice"], chr(97 + n)))
        self.ultima = 0
        o = ["scene %d" % k, ""]
        fin = len(lista)
        r = self.rango(0, fin, "")
        if self.quedan(fin):             # una etiqueta en el final mismo del archivo
            r += ["", "%s:" % self.etiqueta(fin)]
        return "\n".join(o + r).rstrip("\n") + "\n"

    def etiqueta(self, d):
        if d not in self.nombre:
            self.ultima += 1
            self.nombre[d] = "label%d" % self.ultima
        return self.nombre[d]

    def quedan(self, d):
        return any((d, i) not in self.hecho for i in self.refs[d])

    def limpio(self, i, n, desde=None):
        """Que a las posiciones i+1 .. i+n-1 no salte nadie de afuera de [desde, i+n)."""
        desde = i if desde is None else desde
        for j in range(i + 1, i + n):
            if j in self.entradas or any(not desde <= r < i + n for r in self.refs.get(j, ())):
                return False
        return True

    def rango(self, i, fin, sangria):
        """Los renglones de las instrucciones [i, fin)."""
        o = []
        while i < fin:
            b = self.bucle(i, fin, sangria)
            if b:
                n, r = b
            else:
                self.marcar(i, o, sangria)
                n, r = self.trozo(i, fin, sangria)
            o += r
            i += n
        return o

    def marcar(self, i, o, sangria):
        if i == self.empieza:
            o += ["", "start:"] if self.quedan(i) or i != self.primera() else []
        elif i in self.entradas:
            o += ["", "entry %s:" % self.nombre[i]]
        elif self.l[i].op >= 0 and self.quedan(i):
            o += ["", "%s%s:" % (sangria, self.etiqueta(i))]

    def primera(self):
        return next(i for i, x in enumerate(self.l) if x.op >= 0)

    def trozo(self, i, fin, sangria):
        """(cuántas instrucciones, renglones) de lo que empieza en i."""
        x = self.l[i]
        if x.op < 0:
            return 1, self.tabla(i)
        for f in (self.texto, self.transicion, self.orden, self.flujo):
            r = f(i, fin, sangria)
            if r:
                return r
        self.cuenta["raw"] += 1
        return 1, [sangria + q for q in self.crudo(x)]

    # si lo de adentro de un bloque no se puede cerrar, se deshace y se escribe de otra forma
    def guardar(self):
        return self.cuenta.copy(), set(self.hecho), dict(self.nombre), self.ultima

    def volver(self, g):
        self.cuenta, self.hecho, self.nombre, self.ultima = g

    # -- formas
    def texto(self, i, fin, s):
        l, p = self.l, i
        labios = None

        def es(j, op, *args):
            return j < fin and l[j].op == op and list(l[j].args) == list(args)
        if l[p].op == 0x06 and p + 1 < fin and isinstance(l[p].args[0], tuple) and l[p].args[1] == 0xFFFF and \
                l[p].args[2] == p + 2 and 0xD0 <= l[p].args[0][1] < 0xD0 + PERSONAJES and \
                es(p + 1, 0x23, l[p].args[0], 0, 2, 1):
            labios, p = l[p].args[0], p + 2
        elif l[p].op == 0x23 and isinstance(l[p].args[0], int) and l[p].args[0] < 8 and es(p, 0x23, l[p].args[0], 0, 2, 1):
            labios, p = l[p].args[0], p + 1
        cab = p
        while es(p, 0x4F, 13, 1):
            p += 1
        quien = None
        if p > cab and p - cab == (1 if labios is None else 2) and p < fin and l[p].op == 0x47 and l[p].args[0] == 13:
            quien, p, forma = l[p].args[1], p + 1, "nombre"
        elif labios is not None or p > cab:
            return self.boca(i, labios, cab, s)
        elif es(p, 0x4F, 13, 0):
            p, forma = p + 1, "narra"
        else:
            forma = "line"
        voz = None
        if p + 1 < fin and l[p].op == 0x44 and l[p].args[0] == 10 and l[p].args[1] != 0xFFFF and es(p + 1, 0x59):
            voz, p = l[p].args[1], p + 2
        if not (p < fin and l[p].op == 0x45 and l[p].args[0] == PRINCIPAL):
            return self.boca(i, labios, cab, s)
        texto = l[p].args[2]
        p += 1
        cierre = "open"
        for nombre, n in FINALES:
            if p + n <= fin and POR_CABEZA[(nombre,)].coincide(l, p) is not None and self.limpio(p - 1, n + 1, i):
                cierre, p = nombre, p + n
                break
        if not self.limpio(i, p - i) or labios is not None and voz is None:
            return self.boca(i, labios, cab, s)
        t = '"%s"' % de_bytes(texto)
        if quien is not None:
            q, suyos = self.n.personaje(quien)
            t = "%s: %s" % (q, t)
        else:
            suyos = None
            if forma == "line":
                t = "line " + t
        if voz is not None:
            t += " voice=" + self.n.valor(voz)
            if labios != suyos:
                t += " lips=" + labios_texto(labios)
        if cierre != ("pause" if forma == "line" else "page"):
            t += " " + cierre
        return p - i, [s + t]

    def boca(self, i, labios, p, s):
        """La boca de un personaje que habla, sin un texto detrás."""
        if labios is None or not self.limpio(i, p - i):
            return None
        self.adentro(i, p - i)
        return p - i, ["%slips %s" % (s, labios_texto(labios))]

    def adentro(self, i, n):
        """Los saltos de las instrucciones [i, i + n) ya están en el renglón que se escribió."""
        for j in range(i, i + n):
            if self.l[j].op in OPUESTO:
                self.hecho.add((self.l[j].args[-1], j))

    def transicion(self, i, fin, s):
        l = self.l

        def cierra(j):
            """Cuántas instrucciones tiene el final de una transición: 2, 1 si no se espera a que termine, o 0."""
            if j >= fin or l[j].op != 0x2D or l[j].args[0] != 8 or not isinstance(l[j].args[1], int):
                return 0
            return 2 if j + 1 < fin and l[j + 1].op == 0x2E and self.limpio(j, 2) else 1
        n = cierra(i)
        if n:
            return n, ["%stransition %s%s" % (s, self.efecto(l[i].args[1]), " nowait" * (n == 1))]
        if l[i].op != 0x2D or l[i].args[0] != 6 or not isinstance(l[i].args[1], int):
            return None
        j = i + 1
        while j < fin and l[j].op != 0x2D and l[j].op not in (0x45, 0x05, 0x02):
            j += 1
        n = cierra(j)
        if not n or j == i + 1 or not self.limpio(i, j + n - i):
            return None
        # la imagen de la capa 0 al principio es la máscara de un barrido
        a, mascara, ef = i + 1, "", l[j].args[1]
        if 41 <= ef <= 60 and j - a > 3 and l[a].op == 0x1A and l[a].args[0] == 0 and l[a + 1].op == 0x1B and \
                l[a + 2].op == 0x1C and self.limpio(i, a + 3 - i) and not self.refs.get(a + 3):
            mascara, a = " mask=" + self.n.valor(l[a].args[1]), a + 3
        guardado = self.guardar()
        cuerpo = self.rango(a, j, s + "    ")
        if self.quedan(j):
            return self.volver(guardado)
        m = l[i].args[1]
        natural = congela(cuerpo)
        cola = mascara + (" freeze=%d" % m if m != natural else "") + " nowait" * (n == 1)
        uno = [q for q in cuerpo if q.strip()]
        if len(uno) == 1 and lleva_sufijo(uno[0].strip()):
            return j + n - i, ["%s%s transition=%s%s" % (s, uno[0].strip(), self.efecto(ef), cola)]
        return j + n - i, ["%stransition %s%s:" % (s, self.efecto(ef), cola)] + cuerpo

    @staticmethod
    def efecto(n):
        return EFECTOS.get(n, str(n))

    def orden(self, i, fin, s):
        for o in POR_OP.get(self.l[i].op, ()):
            if i + len(o.ins) > fin:
                continue
            val = o.coincide(self.l, i)
            if val is None or not self.limpio(i, len(o.ins)):
                continue
            t = self.renglon(o, val)
            if t:
                self.adentro(i, len(o.ins))
                return len(o.ins), [s + t]
        return None

    def renglon(self, o, val):
        p, q = [o.cabeza], []
        for a in o.args:
            v = [val[h] for h in a.huecos]
            if any(isinstance(z, Pos) for z in v):
                self.hecho.update((v[0], i) for i in self.refs[v[0]] if self.l[i].op in (0x24, 0x3A))
                p.append(self.etiqueta(v[0]))
                continue
            if a.nombre == "table":
                return None
            if a.palabra:
                if v[0] == a.palabra[0]:
                    q.append(a.nombre)
                elif v[0] != a.palabra[1]:
                    return None
                continue
            t = ",".join(CLASES[a.clase].get(z) or self.n.valor(z) if a.clase and isinstance(z, int) else
                         self.n.tiempo(z, TIEMPOS[a.nombre]) if a.nombre in TIEMPOS else self.n.valor(z) for z in v)
            if a.lugar:
                p.append(t)
            elif v != a.por_defecto(val):
                q.append("%s=%s" % (a.nombre, t))
        return " ".join(p + q)

    def condicion(self, x, al_reves):
        op = OPUESTO[x.op] if al_reves else x.op
        a = self.n.valor(x.args[0])
        if op in COMPARA:
            return "%s %s %s" % (a, COMPARA[op], self.n.valor(x.args[1]))
        return a if op == 0x0D else "not " + a

    def bucle(self, i, fin, s):
        """repeat until: un salto condicional hacia atrás, el único que va a i."""
        r = [q for q in self.refs.get(i, ()) if (i, q) not in self.hecho]
        if len(r) != 1 or not i <= r[0] < fin or self.l[r[0]].op not in OPUESTO or i in self.entradas:
            return None
        j = r[0]
        if not self.limpio(i, j + 1 - i) or j == i:
            return None
        guardado = self.guardar()
        self.hecho.add((i, j))
        c = self.condicion(self.l[j], True)
        cuerpo = self.rango(i, j, s + "    ")
        if not cuerpo or self.quedan(j):
            return self.volver(guardado)
        return j + 1 - i, ["%srepeat until %s:" % (s, c)] + cuerpo

    def flujo(self, i, fin, s):
        x, l = self.l[i], self.l
        if x.op in OPUESTO:
            d = x.args[-1]
            if i + 1 < d <= fin and self.limpio(i, d - i):
                return self.si(i, d, fin, s)
            return 1, ["%sif %s goto %s" % (s, self.condicion(x, False), self.etiqueta(d))]
        if x.op == 0x01:
            return 1, ["%sgoto %s" % (s, self.etiqueta(x.args[0]))]
        if x.op == 0x03:
            return 1, ["%scall %s" % (s, self.etiqueta(x.args[0]))]
        if x.op in (0x02, 0x04) and all(isinstance(a, int) for a in x.args):
            k, e = x.args
            t = "scene %d" % k
            if e:
                if not e <= len(self.n.entradas.get(k, ())):
                    return None
                t = "%d.%s" % (k, self.n.entradas[k][e - 1])
            return 1, ["%s%s %s" % (s, "goto" if x.op == 0x02 else "call", t)]
        if x.op in ASIGNA:
            return 1, ["%s%s %s %s" % (s, self.n.valor(x.args[0]), ASIGNA[x.op], self.n.valor(x.args[1]))]
        if x.op == 0x18:
            return 1, ["%s%s = random %s" % (s, self.n.valor(x.args[0]), self.n.valor(x.args[1]))]
        if x.op == 0x83:
            return 1, ["%s%s = system %s" % (s, self.n.valor(x.args[0]), self.n.valor(x.args[1]))]
        if x.op == 0x30:
            v = [self.n.valor(a) for a in x.args]
            return 1, ["%s%s = from %s to %s at %s/%s" % (s, v[0], v[1], v[2], v[4], v[3])]
        if x.op == 0x0E:
            c = x.args[-1]
            if [q[0] for q in c] == list(range(len(c))):
                return 1, ["%sswitch %s -> %s" % (s, self.n.valor(x.args[0]), ", ".join(self.etiqueta(q[1]) for q in c))]
            return 1, ["%sswitch %s:" % (s, self.n.valor(x.args[0]))] + \
                ["%s    %s -> %s" % (s, self.n.valor(v), self.etiqueta(d)) for v, d in c]
        if x.op in (0x31, 0x32):
            v, b, ops = x.args
            if any(it[2] != 0xFFFF for it in ops):
                return None
            r = "choice" + ("" if x.op == 0x31 else " plain") + ("" if v == ("var", 0x80) else " into=" + self.n.valor(v)) + \
                ("" if not b else " flags=" + self.n.valor(b))
            r = [s + r + ":"]
            for cond, _, _, d, t in ops:
                r.append('%s    "%s"%s%s' % (s, de_bytes(t), "" if cond == 1 else " if " + self.n.valor(cond),
                                             " -> " + self.etiqueta(d) if isinstance(d, Pos) else ""))
            return 1, r
        if x.op == 0x47 and x.args[0] == PRINCIPAL:
            return 1, ['%scenter "%s"' % (s, de_bytes(x.args[2]))]
        if x.op == 0x47 and x.args[0] == 13:
            return 1, ['%sname "%s"' % (s, de_bytes(x.args[1]))]
        if x.op == 0x85 and x.args[:2] == [PRINCIPAL, 0xFFFF]:
            t = x.args[2]
            n = len(t) // 2
            r = str(n) if t == b"%N" * n and n else '"%s"' % de_bytes(t)
            if i + 2 < fin and POR_CABEZA[("nowait",)].coincide(l, i + 1) is not None and self.limpio(i, 3):
                return 3, ["%sblank %s" % (s, r)]
            return 1, ["%sblank %s open" % (s, r)]
        if x.op == 0x86:
            return 1, ['%shistory "%s"%s%s' % (s, de_bytes(x.args[2]), "" if x.args[1] == 0xFFFF else
                                               " voice=" + self.n.valor(x.args[1]),
                                               "" if x.args[0] == 102 else " type=" + self.n.valor(x.args[0]))]
        return None

    def si(self, i, d, fin, s):
        """if / elif / else"""
        l = self.l
        self.hecho.add((d, i))
        cab = "if %s:" % self.condicion(l[i], True)
        # «goto fin» al final del cuerpo y otro bloque hasta ahí: else
        e = l[d - 1].args[0] if l[d - 1].op == 0x01 else None
        if e is not None and d - 1 > i + 1 and d < e <= fin and l[d - 2].op not in CORTAN and d not in self.entradas \
                and all(q == i for q in self.refs[d]) and self.limpio(d - 1, e - d + 1):
            guardado = self.guardar()
            self.hecho.add((e, d - 1))
            a = self.rango(i + 1, d - 1, s + "    ")
            if self.quedan(d - 1):
                self.volver(guardado)
            else:
                b = self.rango(d, e, s + "    ")
                uno = [q for q in b if len(q) - len(q.lstrip()) == len(s) + 4]
                if uno and b[0] == uno[0] and re.match(r"\s*if .*:$", b[0]) and \
                        all(q.strip().startswith(("elif ", "else:")) for q in uno[1:]):
                    b = ["%sel%s" % (s, b[0].strip())] + [q[4:] for q in b[1:]]
                else:
                    b = [s + "else:"] + b
                return e - i, [s + cab] + a + b
        return d - i, [s + cab] + self.rango(i + 1, d, s + "    ")

    def tabla(self, i):
        x = self.l[i]
        t = separar_tabla(x.tipo, x.datos)
        nombre = self.etiqueta(i)
        if not t:
            self.cuenta["raw"] += 1
            return ["", "data %s: %s" % (nombre, x.datos.hex(" "))]
        self.cuenta["tablas"] += 1
        r = ["", "%s %s:" % ("frames" if x.tipo == 0x24 else "vibration", nombre)]
        for q in t:
            if x.tipo == 0x3A:
                r.append("    loop" if q == (0, 0, -1) else "    end" if q == (0, 0, 0) else "    %d,%d for %d" % q)
            elif q[0] & 0xFF00 == 0x8000:
                r.append("    %s = %d" % (self.n.variable(q[0] & 0xFF), q[1]))
            else:
                fin = {-1: "loop", -2: "stay", 0: "hide"}.get(q[1])
                r.append("    %d %s" % (q[0], fin or "for %d" % q[1]))
        return r

    def crudo(self, x):
        def v(a, t):
            if isinstance(a, tuple):
                return "$%02X" % a[1]
            if isinstance(a, bytes):
                return '"%s"' % fuente(a)
            return "@" + self.etiqueta(a) if isinstance(a, Pos) else t + str(a)
        if x.op == 0xFF:
            return ["raw ff"]
        sp = cc.SPEC[x.op]
        ops = x.args[-1] if sp in ("M", "W") else []
        args = x.args[:-1] if sp in ("M", "W") else x.args
        r = [("raw %02x %s" % (x.op, ", ".join(v(a, "b" if t == "b" else "") for a, t in
                                               zip(args, sp if sp not in "MW" else "VVV")))).rstrip()]
        for it in ops:
            r.append("raw " + ("- " if sp == "M" else "= ") +
                     ", ".join(v(a, "h" if sp == "M" and n in (1, 2) else "") for n, a in enumerate(it)))
        return r


def lleva_sufijo(l):
    """Si a un renglón se le puede agregar transition=: no es un bloque ni una etiqueta ni un crudo."""
    return not l.endswith(":") and not re.match(r"(raw|data|goto|if|return|transition|freeze)\b", l) and " transition=" not in l


def congela(cuerpo):
    """El valor del 2d 6 con el que el juego usa la primera orden del bloque."""
    for l in cuerpo:
        p = l.split()
        if p:
            o = next((POR_CABEZA[tuple(p[:n])] for n in (3, 2, 1) if tuple(p[:n]) in POR_CABEZA), None)
            return o.congelar if o else 0
    return 0


# ---------------------------------------------------------------- de texto a instrucciones

def leer_cadena(t):
    """Lo que va entre comillas -> Txt."""
    if not re.fullmatch(CADENA, t):
        raise Error("se esperaba un texto entre comillas, no %s" % t)

    def uno(m):
        q = m.group()
        if q == "\\n":
            return "%N"
        if q in ('\\"', "\\\\") or re.fullmatch(r"\\x[0-9a-fA-F]{2}", q) and q != "\\x00":
            return q
        raise Error('no se entiende %s (una barra sola se escribe \\\\, unas comillas \\")' % q)
    return Txt(re.sub(r"\\(?:x[0-9a-fA-F]{2}|.?)", uno, t[1:-1]))


class Lector:
    """Un archivo .scene -> lista de Ins y Tabla, etiquetas {nombre: posición} y entradas."""

    def __init__(self, nombres):
        self.n = nombres

    def escena(self, k, lineas, archivo):
        self.k, self.archivo, self.linea = k, archivo, 1
        self.sal, self.etq, self.ents, self.errores, self.gen = [], {}, [], [], 0
        self.empieza = None
        v = []
        for n, l in enumerate(lineas, 1):
            sangria, t = partir_linea(l)
            if t:
                v.append((n, sangria, t))
        m = re.fullmatch(r"scene\s+(\d+)", v[0][2]) if v else None
        if not m or int(m.group(1)) != k:
            self.linea = v[0][0] if v else 1
            self.mal("el archivo tiene que empezar con: scene %d" % k)
            return
        self.bloque(v[1:], True)
        for i, x in enumerate(self.sal):
            for d in destinos(x):
                if d not in self.etq:
                    self.linea = x.donde
                    self.mal("no hay ninguna etiqueta %s en esta escena" % d)
                elif x.op in cc.DATOS:
                    t = self.sal[self.etq[d]] if self.etq[d] < len(self.sal) else None
                    if t is None or t.op >= 0 or t.tipo not in (0, x.op):
                        self.linea = x.donde
                        self.mal("%s no es una tabla %s" % (d, "vibration" if x.op == 0x3A else "frames"))
                elif self.etq[d] < len(self.sal) and self.sal[self.etq[d]].op < 0:
                    self.linea = x.donde
                    self.mal("%s es una tabla, no un lugar del guion" % d)
        primera = next((i for i, x in enumerate(self.sal) if x.op >= 0), len(self.sal))
        self.ents.insert(0, primera if self.empieza is None else self.empieza)

    def mal(self, que):
        self.errores.append("%s:%d: %s" % (self.archivo, self.linea, que))

    def poner(self, op, *args):
        self.sal.append(Ins(op, list(args), self.linea))

    def etiqueta(self, nombre):
        if nombre in self.etq:
            raise Error("la etiqueta %s está dos veces" % nombre)
        self.etq[nombre] = len(self.sal)

    def nueva(self):
        self.gen += 1
        return "~%d" % self.gen          # no se puede escribir en el archivo

    def sigue(self):
        """Si se puede llegar a lo que venga después de lo último que se escribió."""
        return not self.sal or self.sal[-1].op >= 0 and self.sal[-1].op not in CORTAN or len(self.sal) in self.etq.values()

    # -- bloques
    def bloque(self, v, afuera=False):
        i = 0
        while i < len(v):
            n, sangria, l = v[i]
            self.linea = n
            if sangria != (0 if afuera else v[0][1]):
                self.mal("la sangría no coincide con la de arriba")
            j = i + 1
            while j < len(v) and v[j][1] > sangria:
                j += 1
            try:
                if l[0] == ":" or not R_PALABRA.match(l):
                    raise Error("no se entiende %s" % l)
                if l.startswith("if ") and l.endswith(":"):
                    i = self.si(v, i, j)
                    continue
                if not self.con_bloque(l, v[i + 1:j], afuera):
                    self.renglon(l, afuera)
                    j = i + 1
            except Error as e:
                self.mal(e)
            i = j

    def con_bloque(self, l, dentro, afuera):
        """Las órdenes que llevan renglones debajo, menos if. False si l no es una."""
        if not l.endswith(":") or R_ETIQUETA.fullmatch(l) and l != "choice:":
            return False
        p = l[:-1].split()
        if p[0] not in ("choice", "transition", "repeat", "switch", "frames", "vibration"):
            return False
        if not dentro:
            raise Error("%s: falta lo de adentro, con más sangría" % p[0])
        if p[0] == "choice":
            self.eleccion(p[1:], dentro)
        elif p[0] == "transition":
            cab, (ef, masc, modo, sigue) = self.linea, self.leer_transicion(p[1:])
            self.congelar(masc, congela([q[2] for q in dentro]) if modo is None else modo)
            self.bloque(dentro)
            self.linea = cab
            self.descongelar(ef, sigue)
        elif p[0] == "repeat":
            if p[1:2] != ["until"]:
                raise Error("se esperaba: repeat until condición:")
            op, a = self.condicion(" ".join(p[2:]))
            q, cab = self.nueva(), self.linea
            self.etiqueta(q)
            self.bloque(dentro)
            self.linea = cab
            self.poner(OPUESTO[op], *a, q)
        elif p[0] == "switch":
            if len(p) != 2:
                raise Error("se esperaba: switch variable:")
            casos = []
            for self.linea, _, t in dentro:
                m = re.fullmatch(r"(\S+)\s*->\s*(\S+)", t)
                if not m:
                    raise Error("un caso es: valor -> etiqueta")
                casos.append((self.n.leer_valor(m.group(1)), self.destino(m.group(2))))
            self.poner(0x0E, self.n.leer_valor(p[1]), casos)
        else:
            self.tabla(p, dentro, afuera)
        return True

    def si(self, v, i, j):
        """if / elif / else. Devuelve por dónde se sigue."""
        sangria, fin, cond = v[i][1], self.nueva(), v[i][2][3:-1]
        while True:
            otra = self.nueva()
            try:
                op, a = self.condicion(cond)
                self.poner(OPUESTO[op], *a, otra)
            except Error as e:
                self.mal(e)
            if j == i + 1:
                self.mal("falta lo de adentro, con más sangría")
            self.bloque(v[i + 1:j])
            t = v[j][2] if j < len(v) and v[j][1] == sangria else ""
            if t != "else:" and not (t.startswith("elif ") and t.endswith(":")):
                self.etiqueta(otra)
                break
            self.linea = v[j][0]
            if self.sigue():
                self.poner(0x01, fin)
            self.etiqueta(otra)
            i, j = j, j + 1
            while j < len(v) and v[j][1] > sangria:
                j += 1
            if t == "else:":
                if j == i + 1:
                    self.mal("falta lo de adentro, con más sangría")
                self.bloque(v[i + 1:j])
                break
            cond = t[5:-1]
        self.etiqueta(fin)
        return j

    def eleccion(self, p, v):
        op, var, flags = 0x31, ("var", 0x80), 0
        for q in p:
            if q == "plain":
                op = 0x32
            elif q.startswith("into="):
                var = self.variable(q[5:])
            elif q.startswith("flags="):
                flags = self.n.leer_valor(q[6:])
            else:
                raise Error("choice lleva plain, into= y flags=, no %s" % q)
        ops, cuerpos, i, cab, fin = [], [], 0, self.linea, self.nueva()
        while i < len(v):
            self.linea, base, l = v[i]
            m = R_OPCION.fullmatch(l)
            if not m or base != v[0][1]:
                raise Error('una opción es "texto" -> etiqueta, o "texto": y debajo, con más sangría, lo que pasa')
            j = i + 1
            while j < len(v) and v[j][1] > base:
                j += 1
            if j > i + 1 and not m.group(4):
                raise Error("falta : al final de la opción")
            d = 0
            if m.group(4):
                if j == i + 1:
                    raise Error("falta lo de adentro, con más sangría")
                d = self.nueva()
                cuerpos.append((d, v[i + 1:j]))
            elif m.group(3):
                sc = self.fuera(m.group(3))
                d = self.nueva() if sc else self.destino(m.group(3))
                if sc:
                    cuerpos.append((d, [(self.linea, base + 1, "goto " + m.group(3))]))
            t = leer_cadena(m.group(1))
            if len(cc.fuente_a_texto(t, cc.Gaiji(set()), "")) > 255:
                raise Error("una opción lleva hasta 255 bytes")
            ops.append((self.n.leer_valor(m.group(2)) if m.group(2) else 1, None, 0xFFFF, d, t))
            i = j
        self.linea = cab
        if len(ops) > 32:
            raise Error("una elección lleva hasta 32 opciones, 12 a la vista")
        self.poner(op, var, flags, ops)
        if cuerpos and any(q[3] == 0 for q in ops):
            self.poner(0x01, fin)
        for d, c in cuerpos:
            self.etiqueta(d)
            self.bloque(c)
            if self.sigue() and d != cuerpos[-1][0]:
                self.poner(0x01, fin)
        if cuerpos:
            self.etiqueta(fin)

    def tabla(self, p, dentro, afuera):
        if len(p) != 2 or not es_nombre(p[1]):
            raise Error("se esperaba: %s nombre:" % p[0])
        self.lugar_de_tabla(p[1], afuera)
        cab, tipo, d = self.linea, 0x24 if p[0] == "frames" else 0x3A, b""
        for self.linea, _, t in dentro:
            m = re.fullmatch(r"(\d+)\s+(?:for\s+(\d+)|(loop|stay|hide))", t) if tipo == 0x24 else \
                re.fullmatch(r"(?:(\d+),\s*(\d+)\s+for\s+(\d+)|(loop|end))", t)
            a = re.fullmatch(r"(%s)\s*=\s*(-?\d+)" % SUELTO, t) if tipo == 0x24 else None
            try:
                if a:
                    d += struct.pack("<BBh", self.variable(a.group(1))[1], 0x80, int(a.group(2)))
                elif not m:
                    raise Error("se esperaba: cuadro for cuadros, cuadro loop, stay o hide, o variable = valor"
                                if tipo == 0x24 else "se esperaba: fuerte,débil for cuadros, loop o end")
                elif tipo == 0x24:
                    d += struct.pack("<hh", int(m.group(1)), int(m.group(2)) if m.group(2) else
                                     {"loop": -1, "stay": -2, "hide": 0}[m.group(3)])
                elif m.group(4):
                    d += struct.pack("<HHh", 0, 0, -1 if m.group(4) == "loop" else 0)
                else:
                    d += struct.pack("<HHh", *(int(q) for q in m.groups()[:3]))
            except struct.error:
                raise Error("un número de la tabla no entra")
        self.sal.append(Tabla(tipo, d, p[1], cab))

    def lugar_de_tabla(self, nombre, afuera):
        if not afuera or any(x.op >= 0 for x in self.sal) and self.sigue():
            raise Error("una tabla va al principio de la escena, o después de un goto o un return")
        self.etiqueta(nombre)

    # -- renglones
    def condicion(self, t):
        """-> (op del salto si se cumple, operandos)"""
        m = R_SI.fullmatch(t.strip())
        if not m or m.group(1) and m.group(3):
            raise Error("se esperaba una condición: variable == valor, variable o not variable")
        if m.group(3):
            return next(k for k, c in COMPARA.items() if c == m.group(3)), \
                [self.n.leer_valor(m.group(2)), self.n.leer_valor(m.group(4))]
        return (0x0C if m.group(1) else 0x0D), [self.n.leer_valor(m.group(2))]

    def variable(self, t):
        v = self.n.leer_valor(t)
        if not isinstance(v, tuple):
            raise Error("se esperaba una variable, no %s" % t)
        return v

    def destino(self, t):
        if not re.fullmatch(SUELTO, t):
            raise Error("se esperaba una etiqueta, no %s" % t)
        return t

    def fuera(self, t):
        """(escena, entrada) de «scene N» o «N.entrada»; None si es una etiqueta."""
        m = re.fullmatch(r"scene\s+(\d+)|(\d+)\.(%s)" % SUELTO, t.strip())
        if not m:
            return None
        k = int(m.group(1) or m.group(2))
        if k not in self.n.entradas:
            raise Error("la escena %d no existe" % k)
        if not m.group(3) or m.group(3) == "start":
            return k, 0
        if m.group(3) not in self.n.entradas[k]:
            raise Error("la escena %d no tiene ninguna entrada %s" % (k, m.group(3)))
        return k, self.n.entradas[k].index(m.group(3)) + 1

    def ir(self, t, op_escena, op_local):
        q = self.fuera(t)
        self.poner(op_escena, *q) if q else self.poner(op_local, self.destino(t.strip()))

    def leer_transicion(self, p):
        masc = modo = sigue = None
        if not p:
            raise Error("falta el efecto de la transición")
        ef = next((k for k, q in EFECTOS.items() if q == p[0]), None)
        if ef is None:
            if not p[0].isdigit():
                raise Error("no existe la transición %s (%s...)" % (p[0], ", ".join(list(EFECTOS.values())[:6])))
            ef = self.n.leer_valor(p[0])
        for q in p[1:]:
            if q.startswith("mask="):
                masc = self.n.leer_valor(q[5:])
            elif q.startswith("freeze="):
                modo = self.n.leer_valor(q[7:])
            elif q == "nowait":
                sigue = True
            else:
                raise Error("transition lleva mask=, freeze= y nowait, no %s" % q)
        return ef, masc, modo, sigue

    def descongelar(self, ef, sigue):
        self.poner(0x2D, 8, ef)
        if not sigue:
            self.poner(0x2E)

    def congelar(self, masc, modo):
        self.poner(0x2D, 6, modo)
        if masc is not None:
            self.poner(0x1A, 0, masc)
            self.poner(0x1B)
            self.poner(0x1C)

    def renglon(self, l, afuera=False):
        m = R_ETIQUETA.fullmatch(l)
        if m and (m.group(1) or m.group(2) == "start" or es_nombre(m.group(2))):
            if m.group(2) == "start" or m.group(1):
                if not afuera:
                    raise Error("una entrada no puede ir adentro de un bloque")
                if m.group(2) == "start":
                    if self.empieza is not None:
                        raise Error("start está dos veces")
                    self.empieza = len(self.sal)
                else:
                    self.ents.append(len(self.sal))
            return self.etiqueta(m.group(2))
        m = re.search(r"\stransition=(\S+)((?:\s+(?:(?:mask|freeze)=\S+|nowait))*)$", l)
        if m and l.count('"', m.start()) == 0:
            resto = l[:m.start()]
            if not lleva_sufijo(resto):
                raise Error("transition= no va en este renglón")
            ef, masc, modo, sigue = self.leer_transicion([m.group(1)] + m.group(2).split())
            self.congelar(masc, congela([resto]) if modo is None else modo)
            self.renglon(resto)
            return self.descongelar(ef, sigue)
        m = R_TEXTO.fullmatch(l)
        if m:
            if m.group(1) in RESERVADAS:
                raise Error('%s es una palabra del lenguaje: si es un personaje, va entre comillas ("%s": ...)' % (m.group(1), m.group(1)))
            return self.texto(*m.groups())
        m = R_ASIGNA.fullmatch(l)
        if m and m.group(1) not in RESERVADAS:
            return self.asignar(*m.groups())
        p = R_PALABRA.findall(l)
        c, resto = p[0], l[len(p[0]):].strip()
        if c == "goto":
            return self.ir(resto, 0x02, 0x01)
        if c == "call":
            return self.ir(resto, 0x04, 0x03)
        if c == "if":
            m = re.fullmatch(r"(.+?)\s*(?:\bgoto\s|->)\s*(.+)", resto)
            if not m:
                raise Error("se esperaba: if condición goto etiqueta, o if condición: y debajo lo que pasa")
            op, a = self.condicion(m.group(1))
            if self.fuera(m.group(2)):
                q = self.nueva()
                self.poner(OPUESTO[op], *a, q)
                self.ir(m.group(2), 0x02, 0x01)
                return self.etiqueta(q)
            return self.poner(op, *a, self.destino(m.group(2)))
        if c == "switch":
            m = re.fullmatch(r"(\S+)\s*->\s*(.+)", resto)
            if not m:
                raise Error("se esperaba: switch variable -> etiqueta, etiqueta...")
            return self.poner(0x0E, self.n.leer_valor(m.group(1)),
                              [(n, self.destino(q.strip())) for n, q in enumerate(m.group(2).split(","))])
        if c == "transition":
            ef, masc, modo, sigue = self.leer_transicion(p[1:])
            if masc is not None or modo is not None:
                raise Error("mask= y freeze= van en una transición con algo adentro")
            return self.descongelar(ef, sigue)
        if c == "lips":
            q = leer_labios(resto)
            if q is None:
                raise Error("lips lleva el número de un personaje o layerN")
            return self.mover_labios(q)
        if c in ("center", "name", "blank", "history"):
            return self.texto_suelto(c, p[1:])
        if c == "data":
            m = re.fullmatch(r"(%s):\s*((?:[0-9a-fA-F]{2}\s*)+)" % SUELTO, resto)
            if not m:
                raise Error("se esperaba: data nombre: bytes en hexadecimal")
            self.lugar_de_tabla(m.group(1), afuera)
            return self.sal.append(Tabla(0, bytes.fromhex(m.group(2)), m.group(1), self.linea))
        if c == "raw":
            return self.crudo(resto)
        for n in (3, 2, 1):
            o = POR_CABEZA.get(tuple(p[:n])) if len(p) >= n else None
            if o:
                return self.orden(o, p[n:])
        raise Error("no existe la orden %s" % c)

    def orden(self, o, p):
        lugar, val, dados = [a for a in o.args if a.lugar], {}, set()
        por_nombre = {a.nombre: a for a in o.args if not a.lugar}

        def leer(a, t):
            q = t.split(",")
            if len(q) != len(a.huecos):
                raise Error("%s: %s lleva %d valores separados por comas" % (o.cabeza, a.nombre, len(a.huecos))
                            if len(a.huecos) > 1 else "%s: %s lleva un solo valor" % (o.cabeza, a.nombre))
            for h, x in zip(a.huecos, q):
                if a.nombre == "table":
                    val[h] = self.destino(x)
                    continue
                c = {w: k for k, w in reversed(list(CLASES[a.clase].items()))} if a.clase else {}
                val[h] = c[x] if x in c else self.n.leer_tiempo(x, TIEMPOS[a.nombre]) if a.nombre in TIEMPOS else \
                    self.n.leer_valor(x)
        for q in p:
            k, igual, x = q.partition("=")
            a = por_nombre.get(k)
            if igual or a:
                if not a or bool(igual) == bool(a.palabra):
                    raise Error("%s no lleva %s" % (o.cabeza, q))
                if k in dados:
                    raise Error("%s está dos veces" % k)
                dados.add(k)
                if a.palabra:
                    val[a.huecos[0]] = a.palabra[0]
                else:
                    leer(a, x)
            elif lugar:
                leer(lugar.pop(0), q)
            else:
                raise Error("%s: sobra %s" % (o.cabeza, q))
        if lugar:
            raise Error("%s: falta %s" % (o.cabeza, lugar[0].nombre))
        for k, a in por_nombre.items():
            if k not in dados:
                v = [a.palabra[1]] if a.palabra else a.por_defecto(val)
                if v is None:
                    raise Error("%s: falta %s=" % (o.cabeza, k))
                val.update(zip(a.huecos, v))
        capa = val.get("layer")
        if isinstance(capa, int) and capa > 7:
            raise Error("la capa va de 0 a 7")
        n = len(self.sal)
        self.sal += o.armar(val, self.linea)
        for k, x in enumerate(self.sal[n:]):   # los saltos de adentro de la macro
            for a in x.args:
                if isinstance(a, Salto):
                    q = "~%d+%d" % (n, a)
                    self.etq[q] = n + a
                    x.args = [q if b is a else b for b in x.args]
        if o.ins[0][0] in cc.DESTINO and not isinstance(self.sal[n].args[0], tuple):
            raise Error("%s guarda en una variable" % o.cabeza)

    def asignar(self, var, que, valor):
        v = self.variable(var)
        op = next(k for k, q in ASIGNA.items() if q == que)
        m = re.fullmatch(r"(random|system)\s+(\S+)|from\s+(\S+)\s+to\s+(\S+)\s+at\s+([^\s/]+)/(\S+)", valor)
        if m and que == "=":
            if m.group(1):
                return self.poner(0x18 if m.group(1) == "random" else 0x83, v, self.n.leer_valor(m.group(2)))
            a, b, t, n = (self.n.leer_valor(q) for q in m.groups()[2:])
            return self.poner(0x30, v, a, b, n, t)
        return self.poner(op, v, self.n.leer_valor(valor))

    def mover_labios(self, q):
        if isinstance(q, tuple):
            d = self.nueva()
            self.poner(0x06, q, 0xFFFF, d)
            self.poner(0x23, q, 0, 2, 1)
            self.etiqueta(d)
        else:
            self.poner(0x23, q, 0, 2, 1)

    def macro(self, cabeza):
        self.sal += POR_CABEZA[tuple(cabeza.split())].armar({}, self.linea)

    def texto(self, quien, linea, cuerpo, resto):
        t = leer_cadena(cuerpo)
        nombre, labios = self.n.leer_personaje(quien) if quien else (None, None)
        cierre, voz, dados = "pause" if linea else "page", None, set()
        for q in resto.split():
            k = q.partition("=")[0]
            if k in dados:
                raise Error("%s está dos veces" % k)
            if q in ("page", "pause", "hold", "nowait", "open"):
                cierre, k = q, "cierre"
                if k in dados:
                    raise Error("un texto termina de una sola forma")
            elif q.startswith("voice="):
                voz = self.n.leer_valor(q[6:])
            elif q.startswith("lips=") and quien:
                labios = leer_labios(q[5:])
            else:
                raise Error("después de un texto van voice=, lips= (con un personaje) y page, pause, hold, nowait u open, no %s" % q)
            dados.add(k)
        if "lips" in dados and voz is None:
            raise Error("lips= necesita voice=")
        if voz == 0xFFFF:
            raise Error("para cortar una voz: voice stop")
        if quien:
            if voz is not None and labios is not None:
                self.mover_labios(labios)
                self.poner(0x4F, 13, 1)
            self.poner(0x4F, 13, 1)
            self.poner(0x47, 13, leer_cadena('"%s"' % nombre))
        elif not linea:
            self.poner(0x4F, 13, 0)
        if voz is not None:
            self.poner(0x44, 10, voz)
            self.poner(0x59)
        self.poner(0x45, PRINCIPAL, None, t)
        if cierre != "open":
            self.macro(cierre)

    def texto_suelto(self, c, p):
        t = leer_cadena(p[0]) if p and p[0][:1] == '"' else None
        if t is None and not (c == "blank" and p and re.fullmatch(r"[1-9]\d?", p[0])):
            raise Error("%s lleva un texto entre comillas%s" % (c, " o un número de renglones" if c == "blank" else ""))
        if c == "history":
            voz, tipo = 0xFFFF, 102
            for q in p[1:]:
                k, _, x = q.partition("=")
                if k == "voice":
                    voz = self.n.leer_valor(x)
                elif k == "type":
                    tipo = self.n.leer_valor(x)
                else:
                    raise Error("history lleva voice= y type=, no %s" % q)
            return self.poner(0x86, tipo, voz, t)
        abierto = c == "blank" and p[1:] == ["open"]
        if len(p) > 1 and not abierto:
            raise Error("%s: sobra %s" % (c, p[1]))
        if c == "center":
            self.poner(0x47, PRINCIPAL, None, t)
        elif c == "name":
            self.poner(0x47, 13, t)
        else:
            self.poner(0x85, PRINCIPAL, 0xFFFF, Txt("%N" * int(p[0])) if t is None else t)
            if not abierto:
                self.macro("nowait")

    def crudo(self, l):
        """Una instrucción como la escribe ccscript; las opciones de un menú y los casos, cada uno en su raw."""
        if l[:2] in ("- ", "= "):
            x = self.sal[-1] if self.sal else None
            if x is None or not x.args or not isinstance(x.args[-1], list) or \
                    cc.SPEC[x.op] != ("M" if l[0] == "-" else "W"):
                raise Error("raw %s va después de su instrucción" % l[0])
            t = cc.partir(l[2:], "")
            if len(t) != (5 if l[0] == "-" else 2):
                raise Error("se esperaba: raw - condición, hN, hN, @etiqueta o 0, \"texto\", o raw = valor, @etiqueta")
            x.args[-1].append(tuple(self.operando(q, s) for q, s in zip(t, "VhhuS" if l[0] == "-" else "Vu")))
            return
        c, _, resto = l.partition(" ")
        op = int(c, 16) if re.fullmatch("[0-9a-fA-F]{2}", c) else -1
        if op not in cc.SPEC and op != 0xFF:
            raise Error("raw lleva una instrucción de docs/opcodes.md, no %s" % c)
        toks, sp = cc.partir(resto, ""), cc.SPEC.get(op, "")
        if sp in ("M", "W"):
            sp = "VV" if sp == "M" else "V"
            if len(toks) == len(sp):
                return self.poner(op, *(self.operando(q, s) for q, s in zip(toks, sp)), [])
        if "L" in sp and (not toks or toks[0][1] not in ("10", "-1", "65535")):
            sp = sp.replace("L", "")
        if len(toks) != len(sp):
            raise Error("raw %s lleva %d operandos" % (c, len(sp)))
        self.poner(op, *(self.operando(q, s) for q, s in zip(toks, sp)))

    def operando(self, tok, t):
        clase, x = tok
        if (clase == "s") != (t in "sS"):
            raise Error("un operando %s un texto" % ("es" if t in "sS" else "no es"))
        if clase == "s":
            return leer_cadena('"%s"' % x)
        try:
            if t == "u":
                return self.destino(x[1:]) if x[0] == "@" else int(x, 0)
            if x[0] == "$" and t == "V":
                return ("var", int(x[1:], 16))
            n = int(x.lstrip("bh"), 0)
            if not (0 <= n < 256 if t == "b" else -0x8000 <= n <= 0xFFFF):
                raise ValueError
            return n & 0xFFFF
        except ValueError:
            raise Error("no se entiende el operando %s" % x) from None


# ---------------------------------------------------------------- lo que se hereda del juego

def textos_de(lista):
    """[(instrucción, clave)] de los textos que llevan número de línea. La clave: op, texto, quién y voz."""
    r, quien, voz = [], None, None
    for x in lista:
        if x.op == 0x47 and x.args[0] == 13:
            quien, voz = fuente(x.args[1]), None
        elif x.op == 0x44:
            voz = x.args[1]
        elif x.op == 0x4F and list(x.args) == [13, 0]:
            quien = voz = None
        elif x.op in (0x45, 0x46, 0x47, 0x85) and x.args[0] in (10, PRINCIPAL) and (x.op != 0x85 or x.args[1] != 0xFFFF):
            r.append((x, (x.op, fuente(x.args[2]), quien, voz)))
            voz = None
    return r


def opciones_de(lista):
    return [((x, n), (x.op, fuente(it[4]), None, None)) for x in lista if x.op in (0x31, 0x32) for n, it in enumerate(x.args[-1])]


def fuente(t):
    return cc.texto_a_fuente(t, getattr(t, "letras", None)) if isinstance(t, bytes) else str(t)


def emparejar(A, B):
    """Por cada clave de B, su posición en A o None: primero lo igual; lo cambiado, por parecido y en orden."""
    r = [None] * len(B)
    for i, j, a, b in huecos(A, B, lambda x: x, r):
        x, y = A[i:a], B[j:b]
        if len(x) == len(y) and all(p[0] == q[0] and p[3] == q[3] for p, q in zip(x, y)):
            r[j:b] = range(i, a)        # solo cambió el texto: una traducción
        elif len(x) * len(y) <= 40000:
            alinear(x, y, i, j, r)
        else:                           # muchos cambios juntos: las voces dicen dónde está cada cosa
            q = [None] * len(y)
            for i2, j2, a2, b2 in huecos(x, y, lambda z: (z[0], z[2] is None, z[3]), q):
                if (a2 - i2) * (b2 - j2) <= 40000:
                    alinear(x[i2:a2], y[j2:b2], i2, j2, q)
            r[j:b] = [None if z is None else z + i for z in q]
    libres = collections.defaultdict(list)   # lo que se mudó entero a otro lado sigue siendo lo mismo
    for i in sorted(set(range(len(A))) - set(r), reverse=True):
        libres[A[i]].append(i)
    for j, i in enumerate(r):
        if i is None and libres.get(B[j]):
            r[j] = libres[B[j]].pop()
    return r


def huecos(A, B, clave, r):
    """Anota en r lo que coincide según la clave y devuelve los tramos (i, j, i final, j final) que no."""
    o, i, j = [], 0, 0
    for a, b, n in difflib.SequenceMatcher(None, [clave(x) for x in A], [clave(x) for x in B], False).get_matching_blocks():
        if i < a and j < b:
            o.append((i, j, a, b))
        r[b:b + n] = range(a, a + n)
        i, j = a + n, b + n
    return o


def alinear(a, b, i0, j0, r):
    """Anota en r los pares en orden que suman el mayor parecido."""
    def parecido(x, y):
        if x[0] != y[0]:
            return -1
        p = 0.1 + 0.5 * (x[2] == y[2])
        if x[3] is not None or y[3] is not None:
            p += 3 if x[3] == y[3] else -0.5
        return max(p + 2 * difflib.SequenceMatcher(None, x[1], y[1], False).ratio(), 0.05)
    s = [[parecido(x, y) for y in b] for x in a]
    m = [[0.0] * (len(b) + 1) for _ in range(len(a) + 1)]
    for i in range(len(a) - 1, -1, -1):
        for j in range(len(b) - 1, -1, -1):
            m[i][j] = max(m[i + 1][j], m[i][j + 1], m[i + 1][j + 1] + s[i][j])
    i = j = 0
    while i < len(a) and j < len(b):
        if s[i][j] > 0 and m[i][j] == m[i + 1][j + 1] + s[i][j]:
            r[j0 + j] = i0 + i
            i, j = i + 1, j + 1
        elif m[i][j] == m[i + 1][j]:
            i += 1
        else:
            j += 1


def numero_nuevo(antes, total, tope, usados, clave):
    """Un número, contado desde la escena, que cae en los bits que el juego no usa (de total a tope - 1). Sale del
    texto y no del orden, para que agregar otro no cambie los demás. 0xFFFF si no se llega: es un entero de 16 bits
    con signo, y en las primeras escenas esos bits quedan demasiado lejos."""
    n = min(tope, antes + 0x8000) - total
    if n <= 0:
        return 0xFFFF
    h = zlib.crc32(clave.encode("utf-8", "surrogatepass")) % n
    for i in range(n):
        x = total + (h + i) % n
        if x not in usados:
            usados.add(x)
            return x - antes
    return 0xFFFF


# ---------------------------------------------------------------- el juego y la carpeta

class Juego:
    """Un sn.bin leído: escenas (lista, entradas) y filas de la tabla de líneas."""

    def __init__(self, ruta):
        f = os.path.join(ruta, "data", "sn.bin") if os.path.isdir(ruta) else ruta
        if os.path.isdir(ruta) and not os.path.exists(f):
            f = os.path.join(ruta, "sn.bin")
        try:
            with open(f, "rb") as h:
                self.dec = cc.lzss_descomprimir(h.read())
            cab = cc.cabecera(self.dec)
            o, n = cab[-1][:2]
            self.filas = [struct.unpack_from("<4i", self.dec, o + 16 * i) for i in range(n // 16)]
            if len(self.filas) != len(cab) + 1:
                raise Error("la tabla de líneas no tiene una fila por escena")
            self.escenas = [leer_escena(self.dec[o:o + n], k, self.filas[k]) for k, (o, n, _, _) in enumerate(cab[:-1])]
            self.gaiji(os.path.join(os.path.dirname(f), "gaiji.txt"))
        except OSError as e:
            raise Error("%s: %s" % (f, e.strerror)) from None
        except (Error, struct.error, IndexError) as e:
            raise Error("%s: no parece un guion del juego (%s)" % (f, e)) from None

    def gaiji(self, f):
        """Con el gaiji.txt de un mod, sus códigos se leen como las letras que son."""
        if not os.path.exists(f):
            return
        letras = {bytes.fromhex(m.group(1)): m.group(2)
                  for l in leer_lineas(f) for m in [re.match(r"((?:[0-9A-Fa-f]{2}){1,2})=(.)", l)] if m}

        def con(a):
            if isinstance(a, bytes):
                a = ConLetras(a)
                a.letras = letras
            return a
        for lista, _ in self.escenas:
            for x in lista:
                if x.op >= 0:
                    x.args = [[tuple(con(b) for b in it) for it in a] if isinstance(a, list) else con(a) for a in x.args]


def nombres_del_juego(j):
    """Los nombres con los que se desarma: los personajes que hablan, con sus labios más usados, y las entradas."""
    n = Nombres()
    n.entradas = {k: ["entry%d" % i for i in range(1, len(e[1]))] for k, e in enumerate(j.escenas)}
    for t, i in (("debug", 0x5A), ("answer", 0x80), ("start_mode", 0xFF), ("skip_fade", 0x5B)):
        n.var[t], n.de_var[i] = i, t
    habla, orden = collections.defaultdict(collections.Counter), []
    for lista, _ in j.escenas:
        for i, x in enumerate(lista):
            if x.op == 0x47 and x.args[0] == 13:
                t = de_bytes(x.args[1])
                if t not in habla:
                    orden.append(t)
                p = i - 1
                while p >= 0 and lista[p].op == 0x4F:
                    p -= 1
                labios = lista[p].args[0] if lista[p].op == 0x23 and list(lista[p].args[1:]) == [0, 2, 1] else None
                if i + 1 < len(lista) and lista[i + 1].op == 0x44:
                    habla[t][labios] += 1
                else:
                    habla[t]
    for t in orden:
        q = t if es_nombre(t) else '"%s"' % t
        n.voz[q] = t, habla[t].most_common(1)[0][0] if habla[t] else None
        n.de_voz[t] = q
    return n


def rangos(v):
    r = []
    for x in v:
        if r and r[-1][1] == x - 1:
            r[-1][1] = x
        else:
            r.append([x, x])
    return ", ".join(str(a) if a == b else "%d-%d" % (a, b) for a, b in r)


def escribir_nombres(j, n):
    usadas = set()
    for lista, _ in j.escenas:
        for x in lista:
            if x.op >= 0:
                for a in x.args:
                    usadas |= {q[1] for q in ([a] if isinstance(a, tuple) else [z[0] for z in a] if isinstance(a, list) else [])
                               if isinstance(q, tuple)}
            elif x.tipo == 0x24:
                usadas |= {q[0] & 0xFF for q in separar_tabla(0x24, x.datos) or () if q[0] & 0xFF00 == 0x8000}
    usadas |= {0x7E, 0x7F}
    o = ["# Names for the scene files. Change them here and in the scenes, or add new ones.", "#",
         "# Variables. A flag is 0 or 1; a number goes from -32768 to 32767. All start at 0 in a new game.",
         "# Not used by the game: flag %s" % rangos(i for i in range(128) if i not in usadas),
         "#                       number %s" % rangos(i for i in range(128, 256) if i not in usadas), ""]
    o += ["var %s = %s %d" % (t, "flag" if i < 0x80 else "number", i) for t, i in n.var.items()]
    o += ["", "# Speakers: the name on the screen, and who moves the mouth when a line has a voice.", ""]
    o += ['speaker %s = "%s"%s' % (q, t, "" if l is None else " lips=" + labios_texto(l)) for q, (t, l) in n.voz.items()]
    return "\n".join(o) + "\n"


def leer_nombres(lineas, archivo, n, errores):
    for i, l in enumerate(lineas, 1):
        t = partir_linea(l)[1]
        if not t:
            continue
        try:
            m = re.fullmatch(r"var\s+(%s)\s*=\s*(flag|number)\s*(\d+)" % SUELTO, t)
            if m:
                q = m.group(1)
                if not es_nombre(q) or re.fullmatch(r"(flag|number)\d+", q):
                    raise Error("%s es una palabra del lenguaje" % q)
                if q in n.var:
                    raise Error("%s está dos veces" % q)
                n.var[q] = n.comprobar(m.group(2), int(m.group(3)))
                continue
            m = re.fullmatch(r"speaker\s+(%s|%s)\s*=\s*(%s)(?:\s+lips=(\S+))?" % (SUELTO, CADENA, CADENA), t)
            if not m:
                raise Error('se esperaba: var nombre = number 224, o speaker Nombre = "texto" lips=N')
            q = m.group(1)
            if q[0] != '"' and not es_nombre(q):
                raise Error("%s es una palabra del lenguaje: entre comillas sí se puede" % q)
            if q in n.voz:
                raise Error("%s está dos veces" % q)
            leer_cadena(m.group(2))
            n.voz[q] = m.group(2)[1:-1], leer_labios(m.group(3)) if m.group(3) else None
        except Error as e:
            errores.append("%s:%d: %s" % (archivo, i, e))


def desarmar(juego, carpeta):
    j = juego if isinstance(juego, Juego) else Juego(juego)
    if os.path.isdir(carpeta) and any(f.endswith(".scene") or f == "names.txt" for f in os.listdir(carpeta)):
        raise Error("%s ya tiene escenas: desarmar pisaría los cambios. Usá una carpeta nueva" % carpeta)
    os.makedirs(carpeta, exist_ok=True)
    n = nombres_del_juego(j)
    e = Escritor(n)
    total = 0
    for k, (lista, ents) in enumerate(j.escenas):
        guardar(os.path.join(carpeta, "%03d.scene" % k), e.escena(k, lista, ents))
        total += sum(x.op >= 0 for x in lista) + 1
    guardar(os.path.join(carpeta, "names.txt"), escribir_nombres(j, n))
    return len(j.escenas), total, e.cuenta


def guardar(f, t):
    with open(f, "w", encoding="utf-8", newline="\n") as h:
        h.write(t)


def leer_lineas(f):
    try:
        with open(f, encoding="utf-8-sig") as h:
            return h.read().split("\n")
    except OSError as e:
        raise Error("%s: %s" % (f, e.strerror)) from None
    except UnicodeDecodeError as e:
        raise Error("%s:%d: el archivo no está en UTF-8" % (f, e.object[:e.start].count(b"\n") + 1)) from None


def armar(carpeta, juego, salida=None):
    """-> (guion sin comprimir, avisos). Con salida, escribe sn.bin y gaiji.txt ahí."""
    j = juego if isinstance(juego, Juego) else Juego(juego)
    if not os.path.isdir(carpeta):
        raise Error("%s: no es una carpeta" % carpeta)
    archivos = sorted((f for f in os.listdir(carpeta) if f.endswith(".scene")), key=lambda f: (len(f), f))
    malos = [f for f in archivos if not re.fullmatch(r"\d{3}\.scene", f)]
    if malos:
        raise Error("%s: el nombre de una escena son tres cifras: 045.scene" % malos[0])
    lineas = {int(f[:3]): leer_lineas(os.path.join(carpeta, f)) for f in archivos}
    falta = next((k for k in range(len(j.escenas), max(lineas, default=0)) if k not in lineas), None)
    if falta is not None:
        raise Error("falta %03d.scene: las escenas nuevas van seguidas, desde la %d" % (falta, len(j.escenas)))
    if not lineas:
        raise Error("%s: no hay ninguna escena (045.scene)" % carpeta)
    n, errores, suyos = Nombres(), [], nombres_del_juego(j)
    f = os.path.join(carpeta, "names.txt")
    if os.path.exists(f):
        leer_nombres(leer_lineas(f), "names.txt", n, errores)
    else:
        n.var, n.voz = dict(suyos.var), dict(suyos.voz)
    n.entradas = dict(suyos.entradas)
    for k, v in lineas.items():
        n.entradas[k] = [m.group(2) for l in v for m in [R_ETIQUETA.fullmatch(partir_linea(l)[1])] if m and m.group(1)]
    escritor = Escritor(suyos)
    leidas = []
    for k in range(max(len(j.escenas), len(lineas), *(k + 1 for k in lineas))):
        e = Lector(n if k in lineas else suyos)
        # una escena sin archivo queda como en el juego
        e.escena(k, lineas[k] if k in lineas else escritor.escena(k, *j.escenas[k]).split("\n"), "%03d.scene" % k)
        errores += e.errores
        leidas.append(e)
    if errores:
        raise Error("\n".join(errores[:30] + (["... y %d más" % (len(errores) - 30)] if len(errores) > 30 else [])))
    filas, movidas = heredar(j, leidas)
    gaiji = cc.Gaiji(cc.medio_ancho_usado('"%s"' % t for e in leidas for x in e.sal if x.op >= 0
                                          for a in x.args for t in ([a] if isinstance(a, Txt) else
                                                                    [q[4] for q in a if len(q) == 5] if isinstance(a, list) else [])))
    escenas = [a_ccscript(e, gaiji) for e in leidas]
    datos = [b + cola_de(len(b), filas[k]) for k, b in enumerate(cc.codificar_escenas(escenas))]
    dec = cc.unir(datos + [b"".join(struct.pack("<4i", *f) for f in filas)])
    if salida:
        cc.escribir(dec, gaiji, salida)
    return dec, movidas, len(gaiji.cod)


def heredar(j, leidas):
    """Pone los números de línea y de elección. -> (filas de la tabla de líneas, escenas del juego con otra cantidad de
    instrucciones u otros saltos)."""
    filas = [j.filas[k][:3] if k < len(j.escenas) else (0, 0, 0) for k in range(len(leidas))]
    total = [sum(f[c] for f in filas) for c in (0, 1)]
    usados, pendientes, movidas, antes = (set(), set()), [], [], [0, 0]
    for k, e in enumerate(leidas):
        base = j.escenas[k][0] if k < len(j.escenas) else []
        for c, sacar in ((0, textos_de), (1, opciones_de)):
            A, B = sacar(base), sacar(e.sal)
            numero = [x.args[1] if c == 0 else x[0].args[-1][x[1]][1] for x, _ in A]
            veces = collections.Counter()
            for (x, clave), i in zip(B, emparejar([q for _, q in A], [q for _, q in B])):
                if i is not None:
                    v = numero[i]
                    if v != 0xFFFF:
                        usados[c].add(antes[c] + (v - 0x10000 if v >= 0x8000 and c == 0 else v))
                    poner_numero(c, x, v)
                else:
                    veces[clave] += 1
                    pendientes.append((c, x, antes[c], "%d %s %d" % (k, clave[1], veces[clave])))
        if base and firma(base, {}) != firma(e.sal, e.etq):
            movidas.append(k)
        for c in (0, 1):
            antes[c] += filas[k][c]
    for c, x, a, clave in pendientes:
        if (x.args[1] if c == 0 else x[0].args[-1][x[1]][1]) is None:   # un raw ya puede traer el suyo
            poner_numero(c, x, numero_nuevo(a, total[c], (MAX_LINEAS, MAX_ELECCIONES)[c], usados[c], clave))
    titulos = [next((x.args[0] for x in e.sal if x.op == 0x3B and isinstance(x.args[0], int) and x.args[0] < 0x8000), -1)
               for e in leidas]
    filas = [f + (t,) for f, t in zip(filas, titulos)]
    return filas + [tuple(sum(f[c] for f in filas) for c in (0, 1, 2)) + (j.filas[-2][3] - sum(
        f[3] for f in j.filas[:-2]) + sum(titulos),), j.filas[-1]], movidas


def poner_numero(c, x, v):
    if c == 0:
        x.args[1] = v
    else:
        it = x[0].args[-1]
        it[x[1]] = it[x[1]][:1] + (v,) + it[x[1]][2:]


def firma(lista, etq):
    """Lo que decide cuántas instrucciones se ejecutan: opcodes y destinos."""
    return [(x.op, [d if isinstance(d, Pos) else etq[d] for d in destinos(x)]) for x in lista]


def a_ccscript(e, gaiji):
    """Una escena leída -> cc.Escena, con los errores en la línea del .scene."""
    r = cc.Escena.__new__(cc.Escena)
    r.nombre, r.gaiji, r.items = e.archivo, gaiji, []
    por_lugar = collections.defaultdict(list)
    for t, i in e.etq.items():
        por_lugar[i].append(t)
    r.ents = ["@<%d>" % i for i in range(len(e.ents))]
    for n, i in enumerate(e.ents):
        por_lugar[i].append("<%d>" % n)

    def tok(a):
        return ("s", str(a)) if isinstance(a, Txt) else ("x", "@" + a) if isinstance(a, str) else \
            ("x", "$%02X" % a[1]) if isinstance(a, tuple) else ("x", str(a))
    for i, x in enumerate(e.sal + [None]):
        donde = "%s:%s" % (e.archivo, x.donde if x else len(e.sal))
        r.items += [(donde, "etq", "@" + t) for t in por_lugar.get(i, ())]
        if x is None:
            break
        if x.op < 0:
            r.items.append((donde, "bytes", x.datos))
            continue
        sp, args = cc.SPEC.get(x.op), list(x.args)
        sub = args.pop() if sp in ("M", "W") else []
        r.items.append((donde, "op", {"op": x.op, "args": [tok(a) for a in args if a is not None], "sub": [
            ("-" if sp == "M" else "=", [tok(a) for a in it], donde) for it in sub]}))
    return r


def probar(ruta):
    j = Juego(ruta)
    with tempfile.TemporaryDirectory() as t:
        g = os.path.join(t, "g")
        ne, total, cuenta = desarmar(j, g)
        renglones = sum(1 for f in os.listdir(g) if f.endswith(".scene") for l in leer_lineas(os.path.join(g, f)) if l.strip())
        dec, movidas, _ = armar(g, j)
    if dec != j.dec:
        d = next((i for i in range(min(len(dec), len(j.dec))) if dec[i] != j.dec[i]), min(len(dec), len(j.dec)))
        k = next((k for k, h in enumerate(cc.cabecera(j.dec)) if d < h[0] + h[1] and d >= h[0]), -1)
        raise Error("distinto: primer byte distinto en %X, escena %d (%d y %d bytes)" % (d, k, len(dec), len(j.dec)))
    crudas = cuenta["raw"]
    print("idéntico: %d bytes, %d escenas" % (len(dec), ne))
    print("%d instrucciones en %d renglones; %.4f %% en alto nivel, %d raw" % (
        total, renglones, 100 * (total - crudas) / total, crudas))


def main(a):
    try:
        if len(a) == 3 and a[0] == "desarmar":
            n, total, cuenta = desarmar(a[1], a[2])
            print("%d escenas y names.txt en %s (%d renglones raw)" % (n, a[2], cuenta["raw"]))
        elif len(a) == 4 and a[0] == "armar":
            dec, movidas, ng = armar(a[1], a[2], a[3])
            print("%s: %d bytes sin comprimir%s" % (os.path.join(a[3], "sn.bin"), len(dec),
                                                    ", %d caracteres en gaiji.txt" % ng if ng else ""))
            if movidas:
                print("cambió la cantidad de instrucciones en las escenas %s: las partidas guardadas después de pasar por "
                      "ellas no cargan en el mismo lugar" % rangos(movidas))
        elif len(a) == 2 and a[0] == "probar":
            probar(a[1])
        else:
            print(__doc__.split("\n\n")[1])
            return 2
    except Error as e:
        print("\n".join("ccstory: " + l for l in str(e).split("\n")), file=sys.stderr)
        return 1
    except OSError as e:
        print("ccstory: %s: %s" % (e.filename, e.strerror), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
