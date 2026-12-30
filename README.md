<p align="center"><img src="docs/logo/openxcom3d_logo.png" width="240" alt="OpenXcom3D"></p>

# OpenXcom3D

**Oxce3D** is the official short name for OpenXcom3D. Look for **OpenXcom3D** in the Mods menu, downloads and profile folders.

*A humble attempt at a wish from young days: to stand on the battlescape of* UFO: Enemy Unknown *and look around through a soldier's eyes.*

![Night, through a soldier's eyes](docs/screenshots/night.png)

*My first OpenXcom3D screenshot. No armour, a rifle and a 40% snap shot.*

**This is the development repository for OpenXcom3D 1.21.** It contains the complete OpenXcom Extended engine, 3D renderer, controls and mod in one checkout. You can play the original isometric battlescape, switch to a rotating 3D map or look through a soldier’s eyes in the same battle.

**[Juice Experimental 2](https://github.com/b0realis/OXCE3D/releases/tag/v1.21-juice-experimental.2)** brings [Mumble’s two blast options](docs/JUICE.md#explosions-and-armour) to all three views. For one hit per body and direct rockets that respect frontal armour, select **Unit** and **Yes** under **Options → Advanced → OXCE → Battlescape**. The defaults keep the previous behaviour.

[Download the stable game](https://github.com/b0realis/OpenXcom3D/releases/latest) · [1.21 release notes](https://github.com/b0realis/OpenXcom3D/releases/tag/v1.21) · [Play guide](https://b0realis.github.io/OpenXcom3D/play.html) · [Manual](OpenXcom3D_manual.md) · [Report a problem](https://github.com/b0realis/OpenXcom3D/issues)

You need your own copy of UFO: Enemy Unknown or X-COM: Terror from the Deep to play. Unpack archives into an empty folder.

**Windows.** Run `Setup.exe` when available for a persistent profile in `Documents\OpenXcom3D`. Use Start → OpenXcom3D → Open Mods Folder. Setup can import saves and third-party mods from a previous portable folder. For an independent copy, extract the Windows ZIP and run `play.bat`. Its profile stays in `user` beside the launcher. Juice experimental downloads stay portable. [Installation and migration](OpenXcom3D_manual.md#windows-10-and-11-64-bit)

For a new profile, transfer campaign saves and reinstall matching third-party mods. Let the game create fresh settings. Portable releases from 1.21 load the bundled OpenXcom3D add-on from `data/standard` before any old copy in `user/mods`. See [the upgrade instructions](OpenXcom3D_manual.md#1-installing).

## Work on the engine

[Build and debug in Visual Studio, on Linux or on macOS](BUILDING.md). A normal checkout includes the source. CMake does not fetch another engine or apply a patch.

[Test builds for Windows, macOS, Linux and Steam Deck](BUILDING.md#automated-builds) are available from GitHub Actions. The stable [Steam Deck ZIP](https://github.com/b0realis/OpenXcom3D/releases/download/v1.21/OpenXcom3D-1.21-steamdeck-x86_64.zip) is tuned for Zen 2. Run `play-deck.sh` with Proton off. See the [Deck guide](docs/CONTROLLERS.md#steam-deck) for Steam Input layouts and the F7 renderer check.

| Start here | What you will find |
| --- | --- |
| [Battlescape](src/Battlescape) | Tactical simulation, movement and [projectile flight](src/Battlescape/ProjectileFlyBState.cpp) |
| [FirstPerson](src/FirstPerson) | Camera, 3DIso, CPU and GPU renderers, sound and input |
| [OpenXcom3D mod](mod/OpenXcom3D) | Rules, language files and first-person sprite art |
| [Tests](tools/ci) | Standalone regressions, rendering checks and package tests |

Please send pull requests to **b0realis/OXCE3D**. Choose the base branch for the feature you’re working on.

- `main` carries regular engine, rendering and gameplay changes.
- `Oxce3D-boxce` is the starting point for community work on Brutal AI.
- `Oxce3D-RTC` is the starting point for real-time combat experiments.
- `Oxce3D-Juice` integrates [shotguns, piercing and blast damage](docs/JUICE.md) in classic ISO, 3DIso and first person. The [standalone OXCE patches](https://github.com/b0realis/OXCEjuice) remain available for other forks.

The experimental branches share the engine from `main`. Each can be built directly from its own source tree.

The developer notes explain [how the AI checks cover and ambush positions](docs/AI-SIGHT.md) and [why bubble trails could change a later combat roll](docs/PROJECTILE-RANDOMNESS.md).

## Origins and credits

The base is [OpenXcom Extended 8.7.2 at b98e252da](https://github.com/MeridianOXC/OpenXcom/commit/b98e252dac417ffed339aa76c0c2211a26bfe962). The first integration commit preserves the engine changes and mod from [OpenXcom3D at 51d67dc](https://github.com/b0realis/OpenXcom3D/commit/51d67dc9a45cc74d809fd8fdc4056b865c3af8f3). The [original project](https://github.com/b0realis/OpenXcom3D) hosts the development history, player reports, stable downloads, screenshots and guide.

Special thanks to **pWWWa** for [showing how to process both guns and all their pellets together](https://github.com/pwwwa/oxce-brutal-ai-akimbo-test/blob/6426db4df266c9f80f169156441215dbf3ae2181/src/Battlescape/ProjectileFlyBState.cpp#L1246) and for his [piercing work](https://github.com/pwwwa/oxce-brutal-ai-akimbo-test/blob/6426db4df266c9f80f169156441215dbf3ae2181/src/Battlescape/Projectile.cpp#L1396). His design inspired the shared flight loop in [Juice](docs/JUICE.md). Each round keeps its own weapon, payload and piercing budget, even when the camera switches to a different pellet.

Thanks to the OpenXcom and OpenXcom Extended developers, the mod authors and everyone who has contributed reports and ideas. See the [upstream README](docs/README-OXCE.md) and [GPL licence](LICENSE.txt).

**OpenXcom3D team · b0realis, mumble, tapahob**<br>
Special thanks to our testers, **Spinx42** and **SufferNot**. Without them we’d be nowhere.
