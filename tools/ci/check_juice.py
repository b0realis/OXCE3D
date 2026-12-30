#!/usr/bin/env python3
"""Replay active volleys against real game data. Each run has a fresh profile."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from link_smoke import link_smoke

ROOT = Path(__file__).resolve().parents[2]
SHELL = "    shotgunPellets: 7\n"
MIXED = SHELL + "    shotgunSpecialPellets: 2\n"
BLAST = "    damageType: 3\n    blastRadius: 2\n    hitAnimation: 0\n"
MIXED_BLAST = MIXED + BLAST + "    shotgunNormalPower: 5\n"
PIERCE = "    pierceType: 1\n    pierceKeepWalls: true\n"
PRECISE = "    shotgunSpread: 0\n  - type: STR_RIFLE\n    accuracySnap: 500\n"
PISTOL = "  - type: STR_PISTOL\n    accuracySnap: 500\n"
PAIR = MIXED_BLAST + PRECISE + PISTOL
HARMLESS = "  - type: STR_PISTOL_CLIP\n    power: 0\n"
BURST = MIXED + PRECISE + "    accuracyAuto: 500\n  - type: STR_PISTOL\n    accuracyAuto: 500\n    tuAuto: 25\n"
# Same shell and target. Only the choice of plate changes.
HULL = SHELL + BLAST + PRECISE + """aimAndArmorMultipliers: [1, 1, 1, 1, 1]
armors:
  - type: SECTOID_ARMOR0
    frontArmor: 200
    underArmor: 0
fixedUserOptions:
  oxceBlastHitMode: 1
"""
CASES = {
    "single": PRECISE,
    "single-pierce": PIERCE + PRECISE,
    "spread": MIXED + "    shotgunSpread: 30\n",
    "blast": MIXED_BLAST + PRECISE,
    "blast-all": SHELL + BLAST + PRECISE,
    "blast-front": HULL + "  oxceDirectionalExplosiveHits: true\n",
    "blast-under": HULL + "  oxceDirectionalExplosiveHits: false\n",
    "pierce": MIXED + PIERCE + "    shotgunNormalPower: 1\n" + PRECISE,
    "blast-none": SHELL + "    shotgunSpecialPellets: 0\n" + BLAST + PRECISE,
    "akimbo": PAIR,
    "offhand": PAIR,
    "offhand-kill": PAIR + HARMLESS,
    "offhand-direct": MIXED + PRECISE + PISTOL + HARMLESS,
    "akimbo-burst": BURST,
    "alternating": BURST,
}


def replay(binary, env, folder, ufo, case, view, skip, silent=False):
    folder.mkdir()
    (folder / "UFO").symlink_to(ufo, target_is_directory=True)
    (folder / "mods").mkdir()
    (folder / "mods/OpenXcom3D").symlink_to(ROOT / "mod/OpenXcom3D", target_is_directory=True)
    mod = folder / "mods/FlightTest"
    mod.mkdir()
    (mod / "metadata.yml").write_text("name: FlightTest\nmaster: xcom1\n")
    (mod / "Ruleset").mkdir()
    (mod / "Ruleset/flight.rul").write_text(
        "items:\n  - type: STR_RIFLE_CLIP\n"
        "    power: 40\n    damageAlter:\n      RandomType: 3\n      ToTile: 1.0\n"
        + ("    hitSound: []\n    shotgunPelletSoundLimit: 0\n" if silent else "    hitSound: [1, 2]\n")
        + ("    shotgunPellets: 1\n" + PRECISE if case == "one-pellet" else CASES[case]))
    config = folder / "config"
    config.mkdir()
    (config / "options.cfg").write_text("mods:\n" + "".join(
        f"  - active: true\n    id: {mod_id}\n" for mod_id in ("xcom1", "FlightTest", "OpenXcom3D")))
    profile = str(folder)
    result = subprocess.run(
        [binary, "-data", str(ROOT / "bin") + "/", "-user", profile + "/", "-config", str(config) + "/",
         "-master", "xcom1"], capture_output=True, text=True, timeout=60, cwd=folder,
        env=dict(env, HOME=profile, XDG_DATA_HOME=profile, XDG_CONFIG_HOME=str(config),
                 SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="dummy", OXC3D_ISO3D=str(int(view == 1)),
                 FLIGHT_CASE=case, FLIGHT_VIEW=str(view), FLIGHT_SKIP=str(skip)))
    if result.returncode:
        raise RuntimeError(f"{folder.name} failed. {result.stderr[-1200:]}")
    return result.stdout.strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("ufo", type=Path, help="directory containing the original UFO game files")
    parser.add_argument("--gpu", action="store_true", help="require hardware frames in the two 3D views")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        binary, env = link_smoke(args.build.resolve(), "juice_smoke", work, ["-fno-access-control"])
        if args.gpu:
            env["FLIGHT_GPU"] = "1"
        ufo = args.ufo.resolve(strict=True)
        for case in CASES:
            expected = None
            for view in range(3):
                # Skip piercing shots again between the wall and the target.
                for skip in (0, 1, 20 if case.endswith("pierce") else 5, -1):
                    label = f"{case}-{view}-{skip}"
                    result = replay(binary, env, work / label, ufo, case, view, skip)
                    if expected is None:
                        expected = result
                    if not result or result != expected:
                        raise RuntimeError(f"{label} changed the outcome. Expected {expected}, got {result}")
            # Pellet sound variants use cosmetic rolls. Stock rounds retain OXCE's sound RNG.
            if not case.startswith("single") and replay(
                    binary, env, work / (case + "-silent"), ufo, case, 0, 0, silent=True) != expected:
                raise RuntimeError(f"{case} changed when impact sounds were disabled")
            if case == "single" and replay(binary, env, work / "one-pellet", ufo, "one-pellet", 0, 0) != expected:
                raise RuntimeError("Single round and one-pellet shell disagree")
            print(f"{case} passed in ISO, 3DIso and FPS with full flight, two skips and pellet flight off. {expected}")


if __name__ == "__main__":
    main()
