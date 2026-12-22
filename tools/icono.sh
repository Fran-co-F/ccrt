#!/bin/sh
# Genera los íconos de Android y Windows desde art/icono.svg. Necesita rsvg-convert y Python con Pillow.
# Las salidas van al repo (android/res, win/ccrt.ico): la compilación normal no necesita estas herramientas.
set -e
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
for d in mdpi:1 hdpi:1.5 xhdpi:2 xxhdpi:3 xxxhdpi:4; do
    n=${d%%:*}; k=${d#*:}
    mkdir -p android/res/mipmap-$n
    # capa del ícono adaptable (108 dp) y el ícono clásico para Android 7 (48 dp, el centro de 72 dp)
    rsvg-convert -w "$(python3 -c "print(round(108*$k))")" art/icono.svg -o android/res/mipmap-$n/ic_frente.png
    python3 -I - "android/res/mipmap-$n/ic_frente.png" "android/res/mipmap-$n/ic_launcher.png" "$k" <<'PY'
import sys; from PIL import Image
im=Image.open(sys.argv[1]); s=im.size[0]; m=round(s*18/108)
im.crop((m,m,s-m,s-m)).resize((round(48*float(sys.argv[3])),)*2,Image.LANCZOS).save(sys.argv[2],optimize=True)
PY
done
rsvg-convert -w 256 art/icono.svg -o "$T/256.png"
python3 -I - "$T/256.png" win/ccrt.ico <<'PY'
import sys; from PIL import Image
im=Image.open(sys.argv[1]).convert('RGBA'); m=round(256*14/108)
im=im.crop((m,m,256-m,256-m)).resize((256,256),Image.LANCZOS)
im.save(sys.argv[2],sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(128,128),(256,256)])
PY
