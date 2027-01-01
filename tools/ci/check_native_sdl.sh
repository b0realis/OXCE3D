#!/bin/sh
# Usage after cmake --build BUILD on macOS or Linux: sh tools/ci/check_native_sdl.sh BUILD
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
build=$(cd "$1" && pwd)
cache_path() { sed -n "s|^$1:STATIC=||p" "$build/CMakeCache.txt"; }
sdl=$(cache_path SDL3_BINARY_DIR)
mixer=$(cache_path SDL3_mixer_BINARY_DIR)
temp=$(mktemp -d)
trap 'rm -f "$temp/audio-smoke" "$temp/input-smoke"; rmdir "$temp"' EXIT
"${CXX:-c++}" -std=c++17 -I"$root/src/Engine" \
    -I"$(cache_path SDL3_SOURCE_DIR)/include" -I"$(cache_path SDL3_mixer_SOURCE_DIR)/include" \
    "$root/tools/ci/native_audio_smoke.cpp" "$root/src/Engine/Audio.cpp" \
    "$mixer/libSDL3_mixer.a" -L"$sdl" -Wl,-rpath,"$sdl" -lSDL3 -o "$temp/audio-smoke"
SDL_AUDIO_DRIVER=dummy "$temp/audio-smoke"
"${CXX:-c++}" -std=c++17 -I"$root/src/Engine" -I"$(cache_path SDL3_SOURCE_DIR)/include" \
    "$root/tools/ci/native_input_smoke.cpp" -L"$sdl" -Wl,-rpath,"$sdl" -lSDL3 -o "$temp/input-smoke"
SDL_VIDEO_DRIVER=dummy "$temp/input-smoke"
