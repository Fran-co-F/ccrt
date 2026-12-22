#!/usr/bin/env python3
"""Compara capturas del original (og_estado.py --capturas) y de ccrt (CCRT_STATE_DUMP con -o) página por página.

    comparar_imagen.py OG.st OG_CAPTURAS CC.st CC_CAPTURAS SALIDA [--peores N]

Cada registro de estado tiene su captura (NNNN.png del original, NNNN.bmp de ccrt, en el orden de los
registros). Las páginas se alinean por posición en el guion como en comparar.py. La captura del original
sale de gamescope a 1920x1080 (el juego escalado 1,5x) y se reduce a 1280x720 con promedio por área, así que
los bordes nunca coinciden exactos: se mide la diferencia media (0..255) y el porcentaje de píxeles con
diferencia > 40 en algún canal, que es lo que marca algo que se ve distinto (posición, color, una capa de
más o de menos). En SALIDA quedan, para las N peores, original | ccrt | diferencia en un PNG, y un informe.
"""
import argparse, os, struct
import numpy as np
from PIL import Image

ap = argparse.ArgumentParser()
ap.add_argument('og_st'); ap.add_argument('og_dir'); ap.add_argument('cc_st'); ap.add_argument('cc_dir')
ap.add_argument('salida')
ap.add_argument('--peores', type=int, default=20)
ap.add_argument('--rec', type=lambda x: int(x, 0), default=0x618, help='tamaño de registro (0x690 con sonido)')
a = ap.parse_args()

def pcs(p):
    d = open(p, 'rb').read()
    return [struct.unpack_from('<I', d, i * a.rec)[0] for i in range(len(d) // a.rec)]

def alinear(og, cc):
    """pares (k_og, k_cc) de registros con el mismo pc, saltando repetidos y huecos como comparar.py"""
    def dedup(l):
        r = []
        for k, pc in enumerate(l):
            if not r or r[-1][0] != pc: r.append((pc, k))
        return r
    og, cc = dedup(og), dedup(cc)
    i = j = 0
    pares = []
    while i < len(og) and j < len(cc):
        if og[i][0] == cc[j][0]:
            pares.append((og[i][1], cc[j][1], og[i][0])); i += 1; j += 1; continue
        pos_cc = {pc: k for k, (pc, _) in enumerate(cc[j:j + 50], j)}
        pos_og = {pc: k for k, (pc, _) in enumerate(og[i:i + 50], i)}
        if og[i][0] in pos_cc: j = pos_cc[og[i][0]]
        elif cc[j][0] in pos_og: i = pos_og[cc[j][0]]
        else: break
    return pares

def cargar(p, og):
    im = Image.open(p).convert('RGB')
    if og and im.size != (1280, 720):
        # el juego centrado en la salida de gamescope, escalado para llenar el alto
        w, h = im.size
        s = h / 720
        x0 = (w - 1280 * s) / 2
        im = im.crop((round(x0), 0, round(x0 + 1280 * s), h)).resize((1280, 720), Image.BOX)
    return np.asarray(im, dtype=np.int16)

os.makedirs(a.salida, exist_ok=True)
res = []
for ko, kc, pc in alinear(pcs(a.og_st), pcs(a.cc_st)):
    po, pcc = f'{a.og_dir}/{ko:04d}.png', f'{a.cc_dir}/{kc:04d}.bmp'
    if not (os.path.exists(po) and os.path.exists(pcc)): continue
    o, c = cargar(po, True), cargar(pcc, False)
    d = np.abs(o - c)
    res.append((float((d.max(axis=2) > 40).mean() * 100), float(d.mean()), ko, kc, pc, po, pcc))
if not res: raise SystemExit('no hay pares de capturas')
res.sort(reverse=True)
with open(f'{a.salida}/informe.txt', 'w') as f:
    for pct, med, ko, kc, pc, *_ in res:
        f.write(f'{pc:#x} original {ko:04d} ccrt {kc:04d}: {pct:5.2f} % distinto, diferencia media {med:5.2f}\n')
for pct, med, ko, kc, pc, po, pcc in res[:a.peores]:
    o, c = cargar(po, True).astype(np.uint8), cargar(pcc, False).astype(np.uint8)
    d = np.clip(np.abs(o.astype(np.int16) - c) * 3, 0, 255).astype(np.uint8)
    Image.fromarray(np.concatenate([o, c, d], axis=1)).resize((1920, 360), Image.BOX).save(
        f'{a.salida}/{pc:06x}_{ko:04d}.png')
pcts = [r[0] for r in res]
print(f'páginas comparadas: {len(res)}; con más de 1 % distinto: {sum(p > 1 for p in pcts)}, '
      f'más de 5 %: {sum(p > 5 for p in pcts)}; mediana {sorted(pcts)[len(pcts) // 2]:.2f} %')
print(f'informe en {a.salida}/informe.txt, las {min(a.peores, len(res))} peores en {a.salida}/')
