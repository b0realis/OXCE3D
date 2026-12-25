#!/usr/bin/env python3
"""Link the isometric presentation regression against an already built OXCE engine.

Usage: python3 tools/ci/check_iso_display.py build-m4-optimized
Requires a CMake Makefiles build, its engine objects, and the matching libraries.
No game data or save is needed. The default tests run without a window.
--filters tests the desktop filter matrix without a GPU. --presentation also
checks both rendered paths through a real SDL GL window (Xvfb with Mesa works).
"""
import os
from pathlib import Path
from link_smoke import link_smoke
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
def run(command, **kwargs):
    result = subprocess.run(command, **kwargs)
    if result.returncode:
        raise SystemExit(result.returncode)

build = Path(sys.argv[1]).resolve()
source = build.parent
work = build / "iso-display-test"
work.mkdir(exist_ok=True)
presentation = sys.argv[2:] in (["--presentation"], ["--filters"])
test = "presentation_smoke" if presentation else "iso_display_smoke"
binary, env = link_smoke(build, test, work)
if presentation:
    mode = "frame" if sys.argv[2] == "--presentation" else "filters"
    for route in ["direct", "readback"]:
        env.pop("OPENXCOM3D_GPU_DIRECT", None)
        if route == "readback":
            env["OPENXCOM3D_GPU_DIRECT"] = "0"
        env.update(OPENXCOM3D_SHOT="1:frame.bmp", SDL_AUDIODRIVER="dummy")
        with tempfile.TemporaryDirectory() as output:
            run([str(binary), route, mode, str(source / "bin")], env=env, cwd=output)
else:
    run([str(binary), str(root / "mod/OpenXcom3D/OpenXcom3D.rul"), str(source / "bin")], env=env)
