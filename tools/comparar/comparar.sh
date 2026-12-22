#!/bin/bash
# Compara el estado de ccrt con el del CROSS†CHANNEL original, página por página, desde una partida nueva.
# El original corre sin ventana en el prefijo clonado (ver og.py): no toca el savedata.bin del usuario.
#
# Uso: tools/comparar/comparar.sh SALIDA [páginas]
#   SALIDA/og.st     estado del original (se reusa si ya existe con al menos esas páginas; borralo para repetir).
#                    (conviene guardar una grabación larga, por ejemplo de 300 páginas, y copiarla acá)
#   SALIDA/ccrt.st   estado de ccrt
#   SALIDA/informe.txt
set -u
OUT=$(realpath -m "$1"); N=${2:-100}
AQUI=$(dirname "$(realpath "$0")")
CCRT=$(realpath "$AQUI/../../ccrt")
. "$(git -C "$(dirname "$(realpath "$0")")" rev-parse --show-toplevel)/tools/local.sh" 2>/dev/null   # rutas de esta máquina (no va al repo)
GAME=${CCRT_GAME:?definí CCRT_GAME o tools/local.sh, ver tools/local.sh.example}
mkdir -p "$OUT"
REC=$((0x618))
tiene=0; [ -f "$OUT/og.st" ] && tiene=$(( $(stat -c %s "$OUT/og.st") / REC ))
if [ "$tiene" -lt "$N" ]; then
    echo "original: $N páginas (unas 6 por minuto)..."
    python3 "$AQUI/og_estado.py" "$OUT/og.st" --paginas "$N" --log "$OUT/og.log" > "$OUT/og.txt" 2>&1 || {
        echo "falló el original (ver $OUT/og.txt y $OUT/og.log)"; exit 1; }
fi
echo "ccrt..."
rm -rf "$OUT/s"; mkdir -p "$OUT/s"
# con el volcado, -a espera 100 cuadros por página; el texto y las transiciones suman: 400 por página sobra
SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy CCRT_NO_IMPORT=1 CCRT_SAVE_DIR="$OUT/s" CCRT_NODRAW=1 \
CCRT_NOSOUND=1 CCRT_STATE_DUMP="$OUT/ccrt.st" "$CCRT" -a -s 0 -f $((N * 400)) "$GAME" > "$OUT/ccrt.txt" 2>&1
# diferencias ya explicadas:
#   $a9 (escena 46 @307b): cuenta cuadros de un bucle con dos op 5a, que en el original esperan la carga
#   asíncrona de un efecto (cuadros variables); ccrt no espera
python3 "$AQUI/comparar.py" "$OUT/og.st" "$OUT/ccrt.st" --detalle 15 --ignorar '$a9' | tee "$OUT/informe.txt"
