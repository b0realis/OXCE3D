#!/bin/sh
# Native SDL3 and both add-ons now build as CMake targets. The Windows
# cross-build needs only the LLVM-MinGW compiler and its Windows SDK.
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
D="$ROOT/build-win64/deps"
SRC="$D/src"
TC="$D/toolchain"
HOST=x86_64-w64-mingw32
mkdir -p "$SRC" "$D/shims"

# The compiler: llvm-mingw 20260922 (LLVM 23.1.2), its build for Linux x86-64 with the UCRT
TC_FILE=llvm-mingw-20260922-ucrt-ubuntu-22.04-x86_64.tar.xz
TC_URL=https://github.com/mstorsjo/llvm-mingw/releases/download/20260922/$TC_FILE
TC_SUM=bb7bb7654b33d5aa8712acb837c963b2e0c56352560c76105270a3268c665c21
if [ ! -x "$TC/bin/$HOST-clang" ]; then
	if [ ! -f "$SRC/$TC_FILE" ]; then
		curl -sSfL --retry 5 --retry-all-errors -o "$SRC/$TC_FILE.part" "$TC_URL"
		mv "$SRC/$TC_FILE.part" "$SRC/$TC_FILE"
	fi
	echo "$TC_SUM  $SRC/$TC_FILE" | sha256sum -c --quiet - || { echo "$TC_FILE: wrong SHA-256"; exit 1; }
	mkdir -p "$TC"
	tar xJf "$SRC/$TC_FILE" -C "$TC" --strip-components=1
fi

# rapidyaml asks for alloca.h on Clang. MinGW declares alloca in malloc.h.
echo '#include <malloc.h>' > "$D/shims/alloca.h"
"$TC/bin/$HOST-clang" --version
