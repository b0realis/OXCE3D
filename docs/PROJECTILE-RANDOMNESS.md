# Bubble trails and reproducible combat

## What the TWoTS replays revealed

Three of 72 comparisons initially produced a different final gameplay random number generator (RNG) state. All three involved The World of Terrifying Silence at a range of 11 tiles. Damage, stun, hit count, time units, experience and the other recorded outcomes matched. Twelve isolated repeats matched even the final state.

Each replay ran in its own process. Running several together changed frame timing. A single process also reproduced the difference when we advanced the render clock by one step. The timing determined how many purely visual projectile steps ran before the state was sampled.

## From the last impact to the next roll

1. Once the last in-map impact resolves, `ProjectileFlyBState::endGroup` hands any rounds still heading off the map to `Map::addStrays`. The tactical action can finish while the misses remain visible.
2. Classic ISO and the 3D views call `Map::moveStrays` as they draw. A step is due every 16 ms. A fast frame can advance zero steps and a slow one can advance several.
3. For each eligible voxel, `Projectile::addVaporCloud` obtains a random subsequence. Obtaining the subsequence advances its parent once, even when the probability check later rejects a particle.
4. Previously the parent was the gameplay generator. A shot could therefore deal identical damage yet leave a different random roll for the next action. The test stopped at the end of one shot. It did not establish that a specific later shot had missed or that a save was corrupt.

In these fixtures each stray had four eligible voxels left. With a fixed starting seed of 10001, one extra animation step reproduced both previously observed alternate states exactly.

| Loadout | Remaining misses | Extra gameplay draws before the fix | After the fix |
| --- | ---: | ---: | ---: |
| Dart gun with dart pack | 3 | 12 | 0 |
| Heavy cannon with flak ammunition | 4 | 16 | 0 |

## Scope of the fix

The map keeps one random stream for the vapor of finished shots. Its initial seed is a copy. Reading it costs no gameplay roll. `Map::moveStrays` supplies this stream to `Projectile::move`, and the usual particle calculations and mod vapor scripts receive a subsequence from it. The stream lives with the map and needs no save field.

Active projectiles still use the standard OXCE generator. Their damage and spread rules, the order of rolls during active flight, early impacts, camera behavior and animation pacing are unchanged. Existing mods require no new setting. A subsequent action can differ from older builds that consumed extra rolls between actions.

This fix is limited to leftover vapor. Changing playback speed or skipping an **active** group can still change the order in which the current engine processes impacts. That is a separate problem for the projectile work on `Oxce3D-Juice`.

## How to verify

The linked TFTD regression in `tools/ci/controller_macos_smoke.cpp` uses a copied tactical save. It checks the ordinary active-flight roll order, then advances the real map clock with three visual-only rounds. It requires the map to finish all twelve vapor samples and the gameplay generator to stay at its previous state. See `tools/ci/check_controller_macos.py --help` for the profile, save and build arguments.

For an in-engine replay, use the same battle, position, loadout, target and seed each time. Log the gameplay seed just before and after the map advances its outstanding misses. Compare zero, one, two and twenty elapsed steps in classic ISO, 3DIso and first person. In every case the seed must remain unchanged, including when a late frame finishes the trails.

On the integration Mac all 24 controlled timing cases passed. The full 72-case combat comparison matched all 15 recorded fields against the previous reference, using the isolated control for the two affected loadouts. Four more concurrent runs of the six affected view and weapon combinations also matched, for 24 additional repeats.
