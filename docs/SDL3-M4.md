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
