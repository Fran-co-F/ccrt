#!/usr/bin/env python3
"""Cobertura del guion: qué instrucciones de sn.bin ejecutó ccrt (archivo de CCRT_COVER).

Uso: cobertura.py COVER [--cc-tools DIR] [--escenas] [--huecos N] [--ops]

Cruza el archivo (1 byte por byte de sn.bin, 1 = ahí empezó una instrucción ejecutada) con el guion
desensamblado de cc-tools (desensamblar.Guion sobre sn.dec) y reporta:
  - el porcentaje total de instrucciones ejecutadas;
  - por opcode (y por subcomando del 39 y tipo del 34): cuántas de sus apariciones corrieron, para ver
    qué variantes nunca se probaron;
  - por escena y los tramos sin ejecutar más largos (--huecos), con el salto que los evita.
"""
import argparse, collections, os, sys

ap = argparse.ArgumentParser()
ap.add_argument('cover')
ap.add_argument('--cc-tools', default=os.environ.get('CC_TOOLS'), help='material de ingeniería inversa (o CC_TOOLS)')
ap.add_argument('--escenas', action='store_true', help='listar la cobertura de cada escena')
ap.add_argument('--huecos', type=int, default=20, help='cuántos tramos sin ejecutar mostrar')
ap.add_argument('--ops', action='store_true', help='mostrar también los opcodes cubiertos del todo')
a = ap.parse_args()

sys.path.insert(0, a.cc_tools)
from desensamblar import Guion   # noqa: E402

dec = open(os.path.join(a.cc_tools, 'sn.dec'), 'rb').read()
cov = open(a.cover, 'rb').read()
if len(cov) != len(dec):
    sys.exit(f'el archivo de cobertura ({len(cov)} bytes) no corresponde a sn.dec ({len(dec)} bytes)')
g = Guion(dec)
g.recorrer()

def variante(op, args):
    # los opcodes con subcomandos: el primer operando (39) o el segundo (34, tipo de efecto)
    if op == 0x39 and args: return f'39 sub {args[0]}'
    if op == 0x34 and len(args) > 1: return f'34 tipo {args[1]}'
    if op == 0x2d and args: return f'2d modo {args[0]}' + (f' efecto {args[1]}' if args[0] == 8 and len(args) > 1 else '')
    return f'{op:02x}'

tot = hechas = 0
por_var = collections.defaultdict(lambda: [0, 0])
por_esc = []
huecos = []
for k, (base, n) in enumerate(g.scs):
    inst = sorted(g.inst[k].items())
    e_tot = e_hechas = 0
    tramo = None
    for off, (op, ln, args) in inst:
        ok = cov[base + off] != 0
        tot += 1; e_tot += 1
        v = por_var[variante(op, args if isinstance(args, list) else [])]
        v[0] += 1
        if ok:
            hechas += 1; e_hechas += 1; v[1] += 1
            if tramo: huecos.append(tramo); tramo = None
        else:
            if not tramo: tramo = [k, off, off, 0, collections.Counter()]
            tramo[2] = off; tramo[3] += 1; tramo[4][f'{op:02x}'] += 1
    if tramo: huecos.append(tramo)
    por_esc.append((k, e_hechas, e_tot))

print(f'instrucciones ejecutadas: {hechas} de {tot} ({100 * hechas / max(tot, 1):.1f} %)')
esc_vistas = sum(1 for _, h, _ in por_esc if h)
print(f'escenas con algo ejecutado: {esc_vistas} de {len(por_esc)}')

print('\nvariantes nunca ejecutadas (opcode / subcomando: apariciones):')
nunca = sorted((k, v) for k, v in por_var.items() if v[1] == 0)
for k, v in nunca: print(f'  {k}: {v[0]}')
print('\nvariantes ejecutadas en parte (ejecutadas / apariciones):')
for k, v in sorted(por_var.items()):
    if 0 < v[1] < v[0] or (a.ops and v[1] == v[0]):
        print(f'  {k}: {v[1]} / {v[0]}')

if a.escenas:
    print('\npor escena (ejecutadas / instrucciones):')
    for k, h, t in por_esc:
        if t: print(f'  {k}: {h} / {t} ({100 * h / t:.0f} %)')

if a.huecos:
    print(f'\ntramos sin ejecutar más largos (escena: desde-hasta, instrucciones, opcodes):')
    for k, o0, o1, c, ops_ in sorted(huecos, key=lambda h: -h[3])[:a.huecos]:
        top = ' '.join(f'{o}×{n}' for o, n in ops_.most_common(5))
        print(f'  {k}: {o0:x}-{o1:x}  {c}  {top}')
