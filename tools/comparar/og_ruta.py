#!/usr/bin/env python3
"""Una partida entera del original con Ctrl apretado, siguiendo las elecciones de ccrt.

    og_ruta.py CC.txt SALIDA.st [--log og.log]

CC.txt es el registro de elecciones de ccrt con CCRT_RUTA ("pc opciones elegida" por línea). El original
arranca de cero en el prefijo clonado, con el salto de Ctrl sin frenar en lo no leído (DAT_06981b1c = 0,
la palabra 0x68 del savedata, como el savedata de fábrica de comparar_ruta.sh). En cada elección espera
que el estado quede quieto 1,5 s, lo graba (mismo formato que vm_dump_state) y elige la misma opción
visible que ccrt; si la elección no está en el mismo pc, para: la ruta ya se separó. Al volver al título
graba un último registro. El salto con Ctrl arranca en el flanco de apretar y solo esperando clic
(0x430a30.c:869-877), así que si queda quieto en el estado 1 suelta y vuelve a apretar Ctrl; si no avanza
en 5 s fuera de una elección (videos, esperas sin salto), aprieta Enter.
"""
import argparse, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from og import Original

CTRL_READ = 0x6981b1c   # DAT_06981b1c: el salto con Ctrl frena en lo no leído (1)

ap = argparse.ArgumentParser()
ap.add_argument('elecciones')
ap.add_argument('salida')
ap.add_argument('--log', default=os.devnull)
ap.add_argument('--limite', type=int, default=7200, help='segundos')
a = ap.parse_args()
elec = [tuple(map(int, l.split())) for l in open(a.elecciones) if l.strip()]

os.environ.setdefault('OG_HZ', '240')
with Original(log=a.log) as g:
    print(f'cc.exe pid {g.pid}, DISPLAY {g.display}', flush=True)
    t0 = time.time()
    vb = None
    while g.pc() is None:
        if time.time() - t0 > 90: sys.exit('el guion no arrancó')
        for _ in range(30):   # el volumen de música (b98) de un savedata nuevo: 64 en FUN_00423130, 32 al final
            v = (g.u32(0x6981b98), g.u32(g.MODE), g.u32(g.SUB))
            if v[0] != vb: print(f'b98 = {v[0]} (modo {v[1]}, paso {v[2]:#x})', flush=True); vb = v[0]
            time.sleep(0.05)
        g.enter()
    g.wr32(CTRL_READ, 0)
    g.tecla('Control_L', True)
    print('guion en marcha, Ctrl apretado', flush=True)
    out = open(a.salida, 'wb')
    SON = 0x6981b28   # 0x78 bytes de sonido del guion, después del estado (comparar.py --sonido)
    reg = lambda: g.estado() + g.rd(SON, 0x78)
    k = 0
    jugado = False
    ult, desde = None, time.time()
    ult_ctrl = 0
    while g.vivo() and time.time() - t0 < a.limite:
        time.sleep(0.02)
        modo = g.u32(g.MODE)
        if modo == 13: jugado = True
        elif jugado and modo == 1:
            time.sleep(1.5)
            out.write(reg()); out.flush()
            print(f'título después de {k} elecciones: fin', flush=True)
            break
        pc, st = g.pc(), g.i32(g.STATE)
        if st in (3, 4) and g.i32(g.NOPT) > 0:
            # elección (3: con el cursor, 4: apareciendo); quieta 1,5 s: el mismo registro dos veces seguidas
            e = reg(); time.sleep(1.5)
            if reg() != e or g.i32(g.STATE) not in (3, 4): continue
            n = g.i32(g.NOPT)
            if k >= len(elec):
                print(f'elección {k} en {pc:#x}: ccrt no llegó acá', flush=True); out.write(e); break
            cpc, cn, cel = elec[k]
            out.write(e); out.flush()
            if (pc, n) != (cpc, cn):
                print(f'elección {k}: original {pc:#x} con {n}, ccrt {cpc:#x} con {cn}: se separaron', flush=True)
                break
            print(f'elección {k}: {pc:#x}, opción {cel} de {n}', flush=True)
            k += 1
            # FUN_004260a0: y0 = max(0xf6 - n*0x48/2, 0x18), paso 72, alto 48
            y0 = max(0xf6 - n * 0x48 // 2, 0x18)
            g.tecla('Control_L', False); time.sleep(0.1)
            g.clic(640, y0 + cel * 72 + 24)
            for _ in range(250):
                time.sleep(0.02)
                if g.i32(g.STATE) not in (3, 4): break
            g.tecla('Control_L', True)
            ult, desde = None, time.time()
            continue
        if pc != ult: ult, desde = pc, time.time()
        # el salto con Ctrl arranca en el flanco de apretar, esperando clic (estado 1) y con
        # DAT_0681a6d0 & 8 == 0 (0x430a30.c:869-877): quieto en el estado 1, soltar y volver a apretar
        if st == 1 and time.time() - desde > 0.3 and time.time() - desde < 5 and time.time() - ult_ctrl > 0.3:
            g.tecla('Control_L', False); time.sleep(0.05); g.tecla('Control_L', True); ult_ctrl = time.time()
            continue
        if time.time() - desde > 5:
            print(f'quieto en {pc:#x} estado {st:#x} modo {modo}: Enter', flush=True)
            g.enter(); ult, desde = None, time.time()
    else:
        print('se terminó el tiempo o el juego se cerró', flush=True)
    g.tecla('Control_L', False)
