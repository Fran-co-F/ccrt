#!/usr/bin/env python3
"""Compara lo que suena en cada página: el original (og_estado.py --audio) y ccrt (CCRT_AUDIO con CCRT_PACE).

    comparar_sonido.py OG.st OG_AUDIO CC.st CC_AUDIO [--ventana 1.0] [--peores 20]

OG_AUDIO / CC_AUDIO son prefijos: .f32 (float32 crudo) y .t (por registro de estado: cuadro de audio,
canales, frecuencia). Las páginas se alinean por posición en el guion como en comparar.py. Para cada una se
toma la ventana de audio que termina en el registro (los dos llevan 1,5 s quietos en la página): la música
de fondo no está en la misma posición en los dos (depende de cuánto tardó cada uno en llegar), así que no se
compara la forma de onda sino el nivel (dB RMS) y el espectro promedio en 32 bandas logarítmicas (similitud
de coseno de los dB). Marca las páginas con más de 3 dB de diferencia o similitud < 0,9: volumen distinto,
algo que suena en uno y no en el otro, otra pista o un efecto de más.
"""
import argparse, struct
import numpy as np

ap = argparse.ArgumentParser()
ap.add_argument('og_st'); ap.add_argument('og_audio'); ap.add_argument('cc_st'); ap.add_argument('cc_audio')
ap.add_argument('--ventana', type=float, default=1.0, help='segundos antes del registro')
ap.add_argument('--margen', type=float, default=0.15, help='segundos que se descartan justo antes del registro')
ap.add_argument('--peores', type=int, default=20)
ap.add_argument('--rec', type=lambda x: int(x, 0), default=0x618)
a = ap.parse_args()

def pcs(p):
    d = open(p, 'rb').read()
    return [struct.unpack_from('<I', d, i * a.rec)[0] for i in range(len(d) // a.rec)]

def alinear(og, cc):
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

def audio(pref):
    t = [tuple(map(int, l.split())) for l in open(pref + '.t') if l.strip()]
    ch, rate = t[0][1], t[0][2]
    x = np.fromfile(pref + '.f32', dtype='<f4')
    x = x[:len(x) // ch * ch].reshape(-1, ch).mean(axis=1)
    return x, [k for k, _, _ in t], rate

BANDAS = np.geomspace(40, 16000, 33)

def rasgos(x, rate, fin):
    n0, n1 = int(fin - (a.ventana + a.margen) * rate), int(fin - a.margen * rate)
    if n0 < 0 or n1 > len(x) or n1 <= n0: return None
    w = x[n0:n1]
    rms = float(np.sqrt(np.mean(w ** 2)) + 1e-9)
    f = np.abs(np.fft.rfft(w * np.hanning(len(w)))) ** 2
    hz = np.fft.rfftfreq(len(w), 1 / rate)
    b = np.array([f[(hz >= lo) & (hz < hi)].sum() for lo, hi in zip(BANDAS[:-1], BANDAS[1:])])
    return 20 * np.log10(rms), 10 * np.log10(b + 1e-12)

xo, to, ro = audio(a.og_audio)
xc, tc, rc = audio(a.cc_audio)
res = []
for ko, kc, pc in alinear(pcs(a.og_st), pcs(a.cc_st)):
    if ko >= len(to) or kc >= len(tc): continue
    fo, fc = rasgos(xo, ro, to[ko]), rasgos(xc, rc, tc[kc])
    if not fo or not fc: continue
    (do, bo), (dc, bc) = fo, fc
    if do < -60 and dc < -60:
        sim = 1.0   # silencio en los dos
    else:
        # bandas por encima del piso de las dos; similitud del perfil espectral (dB relativos al máximo)
        po, pc_ = bo - bo.max(), bc - bc.max()
        m = (po > -60) | (pc_ > -60)
        po, pc_ = np.maximum(po[m], -60) + 60, np.maximum(pc_[m], -60) + 60
        sim = float(po @ pc_ / (np.linalg.norm(po) * np.linalg.norm(pc_) + 1e-9)) if m.any() else 1.0
    res.append((abs(do - dc) / 3 + (1 - sim) * 10, pc, ko, kc, do, dc, sim))
if not res: raise SystemExit('no hay páginas con audio en las dos grabaciones')
malas = [r for r in res if abs(r[4] - r[5]) > 3 or r[6] < 0.9]
print(f'páginas comparadas: {len(res)}; distintas (> 3 dB o similitud < 0,9): {len(malas)}')
dif = np.array([r[4] - r[5] for r in res if r[4] > -60 and r[5] > -60])
if len(dif): print(f'nivel original - ccrt: mediana {np.median(dif):+.1f} dB (desvío {dif.std():.1f})')
for p, pc, ko, kc, do, dc, sim in sorted(res, reverse=True)[:a.peores]:
    print(f'  {pc:#x} (original {ko}, ccrt {kc}): {do:6.1f} dB / {dc:6.1f} dB, similitud {sim:.2f}')
