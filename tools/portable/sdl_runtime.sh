# Shared by the packager, ABI guard and Linux/Deck launch checks.
SDL_LIBS="libSDL-1.2.so.0 libSDL2-2.0.so.0 libSDL_image-1.2.so.0 libSDL_mixer-1.2.so.0"
if [ "${OX3D_SDL3:-0}" = 1 ]; then
	SDL_LIBS="$SDL_LIBS libSDL3.so.0"
fi

# The compatibility layers use dlopen, so ldd alone cannot tell whether
# a missing library silently fell back to the one on the build machine.
check_sdl_runtime() (
	trace=$(mktemp) || exit 1
	trap 'rm -f "$trace"' EXIT
	LD_DEBUG=libs LD_BIND_NOW=1 "$@" -version 2>"$trace" || { tail "$trace"; exit 1; }
	for lib in $SDL_LIBS; do
		grep -F 'calling init: ' "$trace" | grep -qF "/bin/../lib/$lib" || {
			echo "Missing bundled $lib in loader trace" >&2
			grep 'calling init: .*libSDL' "$trace" >&2
			exit 1
		}
	done
)
