# Shared by the native SDL3 release builders and packaging checks.
SDL_SUFFIX=-SDL3
SDL_DYLIBS=libSDL3.0.dylib
SDL_DLLS=SDL3.dll
SDL_NOTICE="  SDL3 3.4.22           zlib licence        https://github.com/libsdl-org/SDL
  SDL3_image 3.4.10     zlib licence        https://github.com/libsdl-org/SDL_image
  SDL3_mixer 3.2.6      zlib licence        https://github.com/libsdl-org/SDL_mixer"

# CMake stages the licences next to the build output, also for local sources
# supplied through FETCHCONTENT_SOURCE_DIR_*.
copy_sdl_licenses() {
	for name in sdl3 sdl3_image sdl3_mixer; do
		[ -s "$1/licenses/$name.txt" ] || { echo "Missing $name licence under $1/licenses" >&2; return 1; }
	done
	mkdir -p "$2"
	cp "$1"/licenses/*.txt "$2/"
}
