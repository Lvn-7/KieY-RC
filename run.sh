#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
for program in cmake ffmpeg ffprobe; do
    if ! command -v "$program" >/dev/null; then
        echo "缺少 $program，请先按 README.md 安装依赖。" >&2
        exit 1
    fi
done
# Keep build products and CMake's machine-specific paths outside a checkout.
key=$(printf '%s' "$root" | cksum | cut -d' ' -f1)
build="${XDG_CACHE_HOME:-$HOME/.cache}/KieY-RC/build-$key"
if [ ! -f "$build/CMakeCache.txt" ]; then
    cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
fi
cmake --build "$build" --parallel "${JOBS:-4}"
exec "$build/kiey-rc" "$@"
