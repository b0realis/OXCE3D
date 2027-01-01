#!/bin/sh
# Linux and Steam Deck ship their own native SDL3 library. The image and
# mixer codecs and libstdc++ link into the game. Only glibc 2.34, libgcc_s,
# and the local OpenGL driver are required at launch.
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
P="$ROOT/tools/portable"
FLAGS="-ffile-prefix-map=$ROOT/="
case ${1-linux} in
	linux) B="$ROOT/build" ;;
	steamdeck)
		B="$ROOT/build-steamdeck"
		# Both Deck models use Zen 2. Keep desktop floating-point rounding.
		FLAGS="$FLAGS -march=znver2 -mtune=znver2 -ffp-contract=off" ;;
	*) echo "usage: $0 [linux|steamdeck]" >&2; exit 1 ;;
esac
mkdir -p "$B/portable"
# An older build symlinked this directory to the SDL 1.2 staging prefix.
if [ -L "$B/lib" ]; then
	echo "Use a clean build directory for the native SDL3 release ($B/lib is a symlink)" >&2
	exit 1
fi

# Bind libm to its portable symbols. Keep C feature macros local to each
# SDL source and supply the newer glibc spellings in both final binaries.
COMPAT="$B/portable/glibc_compat.o"
cc -O2 -fPIC -include "$P/glibc_compat.h" -c "$P/glibc_compat.c" -o "$COMPAT"
# GCC LTO can separate calls from their .symver directives. SDL also needs
# its older string and _np spawn fallbacks when building on a newer host.
cmake -S "$ROOT" -B "$B" -DCMAKE_BUILD_TYPE=Release -DDEV_BUILD=OFF -DBUILD_PACKAGE=OFF \
	-DCMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE=OFF -DCMAKE_SKIP_RPATH=ON \
	-DCMAKE_C_FLAGS="$FLAGS -include $P/glibc_pins.h -fno-tree-vectorize" \
	-DCMAKE_CXX_FLAGS="$FLAGS -include $P/glibc_compat.h" \
	-DLIBC_HAS_STRLCPY=0 -DLIBC_HAS_STRLCAT=0 -DLIBC_HAS_WCSLCPY=0 -DLIBC_HAS_WCSLCAT=0 \
	-DLIBC_HAS_WCSTOL=0 -DHAVE_POSIX_SPAWN_FILE_ACTIONS_ADDCHDIR=0 \
	-DCMAKE_SHARED_LINKER_FLAGS="$COMPAT" \
	-DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ $COMPAT -Wl,--disable-new-dtags -Wl,-rpath,'\$ORIGIN/../lib'"
