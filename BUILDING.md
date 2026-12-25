# Building OpenXcom3D

Clone [b0realis/OXCE3D](https://github.com/b0realis/OXCE3D) and run the commands below from the repository root. Game data is required only for play. Keep original game data, saves, third-party mods and build directories out of commits.

```sh
git clone https://github.com/b0realis/OXCE3D.git
cd OXCE3D
```

## Visual Studio 2022

1. Install the **Desktop development with C++** workload with MSVC, the Windows SDK and CMake tools. The repository includes OXCE’s x64 SDL development libraries in `deps`.
2. Run `cmake --preset vs2022` and open **build-vs2022/OpenXcom.sln**. The generated solution includes the 3D sources. The legacy 2010 project under `src` predates them.
3. Before the first build, put your game data in `build-vs2022/user/UFO` or `build-vs2022/user/TFTD`. The folder should contain `GEODATA`, `GEOGRAPH`, `MAPS` and `UFOGRAPH` directly. Directory junctions also work.
4. Choose **RelWithDebInfo** and press **F5**. The startup target is `openxcom`. Building refreshes the 3D mod in the test profile and writes initial options only once. UFO is selected if both games are present. Use the Mods menu to change games.

From the command line, use `cmake --build --preset relwithdebinfo --parallel 4`. The other presets are `debug` and `release`. Reconfigure after changes to the build files. The generated solution keeps its runtime files and user profile separate from installed copies.

## Linux

For an installed game on Linux, `python3 install.py --check` lists missing packages. Then run `python3 install.py --from-source`. For a self-contained installation, add `--portable` and select an empty directory outside this tree. The installer builds your current edits and leaves Git alone.

For a development build on Debian or Ubuntu, install the prerequisites and build with Make.

```sh
sudo apt install build-essential cmake pkg-config python3 libsdl1.2-dev libsdl-image1.2-dev libsdl-mixer1.2-dev libsdl-gfx1.2-dev zlib1g-dev libgl-dev libglu1-mesa-dev
cmake -S . -B build-dev -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DDEV_BUILD=OFF -DBUILD_PACKAGE=OFF
cmake --build build-dev --parallel 4
build-dev/bin/openxcom -version
```

For a private test profile, copy `mod/OpenXcom3D` into `build-dev/user/mods/` and link your UFO or TFTD data into `build-dev/user/`. Start the executable with `-data build-dev/bin/ -user build-dev/user/ -cfg build-dev/user/` and enable OpenXcom3D in Mods.

## macOS

Install Xcode command line tools, CMake and pkg-config. The release scripts download the pinned library sources, verify their checksums and build the dependencies locally. They use the engine in this checkout.

```sh
sh tools/macos/build_libs.sh
sh tools/macos/configure.sh
cmake --build build-macos --parallel 4
sh tools/make_release_macos.sh
```

The universal app appears in `release/`. For a local Apple silicon build on M4 or newer, run `OX3D_TARGET=apple-m4 sh tools/macos/build_libs.sh` followed by `OX3D_TARGET=apple-m4 sh tools/macos/build_apple_silicon.sh`.

## Verify a change

- Run `sh tools/ci/check_core.sh` on macOS or Linux for the standalone tests.
- After a Makefiles build, run `python3 tools/ci/check_iso_display.py build-dev` with your build directory. Use `--filters` to check the filter routes or `--presentation` to compare frames with a real OpenGL context.
- To build without the 3D module, configure a separate directory with `-DOXCE_FIRSTPERSON=OFF`. Shared engine fixes remain active.
- When reporting a rendering change, include the game or mod, view, renderer and a way to reproduce the issue. Leave original game files out of reports.

The [build workflow](.github/workflows/build.yml) also documents the portable Linux and cross-compiled Windows packages. Full Git history is required only to export the optional engine patch during packaging. A normal source build also works from a source archive.

## Upstream and contributions

The first engine import is based on `f0134ef8065799c7723953d64b565f7832bfd782`. The current upstream base is `b98e252dac417ffed339aa76c0c2211a26bfe962`. Use `git diff b98e252da HEAD -- src/Battlescape` to review tactical changes, or specify an individual file. For a standalone binary-safe diff, run `sh tools/engine_patch.sh > build-dev/openxcom3d.patch` after creating the output directory. This exports committed engine and mod changes. Run `sh tools/ci/check_export.sh` to verify it against the pinned base.

For a pull request, branch from the intended OXCE3D branch. In GitHub’s **compare across forks** view, check that the base repository is **b0realis/OXCE3D** and choose the matching branch. Commit source changes directly. Include a short explanation and the tests you ran.
