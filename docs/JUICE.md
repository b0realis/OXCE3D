# Shotguns and piercing in OXCE3D

The `Oxce3D-Juice` branch includes both [OXCEjuice patches](https://github.com/b0realis/OXCEjuice/tree/e04a48e) in the engine source. Build this branch normally. Classic ISO, 3DIso, first person and the helmet camera share the same shot. No additional patch step or test mod is required.

**Compatibility.** Piercing and follow-through are opt-in. Existing shotguns use independent paths, including when the aimed pellet misses the map. Review explosive or spawning shells before using an existing campaign. By default **every pellet** can deliver the payload, so a mod balanced around one explosion may need `shotgunSpecialPellets: 1`.

## Try a mixed shell

In a disposable UFO test mod, put this example in a `Ruleset` file. It converts the rifle clip into a seven-pellet shell. The first two projectiles can punch through a thin wall. The other five deal low-power direct damage.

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

Line up a target behind the wall. Use forced fire (Ctrl with the default binding) where normal targeting refuses a blocked shot. Set the chance to zero to inspect a preserved wall. Rotate the 3DIso camera or switch to first person to check the hit. Markers and sparks respect visibility. A small hole is cosmetic and grants no vision or passage to other rounds.

## What happens at contact

- `shotgunPellets` counts the aimed projectile. Omit `shotgunSpecialPellets` for all special, use `0` for all direct, `1` for only the aimed pellet, or `N` for the first N. Roles are fixed at discharge. A miss takes its payload off the map with it.
- Special pellets can explode, spawn items or units, and use piercing. Each blast applies its strongest exposure once per unit, including a large unit spanning stairs. Separate blasts can each hurt it. Spawns wait for the other pellets so siblings cannot shoot the new units.
- Ordinary pellets stop at their first collision. `shotgunNormalDamageType` and `shotgunNormalPower` override their damage type and base power independently. Omit both to inherit the ammo rule, including its damage adjustments. A value of `-1` clears an inherited override.
- By default a pellet stops at the wall it saw at launch even if a sibling opens a gap. `shotgunFollowThrough: true` lets later special pellets on straight paths use a real breach. Simultaneous hits encounter the same cover. New obstructions can stop a shot in flight. Subsequent shells see the updated terrain.
- One discharge pays the weapon's normal TU and ammunition costs. Each gun uses its own ammo. OXCE3D caps experience at one point per trained stat for the volley, including both hands firing together.

## Piercing rules

| Ammo field | Default | Effect |
| --- | --- | --- |
| `pierceType` | `0` | Off. `1` limits kinetic damage to remaining power. `2` spends the crossing budget while retaining beam damage, subject to range. |
| `piercePowerCap` | `0` | Start with firing power, or supply an independent budget up to 1000. The projectile must still beat armour and have power left. |
| `pierceAOEDamageType` | AP | Damage type for an explosive round attempting entry. It delivers its area effect at the terminal stop. |
| `pierceKeepWalls` | `false` | A successful crossing can preserve an ordinary north or west wall. Doors, base modules, explosive and special wall parts keep their normal behaviour. |
| `pierceWallBreakChance` | `0` | With wall preservation enabled, a percentage chance to try normal destruction on each eligible hit. Even at 100 the hit must defeat the wall. Wall strength never accumulates damage. |

Single rounds and each special pellet have independent budgets and remember already crossed units. The engine limits a path to 32 contacts. Punctures and beam scorch marks survive tactical saves, with at most 16 marks per wall face. Replacing a wall clears its marks.

## Presentation

`shotgunPelletSprite` overrides the trail for additional pellets. `shotgunPelletHitAnimation` selects an early direct hit in `SMOKE.PCK`. Use `-1` to suppress that flash. Blast frames use the explosion sprites. `shotgunPelletSound` accepts a sound or list of variants. `shotgunPelletVolume` shares a total volume of 50 percent by default across early sounds (0–100), and `shotgunPelletSoundLimit` caps them at four per shell (0–8). The last hit uses the normal ammo sound.

## How one discharge travels

The design follows [pWWWa’s grouped projectile work](https://github.com/pwwwa/oxce-brutal-ai-akimbo-test/blob/6426db4df266c9f80f169156441215dbf3ae2181/src/Battlescape/ProjectileFlyBState.cpp#L1246). In Juice, the last projectile to land can trigger the final sound. Its place in the flight order never gives it another pellet’s explosion, spawn or piercing budget.

1. [ProjectileFlyBState](../src/Battlescape/ProjectileFlyBState.cpp) owns every active path. Both hands use `fire` for their aimed round. The engine rolls both aimed paths before `addShell` rolls the spreads, keeping the original random draw order. Each hand pays for the ammunition it fires. If one clip empties mid-burst, the other gun can finish its remaining shots.
2. `showPaths` lends the map a focus for each hand and the other visible rounds. All three views read the same positions. The pellet flight setting affects a shotgun in either hand. A skip changes playback without choosing the hit order.
3. `fly` preserves OXCE’s voxel steps and vapour timing for lone rounds. For simultaneous fire, `advanceVolley` checks the cover for every round at the same distance before applying damage in launch order. This also covers a single pellet configured for direct damage only.
4. `resolveContact` handles range, payload and continuation. [ProjectilePenetration::resolve](../src/Battlescape/ProjectilePenetration.cpp) charges for crossing an obstacle. A continuing round keeps its original aim and unspent power. Stock impacts run their normal explosion state. A group resolves each impact and queues deaths and spawns together after the last contact. Each death keeps the weapon, ammunition and damage type of the killing hit, including an off-hand blast.
5. `nextGun` checks burst length and the ammunition cost of the next shot for each hand. `releasePaths` clears the map’s references and hands off any purely visual misses.

## Run the regression

With a CMake Makefiles build, Python 3 and your own UFO files, run the following from the source root.

```sh
cmake --build build --parallel
python3 tools/ci/check_juice.py build "/path/to/UFO"
```

Add `--gpu` on a machine with a supported graphics context to require GPU frames during the shots in both 3D views. The default uses software rendering.

The runner links the built engine to a New Battle fixture and uses a fresh profile for each replay. It checks the following cases in all three views with full playback, two skip points and pellet flight disabled.

- Single rounds, single piercing rounds and a spread with misses.
- Seven explosive pellets with two, all or zero special pellets. The expected explosion counts are two, seven and zero.
- Two special pellets piercing an intact wall while the other five stop there.
- A pistol paired with an explosive shotgun in either hand, followed by uneven bursts fired together and in turns. With one shotgun shell and three pistol rounds available, both modes must fire all four shots. Two lethal cases pair a zero-power pistol with an off-hand shotgun to verify that both direct and explosive kills credit the shotgun.

The suite compares hits, damage, stun, XP, TU and the final gameplay seed. It also checks ammunition, recoil, explosion counts, wall marks, queue cleanup, muted impacts and a stock single round against a one-pellet shell. See [projectile randomness](PROJECTILE-RANDOMNESS.md) for the timing regression.

Thanks to Yankes for the special-pellet design, pWWWa for the piercing work and discussion of unified flight, mumble for the playtesting and wall feedback, and Meridian for maintaining OXCE.
