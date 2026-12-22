#!/usr/bin/env python3
"""Compara la salida de un caso de tools/regresion.sh entre dos binarios. Imprime "igual" o qué difiere."""
import os, sys

REC, SLOT = 0x618, 0x294   # vm_dump_state: el punto de guardado empieza en +0x294; su fecha está en +4..+0x18


def sin_fecha(d):
    b = bytearray(d)
    for i in range(len(b) // REC):
        b[i * REC + SLOT + 4:i * REC + SLOT + 0x18] = bytes(0x14)
    return bytes(b)


a, b = sys.argv[1], sys.argv[2]
dif = []
ca, cb = sorted(os.listdir(f'{a}/cap')), sorted(os.listdir(f'{b}/cap'))
if ca != cb:
    dif.append(f'capturas: {len(ca)} contra {len(cb)}')
else:
    malas = [f for f in ca if open(f'{a}/cap/{f}', 'rb').read() != open(f'{b}/cap/{f}', 'rb').read()]
    if malas: dif.append(f'{len(malas)} capturas distintas (primera {malas[0]})')
if os.path.exists(f'{a}/estado.st') or os.path.exists(f'{b}/estado.st'):
    ea = sin_fecha(open(f'{a}/estado.st', 'rb').read()) if os.path.exists(f'{a}/estado.st') else b''
    eb = sin_fecha(open(f'{b}/estado.st', 'rb').read()) if os.path.exists(f'{b}/estado.st') else b''
    if ea != eb:
        n = min(len(ea), len(eb)) // REC
        k = next((i for i in range(n) if ea[i * REC:(i + 1) * REC] != eb[i * REC:(i + 1) * REC]), n)
        dif.append(f'estado: {len(ea) // REC} contra {len(eb) // REC} páginas, primera distinta {k}')
sa, sb = open(f'{a}/salida.txt', errors='replace').read(), open(f'{b}/salida.txt', errors='replace').read()
sa, sb = sa.replace(os.path.abspath(a), 'CASO'), sb.replace(os.path.abspath(b), 'CASO')
if sa != sb:
    la, lb = sa.splitlines(), sb.splitlines()
    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
    dif.append(f'salida de texto, línea {k + 1}: {la[k] if k < len(la) else "(fin)"!r} / {lb[k] if k < len(lb) else "(fin)"!r}')
print('; '.join(dif) if dif else 'igual')
