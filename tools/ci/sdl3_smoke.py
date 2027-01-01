"""Check the staged SDL3 runtime, built-in drivers and both presentation depths.

Run python3 tools/ci/sdl3_smoke.py BUILD/lib after building the game.
No game data, display, speakers or system SDL installation are needed.
"""
import ctypes as c
import os
from pathlib import Path
import sys

folder = Path(sys.argv[1]).resolve(strict=True)
mac = sys.platform == 'darwin'
os.environ['SDL_VIDEO_DRIVER'] = os.environ['SDL_AUDIO_DRIVER'] = 'dummy'
sdl = c.CDLL(str(folder / ('libSDL3.0.dylib' if mac else 'libSDL3.so.0')))
ptr, integer, boolean = c.c_void_p, c.c_int, c.c_bool


def bind(name, result, *args):
    function = getattr(sdl, 'SDL_' + name)
    function.argtypes, function.restype = args, result
    return function


def check(value):
    if not value:
        sys.exit(error().decode() or 'SDL operation failed')
    return value


error = bind('GetError', c.c_char_p)
version = bind('GetVersion', integer)()
if version // 1000000 != 3:
    sys.exit(f'Unexpected runtime {version}')
print(f'SDL {version//1000000}.{version//1000%1000}.{version%1000}')

for kind, expected in [('Video', {'cocoa'} if mac else {'x11', 'wayland'}),
                       ('Audio', {'coreaudio'} if mac else {'alsa', 'pulseaudio', 'pipewire'})]:
    driver = bind(f'Get{kind}Driver', c.c_char_p, integer)
    count = bind(f'GetNum{kind}Drivers', integer)()
    found = {driver(i).decode() for i in range(count)}
    print(kind, sorted(found))
    if not expected <= found:
        sys.exit(f'Missing drivers: {expected - found}')

# The game blits an indexed or a true-colour canvas to the same window.
# Verify the displayed colour, including the result of a palette change.
create_window = bind('CreateWindow', ptr, c.c_char_p, integer, integer, c.c_uint64)
create_surface = bind('CreateSurface', ptr, integer, integer, c.c_uint32)
palette = bind('CreateSurfacePalette', ptr, ptr)
set_colours = bind('SetPaletteColors', boolean, ptr, ptr, integer, integer)
fill = bind('FillSurfaceRect', boolean, ptr, ptr, c.c_uint32)
blit = bind('BlitSurface', boolean, ptr, ptr, ptr, ptr)
read = bind('ReadSurfacePixel', boolean, ptr, integer, integer, ptr, ptr, ptr, ptr)
present = bind('UpdateWindowSurface', boolean, ptr)
check(bind('Init', boolean, c.c_uint32)(0x20 | 0x10))  # SDL_INIT_VIDEO | SDL_INIT_AUDIO
try:
    window = check(create_window(b'SDL3 smoke test', 320, 200, 0))
    target = check(bind('GetWindowSurface', ptr, ptr)(window))
    for fmt in (0x13000801, 0x16362004):  # SDL_PIXELFORMAT_INDEX8, SDL_PIXELFORMAT_ARGB8888
        surface = check(create_surface(320, 200, fmt))
        try:
            indexed = fmt == 0x13000801
            colours = check(palette(surface)) if indexed else None
            for rgb in [(17, 103, 207), (202, 49, 8)]:
                if indexed:
                    check(set_colours(colours, (c.c_uint8 * 4)(*rgb, 255), 1, 1))
                    check(fill(surface, None, 1))
                else:
                    check(fill(surface, None, int.from_bytes(bytes((255, *rgb)), 'big')))
                check(blit(surface, None, target, None))
                check(present(window))
                pixel = [c.c_uint8() for _ in range(4)]
                check(read(target, 7, 13, *(c.byref(ch) for ch in pixel)))
                observed = tuple(ch.value for ch in pixel[:3])
                if observed != rgb:
                    sys.exit(f'{fmt:#x}: expected {rgb}, read {observed}')
        finally:
            bind('DestroySurface', None, ptr)(surface)
    bind('DestroyWindow', None, ptr)(window)
    print('Indexed and true-colour frames passed')
finally:
    bind('Quit', None)()
