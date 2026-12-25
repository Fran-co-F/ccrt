#!/bin/bash
# Regresión entre dos binarios de ccrt: corre los mismos casos fijos con cada uno y compara capturas,
# volcados de estado (sin la fecha del punto de guardado) y la salida de texto. Para refactorizar: si
# solo se reordenó código, todo tiene que dar idéntico.
#
# Uso: tools/regresion.sh BINARIO_REFERENCIA BINARIO_NUEVO SALIDA [carpeta del juego]
# Variables: CASOS="auto menu_save ..." para correr solo algunos.
set -u
REF=$(realpath "$1"); NUEVO=$(realpath "$2"); OUT=$(realpath -m "$3")
. "$(git -C "$(dirname "$(realpath "$0")")" rev-parse --show-toplevel)/tools/local.sh" 2>/dev/null   # rutas de esta máquina (no va al repo)
GAME=${4:-${CCRT_GAME:?definí CCRT_GAME o tools/local.sh, ver tools/local.sh.example}}
AQUI=$(dirname "$(realpath "$0")")
export SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy CCRT_NO_IMPORT=1 CCRT_NOSOUND=1 CCRT_FECHA=1766400000 CCRT_MODS=/nonexistent-ccrt-mods CCRT_CONF=/nonexistent-ccrt.ini   # sin mods ni opciones del usuario

# nombre|variables de entorno|argumentos   (ESTADO y CAPTURAS se reemplazan por rutas del caso)
CASOS_TODOS=(
  "auto||-a -s 0 -f 9000 -o CAPTURAS 80 -v|STATE"
  "efecto_s2||-a -s 2 -f 4000 -o CAPTURAS 40|STATE"
  "efecto_s5||-a -s 5 -f 4000 -o CAPTURAS 40|STATE"
  "efecto_s38||-a -s 38 -f 5000 -o CAPTURAS 40|STATE"
  "efecto_s39||-a -s 39 -f 4000 -o CAPTURAS 40|STATE"
  "efecto_s168||-a -s 168 -f 4000 -o CAPTURAS 40|STATE"
  "skip||-a -K 1 -s 0 -f 6000 -S 5999 -o CAPTURAS 1 -v|"
  "splash|CCRT_OPEN=splash|-f 400 -S 399 -o CAPTURAS 1|"
  "titulo||-t -f 300 -S 299 -o CAPTURAS 1|"
  "menu_save|CCRT_OPEN=save|-s 45 -f 90 -S 89 -o CAPTURAS 1|"
  "menu_load|CCRT_OPEN=load|-s 45 -f 90 -S 89 -o CAPTURAS 1|"
  "menu_option|CCRT_OPEN=option|-s 45 -f 90 -S 89 -o CAPTURAS 1|"
  "menu_help|CCRT_OPEN=help|-s 45 -f 90 -S 89 -o CAPTURAS 1|"
  "menu_extrastory|CCRT_OPEN=extrastory|-s 45 -f 120 -S 119 -o CAPTURAS 1|"
  "menu_diary|CCRT_OPEN=diary|-s 45 -f 120 -S 119 -o CAPTURAS 1|"
  "menu_album|CCRT_OPEN=album|-s 45 -f 120 -S 119 -o CAPTURAS 1|"
  "menu_music|CCRT_OPEN=music|-s 45 -f 120 -S 119 -o CAPTURAS 1|"
  "menu_playlog|CCRT_OPEN=playlog1|-s 45 -f 120 -S 119 -o CAPTURAS 1|"
  "backlog|CCRT_OPEN=backlog|-a -s 45 -f 1500 -S 1400 -o CAPTURAS 1|"
  "auto_modo|CCRT_OPEN=auto|-s 45 -f 2500 -S 2400 -o CAPTURAS 1|"
  "menu_sistema||-a -s 45 -M 600 -f 640 -S 639 -o CAPTURAS 1|"
  "volver_titulo||-a -s 45 -T 600 -f 900 -S 899 -o CAPTURAS 1|"
  "guardar_cargar||-a -s 45 -Q 700 -f 720|"
  "guardar_cargar2||-L -f 200 -S 199 -o CAPTURAS 1|"
  "capitulo1||-m 1 -K 1 -s 0 -f 40000 -S 39999 -o CAPTURAS 1|"
)
SEL=${CASOS:-}
mkdir -p "$OUT"
fallas=0
for linea in "${CASOS_TODOS[@]}"; do
  IFS='|' read -r nombre vars args estado <<<"$linea"
  [ -n "$SEL" ] && [[ " $SEL " != *" $nombre "* ]] && continue
  for bin in ref nuevo; do
    B=$REF; [ $bin = nuevo ] && B=$NUEVO
    D="$OUT/$bin/$nombre"; rm -rf "$D"; mkdir -p "$D/cap"
    # guardar_cargar2 usa las partidas que dejó guardar_cargar
    S="$OUT/$bin/s_${nombre%2}"; [ "$nombre" = guardar_cargar2 ] || { rm -rf "$S"; mkdir -p "$S"; }
    a=${args//CAPTURAS/$D/cap}
    env $vars CCRT_SAVE_DIR="$S" ${estado:+CCRT_STATE_DUMP="$D/estado.st"} \
        "$B" $a "$GAME" >"$D/salida.txt" 2>&1
    echo "salida $?" >>"$D/salida.txt"
  done
  r=$(python3 "$AQUI/regresion.py" "$OUT/ref/$nombre" "$OUT/nuevo/$nombre")
  if [ "$r" = igual ]; then echo "  $nombre: igual"; else echo "  $nombre: DISTINTO — $r"; fallas=$((fallas + 1)); fi
done
echo "casos distintos: $fallas"
[ $fallas = 0 ]
