# Building OpenXcom3D

Clone [b0realis/OXCE3D](https://github.com/b0realis/OXCE3D) and run the commands below from the repository root. Game data is required only for play. Keep original game data, saves, third-party mods and build directories out of commits.

```sh
git clone https://github.com/b0realis/OXCE3D.git
cd OXCE3D
```

## SDL3 experiment

The `Oxce3D-SDL3` branch tests SDL3 as the desktop runtime. The engine calls SDL 1.2 through [sdl12-compat](https://github.com/libsdl-org/sdl12-compat). That library and our controller code both call [sdl2-compat](https://github.com/libsdl-org/sdl2-compat), which opens SDL3. The game still uses its existing CPU and OpenGL renderers. A native SDL3 port and the SDL GPU API are outside this experiment.

For a packaged build, select the runtime **before** building dependencies and keep the same setting through packaging. Run these commands in a fresh checkout.

```sh
git switch Oxce3D-SDL3
export OX3D_SDL3=1
```

Then follow the macOS steps below or the Linux, Steam Deck or Windows cross-build in the [workflow](.github/workflows/build.yml). CI enables the experiment for all four package targets. Direct CMake and Visual Studio builds keep their usual dependencies. For a control build set `OX3D_SDL3=0` in a separate clean checkout at the same commit. Both adapters have the same SDL2 library filename. Keep each package together and use separate test profiles copied from the same starting save.

For a side-by-side trial, extract the Windows or Deck ZIP or the Linux tarball into its own folder. Windows Setup upgrades the installed game and the AppImage shares the usual profile. On macOS, run the launcher from the extracted folder with a separate profile, for example `OPENXCOM3D_PROFILE="$HOME/OXCE3D-SDL3-test" ./Play-UFO.command`. Keep the test copy of your game data and mods in that profile.

The SDL3 build checks the [pinned sources](tools/sdl3.sh) by SHA-256. To see the loaded runtime on macOS or Linux, launch the executable with `SDL2COMPAT_DEBUG_LOGGING=1` and look for `talking to SDL3`. On Windows, check that the running game loads all three DLLs from its own `bin` folder. For comparisons use the same screen size, renderer, zoom, camera path and frame limit. Check mouse capture, palette changes, sound and controller input as well as frame times.

### First M4 comparison

The table gives median uncapped frames per second over six runs per build and view. A local benchmark linked the release engine objects, polled events, moved the camera and presented each frame in a 1920 × 1080 Cocoa window. Each run used 60 warm-up frames and 300 timed frames on the same 50 × 50 × 4 UFO crash site with 21 units, fire and smoke. Each of the six possible build orders ran once.

| View | OpenXcom3D 1.21 (`f568acf`) | OXCE3D SDL2 (`6364feb1e`) | OXCE3D SDL3 |
|---|---:|---:|---:|
| Classic ISO | 1,210.1 | 1,212.8 | 1,237.9 |
| 3DIso, GPU | 104.7 | 104.7 | 105.1 |
| First person, GPU | 120.6 | 120.1 | 120.3 |

The two OXCE3D columns use the same 8.7.2 executable with different runtime libraries. Both GPU views were within 0.4% of the SDL2 control. Terrain, unit and gameplay RNG checks matched across all 54 runs. These are rendering measurements for one scene on one Mac.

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

## Automated builds

Open [Actions → Build](https://github.com/b0realis/OXCE3D/actions/workflows/build.yml), choose a successful run for your branch and download an artifact. Unpack the Actions wrapper first. The package inside is the one to copy to the target machine. Use a fresh folder and supply your own original game data.

| Artifact | Package | Tested on |
| --- | --- | --- |
| `windows-release` | Windows x64 portable ZIP and per-user Setup (ZIP only for Juice) | Windows, with a separate native Visual Studio 2022 build |
| `macos-release` | Universal app ZIP, macOS 11 or later | Apple silicon and Intel under Rosetta |
| `linux-release` | Portable x86-64 tarball and AppImage | Rocky Linux 9, Ubuntu 22.04, Debian 12, Fedora and Arch |
| `steamdeck-release` | Zen 2 ZIP with `play-deck.sh` and Steam Input layouts | Arch Linux with a temporary Steam profile |

The [workflow](.github/workflows/build.yml) uses Release optimization (`-O3`) for the game. Windows and macOS also use link-time optimization. Linux and Deck keep separate object files so their math calls stay compatible with glibc 2.34. Only the Deck build targets Zen 2. Desktop packages keep their portable CPU baselines.

Each package must report the workflow commit at startup. The Deck check also verifies template installation, custom bindings and profile separation. Physical controls and frame rates still need a real Deck.

Branch pushes, pull requests and **Run workflow** build test artifacts for 30 days. Pushing a `v*` tag also prepares a draft release once all checks pass. Review the downloads before publishing. Rerunning a tag build adds only missing files to an existing release.

### Windows Setup

The Windows cross-build produces the portable ZIP first. In the same Linux checkout, install Python 3 and NSIS 3 (the `nsis` package on Ubuntu), then run

```sh
python3 tools/windows/make_setup.py release/*-windows-x86_64.zip
```

The installer packages the ZIP executable unchanged, excludes `user/` and adds `installed.flag` so both launchers resolve Windows Documents. The build generates the uninstaller’s file list from this package. The old uninstaller removes obsolete files during an upgrade. Only the installed program and shortcuts belong to Setup. [Profile and import behaviour](OpenXcom3D_manual.md#windows-10-and-11-64-bit).

The Windows CI runner exercises both packages on a clean account. It uses synthetic saves and empty game folders. Never run these CI scripts on a player’s Windows account. Juice branch and experimental tag builds publish only the portable ZIP for Windows to keep development profiles separate.

### Build the Deck ZIP locally

On x86-64 Linux, use the build dependencies from the Linux job and a full Git checkout. The build host must be able to run the Zen 2 binary for the smoke tests. The desktop and Deck builds share the portable libraries and use separate build folders.

```sh
sh tools/portable/build_libs.sh
sh tools/portable/configure.sh steamdeck
cmake --build build-steamdeck --parallel 4
sh tools/make_release.sh steamdeck
sh tools/ci/steamdeck_release_check.sh release/*-steamdeck-x86_64.zip
```

In Desktop Mode, extract the ZIP, add `play-deck.sh` as a non-Steam game and run it once with Proton disabled. Apply **OpenXcom3D - Deck** under **Controller settings → Templates**. See the [controller guide](docs/CONTROLLERS.md#steam-deck) for controls and alternative launchers.

## Verify a change

- Run `sh tools/ci/check_core.sh` on macOS or Linux for the standalone tests.
- After a Makefiles build, run `python3 tools/ci/check_iso_display.py build-dev` with your build directory. Use `--filters` to check the filter routes or `--presentation` to compare frames with a real OpenGL context.
- To build without the 3D module, configure a separate directory with `-DOXCE_FIRSTPERSON=OFF`. Shared engine fixes remain active.
- When reporting a rendering change, include the game or mod, view, renderer and a way to reproduce the issue. Leave original game files out of reports.

The [build workflow](.github/workflows/build.yml) also documents the portable Linux and cross-compiled Windows packages. Full Git history is required only to export the optional engine patch during packaging. A normal source build also works from a source archive.

## Upstream and contributions

The first engine import is based on `f0134ef8065799c7723953d64b565f7832bfd782`. The current upstream base is `b98e252dac417ffed339aa76c0c2211a26bfe962`. Use `git diff b98e252da HEAD -- src/Battlescape` to review tactical changes, or specify an individual file. For a standalone binary-safe diff, run `sh tools/engine_patch.sh > build-dev/openxcom3d.patch` after creating the output directory. This exports committed engine and mod changes. Run `sh tools/ci/check_export.sh` to verify it against the pinned base.

For a pull request, branch from the intended OXCE3D branch. In GitHub’s **compare across forks** view, check that the base repository is **b0realis/OXCE3D** and choose the matching branch. Commit source changes directly. Include a short explanation and the tests you ran.
