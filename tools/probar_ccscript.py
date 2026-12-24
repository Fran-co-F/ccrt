#!/usr/bin/env python3
"""Pruebas de tools/ccscript.py sin datos del juego: un guion inventado de dos escenas.

    tools/probar_ccscript.py

Comprueba que ensamblar -> desensamblar -> ensamblar da los mismos bytes con todos los opcodes de SPEC, y que cada
error de escritura para el ensamblado con el archivo y la línea, sin escribir sn.bin. La ida y vuelta con el guion de
verdad es «ccscript.py probar data/sn.bin».
"""
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ccscript as cc  # noqa: E402

LINEAS = "2 0 0 -1\n0 0 0 -1\n2 0 0 0\n-1 0 0 0\n"
ESC1 = ".entradas @a\n@a:\n  05\n"


def todos_los_opcodes():
    """Una escena con cada opcode de SPEC una vez, con operandos distintos entre sí."""
    n, o = 1, [".entradas @inicio @tabla", "@inicio:"]
    for op, sp in sorted(cc.SPEC.items()):
        if op in cc.NO_SIGUE:
            continue
        args = []
        for i, t in enumerate(sp):
            n += 1
            if t == "V":
                args.append("$%02X" % (n % 256) if op in cc.DESTINO and i == 0 else
                            "65535" if "L" in sp else str(n))
            elif t == "L":
                args.append(str(n))
            elif t == "u":
                args.append("@tabla" if op in cc.DATOS else "@fin")
            elif t == "b":
                args.append("b%d" % (n % 256))
            elif t == "s":
                args.append('"prueba \\"%d\\" \\\\ %%N"' % n)
        if sp == "M":
            args = ["$E0", "0"]
        elif sp == "W":
            args = ["$E0"]
        elif op == 0x04:
            args = ["1", "0"]
        o.append("  %02x %s" % (op, ", ".join(args)))
        if sp == "M":
            o += ['    - 1, h65535, h65535, @fin, "uno"', '    - $40, h3, h65535, 0, "dos"']
        elif sp == "W":
            o += ["    = 0, @fin", "    = $41, @inicio"]
    return "\n".join(o + ["@fin:", "  ff", "  02 1, 0", "@tabla:", "  05", "  .bytes 01 02 FF", ""])


def armar(t, nombre, escenas, lineas=LINEAS):
    g = os.path.join(t, nombre)
    os.makedirs(os.path.join(g, "escenas"))
    for k, e in enumerate(escenas):
        with open(os.path.join(g, "escenas", "%03d.txt" % k), "w", encoding="utf-8") as f:
            f.write(e)
    with open(os.path.join(g, "lineas.txt"), "w", encoding="utf-8") as f:
        f.write(lineas)
    return g


# (línea, bytes que tiene que dar): la forma de los operandos según el original
BYTES = [
    ("  05", "05"),
    ("  10 $E0, -2", "10 e0 80 fe ff"),
    ("  36 5, b55", "36 05 00 37"),
    ("  45 65535, 3, \"a\"", "45 ff ff 03 00 61 00"),
    ("  45 13, \"a\"", "45 0d 00 61 00"),
    ("  90 10, 3, \"a\"", "90 0a 00 03 00 61 00"),   # 0x42f120: lee el número de línea como 45/46/47/85
    ("  90 13, \"a\"", "90 0d 00 61 00"),
]

# (línea mal escrita, que va en la línea 3 de la escena 0; o None y otro lineas.txt; parte del mensaje)
ERRORES = [
    ("  zz 1", "escenas/000.txt:3"),
    ("  fe", "escenas/000.txt:3"),
    ("  10 $E0, uno", "escenas/000.txt:3"),
    ("  10 $E0, 1.5", "escenas/000.txt:3"),
    ("  10 $1E0, 1", "escenas/000.txt:3"),
    ("  10 $E0, 70000", "escenas/000.txt:3"),
    ("  10 $E0", "escenas/000.txt:3"),
    ("  10 $E0, 1, 2", "escenas/000.txt:3"),
    ("  10 5, 1", "escenas/000.txt:3"),
    ("  36 5, b300", "escenas/000.txt:3"),
    ("  .bytes 1FF", "escenas/000.txt:3"),
    ("  ff 1", "escenas/000.txt:3"),
    ("  @otra: 05", "escenas/000.txt:3"),
    ("  01 @no_esta", "escenas/000.txt:3"),
    ("  01 fin", "escenas/000.txt:3"),
    ("  45 65535, \"sin número de línea\"", "escenas/000.txt:3"),
    ("  45 65535, 0, \"\\xZZ\"", "escenas/000.txt:3"),
    ("  45 65535, 0, \"a\" ; comentario", "escenas/000.txt:3"),
    ("  02 2, 0", "escenas/000.txt:3"),
    ("  04 1, 1", "escenas/000.txt:3"),
    ("  05\n    - 1, h65535, h65535, 0, \"suelta\"", "escenas/000.txt:4"),
    ("  31 $E0, 0\n    - 1, h70000, h65535, 0, \"x\"", "escenas/000.txt:4"),
    ("  0e $E0\n    = 1, @a, 2", "escenas/000.txt:4"),
]


def main():
    fallas = 0

    def mal(que):
        nonlocal fallas
        fallas += 1
        print("MAL: " + que)

    with tempfile.TemporaryDirectory() as t:
        g = armar(t, "todo", [todos_los_opcodes(), ESC1])
        dec, _ = cc.ensamblar(g, os.path.join(t, "s"))
        cc.desensamblar(os.path.join(t, "s", "sn.bin"), os.path.join(t, "todo2"))
        dec2, _ = cc.ensamblar(os.path.join(t, "todo2"), os.path.join(t, "s2"))
        if dec != dec2:
            mal("la ida y vuelta cambia los bytes")
        usados = {int(l.split()[0], 16) for l in open(os.path.join(t, "todo2", "escenas", "000.txt"), encoding="utf-8")
                  if l.startswith("  ") and l.split()[0] not in ("-", "=", ".bytes")}
        if set(cc.SPEC) - usados - cc.NO_SIGUE:
            mal("opcodes que no volvieron: %s" % " ".join("%02x" % x for x in set(cc.SPEC) - usados - cc.NO_SIGUE))
        for k, (l, b) in enumerate(BYTES):
            dec, _ = cc.ensamblar(armar(t, "b%d" % k, [".entradas @a\n@a:\n%s\n" % l, ESC1]), os.path.join(t, "sb%d" % k))
            o, n = cc.cabecera(dec)[0][:2]
            if dec[o + 4:o + n].hex(" ") != b:
                mal("«%s» da %s y no %s" % (l.strip(), dec[o + 4:o + n].hex(" "), b))
        casos = [([".entradas @a\n@a:\n%s\n  05\n" % l, ESC1], LINEAS, d) for l, d in ERRORES]
        casos.append(([ESC1, ESC1, ESC1], LINEAS, "lineas.txt"))      # escena nueva sin su fila
        casos.append(([ESC1, ESC1], LINEAS.replace("-1 0 0 0", "-1 0 x 0"), "lineas.txt:4"))
        for k, (esc, lin, donde) in enumerate(casos):
            sal = os.path.join(t, "e%d" % k)
            try:
                cc.ensamblar(armar(t, "g%d" % k, esc, lin), sal)
                mal("caso %d: se ensambló sin error (%s)" % (k, esc[0].splitlines()[2:3]))
            except cc.Error as e:
                if not str(e).startswith(donde):
                    mal("caso %d: «%s» no empieza con %s" % (k, e, donde))
            except Exception as e:   # noqa: BLE001 - justo lo que se prueba: que no salga otra cosa
                mal("caso %d: %s en lugar de un error con archivo y línea" % (k, type(e).__name__))
            if os.path.exists(os.path.join(sal, "sn.bin")):
                mal("caso %d: escribió sn.bin" % k)
    print("ccscript: %s" % ("%d fallas" % fallas if fallas else "bien (%d opcodes, %d errores)" % (len(cc.SPEC), len(casos))))
    return 1 if fallas else 0


if __name__ == "__main__":
    sys.exit(main())
