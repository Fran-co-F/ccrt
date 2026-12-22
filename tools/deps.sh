#!/bin/sh
# Dependencias para compilar ccrt fuera de Linux, en third_party/<objetivo>/ (no se versiona): SDL3 (el
# release oficial) y un FFmpeg mínimo, solo con lo que usan el juego (HCA, WMV3, WMA Pro, ASF) y los mods
# (Vorbis, FLAC, MP3, WAV, Opus, AAC). Ver docs/platforms.md.
#
#   tools/deps.sh win64        # Windows x86_64 con MinGW (x86_64-w64-mingw32-gcc)
#   tools/deps.sh android      # Android arm64-v8a y x86_64 (ANDROID_NDK_HOME, ver tools/local.sh.example)
#   tools/deps.sh web          # navegador (Emscripten: emcc en el PATH, p. ej. con emsdk_env.sh)
set -eu

OBJ=${1:?"objetivo: win64, android o web"}
SDL_V=3.4.22
FF_V=9.1
J=${J:-6}
# verificados: SDL contra el digest del release de GitHub, FFmpeg con su firma (clave FCF986EA...D67658D8)
FF_SHA=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
SDL_MINGW_SHA=ae41d22d9ce52214e9d691415caaa1205d9e3eedd0a903a87b0202dba73975c0
SDL_ANDROID_SHA=803fe14168ce74c638b16a1188d845e893cc52f934795af4cd934861907c3907
ANDROID_API=24

RAIZ=$(cd "$(dirname "$0")/.." && pwd)
TP=$RAIZ/third_party
DL=$TP/descargas
DEST=$TP/$OBJ
mkdir -p "$DL" "$DEST"

bajar() {   # url archivo sha256
    if [ ! -f "$DL/$2" ]; then
        curl -fL --retry 3 -o "$DL/$2.part" "$1"
        mv "$DL/$2.part" "$DL/$2"
    fi
    echo "$3  $DL/$2" | sha256sum -c --quiet -
}

ffmpeg_min() {   # carpeta de instalación, después opciones de configure propias del objetivo
    PRE=$1
    shift
    bajar "https://ffmpeg.org/releases/ffmpeg-$FF_V.tar.xz" "ffmpeg-$FF_V.tar.xz" "$FF_SHA"
    rm -rf "$PRE/ffmpeg-src"
    mkdir -p "$PRE/ffmpeg-src"
    tar -xJf "$DL/ffmpeg-$FF_V.tar.xz" -C "$PRE/ffmpeg-src" --strip-components=1
    (cd "$PRE/ffmpeg-src" && ./configure --prefix="$PRE" "$@" \
        --disable-everything --disable-programs --disable-doc --disable-network --disable-autodetect \
        --disable-debug --enable-static --disable-shared --enable-pic \
        --disable-avdevice --disable-avfilter --disable-swscale \
        --enable-avformat --enable-avcodec --enable-swresample \
        --enable-decoder=hca,wmv3,wmapro,vorbis,opus,flac,mp3,mp3float,aac,pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le,pcm_u8 \
        --enable-demuxer=hca,asf,ogg,flac,mp3,wav,aac \
        --enable-parser=flac,vorbis,opus,mpegaudio,aac \
        --enable-protocol=file \
        && make -j"$J" && make install)
    rm -rf "$PRE/ffmpeg-src"
}

case "$OBJ" in
win64)
    bajar "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_V/SDL3-devel-$SDL_V-mingw.tar.gz" \
        "SDL3-devel-$SDL_V-mingw.tar.gz" "$SDL_MINGW_SHA"
    rm -rf "$DEST/sdl"
    mkdir -p "$DEST/sdl"
    tar -xzf "$DL/SDL3-devel-$SDL_V-mingw.tar.gz" -C "$DEST/sdl" --strip-components=1
    ffmpeg_min "$DEST" --target-os=mingw32 --arch=x86_64 --cross-prefix=x86_64-w64-mingw32-
    ;;
android)
    : "${ANDROID_NDK_HOME:?definí ANDROID_NDK_HOME (tools/local.sh.example)}"
    TC=$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin
    bajar "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_V/SDL3-devel-$SDL_V-android.zip" \
        "SDL3-devel-$SDL_V-android.zip" "$SDL_ANDROID_SHA"
    rm -rf "$DEST/sdl"
    mkdir -p "$DEST/sdl"
    # el .aar trae las cabeceras, libSDL3.so por ABI y las clases Java (SDLActivity)
    bsdtar -xOf "$DL/SDL3-devel-$SDL_V-android.zip" "SDL3-$SDL_V.aar" > "$DEST/sdl/SDL3.aar"
    (cd "$DEST/sdl" && bsdtar -xf SDL3.aar classes.jar prefab && rm SDL3.aar)
    for abi in arm64-v8a x86_64; do
        case $abi in
        arm64-v8a) arch=aarch64; tri=aarch64-linux-android ;;
        x86_64) arch=x86_64; tri=x86_64-linux-android ;;
        esac
        ffmpeg_min "$DEST/$abi" --target-os=android --arch=$arch --enable-cross-compile \
            --cc="$TC/$tri$ANDROID_API-clang" --cxx="$TC/$tri$ANDROID_API-clang++" \
            --ar="$TC/llvm-ar" --nm="$TC/llvm-nm" --ranlib="$TC/llvm-ranlib" --strip="$TC/llvm-strip"
    done
    ;;
web)
    command -v emcc >/dev/null || { echo "falta emcc (Emscripten)" >&2; exit 1; }
    # SDL3 viene como puerto de Emscripten (-sUSE_SDL=3); acá solo FFmpeg, sin ensamblador ni hilos
    ffmpeg_min "$DEST" --target-os=none --arch=x86_32 --enable-cross-compile --disable-asm --disable-inline-asm \
        --disable-pthreads --disable-w32threads --disable-os2threads --disable-runtime-cpudetect --disable-stripping \
        --cc=emcc --cxx=em++ --ar=emar --ranlib=emranlib --nm=emnm
    ;;
*)
    echo "objetivo desconocido: $OBJ" >&2
    exit 1
    ;;
esac
echo "listo: $DEST"
