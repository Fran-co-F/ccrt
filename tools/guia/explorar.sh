#!/bin/bash
# Guía de rutas con ccrt: partidas encadenadas (el savedata se conserva, como un jugador que va
# desbloqueando rutas), cada elección toma la opción visible menos elegida hasta ahora. Para cuando pasan
# SIN_NUEVOS partidas seguidas sin entrar a una escena nueva del guion, o a las MAX. (El op 39 subcomando 1 no
# sirve de criterio: casi todas sus marcas están en escenas de EXTRA, la partida principal marca una sola.)
#   tools/guia/explorar.sh SALIDA [MAX] [SIN_NUEVOS]
# En SALIDA: partidaN.txt (elecciones con su texto y finales) y guia.md (tools/guia/armar.py).
# OJO: la salida tiene la historia entera (textos de las opciones y estructura de rutas). No va al repo.
set -u
OUT=$(realpath -m "$1"); MAX=${2:-60}; SIN=${3:-8}
D=$(dirname "$(realpath "$0")")
CCRT=$D/../../ccrt
. "$(git -C "$(dirname "$(realpath "$0")")" rev-parse --show-toplevel)/tools/local.sh" 2>/dev/null   # rutas de esta máquina (no va al repo)
G=${CCRT_GAME:?definí CCRT_GAME o tools/local.sh, ver tools/local.sh.example}
mkdir -p "$OUT/s" "$OUT/r" || exit 1
export CCRT_NODRAW=1 CCRT_NOSOUND=1 CCRT_NO_IMPORT=1 CCRT_SAVE_DIR=$OUT/s CCRT_MOVIE_FRAMES=1 \
       SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy CCRT_FECHA=1766400000
rm -f "$OUT"/r/* "$OUT"/partida*.txt "$OUT/elecciones.txt" "$OUT/s/savedata.bin"
# savedata de fábrica con el salto de la Z y el de Ctrl sin frenar en lo no leído (0x64, 0x68)
"$CCRT" -t -f 3 "$G" >/dev/null 2>&1
python3 -c "
import struct,sys; p=sys.argv[1]; d=bytearray(open(p,'rb').read())
struct.pack_into('<I',d,0x64,0); struct.pack_into('<I',d,0x68,0); open(p,'wb').write(d)" "$OUT/s/savedata.bin"
vistos=" "; sin=0
for i in $(seq 1 "$MAX"); do
    # CCRT_RUTA: salto con Ctrl, elección menos elegida y fin al volver al título (como la ruta validada)
    CCRT_CHOICE_LOG=$OUT/elecciones.txt CCRT_GUIA=$OUT/partida$i.txt CCRT_RUTA=$OUT/r/p$i \
        timeout 1200 "$CCRT" -a -s 0 -f 40000000 "$G" > "$OUT/r/p$i.log" 2>&1
    nuevos=0
    for f in $(grep -o '^entra [0-9]*' "$OUT/partida$i.txt" 2>/dev/null | awk '{print $2}' | sort -un); do
        case "$vistos" in *" $f "*) ;; *) vistos="$vistos$f "; nuevos=$((nuevos + 1));; esac
    done
    echo "partida $i: $(grep -c '^elección' "$OUT/partida$i.txt" 2>/dev/null) elecciones, $nuevos escenas nuevas (total $(echo $vistos | wc -w)), $(grep -c '^final' "$OUT/partida$i.txt") marcas de final"
    if [ "$nuevos" = 0 ]; then sin=$((sin + 1)); else sin=0; fi
    [ "$sin" -ge "$SIN" ] && break
done
python3 "$D/armar.py" "$OUT" > "$OUT/guia.md"
echo "guía en $OUT/guia.md"
