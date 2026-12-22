#!/bin/sh
# Lanza ccrt con la instalación de CROSS†CHANNEL del prefijo de Wine.
# Teclas: Enter/Espacio/clic avanzar, Ctrl saltear, flechas en elecciones, Esc salir.
# Opciones: -s escena -e entrada (por defecto 1 0 = inicio de la historia), -v muestra el texto en la terminal.
cd "$(dirname "$0")" || exit 1
[ -x ./ccrt ] || make -s || exit 1
. ./tools/local.sh 2>/dev/null   # rutas de esta máquina (no va al repo)
exec ./ccrt "$@" "${CCRT_GAME:?definí CCRT_GAME con la carpeta del juego instalado, o creá tools/local.sh}"
