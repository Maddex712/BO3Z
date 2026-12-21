#!/bin/bash
set -euo pipefail
if (( $#<1 || $#>2 )); then
    echo "Usage: bash tests/viewer.sh ZONE [CAPTURE_DIRECTORY | --smoke | --walk-test | --solo-test]" >&2
    exit 2
fi
zone=$(realpath "$1")
args=("$zone")
if [[ "${2:-}" == --smoke || "${2:-}" == --walk-test || "${2:-}" == --solo-test ]]; then
    args+=("$2")
elif (( $# == 2 )); then
    args+=("$(realpath -m "$2")")
    export EGL_PLATFORM=surfaceless SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1
fi
cd "$(dirname "$0")/.."
out="$PWD/../build/bo3z/linux"
mkdir -p "$out"
for file in tests/viewer.{cpp,sh} tests/{play,hud,sound}.h native/{zone,world,scene,walk,solo,actors,retail,scripts}.{cpp,h} third_party/bcdec.h third_party/lz4/lz4.{c,h}; do
    if [[ ! -x "$out/viewer" || "$file" -nt "$out/viewer" ]]; then
        gcc -O2 -c third_party/lz4/lz4.c -o "$out/view-lz4.o"
        g++ -std=c++20 -O2 -Wall -Wextra -Werror -isystem third_party -I native tests/viewer.cpp \
            native/{zone,world,scene,walk,solo,actors,retail,scripts}.cpp "$out/view-lz4.o" -lz -lSDL2 -lSDL2_mixer -lpng -lGLESv2 \
            $(pkg-config --cflags --libs freetype2) -o "$out/viewer"
        break
    fi
done
exec "$out/viewer" "${args[@]}"
