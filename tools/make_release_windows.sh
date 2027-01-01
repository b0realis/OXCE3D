#!/bin/sh
# Packages release/OpenXcom3D-<version>-windows-x86_64/ and its .zip from the Windows build in
# build-win64 (tools/windows: build_libs.sh, configure.sh, then make -j8 there), its
# SDL3 runtime, the mod, the docs, play.bat and openxcom3d.patch. It runs as it is on 64-bit
# Windows 10 and 11: only the original games' data is needed.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/sdl3.sh"
# the version: the mod's (mod/OpenXcom3D/metadata.yml)
VERSION=$(sed -n 's/^version: *//p' "$ROOT/mod/OpenXcom3D/metadata.yml")
[ -n "$VERSION" ] || { echo "no mod/OpenXcom3D/metadata.yml"; exit 1; }
NAME=OpenXcom3D-$VERSION$SDL_SUFFIX-windows-x86_64
R="$ROOT/release/$NAME"
B="$ROOT/build-win64/bin"
D="$ROOT/build-win64/deps"
T="$D/toolchain/bin/x86_64-w64-mingw32"
[ -f "$B/openxcom.exe" ] || { echo "build build-win64 first (see tools/windows/configure.sh)"; exit 1; }
# this script only packages the build: a source file newer than the program means it wasn't
# rebuilt (an old engine version refuses the new mod, and every game check under Wine dies)
NEWER=$(find "$ROOT/src" -newer "$B/openxcom.exe" -type f \( -name '*.cpp' -o -name '*.h' \) | head -1)
[ -z "$NEWER" ] || { echo "build-win64 is older than the source ($NEWER): run make -C build-win64 -j8 first"; exit 1; }
sh "$ROOT/tools/windows/check.sh" "$B/openxcom.exe" "$B" || { echo "set up the Windows build with tools/windows/build_libs.sh and configure.sh"; exit 1; }
rm -rf "$R"
mkdir -p "$R/bin" "$R/data" "$R/user/mods" "$R/licenses"
mkdir -p "$R/docs"
cp "$ROOT/docs/CONTROLLERS.md" "$R/docs/"
# without their symbol tables (the crash log reads the exported names, which stay)
"$T-strip" -o "$R/bin/openxcom.exe" "$B/openxcom.exe"
for dll in $SDL_DLLS; do
	"$T-strip" --strip-unneeded -o "$R/bin/$dll" "$B/$dll"
done
# the libraries' licences (all allow this; the game itself is GPL 3, see LICENSE in the source),
# and the compiler's runtime linked into the game (LLVM's libc++, libunwind and compiler-rt, and
# MinGW-w64's start-up code)
copy_sdl_licenses "$ROOT/build-win64" "$R/licenses"
cp "$D/toolchain/LICENSE.TXT" "$R/licenses/llvm-LICENSE.txt"
cp "$D/toolchain/x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64-runtime.txt" "$R/licenses/mingw-w64-runtime-COPYING.txt"
cat > "$R/licenses/README.txt" <<TXT
The game ships SDL3.dll and links SDL3_image and SDL3_mixer into openxcom.exe.
The versions and source checksums are in cmake/NativeSDL.cmake.

$SDL_NOTICE

The compiler's runtime, linked into bin\openxcom.exe (llvm-mingw 20260922, LLVM 23.1.2,
https://github.com/mstorsjo/llvm-mingw):

  libc++, libunwind, compiler-rt   Apache 2.0 with LLVM exceptions   llvm-LICENSE.txt
  MinGW-w64 runtime                 its own permissive licences       mingw-w64-runtime-COPYING.txt
TXT
cp -r "$B/common" "$B/standard" "$R/data/"
cp -r "$ROOT/mod/OpenXcom3D" "$R/data/standard/OpenXcom3D"
# the starter and the short read-me, with Windows line ends (cmd misreads a batch file without
# them); play.bat writes the starting options the first time
sed 's/$/\r/' "$ROOT/tools/windows/Play-TWoTS.bat" > "$R/Play-TWoTS.bat"
sed 's/$/\r/' "$ROOT/tools/windows/play.bat" > "$R/play.bat"
sed 's/$/\r/' "$ROOT/tools/windows/README-Windows.txt" > "$R/README-Windows.txt"
cp "$ROOT/README.md" "$ROOT/OpenXcom3D_manual.md" "$R/"
# the logo: its picture, and its icon (bin\openxcom.exe carries it too) for a shortcut to play.bat
cp "$ROOT/docs/logo/openxcom3d_logo.png" "$R/openxcom3d_logo.png"
cp "$ROOT/res/windows/openxcom.ico" "$R/openxcom3d.ico"
sh "$ROOT/tools/engine_patch.sh" > "$R/openxcom3d.patch"
cp "$ROOT/LICENSE.txt" "$R/LICENSE.txt"
# the zip, without this machine's user and group ids (-X)
rm -f "$ROOT/release/$NAME.zip"
(cd "$ROOT/release" && zip -r -X -q -9 "$NAME.zip" "$NAME")
echo "release: $R ($(du -sh "$R" | cut -f1)), zip: $ROOT/release/$NAME.zip ($(du -sh "$ROOT/release/$NAME.zip" | cut -f1))"
