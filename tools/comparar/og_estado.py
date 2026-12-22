#!/usr/bin/env python3
"""Corre el CROSS†CHANNEL original sin ventana y registra su estado en cada página, para compararlo con
ccrt (CCRT_STATE_DUMP). Mismo formato de registro que vm_dump_state (VM_STATE_SIZE = 0x618 bytes).

Uso: og_estado.py SALIDA.st [--paginas N] [--log archivo]

Arranca de cero (savedata nuevo en el prefijo clonado, ver og.py): Enter hasta que arranca el guion
(logo, título → START). Después, en cada página quieta (posición del guion sin cambiar 1,5 s, sin texto
pendiente y en estado 1 = clic o 4 = elección) graba el estado y aprieta Enter; en las elecciones elige la primera opción visible, como
ccrt -a.
"""
import argparse, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from og import Original

ap = argparse.ArgumentParser()
ap.add_argument('salida')
ap.add_argument('--paginas', type=int, default=60)
ap.add_argument('--log', default=os.devnull)
ap.add_argument('--capturas', help='carpeta: una captura PNG por página (NNNN.png, como -o de ccrt)')
ap.add_argument('--audio', help='prefijo: lo que suena en PREFIJO.f32 y la posición de cada página en PREFIJO.t')
a = ap.parse_args()

if a.capturas and a.log == os.devnull: a.log = a.salida + '.log'   # captura() busca el stream en el log
with Original(log=a.log) as g:
    print(f'cc.exe pid {g.pid}, DISPLAY {g.display}', flush=True)
    t0 = time.time()
    while g.pc() is None:
        if time.time() - t0 > 90: sys.exit('el guion no arrancó')
        time.sleep(1.5); g.enter()
    print('guion en marcha', flush=True)

    out = open(a.salida, 'wb')
    if a.audio:
        t_audio = g.grabar_audio(a.audio)
        audio_t = open(a.audio + '.t', 'w')
    pags = 0
    ult, desde = None, time.time()
    while pags < a.paginas and g.vivo():
        time.sleep(0.05)
        pc = g.pc()
        if pc != ult:
            ult, desde = pc, time.time(); continue
        if time.time() - desde < 1.5 or g.i32(g.TEXT_LEFT) > 0: continue
        st = g.i32(g.STATE)
        if st not in (1, 4):
            # quieto pero no esperando clic ni elección (esperas largas, 0x1f6 = ?): apretar solo si no avanza
            if time.time() - desde > 8:
                print(f'quieto en {pc:#x} estado {st:#x}: Enter', flush=True)
                g.enter(); ult, desde = None, time.time()
            continue
        out.write(g.estado()); out.flush()
        if a.audio:
            audio_t.write(f'{round((time.time() - t_audio) * 48000)} 2 48000\n'); audio_t.flush()
        if a.capturas:
            os.makedirs(a.capturas, exist_ok=True)
            g.captura(f'{a.capturas}/{pags:04d}.png')
        pags += 1
        if st == 4:   # elección: primera opción visible (FUN_004260a0: y0 = max(0xf6 - n*0x48/2, 0x18), alto 48)
            n = g.i32(g.NOPT)
            y0 = max(0xf6 - n * 0x48 // 2, 0x18)
            print(f'página {pags}: {pc:#x} estado {st:#x} elección de {n}', flush=True)
            g.clic(640, y0 + 24)
        else:
            print(f'página {pags}: {pc:#x} estado {st:#x}', flush=True)
            g.enter()
        ult, desde = None, time.time()
