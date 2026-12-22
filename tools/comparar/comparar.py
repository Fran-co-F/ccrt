#!/usr/bin/env python3
"""Compara dos registros de estado por página (CCRT_STATE_DUMP de ccrt y og_estado.py del original).

Uso: comparar.py ORIGINAL.st CCRT.st [--detalle N] [--ignorar CAMPO]... [--sonido]

Alinea las páginas por posición en el guion (las repetidas seguidas cuentan una vez) y compara campo por
campo: capas vivas, banderas, palabras y el punto de guardado de 900 bytes (sin fecha ni tiempo de juego).
Con --sonido los registros traen además el sonido del guion (0x6981b28..0x6981ba0, 0x78 bytes: og_ruta.py
y CCRT_RUTA): pistas, bucles, volúmenes y fundidos.
"""
import argparse, collections, struct

REC = 0x618
ap = argparse.ArgumentParser()
ap.add_argument('original'); ap.add_argument('ccrt')
ap.add_argument('--detalle', type=int, default=10, help='cuántas páginas distintas mostrar en detalle')
ap.add_argument('--ignorar', action='append', default=[], help='campo con diferencia ya explicada (repetible)')
ap.add_argument('--sonido', action='store_true', help='registros de 0x690 con el bloque de sonido')
ap.add_argument('--por-indice', action='store_true',
                help='emparejar el registro k con el k (rutas: el mismo pc se repite en los bucles)')
a = ap.parse_args()
if a.sonido: REC = 0x618 + 0x78

def cargar(p):
    d = open(p, 'rb').read()
    out = []
    for i in range(len(d) // REC):
        r = d[i * REC:(i + 1) * REC]
        pc = struct.unpack_from('<I', r)[0]
        if out and out[-1][0] == pc and not a.por_indice: continue
        out.append((pc, r))
    return out

# capa de 0x30 bytes (0x69827f8): (offset, tamaño, nombre)
CAPA = [(0x00, 2, 'img'), (0x02, 2, 'modo'), (0x04, 2, 'z'), (0x06, 2, 'rot x'), (0x08, 2, 'rot y'),
        (0x0a, 2, 'rot z'), (0x0c, 2, 'x'), (0x0e, 2, 'y'), (0x10, 2, 'esc x'), (0x12, 2, 'esc y'),
        (0x14, 2, 'org x'), (0x16, 2, 'org y'), (0x18, 2, 'par x'), (0x1a, 2, 'par y'),
        (0x1c, 2, 'anim 0'), (0x1e, 2, 'anim 1'), (0x20, 2, 'anim_stop 0'), (0x22, 2, 'anim_stop 1'),
        (0x24, 4, '+0x24'), (0x28, 1, 'alfa'), (0x29, 1, 'rojo'), (0x2a, 1, 'verde'), (0x2b, 1, 'azul'),
        (0x2c, 2, '+0x2c'), (0x2e, 2, 'mezcla')]

def campos(r):
    """(nombre, valor) de todo lo comparable."""
    f = {}
    def capas(base, pre):
        for i in range(8):
            for off, n, nom in CAPA:
                b = r[base + i * 0x30 + off: base + i * 0x30 + off + n]
                f[f'{pre}capa {i} {nom}'] = int.from_bytes(b, 'little', signed=n == 2)
    capas(0x004, '')
    for i in range(128):
        f[f'${i:02x}'] = r[0x184 + i // 8] >> (i % 8) & 1
    for i in range(128):
        f[f'${0x80 + i:02x}'] = struct.unpack_from('<h', r, 0x194 + i * 2)[0]
    s = 0x294
    f['guardado: válido'] = struct.unpack_from('<I', r, s)[0]
    f['guardado: posición'] = struct.unpack_from('<I', r, s + 0x18)[0]
    capas(s + 0x20, 'guardado: ')
    for i in range(8): f[f'guardado: orden {i}'] = r[s + 0x1a0 + i]
    for i in range(16): f[f'guardado: efecto {i // 4} [{i % 4}]'] = struct.unpack_from('<h', r, s + 0x1a8 + i * 2)[0]
    f['guardado: instrucciones'] = struct.unpack_from('<I', r, s + 0x1d0)[0]
    for i in range(16): f[f'guardado: elecciones {i}'] = struct.unpack_from('<I', r, s + 0x1d4 + i * 4)[0]
    for i in range(20): f[f'guardado: 6e8 {i}'] = struct.unpack_from('<I', r, s + 0x214 + i * 4)[0]
    for i in range(32): f[f'guardado: op 83 {i // 2} [{i % 2}]'] = struct.unpack_from('<h', r, s + 0x264 + i * 2)[0]
    f['guardado: título de escena'] = struct.unpack_from('<h', r, s + 0x2a4)[0]
    for i in range(53): f[f'guardado: checkpoint {i}'] = struct.unpack_from('<I', r, s + 0x2b0 + i * 4)[0]
    # el resto del bloque, por si hay algo que ccrt no llena
    cubiertos = set(range(0, 0x18)) | set(range(0x18, 0x1c)) | set(range(0x20, 0x1a0)) | set(range(0x1a0, 0x1c8)) \
        | set(range(0x1d0, 0x2a6)) | set(range(0x2b0, 0x2b0 + 53 * 4))
    for o in range(0, 900, 2):
        if o not in cubiertos: f[f'guardado: +{o:#x}'] = struct.unpack_from('<H', r, s + o)[0]
    if len(r) > 0x618:
        b = 0x618
        v = lambda o: struct.unpack_from('<i', r, b + o)[0]
        for ch in range(3):
            for o, nom in ((0x00, 'bucle'), (0x18, 'fundido quedan'), (0x24, 'fundido total'), (0x30, 'fundido hasta'),
                           (0x3c, 'fundido desde'), (0x5c, 'volumen')):
                f[f'sonido: efecto {ch} {nom}'] = v(o + ch * 4)
        for o, nom in ((0x0c, 'pista'), (0x48, 'fundido quedan'), (0x4c, 'fundido total'), (0x50, 'fundido hasta'),
                       (0x54, 'fundido desde'), (0x6c, 'volumen')):
            f[f'sonido: música {nom}'] = v(o)
        for o, nom in ((0x58, 'sistema'), (0x68, 'efectos'), (0x70, 'música'), (0x74, 'voz')):
            f[f'sonido: configuración {nom}'] = v(o)
    return f

og, cc = cargar(a.original), cargar(a.ccrt)
print(f'páginas: original {len(og)}, ccrt {len(cc)}')
i = j = 0
iguales = distintas = 0
hist = collections.Counter()
mostradas = 0
saltos = []
while i < len(og) and j < len(cc):
    if og[i][0] != cc[j][0] and a.por_indice:
        saltos.append(('se separan', f'registro {i}: original {og[i][0]:#x}, ccrt {cc[j][0]:#x}')); break
    if og[i][0] != cc[j][0]:
        # resincronizar: buscar la posición del original más adelante en ccrt, o al revés
        pos_cc = {pc: k for k, (pc, _) in enumerate(cc[j:j + 50], j)}
        pos_og = {pc: k for k, (pc, _) in enumerate(og[i:i + 50], i)}
        if og[i][0] in pos_cc: saltos.append(('ccrt de más', [hex(p) for p, _ in cc[j:pos_cc[og[i][0]]]])); j = pos_cc[og[i][0]]
        elif cc[j][0] in pos_og: saltos.append(('original de más', [hex(p) for p, _ in og[i:pos_og[cc[j][0]]]])); i = pos_og[cc[j][0]]
        else:
            saltos.append(('se separan', f'original {og[i][0]:#x}, ccrt {cc[j][0]:#x}')); break
        continue
    fo, fc = campos(og[i][1]), campos(cc[j][1])
    dif = [(k, fo[k], fc[k]) for k in fo if fo[k] != fc[k] and k not in a.ignorar]
    if dif:
        distintas += 1
        for k, _, _ in dif: hist[k] += 1
        if mostradas < a.detalle:
            mostradas += 1
            print(f'\npágina {i} (posición {og[i][0]:#x}): {len(dif)} diferencias')
            for k, vo, vc in dif[:25]: print(f'  {k}: original {vo}, ccrt {vc}')
            if len(dif) > 25: print(f'  ... y {len(dif) - 25} más')
    else:
        iguales += 1
    i += 1; j += 1
print(f'\ncomparadas {iguales + distintas}: {iguales} iguales, {distintas} con diferencias')
for s in saltos: print('desalineado:', *s)
if hist:
    print('\ncampos que más difieren (páginas):')
    for k, n in hist.most_common(30): print(f'  {k}: {n}')
