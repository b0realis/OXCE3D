/*
 * Copyright 2010-2016 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */
#include <algorithm>
#include "ProjectileFlyBState.h"
#include "../FirstPerson/FirstPersonApi.h"
#include <limits>
#include "ExplosionBState.h"
#include "TileEngine.h"
#include "Map.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Savegame/HitLog.h"
#include "../Mod/Mod.h"
#include "../Engine/Sound.h"
#include "../Engine/RNG.h"
#include "../Mod/Armor.h"
#include "../Mod/RuleItem.h"
#include "../Engine/Options.h"
#include "AIModule.h"
#include "Camera.h"
#include "Explosion.h"
#include "BattlescapeState.h"
#include "../Savegame/BattleUnitStatistics.h"
#include "../fmath.h"

namespace OpenXcom
{

// Guided leg. Set the exact launch voxel separately before init().
ProjectileFlyBState::ProjectileFlyBState(BattlescapeGame *parent, BattleAction action, Position origin, int range)
	: BattleState(parent, action), _unit(0), _ammo(0), _origin(origin),
	  _originVoxel(-1, -1, -1), _range(range), _initialized(false), _targetFloor(false)
{
}

ProjectileFlyBState::ProjectileFlyBState(BattlescapeGame *parent, BattleAction action)
	: BattleState(parent, action), _unit(0), _ammo(0), _origin(action.actor->getPosition()),
	  _originVoxel(-1, -1, -1), _range(0), _initialized(false), _targetFloor(false)
{
	// The click queues a turn before the first shot. Remember Alt even if released during that turn.
	_altAtOrder = action.cameraPosition.z != -1 && parent->getSave()->isAltPressed(true);
}

// An interrupted battle may already be displaying another state's paths.
// Clear the map only if this state still owns the camera projectile.
ProjectileFlyBState::~ProjectileFlyBState()
{
	if (!_rounds.empty())
	{
		auto *map = _parent->getMap();
		if (std::any_of(_rounds.begin(), _rounds.end(), [map](const Round &p) { return p.path.get() == map->getProjectile(); }))
		{
			map->setProjectile(nullptr);
			map->setPartnerProjectile(nullptr);
			map->clearPellets();
		}
	}
}

// Validate the order and find a target voxel before committing either hand.
// A state may resume after an explosion or a turn. Launch only once.
void ProjectileFlyBState::init()
{
	if (_initialized) return;
	_initialized = true;

	BattleItem *weapon = _action.weapon;

	if (!weapon) // can't shoot without weapon
	{
		_parent->popState();
		return;
	}

	if (!_parent->getSave()->getTile(_action.target)) // invalid target position
	{
		_parent->popState();
		return;
	}

	// A guided shot pays once, at the first waypoint.
	if (_range == 0 && !_action.haveTU(&_action.result))
	{
		_parent->popState();
		return;
	}

	_unit = _action.actor;

	bool reactionShoot = _unit->getFaction() != _parent->getSave()->getSide();
	if (_action.type != BA_THROW)
	{
		_ammo = _action.weapon->getAmmoForAction(_action.type, reactionShoot ? nullptr : &_action.result);
		if (!_ammo)
		{
			_parent->popState();
			return;
		}
	}

	if (_unit->isOut() || _unit->isOutThresholdExceed())
	{
		// something went wrong - we can't shoot when dead or unconscious, or if we're about to fall over.
		_parent->popState();
		return;
	}

	// reaction fire
	if (reactionShoot)
	{
		BattleUnit* target = _parent->getSave()->getTile(_action.target)->getUnit();
		// target is dead: cancel the shot.
		if (!target || target->isOut() || target->isOutThresholdExceed() || target != _parent->getSave()->getSelectedUnit())
		{
			_parent->popState();
			return;
		}
		_unit->lookAt(_action.target, _unit->getTurretType() != -1);
		while (_unit->getStatus() == STATUS_TURNING)
		{
			_unit->turn(_unit->getTurretType() != -1);
		}
	}

	Tile *endTile = _parent->getSave()->getTile(_action.target);
	int distanceSq = _action.actor->distance3dToPositionSq(_action.target);
	bool isPlayer = _parent->getSave()->getSide() == FACTION_PLAYER;
	if (isPlayer) _parent->getMap()->resetObstacles();
	switch (_action.type)
	{
	case BA_SNAPSHOT:
	case BA_AIMEDSHOT:
	case BA_AUTOSHOT:
	case BA_LAUNCH:
		if (weapon->getRules()->isOutOfRange(distanceSq))
		{
			// out of range
			_action.result = "STR_OUT_OF_RANGE";
			_parent->popState();
			return;
		}
		break;
	case BA_THROW:
		if (!validThrowRange(&_action, _parent->getTileEngine()->getOriginVoxel(_action, 0), _parent->getSave()->getTile(_action.target), _parent->getSave()->getDepth()))
		{
			// out of range
			_action.result = "STR_OUT_OF_RANGE";
			_parent->popState();
			return;
		}
		if (endTile &&
			endTile->getTerrainLevel() == -24 &&
			endTile->getPosition().z + 1 < _parent->getSave()->getMapSizeZ())
		{
			_action.target.z += 1;
		}
		break;
	default:
		_parent->popState();
		return;
	}

	// Check for close quarters combat
	if (_parent->getMod()->getEnableCloseQuartersCombat() && _action.type != BA_THROW && _action.type != BA_LAUNCH && _unit->getTurretType() == -1 && !_unit->getArmor()->getIgnoresMeleeThreat())
	{
		// Start by finding 'targets' for the check
		std::vector<BattleUnit*> closeQuartersTargetList;
		int surroundingTilePositions [8][2] = {
			{0, -1}, // north (-y direction)
			{1, -1}, // northeast
			{1, 0}, // east (+ x direction)
			{1, 1}, // southeast
			{0, 1}, // south (+y direction)
			{-1, 1}, // southwest
			{-1, 0}, // west (-x direction)
			{-1, -1}}; // northwest
		for (int dir = 0; dir < 8; dir++)
		{
			Position tileToCheck = _origin;
			tileToCheck.x += surroundingTilePositions[dir][0];
			tileToCheck.y += surroundingTilePositions[dir][1];

			if (_parent->getSave()->getTile(tileToCheck)) // Make sure the tile is in bounds
			{
				BattleUnit* closeQuartersTarget = _parent->getSave()->selectUnit(tileToCheck);
				// Variable for LOS check
				int checkDirection = _parent->getTileEngine()->getDirectionTo(tileToCheck, _unit->getPosition());
				if (closeQuartersTarget && _unit->getFaction() != closeQuartersTarget->getFaction() // Unit must exist and not be same faction
					&& closeQuartersTarget->getArmor()->getCreatesMeleeThreat() // Unit must be valid defender, 2x2 default false here
					&& closeQuartersTarget->getTimeUnits() >= _parent->getMod()->getCloseQuartersTuCostGlobal() // Unit must have enough TUs
					&& closeQuartersTarget->getEnergy() >= _parent->getMod()->getCloseQuartersEnergyCostGlobal() // Unit must have enough Energy
					&& _parent->getTileEngine()->validMeleeRange(closeQuartersTarget, _unit, checkDirection) // Unit must be able to see the unit attempting to fire
					&& !(_unit->getFaction() == FACTION_PLAYER && closeQuartersTarget->getFaction() == FACTION_NEUTRAL) // Civilians don't inhibit player
					&& !(_unit->getFaction() == FACTION_NEUTRAL && closeQuartersTarget->getFaction() == FACTION_PLAYER)) // Player doesn't inhibit civilians
				{
					if (RNG::percent(_parent->getMod()->getCloseQuartersSneakUpGlobal()))
					{
						if (_unit->getFaction() == FACTION_HOSTILE) // alien attacker (including mind-controlled xcom)
						{
							if (!closeQuartersTarget->hasVisibleUnit(_unit))
							{
								continue; // the xcom/civilian victim *DOES NOT SEE* the attacker and cannot defend itself
							}
						}
						else // xcom/civilian attacker (including mind-controlled aliens)
						{
							if (_unit->getTurnsSinceSpotted() > 1)
							{
								continue; // the aliens (as a collective) *ARE NOT AWARE* of the attacker and cannot defend themselves
							}
						}
					}
					closeQuartersTargetList.push_back(closeQuartersTarget);
				}
			}
		}

		if (!closeQuartersTargetList.empty())
		{
			int closeQuartersFailedResults[6] = {
				0,   // Fire straight down
				0,   // Fire straight up
				6,   // Fire left 90 degrees
				7,   // Fire left 45 degrees
				1,   // Fire right 45 degrees
				2 }; // Fire right 90 degrees

			for (auto* bu : closeQuartersTargetList)
			{
				BattleActionAttack attack;
				attack.type = BA_CQB;
				attack.attacker = _action.actor;
				attack.weapon_item = _action.weapon;
				attack.damage_item = _action.weapon;

				// Roll for the check
				if (!_parent->getTileEngine()->meleeAttack(attack, bu))
				{
					// Failed the check, roll again to see result
					if (_parent->getSave()->getSide() == FACTION_PLAYER) // Only show message during player's turn
					{
						_action.result = "STR_FAILED_CQB_CHECK";
					}
					int rng = RNG::generate(0, 5);
					Position closeQuartersFailedNewTarget = _unit->getPosition();
					if (rng == 1)
					{
						closeQuartersFailedNewTarget.z += 1;
					}
					else if (rng > 1)
					{
						int newFacing = (_unit->getDirection() + closeQuartersFailedResults[rng]) % 8;
						closeQuartersFailedNewTarget.x += surroundingTilePositions[newFacing][0];
						closeQuartersFailedNewTarget.y += surroundingTilePositions[newFacing][1];
					}

					// Make sure the new target is in bounds
					if (!_parent->getSave()->getTile(closeQuartersFailedNewTarget))
					{
						// Default to firing at our feet
						closeQuartersFailedNewTarget = _unit->getPosition();
					}

					// Turn to look at new target
					_action.target = closeQuartersFailedNewTarget;
					// (OpenXcom3D: the first-person view's own aim, an exact point or FPS-style rounds
					// along the crosshair, gives way: the deflected shot goes where the check sends it.)
					_action.targetVoxel = Position(-1, -1, -1);
					_action.freeAim = false;
					_action.eyeOrigin = false;
					_unit->lookAt(_action.target, _unit->getTurretType() != -1);
					while (_unit->getStatus() == STATUS_TURNING)
					{
						_unit->turn(_unit->getTurretType() != -1);
					}
					FirstPerson::closeQuartersDeflected(_parent->getSave()->getBattleState(), _unit, _action.target); // OpenXcom3D: the 3D view looks there too

					// We're done, spend TUs and Energy; and don't check remaining CQB candidates anymore
					bu->spendTimeUnits(_parent->getMod()->getCloseQuartersTuCostGlobal());
					bu->spendEnergy(_parent->getMod()->getCloseQuartersEnergyCostGlobal());
					break;
				}
			}
		}
	}

	bool forceEnableObstacles = false;
	if (_action.type == BA_LAUNCH || (Options::forceFire && _parent->getSave()->isCtrlPressed(true) && isPlayer) || _action.forced || !_parent->getPanicHandled())
	{
		// target nothing, targets the middle of the tile
		_targetVoxel = _action.target.toVoxel() + TileEngine::voxelTileCenter;
		if (_action.type == BA_LAUNCH)
		{
			if (_targetFloor)
			{
				// launched missiles with two waypoints placed on the same tile: target the floor.
				_targetVoxel.z -= 10;
			}
			else
			{
				// launched missiles go slightly higher than the middle.
				_targetVoxel.z += 4;
			}
		}
		else if (_action.forced && _action.targetVoxel.x >= 0 && !_action.weapon->getArcingShot(_action.type))
		{
			// (OpenXcom3D: a straight shot forced at the point under the first-person crosshair, the
			// setting "Force blocked shots", goes for that point.)
			_targetVoxel = _action.targetVoxel;
		}
	}
	else if (_action.targetVoxel.x >= 0 && !_action.weapon->getArcingShot(_action.type))
	{
		// an exact point was aimed at (first-person crosshair); accuracy still applies
		_targetVoxel = _action.targetVoxel;
	}
	else if (!_action.weapon->getArcingShot(_action.type))
	{
		// determine the target voxel.
		// aim at the center of the unit, the object, the walls or the floor (in that priority)
		// if there is no LOF to the center, try elsewhere (more outward).
		// Store this target voxel.
		Tile *targetTile = _parent->getSave()->getTile(_action.target);
		Position originVoxel = _parent->getTileEngine()->getOriginVoxel(_action, _parent->getSave()->getTile(_origin));
		if (targetTile->getUnit() &&
			((_unit->getFaction() != FACTION_PLAYER) ||
			targetTile->getUnit()->getVisible()))
		{
			if (_origin == _action.target || targetTile->getUnit() == _unit)
			{
				// don't shoot at yourself but shoot at the floor
				_targetVoxel = _action.target.toVoxel() + Position(8, 8, 0);
			}
			else
			{
				bool foundLoF = _parent->getTileEngine()->canTargetUnit(&originVoxel, targetTile, &_targetVoxel, _unit, isPlayer);

				if (!foundLoF && _action.relativeOrigin != BattleActionOrigin::CENTRE)
				{
					// (OpenXcom3D: a soldier leaning out to a side in the first-person view, with no
					// line of fire from there, shoots from the centre as usual.)
					_action.relativeOrigin = BattleActionOrigin::CENTRE;
					originVoxel = _parent->getTileEngine()->getOriginVoxel(_action, _parent->getSave()->getTile(_origin));
					foundLoF = _parent->getTileEngine()->canTargetUnit(&originVoxel, targetTile, &_targetVoxel, _unit, isPlayer);
				}

				if (!foundLoF && Options::oxceEnableOffCentreShooting)
				{
					// If we can't target from the standard shooting position, try a bit left and right from the centre.
					for (auto& rel_pos : { BattleActionOrigin::LEFT, BattleActionOrigin::RIGHT })
					{
						_action.relativeOrigin = rel_pos;
						originVoxel = _parent->getTileEngine()->getOriginVoxel(_action, _parent->getSave()->getTile(_origin));
						foundLoF = _parent->getTileEngine()->canTargetUnit(&originVoxel, targetTile, &_targetVoxel, _unit, isPlayer);
						if (foundLoF)
						{
							break;
						}
					}
				}

				if (!foundLoF)
				{
					// Failed to find LOF
					_action.relativeOrigin = BattleActionOrigin::CENTRE; // reset to the normal origin

					_targetVoxel = TileEngine::invalid.toVoxel(); // out of bounds, even after voxel to tile calculation.
					if (isPlayer)
					{
						forceEnableObstacles = true;
					}
				}
			}
		}
		else if (targetTile->getMapData(O_OBJECT) != 0)
		{
			if (!_parent->getTileEngine()->canTargetTile(&originVoxel, targetTile, O_OBJECT, &_targetVoxel, _unit, isPlayer))
			{
				_targetVoxel = _action.target.toVoxel() + Position(8, 8, 10);
			}
		}
		else if (targetTile->getMapData(O_NORTHWALL) != 0)
		{
			if (!_parent->getTileEngine()->canTargetTile(&originVoxel, targetTile, O_NORTHWALL, &_targetVoxel, _unit, isPlayer))
			{
				_targetVoxel = _action.target.toVoxel() + Position(8, 0, 9);
			}
		}
		else if (targetTile->getMapData(O_WESTWALL) != 0)
		{
			if (!_parent->getTileEngine()->canTargetTile(&originVoxel, targetTile, O_WESTWALL, &_targetVoxel, _unit, isPlayer))
			{
				_targetVoxel = _action.target.toVoxel() + Position(0, 8, 9);
			}
		}
		else if (targetTile->getMapData(O_FLOOR) != 0)
		{
			if (!_parent->getTileEngine()->canTargetTile(&originVoxel, targetTile, O_FLOOR, &_targetVoxel, _unit, isPlayer))
			{
				_targetVoxel = _action.target.toVoxel() + Position(8, 8, 2);
			}
		}
		else
		{
			// dummy attempt (only to highlight obstacles)
			_parent->getTileEngine()->canTargetTile(&originVoxel, targetTile, MapData::O_DUMMY, &_targetVoxel, _unit, isPlayer);

			// target nothing, targets the middle of the tile
			_targetVoxel = _action.target.toVoxel() + TileEngine::voxelTileCenter;
		}
	}

	if (_action.dualWeapon && _range == 0)
	{
		// The chosen gun pays its normal cost. Calculate the difference up to
		// the pair's total and charge it in fire() when the partner fires.
		_partnerCharge = BattleActionCost(_action.dualType, _unit, _action.dualWeapon);
		_partnerCharge.Time = FirstPerson::dualWieldCharge(_action.Time, _partnerCharge.Time);
		_partnerCharge.Energy = FirstPerson::dualWieldCharge(_action.Energy, _partnerCharge.Energy);
		if (_partnerCharge.haveTU())
		{
			_partnerShots = _action.dualWeapon->getActionConf(_action.dualType)->shots;
		}
		// Straight shots can alternate here. First person schedules arcing
		// weapons as two separate actions.
		_turnGuns[0].weapon = _action.weapon;
		_turnGuns[0].type = _action.type;
		_turnGuns[1].weapon = _action.dualWeapon;
		_turnGuns[1].type = _action.dualType;
		_takingTurns = !_action.dualVolley && _partnerShots > 0 && !_action.weapon->getArcingShot(_action.type) && !_action.dualWeapon->getArcingShot(_action.dualType);
		if (_action.sprayTargeting)
		{
			_sprayTargets.assign(_action.waypoints.begin(), _action.waypoints.end());
		}
	}
	if (createNewProjectile())
	{
		auto* conf = weapon->getActionConf(_action.type);
		Map *map = _parent->getMap();
		const bool noFollow = conf && !conf->followProjectiles;
		if (FirstPerson::hasOptionsTab(_parent->getSave()->getMod()))
		{
			// A burst, both hands, and all legs of a guided shot share one camera decision.
			if (!_range)
			{
				const bool fixed = _altAtOrder || _parent->getSave()->isAltPressed(true) || noFollow;
				const Position aim = _action.type == BA_LAUNCH && !_action.waypoints.empty() ? _action.waypoints.back() : _action.target;
				map->projectileCamera().begin(Options::battleProjectileCamera, fixed, isPlayer && !reactionShoot, aim);
			}
			// Count discharges across both hands, never the pellets in one shell.
			map->projectileCamera().newRound(nextGun() < 0);
		}
		else if (map->isAltPressed() || noFollow)
		{
			map->setFollowProjectile(false);
		}
		if (_range == 0) _action.spendTU();
		_parent->getMap()->setCursorType(CT_NONE);
		_parent->getMap()->getCamera()->stopMouseScrolling();
		_parent->getMap()->disableObstacles();
	}
	else if (isPlayer && (_targetVoxel.z >= 0 || forceEnableObstacles))
	{
		_parent->getMap()->enableObstacles();
	}
}

// Crossing feedback belongs to the physical entry voxel, even when a
// terminal blast would be drawn two steps back on the near side.
bool ProjectileFlyBState::pierce(Round &shot, int base, int &power, bool blast)
{
	auto &shell = _shells[shot.partner];
	auto &round = *shot.path;
	const auto *ammo = shell.attack.damage_item->getRules();
	// Save incoming direction before resolve() can replace the rest of the path.
	// base is launch power. power already includes range loss.
	const Position entry = round.getPosition();
	const Position travel = entry - round.getPosition(-6);
	const bool wall = shot.impact == V_WESTWALL || shot.impact == V_NORTHWALL;
	if (!round.piercing->resolve(round, shot.impact, shell.attack, base, power, blast))
		return false;

	auto *map = _parent->getMap();
	auto flash = Map::SparkType::Entry;
	if (wall)
		flash = round.piercing->keptWall() ? Map::SparkType::Puncture : Map::SparkType::Breach;
	const bool visible = map->addPiercingSpark(entry, flash, travel);
	const Position exit = round.piercing->exitPoint();
	if (exit != TileEngine::invalid)
		map->addPiercingSpark(exit, Map::SparkType::Exit, round.getPosition(6) - entry);

	// Never play a blast for a puncture. Single rounds use at most one
	// quiet sample. Pellet groups have their own shared volume budget.
	const auto &sounds = ammo->getHitSoundRaw();
	if (visible && !_pierceSoundPlayed && !ammo->getShotgunPellets() && Options::StereoSound
		&& !sounds.empty() && sounds.front() != Mod::NO_SOUND)
	{
		_parent->playSound(sounds.front(), entry.toTile(), 208);
		_pierceSoundPlayed = true;
	}
	else if (_simultaneous && !_pierceSoundPlayed && visible && shell.soundsLeft)
	{
		playPelletSound(shell, entry, false, power, false);
		_pierceSoundPlayed = true;
	}
	return true;
}

// Every path starts with the same geometry rules, including ordinary pellets.
int ProjectileFlyBState::trace(Projectile &path, double accuracy, bool arcing) const
{
	if (arcing)
		return path.calculateThrow(accuracy);
	if (_originVoxel != TileEngine::invalid)
		return path.calculateTrajectory(accuracy, _originVoxel, false);
	return path.calculateTrajectory(accuracy);
}

// Both hands roll their aimed path before either rolls its spread. A rejected
// shot owns no map pointers and spends no ammunition or extra time units.
ProjectileFlyBState::Round ProjectileFlyBState::fire(const BattleAction &action, BattleItem *clip, Position target, bool partner)
{
	auto &shell = _shells[partner];
	shell = {};
	shell.attack = BattleActionAttack::GetAferShoot(action, clip);
	auto path = std::make_unique<Projectile>(_parent->getMod(), _parent->getSave(), action, _origin, target, clip);
	if (_incoming)
		path->piercing = std::move(_incoming);

	const bool throwing = action.type == BA_THROW;
	const auto *ammo = throwing ? nullptr : clip->getRules();
	const bool shotgun = ammo && ammo->getShotgunPellets() > 0;
	const bool special = !shotgun || ammo->getShotgunSpecialPellets() > 0;
	if (shotgun && special && ammo->getPierceType() && !path->piercing)
		path->piercing = std::make_unique<ProjectilePenetration>();
	// A single ordinary pellet still needs direct-only processing.
	shell.split = shotgun && (path->piercing || ammo->getShotgunPellets() > 1 || !special);
	if (shell.split)
		path->usePelletFlight();

	// Convert the percentage to a fraction. Panic halves effective accuracy.
	double divider = _parent->getPanicHandled() ? 100.0 : 200.0;
	if (action.dualWield || partner)
		divider /= FirstPerson::DualWieldAccuracy;
	const bool arcing = throwing || action.weapon->getArcingShot(action.type);
	const int impact = trace(*path, BattleUnit::getFiringAccuracy(shell.attack, _parent->getMod()) / divider, arcing);
	if (throwing)
	{
		if (impact != V_FLOOR && impact != V_UNIT && impact != V_OBJECT)
			return {};
		const auto *ruleItem = action.weapon->getRules();
		if (_unit->getFaction() != FACTION_PLAYER && ruleItem->isGrenadeOrProxy())
		{
			action.weapon->setFuseTimer(ruleItem->getFuseTimerDefault());
		}
		action.weapon->moveToOwner(nullptr);
		if (action.weapon->getGlow())
		{
			_parent->getTileEngine()->calculateLighting(LL_UNITS, _unit->getPosition());
			_parent->getTileEngine()->calculateFOV(_unit->getPosition(), action.weapon->getGlowRange(), false);
		}
		_parent->getMod()->getSoundByDepth(_parent->getDepth(), Mod::ITEM_THROW)->play(-1, _parent->getMap()->getSoundAngle(_unit->getPosition()));
		if (!Mod::EXTENDED_EXPERIENCE_AWARD_SYSTEM)
		{
			// vanilla compatibility (throwing anything anywhere gives throwing exp)
			_unit->addThrowingExp();
		}
	}
	else
	{
		if (arcing ? (impact == V_EMPTY || impact == V_OUTOFBOUNDS)
		           : (target == TileEngine::invalid.toVoxel() || (impact == V_EMPTY && action.type != BA_LAUNCH)))
			return {};
		if (!partner)
			_unit->aim(true);
		// getFireSound draws from the gameplay RNG. Preserve OXCE's probe
		// and selection order, including the off-hand fallback.
		int sound = ammo->getFireSound();
		if (sound != Mod::NO_SOUND)
			sound = ammo->getFireSound();
		else if (partner || action.weapon->getRules()->getFireSound() != Mod::NO_SOUND)
			sound = action.weapon->getRules()->getFireSound();
		if (sound != Mod::NO_SOUND)
		{
			const auto origin = arcing ? _unit->getPosition() : path->getOrigin();
			_parent->getMod()->getSoundByDepth(_parent->getDepth(), sound)->play(-1, _parent->getMap()->getSoundAngle(origin));
		}
		if ((partner || _turnGun == 1) && !_partnerPaid)
		{
			_partnerCharge.spendTU();
			_partnerPaid = true;
		}
		if (action.type != BA_LAUNCH)
		{
			action.weapon->spendAmmoForAction(action.type, _parent->getSave());
			_unit->getStatistics()->shotsFiredCounter++;
		}
	}
	return {std::move(path), impact, special, true, partner};
}

// Following pWWWa's grouped-flight approach, build one collection for
// the whole discharge. Each hand still owns its ammo, aim roll and costs.
bool ProjectileFlyBState::createNewProjectile(int gun)
{
	// A volley can end with unpaired rounds if the other clip runs dry.
	if (!_takingTurns && gun == 1)
	{
		_turnGuns[1].fired = _action.dualWeapon->getActionConf(_action.dualType)->shots - _partnerShots;
		_takingTurns = true;
	}
	if (_takingTurns)
		takeTurn(gun);
	++_action.autoShotCounter;
	FirstPerson::shotStarted(); // Sum pellet hits for the gore effect until releasePaths().

	// Spray points are stored in reverse firing order.
	if (_action.sprayTargeting)
	{
		// Only the chosen gun consumes waypoints. The alternating partner
		// indexes the original list so neither gun runs out early (#205).
		const bool partnersRound = _takingTurns && _turnGun == 1 && !_sprayTargets.empty();
		if (partnersRound)
		{
			_targetVoxel = _sprayTargets[(size_t)std::clamp((int)_sprayTargets.size() - _action.autoShotCounter, 0, (int)_sprayTargets.size() - 1)];
		}
		else if (!_action.waypoints.empty())
		{
			_targetVoxel = _action.waypoints.back();
		}
		Position targetPosition = _targetVoxel.toTile();

		// The waypoint targeting is possibly out of range of the gun, so move the voxel to the max range of the gun if it is
		int distanceSq = _action.actor->distance3dToPositionSq(targetPosition);
		if (_action.weapon->getRules()->isOutOfRange(distanceSq))
		{
			Position actorPosition = _action.actor->getPosition();
			int maxRange = _action.weapon->getRules()->getMaxRange();
			int distance = (int)std::ceil(sqrt(float(distanceSq)));
			_targetVoxel = (actorPosition + (targetPosition - actorPosition) * maxRange / distance).toVoxel() + TileEngine::voxelTileCenter;
			targetPosition = _targetVoxel.toTile();
		}

		// Turn at the end (to a potentially modified target position)
		_unit->lookAt(targetPosition, _unit->getTurretType() != -1);
		while (_unit->getStatus() == STATUS_TURNING)
		{
			_unit->turn(_unit->getTurretType() != -1);
		}

		if (!partnersRound && !_action.waypoints.empty())
		{
			_action.waypoints.pop_back();
		}
	}

	// Re-sample free aim after recoil from the previous round.
	if (_action.freeAim)
	{
		FirstPerson::freeAimTarget(_parent->getSave()->getBattleState(), _action, _targetVoxel);
	}

	_parent->setStateInterval(FLIGHT_INTERVAL);
	if (!_incoming)
		_pierceSoundPlayed = false;

	auto primary = fire(_action, _ammo, _targetVoxel, false);
	if (!primary.path)
	{
		if (_action.type == BA_THROW)
		{
			_action.result = "STR_UNABLE_TO_THROW_HERE";
			_action.clearTU();
		}
		else
		{
			if (_parent->getPanicHandled())
				_action.result = _action.weapon->getArcingShot(_action.type) ? "STR_NO_TRAJECTORY" : "STR_NO_LINE_OF_FIRE";
			_unit->abortTurn();
		}
		_parent->popState();
		return false;
	}

	// Both hands and all pellets share this hit log entry.
	if (_action.actor)
	{
		_parent->getSave()->appendToHitLog(HITLOG_NEW_SHOT, _action.actor->getFaction());
	}

	// One recoil per discharge, never for a throw or another guided waypoint.
	if (_action.type != BA_THROW && (_action.type != BA_LAUNCH || _originVoxel == TileEngine::invalid))
		_parent->getMap()->noteDischarge(_unit->getId());

	// A guided shell stays together until the last leg or a blocking hit.
	const bool waypoint = _action.type == BA_LAUNCH && _action.waypoints.size() > 1
		&& (primary.path->piercing || primary.impact == V_EMPTY);
	_simultaneous = !waypoint && _shells[0].split;
	if (!_takingTurns && _partnerShots > 0 && _action.type != BA_THROW && _action.type != BA_LAUNCH)
	{
		BattleAction other = _action;
		other.weapon = _action.dualWeapon;
		other.type = _action.dualType;
		other.dualWeapon = nullptr;
		auto *clip = other.weapon->getAmmoForAction(other.type);
		if (!clip || other.weapon->getArcingShot(other.type))
			_partnerShots = 0;
		else
		{
			Position target = _targetVoxel;
			if (other.freeAim)
				FirstPerson::freeAimTarget(_parent->getSave()->getBattleState(), other, target);
			auto partner = fire(other, clip, target, true);
			if (partner.path)
			{
				--_partnerShots;
				_simultaneous = true;
				addShell(std::move(primary), _action, _targetVoxel);
				addShell(std::move(partner), other, target);
			}
		}
	}
	// A successful pair already moved both paths into _rounds. Otherwise
	// fire the chosen gun alone, even if the partner failed its aim check.
	if (primary.path)
		addShell(std::move(primary), _action, _targetVoxel);
	showPaths();
	if (_simultaneous)
	{
		const auto *ammo = _ammo->getRules();
		_flightDistance = _exitTrailEnd = _hitElapsedMs = 0;
		_passedSq = -1;
		_geometryRevision = _parent->getSave()->geometryRevision();
		_aftermath = {};
		_hitFrameMs = std::max(FLIGHT_INTERVAL, ExplosionBState::pelletFrameInterval(ammo->getExplosionSpeed()));
		_hadContact = _rounds.front().path->piercing && _rounds.front().path->piercing->started();
		if (!_hadContact)
			_unit->rememberXP();
		// The presentation option may shorten playback, never change the result.
		const bool spread = _shells[0].split || (_rounds.back().partner && _shells[1].split);
		if (spread && !FirstPerson::pelletsInFlight(_parent->getSave()->getBattleState()))
			_fastForward = true;
	}
	return true;
}

// Return the next firing hand, or -1 at the end of the burst. Check the
// actual ammo cost as well as the shot count, including multi-charge clips.
int ProjectileFlyBState::nextGun() const
{
	if (_stopBurst)
		return -1;
	if (!_takingTurns)
	{
		if (_action.weapon->haveNextShotsForAction(_action.type, _action.autoShotCounter) && _action.weapon->getAmmoForAction(_action.type))
			return 0;
		return _partnerShots > 0 && _action.dualWeapon->getAmmoForAction(_action.dualType) ? 1 : -1;
	}

	const bool started = _action.autoShotCounter > 0 || _turnGuns[0].fired > 0 || _turnGuns[1].fired > 0;
	const int order[2] = { started ? 1 - _turnGun : 0, started ? _turnGun : 1 };
	for (int gun : order)
	{
		const TurnGun &turnGun = _turnGuns[gun];
		const int fired = gun == _turnGun ? _action.autoShotCounter : turnGun.fired; // (the gun firing now counts in the action)
		if (turnGun.weapon->haveNextShotsForAction(turnGun.type, fired) && turnGun.weapon->getAmmoForAction(turnGun.type))
		{
			return gun;
		}
	}
	return -1;
}

// Alternating guns each resume their own shot count. A new round sees
// the terrain and casualties left by the preceding round.
void ProjectileFlyBState::takeTurn(int gun)
{
	_turnGuns[_turnGun].fired = _action.autoShotCounter;
	_turnGun = gun;
	_action.weapon = _turnGuns[gun].weapon;
	_action.type = _turnGuns[gun].type;
	_action.autoShotCounter = _turnGuns[gun].fired;
	_ammo = _action.weapon->getAmmoForAction(_action.type);
}

/**
 * Roll each path and assign its payload once. The aimed round is first.
 *
 * Example UFO test ruleset. Reuse the rifle art and firing modes to test
 * a seven-pellet shotgun with two kinetic penetrators and five weak pellets.
 *
 * items:
 *   - type: STR_RIFLE
 *     compatibleAmmo: [STR_RIFLE_CLIP]
 *   - type: STR_RIFLE_CLIP
 *     power: 40
 *     damageType: 1              # Armour-piercing
 *     damageAlter: {ToTile: 1.0}
 *     shotgunPellets: 7          # Includes the aimed round
 *     shotgunSpecialPellets: 2   # Aimed plus one. Omit for all, 0 for none.
 *     shotgunSpread: 15
 *     shotgunNormalPower: 5      # Base power for the five ordinary pellets
 *     pierceType: 1              # Each special path spends its own power
 *     pierceKeepWalls: true      # Leave punctures in eligible walls
 *
 * Follow-through is separate. With shotgunFollowThrough enabled a later
 * special pellet can use a real opening. A puncture leaves the wall intact.
 */
void ProjectileFlyBState::addShell(Round aimed, BattleAction &action, Position aimPoint)
{
	if (!_simultaneous)
	{
		aimed.tracked = true;
		_rounds.push_back(std::move(aimed));
		return;
	}
	const bool partner = aimed.partner;
	auto *lead = aimed.path.get();
	auto &shell = _shells[partner];
	const auto &attack = shell.attack;
	auto *clip = attack.damage_item;
	lead->usePelletFlight();
	const auto *ammo = clip->getRules();
	const size_t first = _rounds.size(); // Exclude the other hand when choosing this shell's camera path.
	const bool useChoke = ammo->getShotgunBehaviorType() == 1;
	const int spread = ammo->getShotgunSpread();
	const int sprite = ammo->getShotgunPelletSprite();
	const int choke = action.weapon->getRules()->getShotgunChoke();
	const int firingAccuracy = useChoke ? 0 : BattleUnit::getFiringAccuracy(attack, _parent->getMod());

	// Choked shells spread around the aimed round's path, just short of impact.
	Position target = aimPoint;
	if (useChoke)
	{
		const Position end = lead->getEndPosition(Projectile::ItemDropVoxelOffset);
		if (end != _parent->getTileEngine()->getOriginVoxel(action, _parent->getSave()->getTile(_origin)))
		{
			target = end;
		}
	}

	const bool arcing = action.weapon->getArcingShot(action.type);
	if (arcing)
		lead->measureArc();
	shell.follow = ammo->getShotgunFollowThrough() && !arcing;
	const int special = ammo->getShotgunPellets() ? ammo->getShotgunSpecialPellets() : 1;
	_rounds.reserve(_rounds.size() + std::max(1, ammo->getShotgunPellets()));
	_rounds.push_back(std::move(aimed));
	// Assign by original index, including any pellet that will miss.
	for (int i = 1; i < ammo->getShotgunPellets(); ++i)
	{
		auto round = std::make_unique<Projectile>(_parent->getMod(), _parent->getSave(), action, _origin, target, clip);
		round->usePelletFlight();
		if (action.freeAim) round->spreadAsPellet();
		// The trail belongs to the path, even if it later becomes the camera projectile.
		if (sprite != Mod::NO_SURFACE)
			round->setBulletSprite(sprite);

		// Keep both OXCE spread formulas, including the penalty for each successive pellet.
		const double aim = useChoke ? (1.0 - spread / 100.0) * choke / 100.0
		                            : firingAccuracy / 100.0 * (action.dualWield ? FirstPerson::DualWieldAccuracy : 1.0) - i * 5.0 * spread / 100.0;
		// Copy the carrier's remaining power, then spend independently.
		if (lead->piercing && i < special)
			round->piercing = std::make_unique<ProjectilePenetration>(*lead->piercing);
		// The weapon determines flight geometry. Special status only changes
		// what happens at contact. Never send ordinary pellets along a chord.
		const int impact = trace(*round, std::max(0.0, aim), arcing);
		if (impact == V_EMPTY || (arcing && impact == V_OUTOFBOUNDS))
			continue;
		if (arcing)
			round->measureArc();
		_rounds.push_back({std::move(round), impact, i < special, false, partner});
	}

	// Pick a representative path for each hand. Prefer an in-map impact
	// nearest the aim point. Never reorder the payloads to follow the camera.
	auto priority = [&](const Round &p)
	{
		return std::make_pair(p.impact == V_OUTOFBOUNDS, Position::distanceSq(p.path->getEndPosition(), aimPoint));
	};
	auto focus = std::min_element(_rounds.begin() + first, _rounds.end(), [&](const Round &a, const Round &b)
	{
		return priority(a) < priority(b);
	});
	focus->tracked = true;

	// Each hand has its own sound budget, even with mixed ammunition.
	const int volume = (ammo->getShotgunPelletVolume() * 255 + 50) / 100;
	if (volume && ammo->getShotgunPellets() > 1)
		shell.soundsLeft = std::min(ammo->getShotgunPelletSoundLimit(), ammo->getShotgunPellets() - 1);
	if (shell.soundsLeft)
		shell.soundDistance = 255 - std::max(1, volume / shell.soundsLeft);
}

// The three cameras borrow the same paths. Refresh only at discharge and landings.
void ProjectileFlyBState::showPaths()
{
	auto *map = _parent->getMap();
	map->clearPellets();
	for (const auto &round : _rounds)
	{
		if (round.tracked && !round.landed)
		{
			if (round.partner)
				map->setPartnerProjectile(round.path.get());
			else if (map->getProjectile() != round.path.get())
				map->setProjectile(round.path.get());
		}
		else if (!round.landed)
			map->addPellet(round.path.get());
	}
}

// Detach borrowed pointers before deleting paths or handing strays to Map.
void ProjectileFlyBState::releasePaths()
{
	auto *map = _parent->getMap();
	map->setProjectile(nullptr);
	map->setPartnerProjectile(nullptr);
	map->clearPellets();
	if (!_simultaneous)
		map->noteShotLanded(_rounds.front().path.get(), false);
	std::vector<Projectile*> strays;
	for (auto &round : _rounds)
	{
		// A missed shot may still be visible. No further collision or payload
		// can occur after the last in-map impact.
		if (_simultaneous && !round.landed && round.impact == V_OUTOFBOUNDS && !_fastForward)
		{
			round.path->piercing.reset();
			strays.push_back(round.path.release());
		}
	}
	if (!strays.empty())
		map->addStrays(strays);
	_rounds.clear();
	FirstPerson::shotFinished(_parent->getSave());
	_fastForward = false;
}

// Stock rounds count voxel steps (including vapour and remaining steps
// after a puncture). Volleys advance to the next equal-distance group.
// Both clocks deliver contacts to the same resolver.
bool ProjectileFlyBState::fly()
{
	if (!_simultaneous)
	{
		auto &round = _rounds.front();
		auto &path = *round.path;
		// Preserve stock instant flight for a one-pellet shell or a
		// guided carrier. Wait for TU payment and camera setup first.
		if (_fastForward || (_ammo && _ammo->getRules()->getShotgunPellets()))
			path.skipTrajectory();
		if (path.move())
			return true;
		for (;;)
		{
			if (path.piercing)
				round.impact = path.piercing->impactOr(round.impact);
			if (_action.type == BA_THROW)
			{
				dropThrow(path);
				return false;
			}
			if (_action.type == BA_LAUNCH && _action.waypoints.size() > 1 && round.impact == V_EMPTY)
			{
				nextWaypoint(path);
				return false;
			}
			if (!resolveContact(round, true))
				return false;
			if (round.impact == V_EMPTY || path.moveRemaining())
				return true;
		}
	}

	// Start at contact. Carry the remainder so a 50 ms
	// hit animation keeps its cadence on the 16 ms projectile clock.
	auto *map = _parent->getMap();
	if (map->getExplosions()->empty())
		_hitElapsedMs = 0;
	else
	{
		_hitElapsedMs += FLIGHT_INTERVAL;
		if (_hitElapsedMs >= _hitFrameMs)
		{
			ExplosionBState::animateImpacts(map);
			_hitElapsedMs -= _hitFrameMs;
		}
	}
	_flightDistance += _rounds.front().path->getSpeed();
	if (advanceVolley(_fastForward ? std::numeric_limits<double>::infinity() : _flightDistance * _flightDistance))
		return true;
	finishVolley();
	return false;
}

/**
 * Pellets travel at equal speed. Use the squared length of the ray or arc.
 * Resolving each distance as a group keeps even a one-frame
 * shot identical to slow motion. Ties use launch order for damage rolls.
 */
bool ProjectileFlyBState::advanceVolley(double distanceSq)
{
	// Payloads are independent of wall behaviour. Even with follow-through
	// enabled, ordinary pellets and curved shots keep their pre-flight stops.
	for (;;)
	{
		// Invalidate once per change, between equal-time groups. A new
		// obstruction can bring even a former map miss into this group.
		const unsigned revision = _parent->getSave()->geometryRevision();
		// next is the earliest pending distance squared, including map exits.
		// hasContact distinguishes live targets from purely visual strays.
		bool hasContact = false;
		double next = std::numeric_limits<double>::infinity();
		for (auto &round : _rounds)
		{
			if (round.landed)
				continue;
			if (revision != _geometryRevision)
				round.path->recheckTerrain(round.impact, _passedSq);
			hasContact |= round.impact != V_OUTOFBOUNDS;
			next = std::min(next, round.path->contactDistanceSq());
		}
		_geometryRevision = revision;
		if (!std::isfinite(next) || (_hadContact && !hasContact && (_fastForward || _flightDistance >= _exitTrailEnd)))
			return false;
		if (next > distanceSq)
			break;

		// Check the whole group BEFORE applying any of its damage. A special
		// pellet may find its wall gone. Ordinary pellets keep the original stop.
		// Count pending hits per hand across all distances for the last
		// sound cue. A puncture can add another contact to the same hand.
		int hitsLeft[2] = {};
		bool clearExit = false; // A path emerged with no further targets.
		for (auto &round : _rounds)
		{
			if (round.landed)
				continue;
			if (_shells[round.partner].follow && round.special && round.impact != V_OUTOFBOUNDS && round.path->contactDistanceSq() == next)
			{
				round.path->recheckTerrain(round.impact, _passedSq, true);
				clearExit |= round.impact == V_OUTOFBOUNDS;
			}
			if (round.impact != V_OUTOFBOUNDS)
				++hitsLeft[round.partner];
		}

		// Every path tied at this distance has committed to its stop.
		// Resolve in launch order before checking changed terrain again.
		_passedSq = next;
		for (auto &round : _rounds)
		{
			if (round.landed || round.path->contactDistanceSq() != next)
				continue;
			round.path->advancePellet(next);
			round.landed = true;
			if (round.impact != V_OUTOFBOUNDS)
			{
				_hadContact = true;
				if (resolveContact(round, --hitsLeft[round.partner] == 0))
				{
					round.landed = false;
					if (round.impact == V_OUTOFBOUNDS)
						clearExit = true;
					else
						++hitsLeft[round.partner];
				}
			}
			if (round.tracked && round.landed)
			{
				auto *map = _parent->getMap();
				map->noteShotLanded(round.path.get(), round.partner);
				if (round.partner) map->setPartnerProjectile(nullptr);
				else map->setProjectileLanded(true);
			}
		}
		showPaths();
		// Show a pellet emerging even if there is nothing left to hit.
		// One tile is enough. Never follow strays to a distant map edge.
		if (clearExit)
			_exitTrailEnd = std::sqrt(next) + 16;
	}

	_passedSq = distanceSq;
	for (auto &round : _rounds)
	{
		if (!round.landed)
			round.path->advancePellet(distanceSq);
	}
	return true;
}

// Return true only if this exact path continues past the contact.
// "last" selects the presentation for one hand. Payloads were fixed at launch.
bool ProjectileFlyBState::resolveContact(Round &round, bool last)
{
	auto &shell = _shells[round.partner];
	const auto &attack = shell.attack;
	const auto *ammo = attack.damage_item->getRules();
	const auto *weapon = attack.weapon_item->getRules();
	const auto *powerRule = weapon->getIgnoreAmmoPower() ? weapon : ammo;
	// "lead" preserves stock range rounding even when another round is tracked.
	const bool lead = round.lead;
	const bool exit = round.impact == V_OUTOFBOUNDS;
	const int radius = !exit && round.special ? ammo->getExplosionRadius(attack) : 0;
	const bool blast = radius != 0;
	const auto *damage = round.special ? ammo->getDamageType() : ammo->getShotgunNormalDamageType();
	// Preserve OXCE's zero-range exception only for its original direct
	// aimed pellet. Ordinary and piercing rounds pay falloff for the full
	// flight, including earlier legs of a guided shot.
	const bool piercing = round.special && bool(round.path->piercing);
	const bool stockLead = ammo->getShotgunPellets() && lead && round.special && !piercing && damage->isDirect();
	float range = 0;
	if (!stockLead)
	{
		range = _range + (_simultaneous ? round.path->getPathLength() : round.path->getDistance());
		if (lead)
			range = static_cast<int>(range);
	}
	// OXCE detonates just in front of solid terrain and directly on units.
	const int offset = blast && round.impact != V_UNIT ? Projectile::ItemDropVoxelOffset : 0;
	const auto pos = round.path->getLastPositions(offset);
	// Sample the last leg before piercing can extend it. A sprite can hang
	// over a tile edge. Its final contact is moved onto the unit for damage,
	// so use the preceding flight sample to measure the incoming direction.
	Position approach;
	if (blast && round.impact == V_UNIT && Options::oxceDirectionalExplosiveHits)
	{
		const auto from = round.path->getPosition(-Position::TileXY / 2);
		const auto tip = FirstPerson::spriteHitboxes(_parent->getSave()->getBattleState())
			? round.path->getPosition(-1) : pos.last;
		approach = from - (tip == from ? pos.last : tip);
	}
	// The stock explosion state counts hits after its damage. Inline hits
	// must record the victim first, before piercing can change the path.
	if (piercing && !_simultaneous && !exit && !round.path->piercing->started())
		_unit->rememberXP();
	auto *victim = round.impact == V_UNIT && (piercing || _simultaneous) ? projectileHitUnit(pos.last, attack) : nullptr;
	int power = 0;
	if (!exit && (piercing || _simultaneous))
	{
		// An ordinary pellet may override ammo power, but never weapon power.
		const int base = !round.special && !weapon->getIgnoreAmmoPower()
			? ammo->getShotgunNormalPowerBonus(attack) : powerRule->getPowerBonus(attack);
		power = base - powerRule->getPowerRangeReduction(range);
		const bool continues = piercing && pierce(round, base, power, blast);
		if (!piercing && !blast)
			_parent->getTileEngine()->hit(attack, pos.last, power, damage);
		if (_simultaneous && victim && victim->getHealth() <= 0)
		{
			// A piercing explosive can kill by entry before it detonates.
			const auto *type = blast ? _parent->getMod()->getDamageType(ammo->getPierceAOEDamageType()) : damage;
			_aftermath.kills.push_back({victim, type, attack});
		}
		if (continues)
			return true;
	}

	// A lone round lets OXCE run the terminal state immediately. A group
	// applies damage inline and defers deaths and spawns until all land.
	if (!_simultaneous)
	{
		const bool lower = finishShot();
		if (exit && !(piercing && round.path->piercing->started()))
		{
			if (lower)
				_unit->aim(false);
			return false;
		}
		auto *end = new ExplosionBState(_parent, pos, attack, nullptr, lower, static_cast<int>(range));
		end->setDirectImpact(approach);
		if (piercing)
			end->finishPiercing(exit || power <= 0, power, radius);
		_parent->statePushFront(end);
		if (piercing)
			_unit->nerfXP();
		else if (round.impact == V_UNIT)
			projectileHitUnit(pos.last, attack);
		return false;
	}

	if (blast && power > 0)
		_parent->getTileEngine()->explode(attack, pos.last, power, damage, radius, true, &_aftermath, approach);

	if ((blast || piercing) && power <= 0)
		return false;
	if (round.special && (ammo->getSpawnUnit() || ammo->getSpawnItem()))
		_aftermath.spawns.push_back({pos.before.toTile(), attack});
	// Only the representative path from each gun can pull the view. A
	// piercing round reaches this point only after its last crossing.
	if (round.tracked)
		_parent->getMap()->projectileCamera().landed(pos.last, blast);
	else if (!blast)
		FirstPerson::pelletLanded(_parent->getSave()->getBattleState(), pos.last, round.path->getPosition(-12),
			round.impact, attack.weapon_item, attack.damage_item);
	showPelletHit(shell, pos.last, blast, power, last);
	return false;
}

/** One sprite per impact. Even a large explosive shell stays within one
 * sound budget, without queueing a blocking explosion state per round. */
void ProjectileFlyBState::showPelletHit(Shell &shell, Position pos, bool blast, int power, bool last)
{
	const auto *ammo = shell.attack.damage_item->getRules();
	const bool areaAmmo = !ammo->getDamageType()->isDirect();
	// X1.PCK blast frames are not valid SMOKE.PCK bullet frames.
	int frame = blast || (last && !areaAmmo) ? ammo->getHitAnimation() : ammo->getShotgunPelletHitAnimation();
	const int frames = ammo->getHitAnimationFrames();
	if (frame != Mod::NO_SURFACE)
	{
		if (blast && _parent->getDepth() > 0)
			frame -= frames > 0 ? frames : Explosion::EXPLODE_FRAMES;
		if (frame >= 0)
		{
			auto *effect = new Explosion(pos, frame, 0, blast, false, frames);
			_parent->getMap()->getExplosions()->push_back(effect);
			if (blast)
				FirstPerson::blastPlaced(_parent->getSave()->getBattleState(), effect, nullptr, pos);
		}
	}

	playPelletSound(shell, pos, blast, power, last);
}

// Spend a slot only when a sample exists. The last cue has its own volume.
void ProjectileFlyBState::playPelletSound(Shell &shell, Position pos, bool blast, int power, bool last)
{
	if (!last && !shell.soundsLeft)
		return;
	const auto *ammo = shell.attack.damage_item->getRules();
	const int volumePower = ammo->getPowerForAnimation() > 0 ? ammo->getPowerForAnimation() : power;
	const int boom = volumePower <= 80 ? Mod::SMALL_EXPLOSION : Mod::LARGE_EXPLOSION;
	const int sound = ammo->getShotgunPelletSound(blast, last, blast ? boom : Mod::NO_SOUND);
	if (sound == Mod::NO_SOUND)
		return;

	if (!last)
		--shell.soundsLeft;
	_parent->playSound(sound, pos.toTile(), last ? 0 : shell.soundDistance);
}

// All waypoints share a camera. End tracking only on the final leg.
void ProjectileFlyBState::deinit()
{
	if (!_nextLeg) _parent->getMap()->finishProjectileCamera();
	_parent->getMap()->setFollowProjectile(true);
}

// A thrown item can trigger its fuse on landing or remain as a ground item.
void ProjectileFlyBState::dropThrow(Projectile &path)
{
	const auto &attack = _shells[0].attack;
	_parent->getMap()->resetCameraSmoothing();
	Position pos = path.getPosition(Projectile::ItemDropVoxelOffset).toTile();
	if (pos.y > _parent->getSave()->getMapSizeY())
	{
		pos.y--;
	}
	if (pos.x > _parent->getSave()->getMapSizeX())
	{
		pos.x--;
	}

	_parent->getMod()->getSoundByDepth(_parent->getDepth(), Mod::ITEM_DROP)->play(-1, _parent->getMap()->getSoundAngle(pos));
	const RuleItem *ruleItem = _action.weapon->getRules();
	if (_action.weapon->fuseThrowEvent())
	{
		if (ruleItem->getBattleType() == BT_GRENADE || ruleItem->getBattleType() == BT_PROXIMITYGRENADE)
		{
			// it's a hot grenade to explode immediately
			_parent->statePushFront(new ExplosionBState(_parent, path.getLastPositions(Projectile::ItemDropVoxelOffset), attack));
		}
		else
		{
			_parent->getSave()->removeItem(_action.weapon);
		}
	}
	else
	{
		_parent->dropItem(pos, _action.weapon);
		if (_unit->getFaction() != FACTION_PLAYER && ruleItem->isGrenadeOrProxy())
		{
			_parent->getTileEngine()->setDangerZone(pos, ruleItem->getExplosionRadius(attack), _action.actor);
		}
	}
}

// The next leg inherits range, remaining power and playback state.
void ProjectileFlyBState::nextWaypoint(Projectile &path)
{
	_origin = _action.waypoints.front();
	_action.waypoints.pop_front();
	_action.target = _action.waypoints.front();
	_nextLeg = true;
	ProjectileFlyBState *next = new ProjectileFlyBState(_parent, _action, _origin, _range + path.getDistance());
	next->_pierceSoundPlayed = _pierceSoundPlayed;
	next->_incoming = std::move(path.piercing);
	next->setOriginVoxel(path.getPosition(-1));
	if (_origin == _action.target)
	{
		next->targetFloor();
	}
	next->_fastForward = _fastForward;
	_parent->statePushNext(next);
}

// Count a discharge once, regardless of pellet count, crossings or misses.
// Return whether this is the end of the burst for both hands.
bool ProjectileFlyBState::finishShot()
{
	auto *target = _parent->getSave()->getTile(_action.target)->getUnit();
	if (target && target != _unit)
		target->getStatistics()->shotAtCounter++;
	_parent->getMap()->resetCameraSmoothing();
	if (_action.type == BA_LAUNCH)
		_action.weapon->spendAmmoForAction(_action.type, _parent->getSave());
	return nextGun() < 0;
}

// Close the XP window once. Process deaths and spawns after the last hit
// so a newly spawned unit cannot be struck by its own shell.
void ProjectileFlyBState::finishVolley()
{
	const bool lower = finishShot();
	_unit->nerfXP();
	if (_hadContact)
		_parent->statePushFront(new ExplosionBState(_parent, _shells[0].attack, lower, std::move(_aftermath)));
	else if (lower)
		_unit->aim(false);
}

// Finish every flight before starting another discharge. Once both
// weapons finish, return control to the normal reaction-fire checks.
void ProjectileFlyBState::think()
{
	_parent->getSave()->getBattleState()->clearMouseScrollingState();
	if (!_rounds.empty())
	{
		if (!fly())
			releasePaths();
		return;
	}

	bool hasFloor = _action.actor->haveNoFloorBelow() == false;
	// IDCLIP keeps airborne shooters aloft for their whole burst (#206).
	bool unitCanFly = _action.actor->getMovementType() == MT_FLY || FirstPerson::noclipFloats(_parent->getSave()->getBattleState(), _action.actor);

	const int gun = nextGun();
	if (gun >= 0
		&& !_action.actor->isOut()
		&& (hasFloor || unitCanFly))
	{
		if (createNewProjectile(gun))
			_parent->getMap()->projectileCamera().newRound(nextGun() < 0);
		if (!_parent->getMap()->projectileCamera().steady() && _action.cameraPosition.z != -1)
		{
			_parent->getMap()->getCamera()->setMapOffset(_action.cameraPosition);
			_parent->getMap()->invalidate();
		}
	}
	else
	{
		if (_takingTurns)
		{
			takeTurn(0); // (dual wield: the action is the chosen gun's again)
		}
		if (!_parent->getMap()->projectileCamera().steady() && _action.cameraPosition.z != -1 && _action.waypoints.size() <= 1)
		{
			_parent->getMap()->getCamera()->setMapOffset(_action.cameraPosition);
			_parent->getMap()->invalidate();
		}
		if (!_parent->getSave()->getUnitsFalling() && _parent->getPanicHandled())
		{
			_parent->getTileEngine()->checkReactionFire(_unit, _action);
		}
		if (!_unit->isOut())
		{
			_unit->abortTurn();
		}
		if (_parent->getSave()->getSide() == FACTION_PLAYER || _parent->getSave()->getDebugMode())
		{
			_parent->setupCursor();
		}
		_parent->convertInfected();
		_parent->popState();
	}
}

/**
 * Flying projectiles cannot be cancelled,
 * but they can be "skipped".
 */
void ProjectileFlyBState::cancel()
{
	if (!_rounds.empty())
	{
		_fastForward = true;
		const Position p = _parent->getMap()->getProjectile()->getEndPosition().toTile();
		if (!_parent->getMap()->projectileCamera().steady() && !_parent->getMap()->getCamera()->isOnScreen(p, false, 0, false))
			_parent->getMap()->getCamera()->centerOnPosition(p);
	}
	if (_parent->areAllEnemiesNeutralized())
	{
		// A battle that resumes after auto-end must not restart either gun.
		_stopBurst = true;
	}
}

/**
 * Validates the throwing range.
 * @param action Pointer to throw action.
 * @param origin Position to throw from.
 * @param target Tile to throw to.
 * @param depth Battlescape depth.
 * @return True when the range is valid.
 */
bool ProjectileFlyBState::validThrowRange(BattleAction *action, Position origin, Tile *target, int depth)
{
	// Horizontal range uses tiles. The throw arc uses voxels for height and reach.
	if (action->type != BA_THROW)
	{
		return true;
	}
	int xdiff = action->target.x - action->actor->getPosition().x;
	int ydiff = action->target.y - action->actor->getPosition().y;
	int realDistanceSq = (xdiff * xdiff) + (ydiff * ydiff);

	int compatibilityDistanceSq = action->actor->distance3dToPositionSq(action->target); // 3d distance for compatibility with Map::drawTerrain()
	if (action->weapon->getRules()->isOutOfThrowRange(compatibilityDistanceSq, depth))
	{
		// if out of item's throw range, stop... no need to check weight- and strength-based range
		return false;
	}

	double realDistance = sqrt((double)realDistanceSq);

	// The arc lands two voxels above the local surface. Add half a tile
	// to horizontal reach before converting from 16-voxel tiles.
	int offset = 2;
	int zd = (origin.z)-((action->target.z * 24 + offset) - target->getTerrainLevel());
	int weight = action->weapon->getTotalWeight();
	double maxDistance = (getMaxThrowDistance(weight, action->actor->getBaseStats()->strength, zd) + 8) / 16.0;

	if (depth > 0 && Mod::EXTENDED_UNDERWATER_THROW_FACTOR > 0)
	{
		maxDistance = maxDistance * (double)Mod::EXTENDED_UNDERWATER_THROW_FACTOR / 100.0;
	}

	return realDistance <= maxDistance;
}

/**
 * Integrate the throw in half-tile steps until landing or free fall.
 * @param weight the weight of the object.
 * @param strength the strength of the thrower.
 * @param level the difference in height between the thrower and the target.
 * @return Horizontal reach in voxels.
 */
int ProjectileFlyBState::getMaxThrowDistance(int weight, int strength, int level)
{
	double curZ = level + 0.5;
	double dz = 1.0;
	int dist = 0;
	while (dist < 4000) //just in case
	{
		dist += 8;
		if (dz<-1)
			curZ -= 8;
		else
			curZ += dz * 8;

		if (curZ < 0 && dz < 0) //roll back
		{
			dz = std::max(dz, -1.0);
			if (std::abs(dz)>1e-10) //rollback horizontal
				dist -= curZ / dz;
			break;
		}
		dz -= (double)(50 * weight / strength)/100;
		if (dz <= -2.0) //become falling
			break;
	}
	return dist;
}

/**
 * Set the origin voxel, used for the blaster launcher.
 * @param pos the origin voxel.
 */
void ProjectileFlyBState::setOriginVoxel(const Position& pos)
{
	_originVoxel = pos;
}

/**
 * Set the boolean flag to angle a blaster bomb towards the floor.
 */
void ProjectileFlyBState::targetFloor()
{
	_targetFloor = true;
}

// Credit friendly fire on any hit, but count marksmanship only for the
// intended target. A tall unit may extend into the tile above its feet.
BattleUnit *ProjectileFlyBState::projectileHitUnit(Position pos, const BattleActionAttack &attack)
{
	BattleUnit *victim = _parent->getSave()->getTile(pos.toTile())->getOverlappingUnit(_parent->getSave());
	BattleUnit *targetVictim = _parent->getSave()->getTile(_action.target)->getUnit(); // Who we were aiming at (not necessarily who we hit)
	if (victim && !victim->isOut())
	{
		victim->getStatistics()->hitCounter++;
		if (_unit->getOriginalFaction() == FACTION_PLAYER && victim->getOriginalFaction() == FACTION_PLAYER)
		{
			victim->getStatistics()->shotByFriendlyCounter++;
			_unit->getStatistics()->shotFriendlyCounter++;
		}
		if (victim == targetVictim) // Hit our target
		{
			int distanceSq = _action.actor->distance3dToUnitSq(victim);
			int distance = (int)std::ceil(sqrt(float(distanceSq)));
			int accuracy = BattleUnit::getFiringAccuracy(attack, _parent->getMod());

			{
				int upperLimit, lowerLimit;
				int dropoff = attack.weapon_item->getRules()->calculateLimits(upperLimit, lowerLimit, _parent->getSave()->getDepth(), attack.type);

				if (distance > upperLimit)
				{
					accuracy -= (distance - upperLimit) * dropoff;
				}
				else if (distance < lowerLimit)
				{
					accuracy -= (lowerLimit - distance) * dropoff;
				}
				if (accuracy < 0)
				{
					accuracy = 0;
				}
			}

			_unit->getStatistics()->shotsLandedCounter++;
			if (distance > 30)
			{
				_unit->getStatistics()->longDistanceHitCounter++;
			}
			if (accuracy < distance)
			{
				_unit->getStatistics()->lowAccuracyHitCounter++;
			}
		}
		// Death processing waits for the shell. Later hits cannot claim the kill.
		if (victim->getHealth() > 0)
			return victim;
	}
	return nullptr;
}

}
