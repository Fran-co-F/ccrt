#!/usr/bin/env python3
"""Arma guia.md con los partidaN.txt de tools/guia/explorar.sh.

Cada partida empieza con NEW GAME pero conserva el savedata de las anteriores (como un jugador que va
desbloqueando). Para cada partida que vio escenas nuevas lista sus elecciones y las escenas nuevas; las
elecciones en las que esa partida se separó de todas las anteriores (misma posición del guion, otra
opción, o una pregunta que las anteriores nunca vieron) se marcan como «distinta».
OJO: la salida tiene la historia entera. No va al repo ni se muestra.
"""
import glob, re, sys

out = sys.argv[1]
partidas = []
for p in sorted(glob.glob(f'{out}/partida*.txt'), key=lambda x: int(re.search(r'(\d+)\.txt$', x).group(1))):
    el, esc, fin, ent = [], [], [], []
    for l in open(p, encoding='utf-8', errors='replace'):
        m = re.match(r'elección escena (\d+) pc (\d+) opción (\d+) de (\d+): (.*)', l)
        if m: el.append((int(m[1]), int(m[2]), int(m[3]), int(m[4]), m[5].strip()))
        m = re.match(r'escena (\d+) título (-?\d+): ?(.*)', l)
        if m: esc.append((int(m[2]), m[3].strip()))
        m = re.match(r'entra (\d+)', l)
        if m: ent.append(int(m[1]))
        m = re.match(r'final (\d+) escena (\d+)', l)
        if m: fin.append(int(m[1]))
    partidas.append((int(re.search(r'(\d+)\.txt$', p).group(1)), el, esc, fin, ent))

print('# Guía de rutas de CROSS†CHANNEL (generada por ccrt, tools/guia)\n')
print('Cada partida es un NEW GAME jugado después de las anteriores, con el mismo savedata: hay contenido')
print('que solo aparece después de haber visto otro. Se listan solo las partidas que mostraron escenas')
print('nuevas. «distinta» = elección donde esa partida se separa de todas las anteriores.\n')
vistas, elegidas, entradas = set(), set(), set()
total = 0
for n, el, esc, fin, ent in partidas:
    nuevas = [(t, nm) for t, nm in dict.fromkeys(esc) if t not in vistas]
    nuevas_ent = [k for k in dict.fromkeys(ent) if k not in entradas]
    if nuevas_ent:
        total += 1
        print(f'## Partida {n}\n')
        print(f'Partes nuevas del guion: {len(nuevas_ent)}. Capítulos nuevos: ' + (', '.join(nm or f'#{t}' for t, nm in nuevas) or 'ninguno') + '\n')
        print('Elecciones:\n')
        for esc_k, pc, op, no, txt in el:
            marca = '' if (pc, op) in elegidas else ' **(distinta)**'
            print(f'- opción {op + 1} de {no}: {txt}{marca}')
        print()
    vistas.update(t for t, _ in esc)
    entradas.update(ent)
    elegidas.update((pc, op) for _, pc, op, _, _ in el)
print(f'Partes del guion vistas: {len(entradas)}; capítulos: {len(vistas)}; {len(partidas)} partidas ({total} con partes nuevas).')
