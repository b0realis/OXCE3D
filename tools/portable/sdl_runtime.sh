# Shared by the packager, ABI guard and Linux/Deck launch checks.
SDL_LIBS=libSDL3.so.0

# Check where the loader actually found SDL3. A system copy must never
# mask a missing packaged runtime, including inside the AppImage.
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
