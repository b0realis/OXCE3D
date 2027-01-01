#!/bin/sh
# Configure the Windows 10/11 x64 portable build from Linux. CMake stages
# SDL3.dll beside openxcom.exe and links the image and mixer add-ons into it.
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
B="$ROOT/build-win64"
[ -f "$B/deps/shims/alloca.h" ] || { echo "Run tools/windows/build_libs.sh first" >&2; exit 1; }
FLAGS="-ffile-prefix-map=$ROOT/="
# No package discovery from the Linux host. Keep the CRT in SDL3.dll too.
PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$B/deps/toolchain/x86_64-w64-mingw32/lib/pkgconfig" \
cmake -S "$ROOT" -B "$B" -DCMAKE_TOOLCHAIN_FILE="$ROOT/tools/windows/toolchain.cmake" \
	-DCMAKE_BUILD_TYPE=Release -DDEV_BUILD=OFF -DBUILD_PACKAGE=OFF \
	-DCMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE=ON \
	-DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS -I$B/deps/shims" \
	-DCMAKE_SHARED_LINKER_FLAGS=-static -DHAVE_GDWARF_4=OFF
