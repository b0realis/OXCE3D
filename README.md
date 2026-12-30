<p align="center"><img src="docs/logo/openxcom3d_logo.png" width="240" alt="OpenXcom3D"></p>

# OpenXcom3D

**Oxce3D** is the official short name for OpenXcom3D. Look for **OpenXcom3D** in the Mods menu, downloads and profile folders.

*A humble attempt at a wish from young days: to stand on the battlescape of* UFO: Enemy Unknown *and look around through a soldier's eyes.*

![Night, through a soldier's eyes](docs/screenshots/night.png)

*My first OpenXcom3D screenshot. No armour, a rifle and a 40% snap shot.*

**This is the development repository for OpenXcom3D 1.21.** It contains the complete OpenXcom Extended engine, 3D renderer, controls and mod in one checkout. You can play the original isometric battlescape, switch to a rotating 3D map or look through a soldier’s eyes in the same battle.

## Juice Experimental 2

**[Download the experimental build](https://github.com/b0realis/OXCE3D/releases/tag/v1.21-juice-experimental.2)** · Windows portable, universal macOS, Linux and Steam Deck

[Try a mixed shell](#try-a-mixed-shell) · [Blast settings](#a-rocket-to-the-front-a-grenade-underneath) · [Modding guide](https://github.com/b0realis/OXCEjuice/blob/main/MODDING.md) · [Developer walkthrough](https://github.com/b0realis/OXCEjuice/blob/main/UNIFIED.md) · [3D rules and tests](docs/JUICE.md)

This branch includes the **OXCEjuice Experimental 9** rules. Fire a shotgun in classic ISO, follow the pellets in **3DIso** or watch the sparks through a soldier’s eyes. The three views and the helmet camera share one simulation. You can play straight away with your own UFO or TFTD data.

- **Independent pellets.** Each pellet follows its own path, even if the aimed one leaves the map. Special pellets can explode, pierce or spawn units and items. Ordinary pellets deal direct damage. Spawned units appear after the shell lands, safe from the other pellets in that shell.
- **Two weapons, one volley.** Each hand keeps its weapon, ammo and payload. The other gun can finish its burst if one clip runs dry. Both hands share a cap of one XP per trained stat for the volley.
- **Piercing and cover.** Kinetic rounds lose power as they cross obstacles. Beams keep their damage at that range while spending a separate penetration budget. A bullet chip or beam scorch survives a save and reload. The wall still blocks movement and sight.
- **Changing terrain.** Simultaneous hits encounter the same cover. With `shotgunFollowThrough: true`, a later special pellet on a straight path can use a real breach. New obstructions can stop a shot in flight. The next shell always sees the updated map.

### A rocket to the front, a grenade underneath

In **Options → Advanced → OXCE**, scroll down to **Battlescape**. Try **Unit** and **Yes** against a vehicle. Shoot the front and rear, then the ground beside it.

| Setting | What changes |
| --- | --- |
| **Blast hits** | **Unit** takes the strongest exposure after cover and distance once per body per explosion, including across floors. **Tile** checks each occupied tile. **Auto** (default) uses Unit for grouped pellet blasts and Tile for other blasts. |
| **Directional explosive hits** | **Yes** selects the armour plate facing a projectile that stops on the unit and explodes. Ground grenades, wall hits, purely vertical shots and splash keep their usual rules. **No** (default) keeps the previous armour calculation. |

Three explosive pellets can still cause three blasts. An exploding fuel drum adds another. In our controlled seven-hit test, the unprotected underside cost the target 280 HP. With directional hits enabled, the armoured front stopped all seven.

For large targets under per-unit resolution, `blastDamageModifier` on the unit and `blastVsLargeModifier` on the damage item scale the HP loss that gets through armour. Both default to 1. Ammo can override its launcher. [Try Mumble’s Reaper example](docs/JUICE.md#mod-example) · [Balance a blast](https://github.com/b0realis/OXCEjuice/blob/main/MODDING.md#balance-a-blast)

### Try a mixed shell

Use this UFO clip in a disposable test mod. Aim through thin brick, then switch views to inspect the marks. Each of the two penetrators pays for its own crossings. The other five pellets stop at first contact.

```yaml
items:
  - type: STR_RIFLE_CLIP
    power: 40                  # Per special pellet
    damageType: 1              # AP
    damageAlter:
      ToTile: 1.0              # Enough terrain damage to test thin cover
    shotgunPellets: 7
    shotgunSpecialPellets: 2   # Aimed pellet and one more
    shotgunSpread: 15
    shotgunNormalPower: 5      # Ordinary pellets inherit the ammo damage type
    pierceType: 1              # Kinetic
    pierceKeepWalls: true      # Leave a puncture on ordinary walls
    pierceWallBreakChance: 20  # Sometimes try normal terrain destruction
```

Set `pierceWallBreakChance` to `0` to keep eligible walls standing. At `20` each eligible contact has a one-in-five chance to **attempt** normal destruction. The damage still has to beat the panel. Piercing and follow-through are both off unless enabled.

> [!IMPORTANT]
> **Check older explosive and spawning ammo.** Without a defined or inherited `shotgunSpecialPellets` count, every pellet gets the full effect. In our [40K Arbites test](https://github.com/b0realis/OXCEjuice/blob/main/MODDING.md#port-an-existing-mod), the original clip gave six blasts. One **special** pellet gave one blast plus five direct pellets. One **total** pellet gave just one blast. Set the special count to `0` for all direct hits.

[Build your first clip](https://github.com/b0realis/OXCEjuice/blob/main/MODDING.md#build-your-first-clip) · [Mix damage types and power](https://github.com/b0realis/OXCEjuice/blob/main/MODDING.md#optional-damage-for-ordinary-pellets) · [Tune trails, flashes, sounds and volume](https://github.com/b0realis/OXCEjuice/blob/main/MODDING.md#sound-and-graphics) · [Five classic ISO replays with rulesets](https://github.com/b0realis/OXCEjuice#five-replays-with-the-ufo-rifle)

## Installation and saves

Use a fresh folder and a copy of your campaign. The modding guide uses a classic Linux test profile. Put your test mod in **your OpenXcom3D profile** for this branch. On macOS, a second copy of the app shares `~/Library/Application Support/OpenXcom3D` by default. Back it up first.

[Download the stable game](https://github.com/b0realis/OpenXcom3D/releases/latest) · [1.21 release notes](https://github.com/b0realis/OpenXcom3D/releases/tag/v1.21) · [Play guide](https://b0realis.github.io/OpenXcom3D/play.html) · [Manual](OpenXcom3D_manual.md) · [Report a problem](https://github.com/b0realis/OpenXcom3D/issues)

You need your own copy of UFO: Enemy Unknown or X-COM: Terror from the Deep to play. Unpack archives into an empty folder.

**Windows.** Run `Setup.exe` when available for a persistent profile in `Documents\OpenXcom3D`. Use Start → OpenXcom3D → Open Mods Folder. Setup can import saves and third-party mods from a previous portable folder. For an independent copy, extract the Windows ZIP and run `play.bat`. Its profile stays in `user` beside the launcher. Juice experimental downloads stay portable. [Installation and migration](OpenXcom3D_manual.md#windows-10-and-11-64-bit)

For a new profile, transfer campaign saves and reinstall matching third-party mods. Let the game create fresh settings. Portable releases from 1.21 load the bundled OpenXcom3D add-on from `data/standard` before any old copy in `user/mods`. See [the upgrade instructions](OpenXcom3D_manual.md#1-installing).

## Work on the engine

Start with the [OXCEjuice developer walkthrough](https://github.com/b0realis/OXCEjuice/blob/main/UNIFIED.md#where-to-start-the-review) for contact ordering, terrain checks and blast damage. For this branch, follow [both hands through the 3D engine](docs/JUICE.md#how-one-discharge-travels) and [run the three-view regression](docs/JUICE.md#run-the-regression). The classic patches are already integrated here. Build `Oxce3D-Juice` directly.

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

Thank you to **Yankes** for the special-pellet design, **Mumble** for testing, the wall-break idea and [both blast proposals](docs/JUICE.md#explosions-and-armour), and **Meridian** for maintaining OXCE.

Special thanks to **pWWWa** for [showing how to process both guns and all their pellets together](https://github.com/pwwwa/oxce-brutal-ai-akimbo-test/blob/6426db4df266c9f80f169156441215dbf3ae2181/src/Battlescape/ProjectileFlyBState.cpp#L1246) and for his [piercing work](https://github.com/pwwwa/oxce-brutal-ai-akimbo-test/blob/6426db4df266c9f80f169156441215dbf3ae2181/src/Battlescape/Projectile.cpp#L1396). His design inspired the shared flight loop in [Juice](docs/JUICE.md). Each round keeps its own weapon, payload and piercing budget, even when the camera switches to a different pellet.

Thanks to the OpenXcom and OpenXcom Extended developers, the mod authors and everyone who has contributed reports and ideas. See the [upstream README](docs/README-OXCE.md) and [GPL licence](LICENSE.txt).

**OpenXcom3D team · b0realis, mumble, tapahob**<br>
Special thanks to our testers, **Spinx42** and **SufferNot**. Without them we’d be nowhere.
