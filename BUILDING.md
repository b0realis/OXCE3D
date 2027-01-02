# Building OpenXcom3D

Clone [b0realis/OXCE3D](https://github.com/b0realis/OXCE3D) and run the commands below from the repository root. Game data is required only for play. Keep original game data, saves, third-party mods and build directories out of commits.

```sh
git clone https://github.com/b0realis/OXCE3D.git
cd OXCE3D
```

## SDL3 experiment

Switch to the experimental branch with `git switch Oxce3D-SDL3`. Use a fresh build directory. This is a desktop port. The separate Android/Quest wrapper is outside this experiment.

The game calls SDL3 directly. [NativeSDL.cmake](cmake/NativeSDL.cmake) pins and checks the three source archives at configure time. The executable loads one shared SDL3 library. SDL3_image and SDL3_mixer link statically with built-in codecs. For an offline build, set `FETCHCONTENT_SOURCE_DIR_SDL3`, `FETCHCONTENT_SOURCE_DIR_SDL3_IMAGE` and `FETCHCONTENT_SOURCE_DIR_SDL3_MIXER` to the corresponding unpacked source directories. MIDI requires a TiMidity configuration and instrument bank.

For a separate test profile, copy your data, mods and saves into a temporary directory. Launch with `-user /path/to/profile/ -cfg /path/to/profile/`. The usual launchers can share your existing profile. Use the portable Windows ZIP for comparisons because Setup updates the installed game. The options reader translates existing numeric key bindings and saves shared keys in the original numbering. Keep a backup before trying the experiment.

To verify the runtime, run `python3 tools/ci/sdl3_smoke.py build-macos/lib` or substitute your Linux build's lib directory. On macOS, `otool -L build-macos/bin/openxcom` should list only one SDL library, `@rpath/libSDL3.0.dylib`. For linked tests, run `sh tools/ci/check_native_sdl.sh build-macos` and `python3 tools/ci/check_iso_display.py build-macos --filters`. Use `--presentation` on a Mac with hardware OpenGL. The [workflow](.github/workflows/build.yml) also builds Linux, Steam Deck, Windows and the universal macOS app.

See the [Apple M4 comparison](docs/SDL3-M4.md) for the original three-way benchmark and the [phase 3 stability results](docs/SDL3-M4.md#phase-3-stability-on-mac) for repeated resizes, movie playback, controllers and frame times.

## Visual Studio 2022

1. Install the **Desktop development with C++** workload with MSVC, the Windows SDK and CMake tools. CMake builds the native SDL libraries alongside the game.
2. Run `cmake --preset vs2022` and open **build-vs2022/OpenXcom.sln**. The generated solution includes the 3D sources. The legacy 2010 project under `src` predates them.
3. Before the first build, put your game data in `build-vs2022/user/UFO` or `build-vs2022/user/TFTD`. The folder should contain `GEODATA`, `GEOGRAPH`, `MAPS` and `UFOGRAPH` directly. Directory junctions also work.
4. Choose **RelWithDebInfo** and press **F5**. The startup target is `openxcom`. Building refreshes the 3D mod in the test profile and writes initial options only once. UFO is selected if both games are present. Use the Mods menu to change games.

From the command line, use `cmake --build --preset relwithdebinfo --parallel 4`. The other presets are `debug` and `release`. Reconfigure after changes to the build files. The generated solution keeps its runtime files and user profile separate from installed copies.

## Linux

For an installed game on Linux, `python3 install.py --check` lists missing packages. Then run `python3 install.py --from-source`. For a self-contained installation, add `--portable` and select an empty directory outside this tree. The installer builds your current edits and leaves Git alone.

For a development build on Debian or Ubuntu, install the prerequisites and build with Make.

```sh
sudo apt install build-essential cmake pkg-config python3 libx11-dev libxext-dev libxcursor-dev libxfixes-dev libxi-dev libxrandr-dev libxss-dev libxtst-dev libasound2-dev libpulse-dev libudev-dev libwayland-dev libxkbcommon-dev libegl-dev wayland-protocols zlib1g-dev libgl-dev libglu1-mesa-dev
cmake -S . -B build-dev -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DDEV_BUILD=OFF -DBUILD_PACKAGE=OFF
cmake --build build-dev --parallel 4
build-dev/bin/openxcom -version
```

For a private test profile, copy `mod/OpenXcom3D` into `build-dev/user/mods/` and link your UFO or TFTD data into `build-dev/user/`. Start the executable with `-data build-dev/bin/ -user build-dev/user/ -cfg build-dev/user/` and enable OpenXcom3D in Mods.

## macOS

Install Xcode command line tools, CMake and pkg-config. The release scripts download the pinned library sources, verify their checksums and build the dependencies locally. They use the engine in this checkout.

```sh
sh tools/macos/configure.sh
cmake --build build-macos --parallel 4
sh tools/make_release_macos.sh
```

The universal app appears in `release/`. For a local Apple silicon build on M4 or newer, run `OX3D_TARGET=apple-m4 sh tools/macos/build_apple_silicon.sh`.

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
- After a Makefiles build, run `python3 tools/ci/check_iso_display.py build-dev` with your build directory. Use `--filters` to check the filter routes or `--presentation` to compare frames with a real OpenGL context. On hardware with direct GPU presentation, `--lifecycle` checks that the renderer survives resizing and reconnects after switching windows.
- To build without the 3D module, configure a separate directory with `-DOXCE_FIRSTPERSON=OFF`. Shared engine fixes remain active.
- When reporting a rendering change, include the game or mod, view, renderer and a way to reproduce the issue. Leave original game files out of reports.

The [build workflow](.github/workflows/build.yml) also documents the portable Linux and cross-compiled Windows packages. Full Git history is required only to export the optional engine patch during packaging. A normal source build also works from a source archive.

## Upstream and contributions

The first engine import is based on `f0134ef8065799c7723953d64b565f7832bfd782`. The current upstream base is `b98e252dac417ffed339aa76c0c2211a26bfe962`. Use `git diff b98e252da HEAD -- src/Battlescape` to review tactical changes, or specify an individual file. For a standalone binary-safe diff, run `sh tools/engine_patch.sh > build-dev/openxcom3d.patch` after creating the output directory. This exports committed engine and mod changes. Run `sh tools/ci/check_export.sh` to verify it against the pinned base.

For a pull request, branch from the intended OXCE3D branch. In GitHub’s **compare across forks** view, check that the base repository is **b0realis/OXCE3D** and choose the matching branch. Commit source changes directly. Include a short explanation and the tests you ran.
