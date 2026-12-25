"""Link a native regression with the engine objects from a CMake Makefiles build."""
from pathlib import Path
import os
import shlex
import subprocess
import sys


def link_smoke(build, test, work, extra=()):
    root = Path(__file__).resolve().parents[2]
    make = build / "src/CMakeFiles/openxcom.dir"
    link = shlex.split((make / "link.txt").read_text())
    flags = {k: shlex.split(v) for line in (make / "flags.make").read_text().splitlines()
             if " = " in line for k, v in [line.split(" = ", 1)]}
    obj, binary = work / (test + ".o"), work / test
    subprocess.run([link[0], *flags["CXX_FLAGS"], *flags["CXX_INCLUDES"], *extra,
                    "-I", str(root / "src"), "-c", str(root / "tools/ci" / (test + ".cpp")),
                    "-o", str(obj)], check=True)
    link[link.index("-o") + 1] = str(binary)
    command = [arg for arg in link if not arg.endswith(("/main.cpp.o", "/apple/SDLMain.m.o", "-lSDLmain"))]
    subprocess.run([*command, str(obj)], cwd=build / "src", check=True)
    env = dict(os.environ)
    prefix = build / "deps/prefix/lib"
    if sys.platform == "darwin":
        env["DYLD_LIBRARY_PATH"] = str(prefix)
    else:
        env["LD_LIBRARY_PATH"] = str(build / "lib") + os.pathsep + str(prefix)
    return binary, env
