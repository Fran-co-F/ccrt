#!/usr/bin/env python3
"""Pruebas de tools/ccstory.py sin datos del juego: un guion inventado.

    tools/probar_ccstory.py

Comprueba, con un sn.bin que arma acá mismo: que desarmar -> armar da los mismos bytes con todas las órdenes del
lenguaje y con todos los opcodes; qué instrucciones da cada forma; qué números de línea quedan al agregar, traducir, mover
o borrar textos; y que cada error de escritura se dice con el archivo y la línea, sin escribir sn.bin ni salir con un
error de Python. La ida y vuelta con el guion de verdad es «ccstory.py probar JUEGO».
"""
import os
import random
import re
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ccscript as cc  # noqa: E402
import ccstory as st  # noqa: E402
import probar_ccscript as pc  # noqa: E402

NOMBRES = 'var visitas = number 224\nvar abierta = flag 64\nspeaker Ana = "Ana" lips=2\nspeaker "?" = "¿?"\n'
BASE = '''scene 1
# una escena inventada
frames ojos:
    0 for 2
    visitas = 5
    1 loop
vibration golpe:
    100,50 for 10
    end

layers default
clear black transition=fade32
bg 39 at=0,-100 transition=wipe64 mask=570
music 5
textbox show transition=fade8
show 1464 at=0,-40 transition=fade8
Ana: "Hola." voice=1234
Ana: "Sin voz."
"Un texto de narración."   # con un comentario
"Otro, con \\"comillas\\"\\ny dos renglones."
"?": "¿Quién?" voice=visitas
"Una pregunta." hold
choice:
    "Ir a casa" -> casa
    "Quedarse":
        clear text
        "Me quedo."
        visitas += 1
        if visitas == 3:
            "Tres veces."
        elif visitas > 3:
            goto scene 0
        else:
            "Todavía no."
    "Secreto" if abierta -> 0.otra
goto fin
casa:
clear text
abierta = 1
repeat until visitas >= 10:
    visitas += 2
    wait 0.5s
if not abierta goto casa
switch visitas -> casa, fin
switch visitas:
    7 -> casa
    -3 -> fin
transition fade16 nowait:
    layer set 4 226 alpha=0
    layer show 4
wait transition
layer frames 4 ojos
vibrate golpe
visitas = from 10 to 20 at 3/4
visitas = random 6
fin:
call 0.otra
next scene 0
'''
# la escena 0 del juego tiene siete entradas más; show usa la última
OTRA = 'scene 0\n"Primera."\nreturn\n' + "".join("entry e%d:\nreturn\n" % k for k in range(1, 7)) + 'entry otra:\ntitle 3\nblank 4\ncenter "Fin"\npause\nline "Uno"\nline "Dos" page\n'

# (renglón, las instrucciones que tiene que dar, como las escribe ccscript con las etiquetas por posición)
FORMAS = [
    ('"a"', '4f 13,0|45 65535,L,"a"|4a 65535|6a 65535,65535|49 65535,65535'),
    ('Ana: "a"', '4f 13,1|47 13,"Ana"|45 65535,L,"a"|4a 65535|6a 65535,65535|49 65535,65535'),
    ('Ana: "a" voice=7 hold', '06 $D2,65535,@2|23 $D2,0,2,1|4f 13,1|4f 13,1|47 13,"Ana"|44 10,7|59|45 65535,L,"a"|4a 65535|6a 65535,65535'),
    ('Ana: "a" voice=7 lips=none open', '4f 13,1|47 13,"Ana"|44 10,7|59|45 65535,L,"a"'),
    ('Otro: "a" open', '4f 13,1|47 13,"Otro"|45 65535,L,"a"'),
    ('line "a"', '45 65535,L,"a"|4a 65535|6a 65535,65535|48 65535'),
    ('voice 9000', '44 10,9000|59'),
    ('sound 40', '71 0,65535,0|5a|74 0,0,0|71 0,40,0|5a|74 0,100,0'),
    ('sound 40 channel=1 loop volume=80 fade=2s', '71 1,65535,0|5a|74 1,0,0|71 1,40,1|5a|74 1,80,120'),
    ('music 5 fade=30', '36 65535,55|75 0,0|36 5,55|75 100,30'),
    ('music stop fade=60', '75 65535,60'),
    ('wait 500ms', '3c 30'),
    ('wait 0.5s', '3c 30'),
    ('fade 6 0 0.3s', '51 6,300,0'),
    ('wait click', '4a 65535'),
    ('layer hide 3 transition=cut', '2d 6,0|25 3,0|2d 8,37|2e'),
    ('hide all transition=fade8 freeze=3 nowait', '|'.join(['2d 6,3'] + ['25 %d,0' % k for k in range(8)] + ['2d 8,4'])),
    ('visitas = -2', '10 $E0,65534'),
    ('visitas *= abierta', '13 $E0,$40'),
    ('goto scene 0', '02 0,0'),
    ('call 0.otra', '04 0,7'),
    ('next scene 0', '0d $5A,@2|02 0,0|05'),
    ('if visitas == 1 -> a\na:', '06 $E0,1,@1'),
    ('if visitas == 1:\n    return', '07 $E0,1,@2|05'),
    ('if visitas < 1 goto scene 0', '09 $E0,1,@2|02 0,0'),
    ('if abierta:\n    return\nelse:\n    wait 1', '0c $40,@2|05|3c 1'),
    ('if not abierta:\n    wait 2\nelse:\n    wait 1', '0d $40,@3|3c 2|01 @4|3c 1'),
    ('repeat until visitas == 2:\n    wait 1', '3c 1|07 $E0,2,@0'),
    ('read at 7 visitas number225', '1d 107,$E0,$E1'),
    ('effect grey 96 channel=1', '34 1,10,0,96,0'),
    ('blank 2', '85 65535,65535,"%N%N"|6a 65535,65535|48 65535'),
    ('history "a" voice=3', '86 102,3,"a"'),
    ('raw 1d 7, $E0, -1', '1d 7,$E0,65535'),
]

# (escena 1 sin su primer renglón, renglón del error, parte del mensaje)
ERRORES = [
    ('musica 5', 2, 'no existe la orden musica'),
    ('music', 2, 'falta track'),
    ('music 5 6', 2, 'sobra 6'),
    ('music 5 volumen=3', 2, 'no lleva volumen=3'),
    ('music 5 fade=1 fade=2', 2, 'dos veces'),
    ('music cinco', 2, 'no hay ninguna variable cinco'),
    ('music 70000', 2, 'no entra'),
    ('bg 1 at=5', 2, 'at lleva 2 valores'),
    ('layer hide 9', 2, 'la capa va de 0 a 7'),
    ('5 = visitas', 2, 'no existe'),
    ('fade 6 0 300', 2, 'falta la unidad'),
    ('visitas = 1.5', 2, 'se esperaba un número'),
    ('return\ngoto casa', 3, 'no hay ninguna etiqueta casa'),
    ('casa:\nreturn\ncasa:', 4, 'dos veces'),
    ('goto scene 9', 2, 'la escena 9 no existe'),
    ('call 0.nada', 2, 'no tiene ninguna entrada nada'),
    ('if visitas = 1:\n    return', 2, 'condición'),
    ('if visitas == 1:\nreturn', 2, 'falta lo de adentro'),
    ('if visitas == 1', 2, 'se esperaba: if'),
    ('return\n    return', 3, 'sangría'),
    ('choice:\nreturn', 2, 'falta lo de adentro'),
    ('choice:\n    Ir -> casa', 3, 'una opción es'),
    ('choice:\n    "Ir" -> casa', 2, 'no hay ninguna etiqueta casa'),
    ('choice:\n    "%s"' % ('a' * 256), 3, '255 bytes'),
    ('"sin cerrar', 2, 'no se entiende'),
    ('"a" voz=3', 2, 'después de un texto'),
    ('"a\\q"', 2, 'no se entiende \\q'),
    ('"a" page hold', 2, 'una sola forma'),
    ('Ana: "a" lips=50 voice=1', 2, 'lips lleva'),
    ('music: "a"', 2, 'es una palabra del lenguaje'),
    ('transition nada:\n    bg 1', 2, 'no existe la transición'),
    ('bg 1 transition=nada', 2, 'no existe la transición'),
    ('goto a transition=cut\na:', 2, 'transition= no va'),
    ('wait 1\nframes f:\n    0 loop', 3, 'una tabla va al principio'),
    ('frames f:\n    0 siempre', 3, 'cuadro for cuadros'),
    ('layer frames 3 f\nf:', 2, 'no es una tabla'),
    ('frames f:\n    0 loop\ngoto f', 4, 'es una tabla'),
    ('raw zz 1', 2, 'opcodes.md'),
    ('raw 1d 7', 2, 'lleva 3 operandos'),
    ('raw 10 5, 1', 2, 'primer operando'),
    ('raw - 1, h1, h1, 0, "a"', 2, 'va después'),
    ('raw 45 65535, 0, "\\xZZ"', 2, 'no se entiende'),
    ('switch visitas:\n    1 casa', 3, 'un caso es'),
    ('if abierta:\n    entry x:', 3, 'adentro de un bloque'),
]


def carpeta(t, nombre, *escenas, nombres=NOMBRES):
    g = os.path.join(t, nombre)
    os.makedirs(g)
    for k, e in enumerate(escenas):
        if e is not None:
            st.guardar(os.path.join(g, "%03d.scene" % k), e)
    st.guardar(os.path.join(g, "names.txt"), nombres)
    return g


def ver_ins(lista, etq):
    """Una lista de instrucciones como ccscript, con @posición y L en los números de línea sin poner."""
    def v(a):
        return "L" if a is None else "$%02X" % a[1] if isinstance(a, tuple) else '"%s"' % a if isinstance(a, st.Txt) else \
            "@%d" % etq[a] if isinstance(a, str) else str(a)
    return "|".join(("%02x %s" % (x.op, ",".join(v(a) for a in x.args))).strip() for x in lista)


def main():
    fallas = []

    def mal(que):
        fallas.append(que)
        print("MAL: " + que)

    with tempfile.TemporaryDirectory() as t:
        # un «juego» de dos escenas, hecho con ccscript, y otro con el lenguaje sobre ese
        cc.ensamblar(pc.armar(t, "cero", [pc.ESC1, pc.ESC1], "0 0 0 -1\n0 0 0 -1\n0 0 0 0\n-1 0 0 0\n"), os.path.join(t, "j0"))
        cero = st.Juego(os.path.join(t, "j0"))

        def armar(nombre, *escenas, juego=cero, nombres=NOMBRES):
            sal = os.path.join(t, "s_" + nombre)
            st.armar(carpeta(t, nombre, *escenas, nombres=nombres), juego, sal)
            return st.Juego(sal)

        def vuelta(que, j):
            g = os.path.join(t, "v_" + que)
            cuenta = st.desarmar(j, g)[2]
            if st.armar(g, j)[0] != j.dec:
                mal("%s: la ida y vuelta cambia los bytes" % que)
            return g, cuenta["raw"]

        j = armar("base", OTRA, BASE)
        g, crudas = vuelta("base", j)
        if crudas:
            mal("base: %d renglones raw" % crudas)
        # el juego con sus números puestos: 0, 1, 2... como los del original
        dec = bytearray(j.dec)
        filas = cc.cabecera(dec)[-1][0]
        for k, (o, _, _, _) in enumerate(cc.cabecera(dec)[:-1]):
            n = 0
            for i, (op, args, _) in sorted(cc.recorrer(dec[o:], cc.entradas(j.dec[o:]))[0].items()):
                if op in (0x45, 0x47) and args[0][1] == st.PRINCIPAL:
                    struct.pack_into("<H", dec, o + i + 3, n)
                    n += 1
            struct.pack_into("<I", dec, filas + 16 * k, n)
            struct.pack_into("<I", dec, filas + 16 * 2, struct.unpack_from("<I", dec, filas + 32)[0] + n)
        j.dec = bytes(dec)
        with open(os.path.join(t, "juego.bin"), "wb") as f:
            f.write(cc.lzss_comprimir(j.dec))
        st.armar(g, st.Juego(os.path.join(t, "juego.bin")), os.path.join(t, "juego"))   # las colas, con la cantidad nueva
        j = st.Juego(os.path.join(t, "juego"))
        if [f[0] for f in j.filas] != [4, 9, 13, -1]:
            mal("las cantidades de líneas: %s" % j.filas)
        vuelta("numerado", j)

        # una carpeta con una sola escena, y sin names.txt: lo demás queda como en el juego
        solo = carpeta(t, "solo", None, BASE)
        os.remove(os.path.join(solo, "names.txt"))
        st.guardar(os.path.join(solo, "001.scene"), "\n".join(st.leer_lineas(os.path.join(g, "001.scene"))))
        if st.armar(solo, j)[0] != j.dec:
            mal("con una sola escena no da los mismos bytes")

        # un sn.bin con su gaiji.txt se lee con las letras que son (las de BASE tienen «í», «é» y «¿»)
        if not any("¿Quién?" in l for l in st.leer_lineas(os.path.join(g, "001.scene"))):
            mal("no lee el gaiji.txt")
        ejemplos(j, mal)

        # todas las órdenes, una vez, con valores distintos
        o, n = ["scene 1", "frames tabla:", "    0 loop", "vibration tabla2:", "    end"], 1
        for q in st.ORDENES:
            p = [q.cabeza]
            for a in q.args:
                n += 1
                v = ["visitas" if q.cabeza.startswith("read") else "tabla2" if q.cabeza == "vibrate" else
                     "tabla" if a.nombre == "table" else str(n % 7) if a.nombre == "layer" else "0" if a.nombre == "scene" else
                     "%dms" % n if a.nombre == "ms" else str(n + i) for i in range(len(a.huecos))]
                if q.cabeza.startswith("read") and a.nombre == "layer":
                    v = ["3"]
                p.append(a.nombre if a.palabra else ",".join(v) if a.lugar else "%s=%s" % (a.nombre, ",".join(v)))
            o.append(" ".join(p))
        g, crudas = vuelta("ordenes", armar("ordenes", OTRA, "\n".join(o) + "\n"))
        if crudas:
            mal("órdenes: %d renglones raw: %s" % (crudas, [l for l in st.leer_lineas(os.path.join(g, "001.scene")) if "raw" in l]))

        # todos los opcodes, desde ccscript: lo que no tiene orden va en raw
        ops = pc.todos_los_opcodes().replace("@inicio @tabla", "@inicio").replace("  05\n  .bytes 01 02 FF", "  .bytes 01 00 FE FF")
        cc.ensamblar(pc.armar(t, "ops", [ops, pc.ESC1]), os.path.join(t, "j_ops"))
        juego_ops = st.Juego(os.path.join(t, "j_ops"))
        g = os.path.join(t, "v_ops")
        st.desarmar(juego_ops, g)
        vistos = {x.op for x in juego_ops.escenas[0][0]}
        sal = os.path.join(t, "s_ops")
        st.armar(g, juego_ops, sal)
        if [x.args for x in st.Juego(sal).escenas[0][0] if x.op >= 0] != [x.args for x in juego_ops.escenas[0][0] if x.op >= 0]:
            mal("opcodes: la ida y vuelta los cambia")
        if set(cc.SPEC) - vistos - cc.NO_SIGUE:
            mal("opcodes que no volvieron: %s" % " ".join("%02x" % x for x in set(cc.SPEC) - vistos - cc.NO_SIGUE))

        # qué instrucciones da cada forma
        for l, espera in FORMAS:
            nom = st.Nombres()
            err = []
            st.leer_nombres(NOMBRES.split("\n"), "names.txt", nom, err)
            nom.entradas = {0: ["e%d" % k for k in range(1, 7)] + ["otra"], 1: []}
            e = st.Lector(nom)
            e.escena(1, ["scene 1"] + l.split("\n"), "001.scene")
            da = ver_ins(e.sal, e.etq) if not e.errores else e.errores[0]
            if err or da != espera:
                mal("«%s» da %s y no %s" % (l, da, espera))

        numeros(t, j, mal)
        errores(t, cero, mal)
        al_azar(t, cero, mal)
    print("ccstory: %s" % ("%d fallas" % len(fallas) if fallas else "bien (%d órdenes, %d formas, %d errores)" % (
        len(st.ORDENES), len(FORMAS), len(ERRORES))))
    return 1 if fallas else 0


def numeros(t, j, mal):
    """Los números de línea al editar: lo que sigue estando conserva el suyo."""
    g = os.path.join(t, "num")
    st.desarmar(j, g)
    with open(os.path.join(g, "001.scene"), encoding="utf-8") as f:
        orig = f.read()

    def lineas(texto):
        st.guardar(os.path.join(g, "001.scene"), texto)
        dec, movidas, _ = st.armar(g, j, os.path.join(t, "s_num"))
        lista = st.Juego(os.path.join(t, "s_num")).escenas[1][0]
        return [(x.args[1], cc.texto_a_fuente(x.args[2])) for x, _ in st.textos_de(lista)], movidas
    antes, movidas = lineas(orig)
    if [n for n, _ in antes] != list(range(len(antes))) or movidas:
        mal("sin cambios: los números son %s" % antes)
    total = j.filas[-2][0]
    # una página nueva y otra igual a una que ya estaba
    con, movidas = lineas(orig.replace('Ana: "Sin voz."', 'Ana: "Sin voz."\nAna: "Nueva."\nAna: "Sin voz."'))
    viejas = [x for x in con if x[0] < total]
    if viejas != antes or movidas != [1]:
        mal("agregar: %s" % con)
    if len({n for n, _ in con}) != len(con) or any(n >= st.MAX_LINEAS for n, _ in con):
        mal("agregar: números repetidos o fuera de lugar")
    # una traducción: otro texto, el mismo número, y las partidas siguen valiendo
    trad, movidas = lineas(re.sub(r'(?<!: )"([^"\\]*\.)"', r'"T: \1"', orig))
    if [n for n, _ in trad] != [n for n, _ in antes] or trad == antes or movidas:
        mal("traducir: %s %s" % (trad, movidas))
    # borrar una y cambiar otra
    menos, _ = lineas(orig.replace('Ana: "Sin voz."\n', "").replace("Un texto de narración.", "Un texto de narración, cambiado."))
    if [n for n, _ in menos] != [n for n, _ in antes if n != 1]:
        mal("borrar: %s" % menos)
    # mudar una al final
    muda, _ = lineas(orig.replace('Ana: "Sin voz."\n', "").replace("next scene 0", 'Ana: "Sin voz."\nnext scene 0'))
    if dict((b, a) for a, b in muda) != dict((b, a) for a, b in antes):
        mal("mudar: %s" % muda)
    # una escena de las primeras no llega a los números libres; una nueva sí
    if st.numero_nuevo(0, 53812, 60000, set(), "a") != 0xFFFF or not 0 <= st.numero_nuevo(53812, 53812, 60000, set(), "a") < 6188:
        mal("los números de lo nuevo")


def errores(t, juego, mal):
    casos = [([OTRA, "scene 1\n" + l + "\n"], NOMBRES, "001.scene:%d: " % n, que) for l, n, que in ERRORES]
    casos += [
        ([OTRA, "scene 5\n"], NOMBRES, "001.scene:1: ", "scene 1"),
        ([OTRA, ""], NOMBRES, "001.scene:1: ", "scene 1"),
        ([OTRA, BASE, None, "scene 3\n"], NOMBRES, "falta 002.scene", ""),
        ([None, None], NOMBRES, "", "no hay ninguna escena"),
        ([OTRA, BASE], NOMBRES + "var x\n", "names.txt:5: ", "se esperaba"),
        ([OTRA, BASE], NOMBRES + "var x = flag 200\n", "names.txt:5: ", "van de 0 a 127"),
        ([OTRA, BASE], NOMBRES + "var goto = flag 2\n", "names.txt:5: ", "palabra del lenguaje"),
        ([OTRA, BASE], NOMBRES + 'speaker Ana = "x"\n', "names.txt:5: ", "dos veces"),
    ]
    for k, (esc, nom, donde, que) in enumerate(casos):
        sal = os.path.join(t, "es%d" % k)
        try:
            st.armar(carpeta(t, "e%d" % k, *esc, nombres=nom), juego, sal)
            mal("caso %d: se armó sin error (%s)" % (k, esc[-1]))
        except cc.Error as e:
            if not str(e).startswith(donde) or que not in str(e).split("\n")[0]:
                mal("caso %d: «%s» no es %s...%s" % (k, e, donde, que))
        except Exception as e:   # noqa: BLE001 - justo lo que se prueba: que no salga otra cosa
            mal("caso %d: %s en lugar de un error con archivo y línea" % (k, type(e).__name__))
        if os.path.exists(os.path.join(sal, "sn.bin")):
            mal("caso %d: escribió sn.bin" % k)


def ejemplos(juego, mal):
    """Los bloques sin lenguaje de docs/script.md son renglones de una escena, o de names.txt."""
    f = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "script.md")
    bloques = [b for q, b in re.findall(r"^```(\w*)\n(.*?)^```", "\n".join(st.leer_lineas(f)), re.S | re.M) if not q]
    nombres = st.nombres_del_juego(juego)
    nombres.voz = {}
    st.leer_nombres(["var %s = number %d" % (q, 230 + i) for i, q in enumerate(("other", "loop_count"))], "names.txt", nombres, [])
    for b in sorted(bloques, key=lambda b: not b.startswith("var ")):
        if b.startswith("var "):
            e = []
            st.leer_nombres(b.split("\n"), "names.txt", nombres, e)
        else:
            q = st.Lector(nombres)
            b = b if b.startswith("scene ") else "scene 352\n" + b
            q.escena(int(b.split()[1]), b.split("\n"), "ejemplo")
            e = q.errores
        for x in e:
            mal("docs/script.md: %s en «%s»" % (x, b.split("\n")[1]))


def al_azar(t, juego, mal):
    """Renglones rotos al azar: o se arma, o es un Error que dice dónde."""
    r = random.Random(1)
    lineas = BASE.split("\n") + [l for f, _ in FORMAS for l in f.split("\n")]
    for k in range(1500):
        l = list(BASE.split("\n"))
        for _ in range(r.randint(1, 3)):
            i = r.randrange(1, len(l))
            q = r.choice(lineas)
            a, b = r.randrange(len(q) + 1), r.randrange(len(l[i]) + 1)
            l[i] = r.choice([l[i][:b], q[:a] + l[i][b:], l[i][:b] + r.choice('":=,->$#\\ 9') + l[i][b:], q, "    " + l[i], l[i].strip()])
        g = carpeta(t, "azar%d" % k, OTRA, "\n".join(l))
        try:
            st.armar(g, juego)
        except cc.Error as e:
            if not re.match(r"\d{3}\.scene:\d+: ", str(e)):
                mal("al azar %d: «%s» no dice dónde" % (k, e))
        except Exception as e:   # noqa: BLE001
            mal("al azar %d: %s: %s" % (k, type(e).__name__, e))


if __name__ == "__main__":
    sys.exit(main())
