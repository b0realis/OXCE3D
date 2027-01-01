"""Exercise the actual SDL 1.2 -> SDL2 -> SDL3 chain without any game data.

Run this in a fresh process. On Linux set LD_LIBRARY_PATH to the library
directory before starting Python. macOS loads the libraries beside each other.
"""
import ctypes as c
import os
from pathlib import Path
import sys

folder = Path(sys.argv[1]).resolve(strict=True)
mac = sys.platform == 'darwin'
for name in ('VIDEO', 'AUDIO'):
    os.environ[f'SDL_{name}DRIVER'] = os.environ[f'SDL_{name}_DRIVER'] = 'dummy'

# Open only the ABI the game links. NOLOAD fails if either adapter found a
# system library instead. Loading SDL3 ourselves would mask that failure.
sdl = c.CDLL(str(folder / ('libSDL-1.2.0.dylib' if mac else 'libSDL-1.2.so.0')))
sdl.SDL_GetError.restype = c.c_char_p
sdl.SDL_SetVideoMode.restype = c.c_void_p
sdl.SDL_Flip.argtypes = [c.c_void_p]
sdl.SDL_SetColors.argtypes = [c.c_void_p, c.c_void_p, c.c_int, c.c_int]
if sdl.SDL_Init(0x20 | 0x10) < 0:  # video and audio
    sys.exit(sdl.SDL_GetError())
try:
    shim = c.CDLL(str(folder / ('libSDL2-2.0.0.dylib' if mac else 'libSDL2-2.0.so.0')), os.RTLD_NOLOAD)
    runtime = c.CDLL(str(folder / ('libSDL3.dylib' if mac else 'libSDL3.so.0')), os.RTLD_NOLOAD)
    version = runtime.SDL_GetVersion()
    if version // 1000000 != 3:
        sys.exit(f'Unexpected runtime {version}')
    print(f'SDL {version//1000000}.{version//1000%1000}.{version%1000} loaded through both adapters')

    for kind, expected in [('Video', {'cocoa'} if mac else {'x11', 'wayland'}),
                           ('Audio', {'coreaudio'} if mac else {'alsa', 'pulseaudio', 'pipewire'})]:
        driver = getattr(runtime, f'SDL_Get{kind}Driver')
        driver.restype = c.c_char_p
        count = getattr(runtime, f'SDL_GetNum{kind}Drivers')()
        found = {driver(i).decode() for i in range(count)}
        print(kind, sorted(found))
        if not expected <= found:
            sys.exit(f'Missing drivers: {expected - found}')

    # Exercise a palette change and a second mode, both used by the game.
    for depth in (8, 32):
        surface = sdl.SDL_SetVideoMode(320, 200, depth, 0)
        if not surface:
            sys.exit(sdl.SDL_GetError())
        if depth == 8 and not sdl.SDL_SetColors(surface, c.byref(c.c_uint32(255)), 1, 1):
            sys.exit('Failed to install palette')
        if sdl.SDL_Flip(surface) < 0:
            sys.exit(sdl.SDL_GetError())
finally:
    sdl.SDL_Quit()
