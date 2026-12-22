#!/bin/bash
# Batería de cobertura del guion, sin ventana ni sonido, una corrida por vez.
#   tools/cobertura.sh SALIDA [PARTIDAS]
# SALIDA: carpeta nueva (cobertura en SALIDA/cover.bin, logs en SALIDA/runs, informe en SALIDA/informe.txt).
# PARTIDAS: cuántas partidas completas, por defecto 30. Cada elección toma la opción menos elegida hasta
# ahora (CCRT_CHOICE_LOG en SALIDA/elecciones.txt), así las partidas van cubriendo todas las ramas.
# El savedata se conserva entre partidas (como un jugador que va desbloqueando rutas), con el salto
# "solo lo leído" apagado para que -K no frene. Nunca toca ~/.local/share/ccrt.
set -u
OUT=$(realpath -m "$1"); N=${2:-30}
CCRT=$(dirname "$(realpath "$0")")/../ccrt
. "$(git -C "$(dirname "$(realpath "$0")")" rev-parse --show-toplevel)/tools/local.sh" 2>/dev/null   # rutas de esta máquina (no va al repo)
G=${CCRT_GAME:?definí CCRT_GAME o tools/local.sh, ver tools/local.sh.ejemplo}
CC_TOOLS=${CC_TOOLS:?definí CC_TOOLS (material de ingeniería inversa)}; export CC_TOOLS
mkdir -p "$OUT/runs" "$OUT/s" || exit 1
export CCRT_COVER=$OUT/cover.bin CCRT_NODRAW=1 CCRT_NOSOUND=1 CCRT_NO_IMPORT=1 CCRT_SAVE_DIR=$OUT/s CCRT_MOVIE_FRAMES=1 \
       SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy ASAN_OPTIONS=detect_leaks=0

# savedata de fábrica con la palabra 0x64 (salto de la Z "solo lo leído") en 0
"$CCRT" -t -f 3 "$G" >/dev/null 2>&1
python3 -c "
import struct,sys; p=sys.argv[1]; d=bytearray(open(p,'rb').read()); struct.pack_into('<I',d,0x64,0); open(p,'wb').write(d)" "$OUT/s/savedata.bin"

corre() {   # nombre, límite en segundos, args...
    local n=$1 t=$2; shift 2
    timeout "$t" "$CCRT" "$@" -v "$G" > "$OUT/runs/$n.txt" 2>&1
    echo "$n salida $?" >> "$OUT/estado.txt"
}
: > "$OUT/estado.txt"
for i in $(seq 1 "$N"); do
    CCRT_CHOICE_LOG=$OUT/elecciones.txt corre partida$i 2400 -a -K 1 -s 0 -f 4000000
done
for m in $(seq 1 23); do   # capítulos de EXTRA STORY (1..9) y DIARY (10..23)
    CCRT_CHOICE_LOG=$OUT/elecciones.txt corre extra$m 600 -a -K 1 -m "$m" -s 0 -f 200000
done
# escenas que siguen sin nada ejecutado, sueltas
python3 - "$OUT/cover.bin" > "$OUT/sin_tocar.txt" <<'EOF'
import os, sys
sys.path.insert(0, os.environ['CC_TOOLS'])
from desensamblar import escenas
cov = open(sys.argv[1], 'rb').read()
dec = open(os.path.join(os.environ['CC_TOOLS'], 'sn.dec'), 'rb').read()
for k, (o, n) in enumerate(escenas(dec)):
    if not any(cov[o:o + n]): print(k)
EOF
for s in $(cat "$OUT/sin_tocar.txt"); do
    CCRT_CHOICE_SEED=$s corre e$s 300 -a -K 1 -s "$s" -f 60000
done
python3 "$(dirname "$(realpath "$0")")/cobertura.py" "$OUT/cover.bin" --huecos 40 > "$OUT/informe.txt"
grep -l 'AddressSanitizer\|runtime error' "$OUT"/runs/*.txt >> "$OUT/informe.txt" 2>/dev/null
echo LISTO >> "$OUT/estado.txt"
