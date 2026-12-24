#!/usr/bin/env python3
"""Que la documentación no se contradiga con el código. No necesita el juego.

    tools/revisar_opcodes.py [data/sn.bin]

1. docs/opcodes.md, SPEC de tools/ccscript.py y SPEC de src/vm.c tienen los mismos opcodes con los mismos operandos.
2. La columna «ccrt» dice «yes» justo en los opcodes que tienen un «case» en step() de src/vm.c.
3. Los enlaces relativos de los .md del repositorio, con sus anclas, llegan a algún lado.
4. Con sn.bin, además, la columna «Uses» es la cuenta del guion.

Los operandos del cuadro se leen por su forma: $dest o nombre = V, @x = u, bNN = b, [line,] = L, "text" = s;
«líneas -» = M y «líneas =» = W. Sale con 1 si algo no coincide.
"""
import collections
import os
import re
import subprocess
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tools"))
import ccscript as cc  # noqa: E402

fallas = []


def leer(p):
    with open(os.path.join(RAIZ, p), encoding="utf-8") as f:
        return f.read()


def spec_de_doc(celda):
    if "`-` lines" in celda:
        return "M"
    if "`= case, @to` lines" in celda:
        return "W"
    s = ""
    for x in celda.replace("`", "").replace("[line,]", "[line],").split(","):
        x = x.strip()
        if x:
            s += "u" if x[0] == "@" else "s" if x[0] == '"' else "L" if x[0] == "[" else \
                 "b" if re.fullmatch(r"b(\d+|NN)", x) else "V"
    return s


def cuadro():
    r = {}
    for l in leer("docs/opcodes.md").splitlines():
        c = [x.strip() for x in l.strip("|").split("|")]
        if len(c) == 7 and re.fullmatch(r"`[0-9a-f]{2}`", c[0]):
            op = int(c[0][1:3], 16)
            if op in r:
                fallas.append("docs/opcodes.md: %02x está dos veces" % op)
            r[op] = {"spec": spec_de_doc(c[2]), "usos": int(c[3].replace(",", "")), "ccrt": c[5]}
    return r


def comparar(nombre, a, b):
    for op in sorted(set(a) | set(b)):
        if a.get(op) != b.get(op):
            fallas.append("%02x: la documentación dice %r y %s %r" % (op, a.get(op), nombre, b.get(op)))


def ancla(titulo):
    t = re.sub(r"\[([^]]*)\]\([^)]*\)", r"\1", titulo).strip().lower()
    return re.sub(r"[^\w\- ]", "", t).replace(" ", "-")


def anclas(p):
    r, vistas, bloque = set(), collections.Counter(), False
    for l in leer(p).splitlines():
        if l.lstrip().startswith("```"):
            bloque = not bloque
        m = None if bloque else re.match(r"#+ (.*)", l)
        if m:
            a = ancla(m[1])
            r.add(a if not vistas[a] else "%s-%d" % (a, vistas[a]))
            vistas[a] += 1
    return r


def enlaces():
    n = 0
    # con los nuevos sin agregar todavía, y sin los borrados
    ls = subprocess.run(["git", "-C", RAIZ, "ls-files", "-co", "--exclude-standard", "*.md"],
                        capture_output=True, text=True, check=True).stdout.split()
    for p in (x for x in sorted(set(ls)) if os.path.exists(os.path.join(RAIZ, x))):
        t = re.sub(r"```.*?```", "", leer(p), flags=re.S)
        t = re.sub(r"`[^`\n]*`", "", t)
        for d in re.findall(r"\]\(([^)\s]+)\)", t):
            if re.match(r"[a-z]+:", d):
                continue
            n += 1
            f, _, a = d.partition("#")
            q = os.path.normpath(os.path.join(os.path.dirname(p), f)) if f else p
            if not os.path.exists(os.path.join(RAIZ, q)):
                fallas.append("%s: enlace roto a %s" % (p, d))
            elif a and q.endswith(".md") and a not in anclas(q):
                fallas.append("%s: el ancla de %s no existe" % (p, d))
    return n


def main():
    doc = cuadro()
    vm = leer("src/vm.c")
    ini = vm.index("*SPEC[") if "*SPEC[" in vm else vm.index("SPEC[")
    en_vm = {int(a, 16): b for a, b in re.findall(r'\[0x([0-9a-f]{2})\] = "(\w*)"', vm[ini:vm.index("};", ini)])}
    specs = {k: v["spec"] for k, v in doc.items()}
    comparar("ccscript.py", specs, cc.SPEC)
    comparar("vm.c", specs, en_vm)
    paso = vm[vm.index("static int step(Vm *vm)\n{"):]
    paso = paso[:paso.index("\n}\n")]
    # los «case» de los switch interiores llevan más sangría
    hechos = {int(x, 16) for l in re.findall(r"^    case .*", paso, re.M) for x in re.findall(r"case 0x([0-9a-f]{2}):", l)}
    for op, d in sorted(doc.items()):
        if d["ccrt"] != ("yes" if op in hechos else "no"):
            fallas.append("%02x: la columna ccrt dice %r y step() %s" % (op, d["ccrt"], "lo tiene" if op in hechos else "no lo tiene"))
    for op in sorted(hechos - set(doc)):
        fallas.append("%02x: está en step() y no en la documentación" % op)
    if len(sys.argv) > 1:
        with open(sys.argv[1], "rb") as f:
            dec = cc.lzss_descomprimir(f.read())
        usos = collections.Counter()
        for o, n, *_ in cc.cabecera(dec)[:-1]:
            s = dec[o:o + n]
            usos.update(op for op, _, _ in cc.recorrer(s, cc.entradas(s))[0].values())
        for op, d in sorted(doc.items()):
            if d["usos"] != usos[op]:
                fallas.append("%02x: la documentación dice %d usos y el guion tiene %d" % (op, d["usos"], usos[op]))
    n = enlaces()
    for f in fallas:
        print("MAL: " + f)
    if not fallas:
        print("opcodes: bien (%d opcodes, %d en ccrt, %d enlaces%s)" %
              (len(doc), len(hechos), n, ", usos contados" if len(sys.argv) > 1 else ""))
    return 1 if fallas else 0


if __name__ == "__main__":
    sys.exit(main())
