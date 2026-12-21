#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/../build/bo3z/linux"
mkdir -p "$out"
export EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1
gcc -O2 -c third_party/lz4/lz4.c -o "$out/lz4.o"
flags=(-std=c++20 -O2 -Wall -Wextra -Werror -isystem third_party -I native)
for src in zone draw scripts world walk solo retail; do
    g++ "${flags[@]}" -c native/"$src".cpp -o "$out/$src.o"
done
link=("$out"/{zone,draw,scripts,world,walk,solo,retail,lz4}.o -lz -lEGL -lGLESv2)
g++ "${flags[@]}" native/probe.cpp "${link[@]}" -o "$out/t7probe"
g++ "${flags[@]}" tests/steam.cpp "${link[@]}" -o "$out/steam-test"
python3 -B tests/device.py --host "$out/t7probe"
python3 -B tests/scripts.py "$out/steam-test"
g++ "${flags[@]}" tests/walk.cpp native/walk.cpp -o "$out/walk-test"
"$out/walk-test"
if (($#)); then
    "$out/steam-test" "$@" | tee "$out/desktop.log"
    if [[ -n "${BO3Z_QEMU:-}" ]]; then
        "$BO3Z_QEMU" "$out/../steam-arm64" "$@" > "$out/arm64.log"
        diff -u <(grep -E '^(scripts=|maps=|world=|[0-9]+ fastfile)' "$out/desktop.log") "$out/arm64.log"
        echo "ARM64 and desktop sample fingerprints and counts match"
    fi
fi
