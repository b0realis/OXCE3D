# Sourced by the platform builders and packagers. Keep SDL2 available for
# comparisons. Only the runtime changes, including for the controller bridge.
: "${OX3D_SDL3:=0}"
case "$OX3D_SDL3" in
    0)
        SDL_SUFFIX=""
        SDL3_SOURCES=""
        SDL_LICENSES="SDL2/LICENSE.txt"
        SDL_NOTICE="  SDL2 2.32.10          zlib licence        https://github.com/libsdl-org/SDL"
        ;;
    1)
        SDL_SUFFIX="-SDL3"
        SDL3_SOURCES="
SDL3 SDL3-3.4.22.tar.gz https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz 60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
sdl2-compat sdl2-compat-2.32.76.tar.gz https://github.com/libsdl-org/sdl2-compat/releases/download/release-2.32.76/sdl2-compat-2.32.76.tar.gz 36494b2094f0db24abdc8881c00ac584dc2e2b610d32cb2ffcd6aeac61eea936"
        SDL_LICENSES="SDL3/LICENSE.txt sdl2-compat/LICENSE.txt"
        SDL_NOTICE="  SDL3 3.4.22           zlib licence        https://github.com/libsdl-org/SDL
  sdl2-compat 2.32.76   zlib licence        https://github.com/libsdl-org/sdl2-compat"
        ;;
    *) echo "OX3D_SDL3 must be 0 or 1" >&2; exit 1 ;;
esac

# On macOS sdl2-compat opens @loader_path/libSDL3.dylib (unversioned).
SDL_DYLIBS="libSDL-1.2.0.dylib libSDL2-2.0.0.dylib"
SDL_DLLS="SDL.dll SDL2.dll"
if [ "$OX3D_SDL3" = 1 ]; then
    SDL_DYLIBS="$SDL_DYLIBS libSDL3.dylib"
    SDL_DLLS="$SDL_DLLS SDL3.dll"
fi

# Reuse each platform's verified unpacker, toolchain and installation prefix.
# sdl2-compat uses the SDL3 headers at build time and opens the library at run time.
build_sdl3() {
    for project in SDL3 sdl2-compat; do
        echo "$project"
        unpack "$project"
        if [ "$project" = SDL3 ]; then
            cmake_configure -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF \
                -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF "$@" -B build
        else
            cmake_configure -DSDL2COMPAT_TESTS=OFF -DSDL3_DIR="$PREFIX/lib/cmake/SDL3" -B build
        fi
        cmake --build build -j "$JOBS" > /dev/null
        cmake --install build > /dev/null
    done
}

# Both implementations install the same SDL2 library name. Reject a mixed
# prefix or a different selection at package time, before replacing any ZIP.
check_sdl_prefix() {
    pc="$1/lib/pkgconfig"
    if [ "$OX3D_SDL3" = 1 ]; then
        [ -f "$pc/sdl2-compat.pc" ] && [ -f "$pc/sdl3.pc" ] && [ ! -f "$pc/sdl2.pc" ] && return 0
    else
        [ ! -f "$pc/sdl2-compat.pc" ] && [ -f "$pc/sdl2.pc" ] && return 0
    fi
    echo "Rebuild dependencies in a clean prefix with OX3D_SDL3=$OX3D_SDL3: $1" >&2
    exit 1
}
