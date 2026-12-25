# How the tactical AI checks a possible move

When choosing cover, the AI asks whether another soldier could fire on a unit **if it moved to a particular tile**. It also checks a predicted path when deciding which way to face during an ambush. A wrong answer can make an exposed square look safe.

## Why clear tiles were missed

The AI calls `TileEngine::canTargetUnit` with a proposed tile and an existing unit. That function traces several rays toward the expected body. The line walker saves only impacts when full trajectory storage is disabled. A clear ray returns `V_EMPTY` and leaves the impact list empty. The old check required both a clear result and a nonempty list, so it rejected a clear path to an empty destination. This condition was present in the previous 3D build and in the OXCE 8.7.2 base.

## What counts as a hit

| Question | Required result |
| --- | --- |
| Can I hit a real target, including an explicit unit at its current position? | A ray must hit a unit inside the expected footprint and height range. A clear miss is insufficient. |
| Could I hit a unit if it moved? | At least one sampled ray must reach the proposed body without meeting an obstacle. A hit on an intervening unit blocks that ray. |
| Could a large unit stand here? | The entire footprint must be inside the map and free of other units. It may overlap its own previous tiles. Pathfinding still checks movement legality. |

A probe ignores the shooter's body and the moving unit's old body. It does this in the collision query for the duration of that line. It never relocates units, changes tile ownership or temporarily hides a unit from the battle. All other bodies and terrain keep their normal collision rules. Both intermediate diagonal steps and ordinary steps use the same exclusions.

## OXCE 8.7.2 and elevation

A two-by-two unit stands on the highest ground under its four tiles. Because OXCE stores raised terrain as a negative level, this is the minimum terrain level. `BattleUnit::getTerrainLevelAt` evaluates the proposed footprint. Real shots use the current footprint. Large sprite targets use the centre of all their tiles, so clicking a corner still aims at the body. Projecting through the floor above does not add another level offset to the impact.

The probe estimates a potential body's exposure with the existing sample pattern. It does not predict an exact future animation pose, change the AI's knowledge of enemies or guarantee a hit. It can affect movement choices, the direction of an ambush and subsequent turns. No new setting, save field or ruleset property is required.

## Regression checks

Run `python3 tools/ci/check_iso_display.py build-dev` after a Makefiles build. The linked test uses synthetic terrain and units. Look for `AI_SIGHT_OK`. It covers a real target, an empty square, a move through the unit's old body, partial overlap, a raised far corner, an occupied far corner, a blocking soldier, a wall and a map edge. It also checks that the original unit position and tile contents survive the probe.

For a gameplay check, place a large enemy near a step, with an open route and a route behind solid cover. Check the same positions with realistic hitboxes off and on. Move the obstruction between the shooter and the open position, then remove it. Only the unobstructed probes should succeed. Repeat in classic ISO, rotated 3DIso and first person.

During integration the linked engine exercised a Reaper with each corner raised in turn, both hitbox settings and all three views. All 24 cases passed. A generated battle in each of XPiratez, The X-Com Files, Final Mod Pack and The World of Terrifying Silence returned to the player in all three views. The action counts and final simulation seed matched across views for each scenario.
