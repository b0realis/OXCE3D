# Native SDL3 on Apple M4

The desktop engine now uses SDL3 for the window, input, controllers and audio, with SDL3_image and SDL3_mixer built into the game. The game retains its OpenGL and software renderers. The SDL GPU API is outside this experiment.

## Frame rates

Each entry is the median of six uncapped runs at 1920 × 1080 on one Mac. The two controls used the same OXCE 8.7.2 game executable with the SDL2 runtime from main (`6364feb1e`) and the SDL3 compatibility libraries from phase 1 (`fa523811f`). Phase 2 used native SDL3 (`d1a9c7d63`, with additional input and packaging refinements for the weather runs). All timings predate the final fixes to fullscreen mode selection and Unicode shortcut storage. These tests run windowed. We checked which libraries actually loaded in each process.

| View | SDL2 | SDL3 via adapters | Native SDL3 | vs SDL2 | vs adapters |
|---|---:|---:|---:|---:|---:|
| Classic ISO | 1237.45 | 1263.71 | 1294.53 | +4.61% | +2.44% |
| 3DIso GPU | 104.96 | 105.15 | 107.05 | +1.99% | +1.81% |
| First person GPU | 121.05 | 120.82 | 123.34 | +1.89% | +2.09% |
| 3DIso CPU | 19.30 | 19.54 | 19.43 | +0.68% | -0.57% |
| First person CPU | 21.14 | 21.36 | 21.31 | +0.79% | -0.25% |
| 3DIso GPU + snow | 69.81 | 70.01 | 71.09 | +1.84% | +1.54% |
| First person GPU + rain | 68.18 | 64.10 | 66.03 | -3.16% | +3.01% |
| First person GPU + rain (long) | 64.13 | 64.67 | 64.95 | +1.28% | +0.43% |

| 95th percentile frame time (ms) | SDL2 | SDL3 via adapters | Native SDL3 |
|---|---:|---:|---:|
| Classic ISO | 1.356 | 1.345 | 1.261 |
| 3DIso GPU | 9.904 | 9.917 | 9.635 |
| First person GPU | 9.367 | 9.384 | 9.177 |
| 3DIso CPU | 55.872 | 54.470 | 55.033 |
| First person CPU | 49.984 | 49.530 | 49.947 |
| 3DIso GPU + snow | 15.353 | 15.334 | 15.093 |
| First person GPU + rain | 16.644 | 16.874 | 16.587 |
| First person GPU + rain (long) | 16.974 | 16.925 | 16.808 |

Native SDL3 gained about 2% in the standard GPU scenes. CPU results stayed within 1% of both previous builds. The short rain test showed a 3.2% drop against SDL2, but the longer repeat showed a 1.3% gain. That variation makes the rain result inconclusive. The two tables include both runs.

## How we tested

A local test driver linked the optimised release objects (`-O3`, Apple M4, ThinLTO). It polled events, advanced the battlescape, moved the camera, drew the scene and presented each frame in a Cocoa window. We disabled audio, frame caps, OpenGL vertical sync and image filters. Classic ISO used a 640 × 360 canvas scaled to the window. Both 3D views rendered at full resolution.

We used each of the six possible build orders once per scenario. Every run started with 60 untimed frames. FPS is the reciprocal of each run's mean frame time. The frame time table reports the median of the six per-run 95th percentiles. Lower times are better.

- **UFO** · 50 × 50 × 4 crash site with 21 units, fire and smoke. We timed 300 frames for Classic ISO and the two GPU views, and 120 for each CPU view.
- **TFTD** · 150 × 150 × 4 map with 15 units and 66 added smoke tiles. We timed 180 frames with snow in 3DIso and rain in first person. We repeated first-person rain with 600 frames per run because the short runs varied.

The terrain, units and gameplay random number state matched across all builds for every scenario. These results cover camera motion on one machine. They do not measure loading times, AI turns or battery life.

## Gameplay checks

Across UFO, TFTD and ten mod profiles, 5,232 sprite measurements and 1,374 reference images matched. All 72 combat cases matched both controls across Classic ISO, 3DIso and first person, including damage, stun, experience and final gameplay random state.

One existing difference deserves separate investigation. Comparing skipped with animated projectiles **within** each build changed stun and final random state in eight of twelve weapon and distance combinations, and health loss in seven. This happened with both controls as well as native SDL3. We kept projectile rules unchanged for this comparison.

## Sound and startup

The timing runs used muted sound. Separate tests with a dummy output device exercised the mixer and the actual campaign launchers. The native sound loader decoded 961 WAV and AIFF files from X-Piratez, The X-Com Files and TWoTS with finite durations. It lets the game control effect repetition, including for files with embedded sampler loops. The automated test uses synthetic samples.

All twelve profiles reached the main menu. Eleven had no logged errors. The tested Bureau 11 archive reported the same four invalid reload sounds and two invalid gadget images on phase 1 and phase 2. Three of the files named `reload.wav` contain PNG data. No mod files were changed. These checks cover resource loading and playback logic. Speaker output and physical Steam Deck input still need hands-on testing.

## Phase 3 stability on Mac

On an Apple M4 running macOS 26.5.2, we tested native SDL 3.4.22 in a Cocoa window. We kept SDL3 on the experimental branch. The engine still uses its existing OpenGL raycaster and SDL presentation paths.

### Repeated window changes

A continuous resize left the renderer holding pictures for every intermediate size. In a saved UFO battle we requested 40 sizes from 960 × 600 to 1311 × 717, drawing three frames at each size. The table shows the highest sampled process footprint reported by macOS, including graphics allocations. The control used the same build with only the new resize cleanup disabled.

| View | Control | With cleanup | Reduction |
|---|---:|---:|---:|
| 3DIso | 1,776 MiB | 907 MiB | 49% |
| First person | 1,736 MiB | 843 MiB | 51% |

These numbers describe a resize stress test. Players at a fixed resolution should expect similar memory use to phase 2. Once several sizes accumulate the renderer frees old framebuffers between frames and keeps the compiled programs and terrain models. Replacing the whole window retires the worker before SDL destroys its context. Each view resumed direct GPU presentation after three round trips through software output.

The M4 driver rejected a shader above its 16-sampler limit in both phases. The engine rebuilt it with fewer inputs and continued rendering on the GPU.

In the Mac test session, SDL sometimes accepted a request for a separate fullscreen Space but the game stayed windowed. The Mac build now uses the current desktop by default. Set `SDL_VIDEO_MAC_FULLSCREEN_SPACES=1` before launch to restore native Spaces and the green fullscreen button on a resizable window.

Option+Return (Alt+Enter) returned to the original 720 × 450 window from desktop fullscreen with both SDL and OpenGL output in three runs each. The checks also cover superseded resize notifications, simulated SDL texture loss, odd window dimensions and cursor alignment at 640 × 480 with non-square pixels.

### Input, sound and movies

- All 690 checks in the virtual controller suite passed with a TFTD tactical save. Losing focus cancels the action wheel. Queued mouse, scroll, keyboard and text events from a closed window no longer reach its replacement.
- Five CoreAudio runs used silent samples to check mixing, callbacks, pause and device reopening. Separate dummy-output tests covered 44 AdLib tracks and 44 MIDI tracks across UFO and TFTD. Releasing another song used to stop the active synthesizer.
- TFTD movies now keep their indexed frames across display changes. For each of five movies, the first 80 decoded frames matched a fixed-window run through resizes and switches between indexed and OpenGL display. The audio test measured the full 200-frame logo at 13.270 seconds between first and last frame, against 13.267 expected. The intro previously queued its entire soundtrack during the first wait. The new queue stayed below 7 KiB in the startup checks.
- Native input and audio tests passed with UndefinedBehaviorSanitizer and again with macOS heap scribbling and guard pages enabled. AddressSanitizer stalled during runtime initialization before the test code ran. Speaker quality and physical Steam Deck input have separate test requirements.

### Battle compatibility

All 12 profiles loaded. The armour audit matched 5,232 configurations and all 1,374 reference PNGs byte for byte. All 72 combat replays matched phase 2, including final random states for the same playback mode. The existing difference between skipping and watching some shots is described above.

### Frame rates after the fixes

We alternated phase 2 and phase 3 over four pairs of runs per scene at 1920 × 1080 on the same M4. The control used the native engine from `c49d71365` (identical engine code to `94fa9c8bf`). Each run discarded 60 warm-up frames, then timed 240 frames for the UFO GPU and classic views, 180 for TFTD weather or 90 for CPU rendering. The table shows median frame rates and the median of each run's 95th-percentile frame time in milliseconds. Lower frame times are better.

| Scene | Phase 2 FPS | Phase 3 FPS | Change | Phase 2 p95 ms | Phase 3 p95 ms |
|---|---:|---:|---:|---:|---:|
| Classic ISO | 1,298.91 | 1,307.94 | +0.70% | 1.26 | 1.26 |
| 3DIso GPU | 106.66 | 106.68 | +0.02% | 9.81 | 9.69 |
| First person GPU | 123.57 | 123.12 | -0.36% | 9.18 | 9.25 |
| 3DIso GPU with snow | 71.11 | 71.06 | -0.06% | 15.11 | 15.08 |
| First person GPU with rain | 65.14 | 65.13 | -0.01% | 16.71 | 16.72 |
| 3DIso CPU | 19.50 | 19.37 | -0.65% | 54.62 | 55.83 |
| First person CPU | 21.20 | 21.24 | +0.19% | 50.60 | 50.12 |

The 56 runs covered 10,080 measured frames. Each scene ended with matching unit and terrain checksums, smoke and fire counts, and gameplay random state. The windowed timing runs preceded the Mac fullscreen preference change. The memory test above covers resizing.

### Repeating the checks

After a Makefiles build, substitute your build directory below. On macOS the ISO suite and the presentation tests require a real OpenGL context. The lifecycle check also needs direct GPU presentation.

```sh
sh tools/ci/check_core.sh
sh tools/ci/check_native_sdl.sh build-native-m4
python3 tools/ci/sdl3_smoke.py build-native-m4/lib
python3 tools/ci/check_iso_display.py build-native-m4
python3 tools/ci/check_iso_display.py build-native-m4 --presentation
python3 tools/ci/check_iso_display.py build-native-m4 --lifecycle
```

The save, mod, movie and timing runs used locally installed game data and separate test profiles. They are additional checks beyond the asset-free suite.

## Phase 4 and SDL3 Experimental 1

The skip difference above was real. Fast-forward used to move the rounds to their endpoints individually. That changed which projectile arrived first and when effects consumed random numbers. Skipping now advances the same group simulation as watching a shot, without waiting between ticks. Trailing misses are discarded after the last impact on a skip.

On Mac, 72 replays covered six weapons, two distances, three views and both playback modes. All 36 watched results matched phase 3. All 36 skipped results matched their watched counterparts, including damage, stun and the final random state. Frame counts naturally differ. For example, the short-range X-Piratez sawed-off shot now deals 9 damage and 0 stun either way. Previously a skip produced 7 damage and 1 stun in that fixture.

The native checks also exercise SDL app lifecycle notifications, retained window and quit events during input cleanup, and mixer failure and recovery. The controller checks require a neutral sample after interruptions, including a long gap with no focus event. These checks simulate interruptions. They do not measure physical sleep and wake or the feel of gyro aiming.

See the [experimental release notes](releases/v1.21-sdl3-experimental.1.md) for installation and reporting.
