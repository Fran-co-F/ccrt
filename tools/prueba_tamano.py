#!/usr/bin/env python3
"""Todos los textos y las elecciones del guion en los cuatro tamaños de letra (docs/options.md, «Text size»), sin
ventana: que no falten letras, que nada salga del marco ni toque el cursor, que el tamaño no cambie a mitad de
página y que volver a 100 % deje todo como estaba. Solo escribe números.

    tools/prueba_tamano.py JUEGO [mods/10-mio/sn.bin]     # después de make
"""
import glob
import os
import subprocess
import sys
import tempfile

AQUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, AQUI)
import ccscript as cc  # noqa: E402


def renglones(dec):
    for k, (o, n, _, _) in enumerate(cc.cabecera(dec)[:-1]):
        s = dec[o:o + n]
        yield "E %d" % k
        inst, _ = cc.recorrer(s, cc.entradas(s))
        for i in sorted(inst):
            op, args, fin = inst[i]
            v = [a if isinstance(a, int) else 0 for t, a in args if t in ("V", "L")]
            v = [x - 0x10000 if x >= 0x8000 else x for x in v]
            if op in (0x45, 0x46, 0x47, 0x85):
                texto = next(a for t, a in args if t == "s")
                yield "T %x %d %d %d" % (0x45 if op == 0x46 else op, v[0], fin, o + fin - len(texto) - 1)
            elif op == 0x48:
                yield "T 48 %d %d -1" % (v[0], fin)
            elif op == 0x49:
                yield "F"
            elif op in (0x4c, 0x68, 0x6e, 0x69):
                yield {0x4c: "P", 0x68: "R", 0x6e: "S", 0x69: "C"}[op] + "".join(" %d" % x for x in v)
            elif op in (0x31, 0x32, 0x54):
                # las cadenas, por su lugar: van en orden dentro de la instrucción
                p = i
                for t, a in args:
                    if t == "item":
                        b = a[4][1] + b"\0"
                        p = s.index(b, p)
                        yield "O %d" % (o + p)
                        p += len(b)
                yield "M"
        yield "F"


def main(a):
    if len(a) not in (1, 2):
        print(__doc__)
        return 2
    raiz, sn = os.path.dirname(AQUI), a[1] if len(a) == 2 else os.path.join(a[0], "data", "sn.bin")
    dec = cc.lzss_descomprimir(open(sn, "rb").read())
    with tempfile.TemporaryDirectory() as t:
        prog = os.path.join(t, "prueba")
        libs = subprocess.run(["pkg-config", "--cflags", "--libs", "sdl3", "libavformat", "libavcodec", "libswresample", "libavutil"]
                              + (["shaderc"] if not subprocess.run(["pkg-config", "--exists", "shaderc"]).returncode else []),
                              capture_output=True, text=True, check=True).stdout.split()
        # main.o trae otro main
        subprocess.run(["objcopy", "--redefine-sym", "main=main_ccrt", os.path.join(raiz, "build", "main.o"),
                        os.path.join(t, "main.o")], check=True)
        obj = [f for f in glob.glob(os.path.join(raiz, "build", "*.o")) if os.path.basename(f) != "main.o"]
        subprocess.run(["cc", "-O2", "-g", "-Wall", "-Wextra", "-Wno-unused-parameter", "-o", prog, os.path.join(t, "main.o"), os.path.join(AQUI, "prueba_tamano.c")] + obj + libs + ["-lm"]
                       + os.environ.get("CCRT_PRUEBA_FLAGS", "").split(), check=True)
        return subprocess.run([prog, sn, os.path.join(a[0], "data", "font48.xtx")], input="\n".join(renglones(dec)) + "\n",
                              text=True).returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
