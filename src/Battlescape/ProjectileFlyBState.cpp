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
#include "ExplosionBState.h"
#include "Projectile.h"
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

/**
 * Sets up an ProjectileFlyBState.
 */
ProjectileFlyBState::ProjectileFlyBState(BattlescapeGame *parent, BattleAction action, Position origin, int range) : BattleState(parent, action), _unit(0), _ammo(0), _origin(origin), _originVoxel(-1,-1,-1), _projectileImpact(0), _range(range), _initialized(false), _targetFloor(false)
{
}

ProjectileFlyBState::ProjectileFlyBState(BattlescapeGame *parent, BattleAction action) : BattleState(parent, action), _unit(0), _ammo(0), _origin(action.actor->getPosition()), _originVoxel(-1,-1,-1), _projectileImpact(0), _range(0), _initialized(false), _targetFloor(false)
{
	// The click queues a turn before the first shot. Remember Alt even if released during that turn.
	_altAtOrder = action.cameraPosition.z != -1 && parent->getSave()->isAltPressed(true);
}

/**
 * Deletes the ProjectileFlyBState.
 */
ProjectileFlyBState::~ProjectileFlyBState()
{
	if (_partner)
	{
		if (_parent->getMap()->getPartnerProjectile() == _partner) _parent->getMap()->setPartnerProjectile(nullptr);
		delete _partner;
	}
	dropPellets(_pellets);
	dropPellets(_partnerPellets);
}

/**
 * Initializes the sequence:
 * - checks if the shot is valid,
 * - calculates the base accuracy.
 */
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

	//test TU only on first lunch waypoint or normal shoot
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
		// dual wield: the other gun fires along if it has the time units; they are paid when its first round goes (createPartnerProjectile, takeTurn);
		// the pair costs the more expensive gun's shot and a tenth more, so it pays the rest beyond this gun's (FirstPerson::dualWieldCharge)
		_partnerCharge = BattleActionCost(_action.dualType, _unit, _action.dualWeapon);
		_partnerCharge.Time = FirstPerson::dualWieldCharge(_action.Time, _partnerCharge.Time);
		_partnerCharge.Energy = FirstPerson::dualWieldCharge(_action.Energy, _partnerCharge.Energy);
		if (_partnerCharge.haveTU())
		{
			_partnerShots = _action.dualWeapon->getActionConf(_action.dualType)->shots;
		}
		// the two guns take turns round by round (see takeTurn), unless they fire as a volley
		// (straight shots only: an arcing pair is fired gun after gun by the first-person view)
		_turnGuns[0].weapon = _action.weapon;
		_turnGuns[0].type = _action.type;
		_turnGuns[1].weapon = _action.dualWeapon;
		_turnGuns[1].type = _action.dualType;
		_takingTurns = !_action.dualVolley && _partnerShots > 0 && !_action.weapon->getArcingShot(_action.type) && !_action.dualWeapon->getArcingShot(_action.dualType);
		if (_takingTurns && _action.sprayTargeting)
		{
			_sprayTargets.assign(_action.waypoints.begin(), _action.waypoints.end()); // (the spray's points, for the other gun's rounds: see createNewProjectile)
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
			map->projectileCamera().newRound(noMoreShotsToShoot());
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

/**
 * Tries to create a projectile sprite and add it to the map,
 * calculating its trajectory.
 * @return True, if the projectile was successfully created.
 */
bool ProjectileFlyBState::createNewProjectile()
{
	// (dual wield taking turns: this round is the next gun's, see takeTurn)
	if (_takingTurns)
	{
		takeTurn(std::max(0, nextTurnGun()));
	}
	++_action.autoShotCounter;
	_hitQueued = false;
	FirstPerson::shotStarted(); // (OpenXcom3D: setting "Gore", the hits after it are this round's, a shotgun's pellets summed)

	// Special handling for "spray" auto-attack, get target positions from the action's waypoints, starting from the back
	if (_action.sprayTargeting)
	{
		// Since we're just spraying, target the middle of the tile
		// (OpenXcom3D, dual wield taking turns: the other gun's rounds sweep the same points, each round its own of them;
		// the list is the chosen gun's to use up. Each gun's round took a point off it, and the burst ended, or read
		// past the list's end, after one gun's worth of rounds: GitHub issue #205.)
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

	// an FPS-style shot (first-person view): each round where the view aims it now (recoil climbs)
	if (_action.freeAim)
	{
		FirstPerson::freeAimTarget(_parent->getSave()->getBattleState(), _action, _targetVoxel);
	}

	// create a new projectile
	Projectile *projectile = new Projectile(_parent->getMod(), _parent->getSave(), _action, _origin, _targetVoxel, _ammo);

	// add the projectile on the map
	_parent->getMap()->setProjectile(projectile);

	// set the speed of the state think cycle to 16 ms (roughly one think cycle per frame)
	_parent->setStateInterval(1000/60);

	// let it calculate a trajectory
	_projectileImpact = V_EMPTY;

	double accuracyDivider = 100.0;
	// berserking units are half as accurate
	if (!_parent->getPanicHandled())
	{
		accuracyDivider = 200.0;
	}
	if (_action.dualWield)
	{
		accuracyDivider /= FirstPerson::DualWieldAccuracy; // both hands at once (first-person view): less accurate
	}

	BattleActionAttack attack = BattleActionAttack::GetAferShoot(_action, _ammo);
	if (_action.type == BA_THROW)
	{
		_projectileImpact = projectile->calculateThrow(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / accuracyDivider);
		const RuleItem *ruleItem = _action.weapon->getRules();
		if (_projectileImpact == V_FLOOR || _projectileImpact == V_UNIT || _projectileImpact == V_OBJECT)
		{
			if (_unit->getFaction() != FACTION_PLAYER && ruleItem->isGrenadeOrProxy())
			{
				_action.weapon->setFuseTimer(ruleItem->getFuseTimerDefault());
			}
			_action.weapon->moveToOwner(nullptr);
			if (_action.weapon->getGlow())
			{
				_parent->getTileEngine()->calculateLighting(LL_UNITS, _unit->getPosition());
				_parent->getTileEngine()->calculateFOV(_unit->getPosition(), _action.weapon->getGlowRange(), false);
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
			// unable to throw here
			delete projectile;
			_parent->getMap()->setProjectile(0);
			_action.result = "STR_UNABLE_TO_THROW_HERE";
			_action.clearTU();
			_parent->popState();
			return false;
		}
	}
	else if (_action.weapon->getArcingShot(_action.type)) // special code for the "spit" trajectory
	{
		_projectileImpact = projectile->calculateThrow(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / accuracyDivider);
		if (_projectileImpact != V_EMPTY && _projectileImpact != V_OUTOFBOUNDS)
		{
			// set the soldier in an aiming position
			_unit->aim(true);
			// and we have a lift-off
			if (_ammo->getRules()->getFireSound() != Mod::NO_SOUND)
			{
				_parent->getMod()->getSoundByDepth(_parent->getDepth(), _ammo->getRules()->getFireSound())->play(-1, _parent->getMap()->getSoundAngle(_unit->getPosition()));
			}
			else if (_action.weapon->getRules()->getFireSound() != Mod::NO_SOUND)
			{
				_parent->getMod()->getSoundByDepth(_parent->getDepth(), _action.weapon->getRules()->getFireSound())->play(-1, _parent->getMap()->getSoundAngle(_unit->getPosition()));
			}
			if (_action.type != BA_LAUNCH)
			{
				_action.weapon->spendAmmoForAction(_action.type, _parent->getSave());
			}
		}
		else
		{
			// no line of fire
			delete projectile;
			_parent->getMap()->setProjectile(0);
			if (_parent->getPanicHandled())
			{
				_action.result = "STR_NO_TRAJECTORY";
			}
			_unit->abortTurn();
			_parent->popState();
			return false;
		}
	}
	else
	{
		if (_originVoxel != TileEngine::invalid)
		{
			_projectileImpact = projectile->calculateTrajectory(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / accuracyDivider, _originVoxel, false);
		}
		else
		{
			_projectileImpact = projectile->calculateTrajectory(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / accuracyDivider);
		}
		if (_targetVoxel != TileEngine::invalid.toVoxel() && (_projectileImpact != V_EMPTY || _action.type == BA_LAUNCH))
		{
			// set the soldier in an aiming position
			_unit->aim(true);
			// and we have a lift-off
			if (_ammo->getRules()->getFireSound() != Mod::NO_SOUND)
			{
				_parent->getMod()->getSoundByDepth(_parent->getDepth(), _ammo->getRules()->getFireSound())->play(-1, _parent->getMap()->getSoundAngle(projectile->getOrigin()));
			}
			else if (_action.weapon->getRules()->getFireSound() != Mod::NO_SOUND)
			{
				_parent->getMod()->getSoundByDepth(_parent->getDepth(), _action.weapon->getRules()->getFireSound())->play(-1, _parent->getMap()->getSoundAngle(projectile->getOrigin()));
			}
			if (_action.type != BA_LAUNCH)
			{
				_action.weapon->spendAmmoForAction(_action.type, _parent->getSave());
			}
		}
		else
		{
			// no line of fire
			delete projectile;
			_parent->getMap()->setProjectile(0);
			if (_parent->getPanicHandled())
			{
				_action.result = "STR_NO_LINE_OF_FIRE";
			}
			_unit->abortTurn();
			_parent->popState();
			return false;
		}
	}

	if (_action.type != BA_THROW && _action.type != BA_LAUNCH)
		_unit->getStatistics()->shotsFiredCounter++;

	// hit log - new bullet
	if (_action.actor)
	{
		_parent->getSave()->appendToHitLog(HITLOG_NEW_SHOT, _action.actor->getFaction());
	}

	// One recoil per discharge, never for a throw or another guided waypoint.
	if (_action.type != BA_THROW && (_action.type != BA_LAUNCH || _originVoxel == TileEngine::invalid))
		_parent->getMap()->noteDischarge(_unit->getId());
	// (dual wield as a volley: the other gun's round flies beside this one; taking turns, it has a turn of its own)
	if (!_takingTurns)
	{
		createPartnerProjectile();
	}
	createPellets();
	startGroup(); // (each pellet on its own, its setting on)
	return true;
}

/**
 * Dual wield taking turns: which gun fires the next round: the other one than the last round's
 * (the chosen gun first), or the same one again when the other has no rounds left, so each fires
 * its own mode's full burst (a player's report: a 4-round and a 5-round gun fired 4 and 1; now
 * A B A B A B A B B). A gun is done when its mode's rounds are fired or it's out of ammo.
 * @return The gun (0 the chosen one, 1 the other), or -1 when neither has a round left.
 */
int ProjectileFlyBState::nextTurnGun() const
{
	const bool started = _action.autoShotCounter > 0 || _turnGuns[0].fired > 0 || _turnGuns[1].fired > 0;
	const int order[2] = { started ? 1 - _turnGun : 0, started ? _turnGun : 1 };
	for (int gun : order)
	{
		const TurnGun &turnGun = _turnGuns[gun];
		const int fired = gun == _turnGun ? _action.autoShotCounter : turnGun.fired; // (the gun firing now counts in the action)
		const BattleItem *ammo = static_cast<const BattleItem*>(turnGun.weapon)->getAmmoForAction(turnGun.type);
		if (ammo && ammo->getAmmoQuantity() != 0 && turnGun.weapon->haveNextShotsForAction(turnGun.type, fired))
		{
			return gun;
		}
	}
	return -1;
}

/**
 * Dual wield taking turns (a player's report: two guns fired "ESSENTIALLY like a 2 round shotgun",
 * both rounds traced at once and landing together, so they couldn't burst through two enemies in
 * a row as an auto burst's rounds do): makes the next round a gun's. The action fires that gun's
 * weapon, mode and ammo, counting that gun's rounds, so the rest is the game's own round, as in
 * an auto burst: its sound, accuracy (cut for both guns, see DualWieldAccuracy) and trace when it
 * leaves, its hit, deaths and walls resolved before the next one, the hit and experience counted
 * for that gun. The other gun pays its share of the pair's time units with its first round.
 * @param gun The gun (0 the chosen one, 1 the other).
 */
void ProjectileFlyBState::takeTurn(int gun)
{
	_turnGuns[_turnGun].fired = _action.autoShotCounter;
	_turnGun = gun;
	_action.weapon = _turnGuns[gun].weapon;
	_action.type = _turnGuns[gun].type;
	_action.autoShotCounter = _turnGuns[gun].fired;
	_ammo = _action.weapon->getAmmoForAction(_action.type);
	if (gun == 1 && !_partnerPaid)
	{
		_partnerCharge.spendTU();
		_partnerPaid = true;
	}
}

/**
 * A shotgun's pellet lands at the end of its path, the game's own way: its hit on a unit, its puff
 * and its damage there (for a pellet traced as the round lands, or, in the first-person view, one
 * that flew beside it). The weapon and ammo are this state's action's (for the other gun's pellets
 * they're swapped in, see partnerHit).
 * @param proj The pellet.
 * @param impact What its path meets (V_OUTOFBOUNDS: nothing in the map).
 * @param attack The shot's attack.
 * @param offset Where on its path the hit goes (two steps back for an explosive).
 * @return Its puff, put on the map; null if it left the map.
 */
Explosion *ProjectileFlyBState::pelletLands(Projectile *proj, int impact, const BattleActionAttack &attack, int offset)
{
	// as above: skip the shot to the end of it's path
	proj->skipTrajectory();
	// insert an explosion and hit
	if (impact != V_OUTOFBOUNDS)
	{
		if (impact == V_UNIT)
		{
			projectileHitUnit(proj->getPosition(offset));
		}
		Explosion *explosion = new Explosion(proj->getPosition(offset), _ammo->getRules()->getHitAnimation(), 0, false, false, _ammo->getRules()->getHitAnimationFrames());
		int power = 0;
		if (_action.weapon->getRules()->getIgnoreAmmoPower())
		{
			power = _action.weapon->getRules()->getPowerBonus(attack) - _action.weapon->getRules()->getPowerRangeReduction(proj->getDistance());
		}
		else
		{
			power = _ammo->getRules()->getPowerBonus(attack) - _ammo->getRules()->getPowerRangeReduction(proj->getDistance());
		}
		_parent->getMap()->getExplosions()->push_back(explosion);
		_parent->getSave()->getTileEngine()->hit(attack, proj->getPosition(offset), power, _ammo->getRules()->getDamageType());
		// (first-person view: each pellet heard, and marked in the 3D view as the round is)
		FirstPerson::pelletLanded(_parent->getSave()->getBattleState(), proj->getPosition(offset), proj->getPosition(offset - 12), impact, _action.weapon, _ammo);

		//do not work yet
//									if (_ammo->getRules()->getExplosionRadius(_unit) != 0)
//									{
//										_parent->getTileEngine()->explode({ _action, _ammo }, proj->getPosition(offset), _ammo->getRules()->getPower(), _ammo->getRules()->getDamageType(), _ammo->getRules()->getExplosionRadius(), _unit);
//									}
		return explosion;
	}
	return nullptr;
}

/**
 * A shotgun's pellets in flight (first-person view, setting "Shotgun pellets in flight"): traced
 * now as the game traces them when the round lands (see tracePellets), each kept flying beside the
 * round if it goes anywhere; they hit as the round lands (see think). Otherwise the round skips to
 * its end and the pellets are traced there, as the game does.
 */
void ProjectileFlyBState::createPellets()
{
	_pelletsFly = false;
	if (_action.type == BA_THROW || !_ammo || _ammo->getRules()->getShotgunPellets() == 0 || !_ammo->getRules()->getDamageType()->isDirect()
		|| !FirstPerson::pelletsInFlight(_parent->getSave()->getBattleState()))
	{
		return;
	}
	_pelletsFly = true;
	tracePellets(_action, _ammo, _targetVoxel, *_parent->getMap()->getProjectile(), _pellets);
	showPellets();
}

/**
 * Traces a shotgun round's extra pellets as the game does when it lands: from the shot's origin, at
 * the end of the round's path (two steps short) for the spread-and-choke kind, else at the round's
 * target, each spread by its kind's rule; those that go anywhere are kept.
 * @param action The shot (the weapon, its mode, whether both guns fire at once).
 * @param ammo The round's ammo.
 * @param target The point the round was fired at.
 * @param round The round (its path traced already).
 * @param into Gets each pellet kept, with what its path meets.
 */
void ProjectileFlyBState::tracePellets(const BattleAction &action, BattleItem *ammo, const Position &target, const Projectile &round, std::vector<std::pair<Projectile*, int>> &into)
{
	const BattleActionAttack attack = BattleActionAttack::GetAferShoot(action, ammo);
	const int behaviorType = ammo->getRules()->getShotgunBehaviorType();
	const int spread = ammo->getRules()->getShotgunSpread();
	const int choke = action.weapon->getRules()->getShotgunChoke();
	const Position firstPelletImpact = round.getEndPosition(-2); // (where the round's end is: not flown there, which would break glass on the way now)
	BattleAction originAction = action;
	const Position origin = _parent->getSave()->getTileEngine()->getOriginVoxel(originAction, _parent->getSave()->getTile(_origin));
	for (int i = 1; i != ammo->getRules()->getShotgunPellets(); ++i)
	{
		const Position aim = behaviorType == 1 && firstPelletImpact != origin ? firstPelletImpact : target;
		Projectile *proj = new Projectile(_parent->getMod(), _parent->getSave(), action, _origin, aim, ammo);
		if (action.freeAim)
		{
			proj->spreadAsPellet(); // (an FPS-style shot's pellets spread round its line as the game's do: they all flew on it)
		}
		const int impact = behaviorType == 1
			? proj->calculateTrajectory(std::max(0.0, (1.0 - spread / 100.0) * choke / 100.0))
			: proj->calculateTrajectory(std::max(0.0, (BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / (action.dualWield ? 100.0 / FirstPerson::DualWieldAccuracy : 100.0)) - i * 5.0 * spread / 100.0));
		if (impact != V_EMPTY)
		{
			into.push_back(std::make_pair(proj, impact));
		}
		else
		{
			delete proj;
		}
	}
}

/**
 * Tells the map (the first-person view draws them) which pellets are in flight: this gun's and the
 * other gun's.
 */
void ProjectileFlyBState::showPellets()
{
	std::vector<Projectile*> flying;
	for (const auto *list : { &_pellets, &_partnerPellets })
	{
		for (const auto &pellet : *list) flying.push_back(pellet.first);
	}
	_parent->getMap()->setPellets(flying);
}

/**
 * Forgets a gun's pellets (landed, or the shot over).
 * @param pellets This gun's or the other gun's.
 */
void ProjectileFlyBState::dropPellets(std::vector<std::pair<Projectile*, int>> &pellets)
{
	for (const auto &pellet : pellets) delete pellet.first;
	pellets.clear();
	showPellets();
}

/**
 * Dual wield as a volley (first-person view, "Akimbo volley"): the other gun fires its round at the same moment, with its
 * own accuracy (cut as this one's, see FirstPerson::DualWieldAccuracy), ammo and sound; it flies beside this round (see think).
 */
void ProjectileFlyBState::createPartnerProjectile()
{
	BattleItem *partnerWeapon = _action.dualWeapon;
	if (!partnerWeapon || _partnerShots <= 0 || _partner || _action.type == BA_THROW || _action.type == BA_LAUNCH)
	{
		return;
	}
	_partnerAction = _action;
	_partnerAction.weapon = partnerWeapon;
	_partnerAction.type = _action.dualType;
	_partnerAction.dualWeapon = nullptr;
	_partnerAmmo = partnerWeapon->getAmmoForAction(_partnerAction.type);
	if (!_partnerAmmo || partnerWeapon->getArcingShot(_partnerAction.type))
	{
		_partnerShots = 0;
		return;
	}
	Position target = _targetVoxel;
	if (_partnerAction.freeAim)
	{
		FirstPerson::freeAimTarget(_parent->getSave()->getBattleState(), _partnerAction, target);
	}
	_partner = new Projectile(_parent->getMod(), _parent->getSave(), _partnerAction, _origin, target, _partnerAmmo);
	_partnerTarget = target;
	const BattleActionAttack attack = BattleActionAttack::GetAferShoot(_partnerAction, _partnerAmmo);
	const double divider = (_parent->getPanicHandled() ? 100.0 : 200.0) / FirstPerson::DualWieldAccuracy; // (together or in turn)
	_partnerImpact = _partner->calculateTrajectory(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / divider);
	if (_partnerImpact == V_EMPTY)
	{
		delete _partner; // no line of fire for it
		_partner = nullptr;
		return;
	}
	// a shotgun in the other hand: its pellets fly beside it too (first-person view, "Shotgun pellets
	// in flight"); otherwise they're traced as it lands (see partnerHit)
	_partnerPelletsFly = false;
	if (_partnerAmmo->getRules()->getShotgunPellets() != 0 && _partnerAmmo->getRules()->getDamageType()->isDirect()
		&& FirstPerson::pelletsInFlight(_parent->getSave()->getBattleState()))
	{
		_partnerPelletsFly = true;
		tracePellets(_partnerAction, _partnerAmmo, target, *_partner, _partnerPellets);
		showPellets();
	}
	const int sound = _partnerAmmo->getRules()->getFireSound() != Mod::NO_SOUND ? _partnerAmmo->getRules()->getFireSound() : partnerWeapon->getRules()->getFireSound();
	if (sound != Mod::NO_SOUND)
	{
		_parent->getMod()->getSoundByDepth(_parent->getDepth(), sound)->play(-1, _parent->getMap()->getSoundAngle(_partner->getOrigin()));
	}
	if (!_partnerPaid)
	{
		// its time units, now that it fires (none if this shot never got off, or it had no line of fire):
		// the rest of the pair's cost
		_partnerCharge.spendTU();
		_partnerPaid = true;
	}
	partnerWeapon->spendAmmoForAction(_partnerAction.type, _parent->getSave());
	_unit->getStatistics()->shotsFiredCounter++;
	--_partnerShots;
	_parent->getMap()->setPartnerProjectile(_partner);
}

/**
 * Dual wield: the other gun's round lands with this one, like a shotgun's extra pellet (its
 * hit and puff go in with this round's; an explosive one, or one with no hit of this round to
 * go with, gets its own explosion), and a shotgun's own pellets with it.
 */
void ProjectileFlyBState::partnerHit()
{
	if (!_partner)
	{
		return;
	}
	_partner->skipTrajectory();
	if (!_partnerHitShown)
	{
		_parent->getMap()->noteShotLanded(_partner, true); // (for the first-person views; one that landed first was noted then, see partnerStops)
	}
	if (_partnerImpact != V_OUTOFBOUNDS)
	{
		const BattleActionAttack attack = BattleActionAttack::GetAferShoot(_partnerAction, _partnerAmmo);
		const RuleItem *ammoRules = _partnerAmmo->getRules();
		const bool explosive = ammoRules->getExplosionRadius(attack) != 0 || !ammoRules->getDamageType()->isDirect();
		const int offset = explosive && _partnerImpact != V_UNIT ? -2 : 0;
		const Position at = _partner->getPosition(offset);
		if (explosive || !_hitQueued)
		{
			_parent->statePushFront(new ExplosionBState(_parent, _partner->getLastPositions(offset), attack, 0, false, _partner->getDistance()));
		}
		else
		{
			if (!_partnerHitShown) // (shown already when it landed first, see partnerStops)
			{
				_parent->getMap()->addHitAnimation(new Explosion(at, ammoRules->getHitAnimation(), 0, false, false, ammoRules->getHitAnimationFrames()));
				if (ammoRules->getHitSound() != Mod::NO_SOUND)
				{
					_parent->getMod()->getSoundByDepth(_parent->getDepth(), ammoRules->getHitSound())->play(-1, _parent->getMap()->getSoundAngle(at.toTile()));
				}
			}
			const int power = (_partnerAction.weapon->getRules()->getIgnoreAmmoPower() ? _partnerAction.weapon->getRules()->getPowerBonus(attack) : ammoRules->getPowerBonus(attack)) - ammoRules->getPowerRangeReduction(_partner->getDistance());
			_parent->getSave()->getTileEngine()->hit(attack, at, power, ammoRules->getDamageType());
		}
		if (_partnerImpact == V_UNIT)
		{
			// the hit counted for the other gun
			std::swap(_action, _partnerAction);
			std::swap(_ammo, _partnerAmmo);
			projectileHitUnit(at);
			std::swap(_action, _partnerAction);
			std::swap(_ammo, _partnerAmmo);
		}
		// a shotgun in the other hand: its pellets land with it, those that flew beside it or traced
		// now as the game traces a shotgun's (a player's report: it fired single slugs); counted for
		// the other gun, and its experience as nerfed as this gun's pellets' (see think)
		if (ammoRules->getShotgunPellets() != 0 && ammoRules->getDamageType()->isDirect())
		{
			if (!_partnerPelletsFly)
			{
				tracePellets(_partnerAction, _partnerAmmo, _partnerTarget, *_partner, _partnerPellets);
			}
			std::swap(_action, _partnerAction);
			std::swap(_ammo, _partnerAmmo);
			_unit->rememberXP();
			for (const auto &pellet : _partnerPellets)
			{
				pelletLands(pellet.first, pellet.second, attack, 0);
			}
			_unit->nerfXP();
			std::swap(_action, _partnerAction);
			std::swap(_ammo, _partnerAmmo);
		}
	}
	dropPellets(_partnerPellets);
	_parent->getMap()->setPartnerProjectile(nullptr);
	delete _partner;
	_partner = nullptr;
	_partnerStopped = _partnerHitShown = false;
}

/**
 * Dual wield as a volley: the other gun's round has reached its end before this gun's (a faster
 * round, a shorter path: a player's report, it hung there "floating, waiting for the second
 * bullet to hit before the hit animation"). Its hit shows at once: no longer drawn (the
 * first-person view marks where it ended), the game's hit animation (played on here, see think,
 * until this round lands and the explosion state takes it over) and its sound; its damage still
 * goes in with this round's hit, as the volley's does (see partnerHit). An explosive round, whose
 * blast is its hit, and one with no hit of this round to go with (it left the map) wait for it.
 */
void ProjectileFlyBState::partnerStops()
{
	_partnerStopped = true;
	const RuleItem *ammoRules = _partnerAmmo->getRules();
	const BattleActionAttack attack = BattleActionAttack::GetAferShoot(_partnerAction, _partnerAmmo);
	if (ammoRules->getExplosionRadius(attack) != 0 || !ammoRules->getDamageType()->isDirect() || _projectileImpact == V_OUTOFBOUNDS)
	{
		return;
	}
	_parent->getMap()->noteShotLanded(_partner, true); // (for the first-person views: it lands now, see partnerHit)
	_parent->getMap()->setPartnerProjectile(nullptr);
	_partnerHitShown = true;
	if (_partnerImpact == V_OUTOFBOUNDS)
	{
		return; // (out of the map: nothing to show)
	}
	_partnerEarlyHit = new Explosion(_partner->getPosition(0), ammoRules->getHitAnimation(), 0, false, false, ammoRules->getHitAnimationFrames());
	_parent->getMap()->addHitAnimation(_partnerEarlyHit);
	if (ammoRules->getHitSound() != Mod::NO_SOUND)
	{
		_parent->getMod()->getSoundByDepth(_parent->getDepth(), ammoRules->getHitSound())->play(-1, _parent->getMap()->getSoundAngle(_partner->getPosition(0).toTile()));
	}
}

/**
 * Each pellet on its own (setting "Each pellet on its own", a player's report on OXCE's "shotgun
 * void": the game traces only its round, the lead pellet; the rest are traced and hit as it lands,
 * and when it flies off the map they're never traced at all, every one lost): a shotgun's round
 * and its pellets, and in a volley the other gun's round (and pellets) too, become the shot's rounds
 * in flight together, each landing on its own as it gets there (see flyGroup). A shotgun whose
 * pellets don't fly (the setting "Shotgun pellets in flight" off) has them traced now and all of it
 * lands at once, as the game's does, none lost. A single round, or one whose hit is a blast (only
 * the explosion state brings a blast), goes the game's own way.
 */
void ProjectileFlyBState::startGroup()
{
	_group.clear();
	_groupHits.clear();
	Projectile *round = _parent->getMap()->getProjectile();
	if (!round || !_ammo || _action.type == BA_THROW || _action.type == BA_LAUNCH || _action.weapon->getArcingShot(_action.type)
		|| !FirstPerson::eachPellet(_parent->getSave()->getBattleState()))
	{
		return;
	}
	// A round whose hit is a bullet's (no blast), and whether it's a shotgun's.
	auto bulletHit = [](const BattleAction &action, BattleItem *ammo)
	{
		return ammo->getRules()->getDamageType()->isDirect() && ammo->getRules()->getExplosionRadius(BattleActionAttack::GetAferShoot(action, ammo)) == 0;
	};
	const bool shotgun = _ammo->getRules()->getShotgunPellets() != 0;
	const bool partnerShotgun = _partner && _partnerAmmo->getRules()->getShotgunPellets() != 0;
	if (!bulletHit(_action, _ammo) || (!shotgun && !_partner) || (_partner && !bulletHit(_partnerAction, _partnerAmmo)))
	{
		return;
	}
	if (shotgun && !_pelletsFly)
	{
		tracePellets(_action, _ammo, _targetVoxel, *round, _pellets);
	}
	if (partnerShotgun && !_partnerPelletsFly)
	{
		tracePellets(_partnerAction, _partnerAmmo, _partnerTarget, *_partner, _partnerPellets);
	}
	const bool instant = shotgun && !_pelletsFly, partnerInstant = partnerShotgun && !_partnerPelletsFly;
	_group.push_back({ round, _projectileImpact, 0, true, instant, false });
	for (const auto &pellet : _pellets)
	{
		_group.push_back({ pellet.first, pellet.second, 0, false, instant, false });
	}
	if (_partner)
	{
		_group.push_back({ _partner, _partnerImpact, 1, true, partnerInstant, false });
		for (const auto &pellet : _partnerPellets)
		{
			_group.push_back({ pellet.first, pellet.second, 1, false, partnerInstant, false });
		}
	}
	// what all the pellets bring in experience counts as one hit's, as the game's (see endGroup)
	_unit->rememberXP();
}

/**
 * Each pellet on its own: the shot's rounds fly on, one step (see startGroup). Those reaching the
 * end of their path land now, each on its own (see landGroupRound); the last of them to land in
 * the map, when none flies on to land in it later, brings the explosion state that ends the shot
 * (see endGroup): this gun's round before the other gun's and before a pellet, when they land
 * together. Rounds still flying then are leaving the map, and go with the shot. With nothing
 * landing in the map, the shot ends once the last has left it.
 * @param lastShot Whether this is the shot's last round (its explosion state puts the gun down).
 */
void ProjectileFlyBState::flyGroup(bool lastShot)
{
	// Each round still in flight moves on (a shotgun's whose pellets don't fly is at its end at
	// once); those at the end of their path land.
	std::vector<GroupRound*> landing;
	for (GroupRound &groupRound : _group)
	{
		if (groupRound.landed)
		{
			continue;
		}
		if (groupRound.instant)
		{
			groupRound.projectile->skipTrajectory();
		}
		if (!groupRound.projectile->move())
		{
			landing.push_back(&groupRound);
		}
	}
	// The hits shown so far play on.
	for (auto hit = _groupHits.begin(); hit != _groupHits.end(); )
	{
		if ((*hit)->animate())
		{
			++hit;
			continue;
		}
		_parent->getMap()->getExplosions()->remove(*hit);
		delete *hit;
		hit = _groupHits.erase(hit);
	}
	if (landing.empty())
	{
		return;
	}
	// The one ending the shot: of those landing now in the map, when no other round will land in
	// it later.
	GroupRound *carrier = nullptr;
	const bool laterInMap = std::any_of(_group.begin(), _group.end(), [&landing](const GroupRound &groupRound) {
		return !groupRound.landed && groupRound.impact != V_OUTOFBOUNDS && std::find(landing.begin(), landing.end(), &groupRound) == landing.end();
	});
	for (GroupRound *groupRound : landing)
	{
		if (!laterInMap && groupRound->impact != V_OUTOFBOUNDS
			&& (!carrier || (groupRound->round && (!carrier->round || groupRound->gun < carrier->gun))))
		{
			carrier = groupRound;
		}
	}
	for (GroupRound *groupRound : landing)
	{
		if (groupRound != carrier)
		{
			landGroupRound(*groupRound);
		}
	}
	if (carrier || std::all_of(_group.begin(), _group.end(), [](const GroupRound &groupRound) { return groupRound.landed; }))
	{
		endGroup(carrier, lastShot);
	}
}

/**
 * Each pellet on its own: one of the shot's rounds lands at the end of its path, before the one
 * that ends the shot (see flyGroup). In the map it hits at once: a pellet the game's own way (see
 * pelletLands); a gun's round as the explosion state hits a bullet (its power less the range's
 * toll, see groupRange; its hit animation and sound), its hit counted for its gun. Its hit's
 * animation plays on here until the explosion state takes it over, and the deaths it brings come
 * with that state, at the end of the shot. Then it's no longer drawn.
 * @param landing The round landing.
 */
void ProjectileFlyBState::landGroupRound(GroupRound &landing)
{
	landing.landed = true;
	if (landing.round)
	{
		_parent->getMap()->noteShotLanded(landing.projectile, landing.gun == 1); // (for the first-person views)
	}
	if (landing.gun == 1)
	{
		std::swap(_action, _partnerAction); // (the other gun's round: its action and ammo)
		std::swap(_ammo, _partnerAmmo);
	}
	if (landing.impact != V_OUTOFBOUNDS)
	{
		const BattleActionAttack attack = BattleActionAttack::GetAferShoot(_action, _ammo);
		Explosion *hit = nullptr;
		if (landing.round)
		{
			const RuleItem *ammoRules = _ammo->getRules(), *weaponRules = _action.weapon->getRules();
			const Position at = landing.projectile->getPosition(0);
			if (landing.impact == V_UNIT)
			{
				projectileHitUnit(at);
			}
			hit = new Explosion(at, ammoRules->getHitAnimation(), 0, false, false, ammoRules->getHitAnimationFrames());
			_parent->getMap()->addHitAnimation(hit);
			_parent->playSound(ammoRules->getHitSound(), at.toTile());
			const int range = groupRange(landing);
			const int power = weaponRules->getIgnoreAmmoPower() ? weaponRules->getPowerBonus(attack) - weaponRules->getPowerRangeReduction(range)
				: ammoRules->getPowerBonus(attack) - ammoRules->getPowerRangeReduction(range);
			_parent->getSave()->getTileEngine()->hit(attack, at, power, ammoRules->getDamageType());
		}
		else
		{
			hit = pelletLands(landing.projectile, landing.impact, attack, 0);
		}
		if (hit)
		{
			_groupHits.push_back(hit);
		}
	}
	if (landing.gun == 1)
	{
		std::swap(_action, _partnerAction);
		std::swap(_ammo, _partnerAmmo);
	}
	// No longer drawn: this gun's round stays the map's (the shot goes on), the other gun's
	// leaves the map, a pellet goes.
	if (landing.round && landing.gun == 0)
	{
		_parent->getMap()->setProjectileLanded(true);
	}
	else if (landing.round)
	{
		_parent->getMap()->setPartnerProjectile(nullptr);
	}
	else
	{
		auto &pellets = landing.gun == 0 ? _pellets : _partnerPellets;
		pellets.erase(std::remove_if(pellets.begin(), pellets.end(), [&landing](const std::pair<Projectile*, int> &pellet) { return pellet.first == landing.projectile; }), pellets.end());
		delete landing.projectile;
		landing.projectile = nullptr;
		showPellets();
	}
}

/**
 * Each pellet on its own: the shot ends (see flyGroup). The round landing last in the map brings
 * the explosion state, as the game's round does: its own hit and sound, the hits before it played
 * out, then the deaths they all brought, the gun put down after the last round, the walls set off.
 * A pellet that does is marked in the 3D view as the others are (its sound the state's). What
 * still flies is leaving the map: it flies on to the map's edge only to be seen, nothing waiting
 * for it (see Map::addStrays). With nothing landing in the map, the gun is put down as the game
 * does after a round that left it.
 * @param carrier The round bringing the explosion state, or null if none landed in the map.
 * @param lastShot Whether this is the shot's last round.
 */
void ProjectileFlyBState::endGroup(GroupRound *carrier, bool lastShot)
{
	// counted at its target, as the game counts a round when it lands
	BattleUnit *targetUnit = _parent->getSave()->getTile(_action.target)->getUnit();
	if (targetUnit && targetUnit != _unit)
	{
		targetUnit->getStatistics()->shotAtCounter++;
	}
	_parent->getMap()->resetCameraSmoothing();
	if (carrier)
	{
		carrier->landed = true;
		if (carrier->round)
		{
			_parent->getMap()->noteShotLanded(carrier->projectile, carrier->gun == 1); // (for the first-person views)
		}
		if (carrier->gun == 1)
		{
			std::swap(_action, _partnerAction);
			std::swap(_ammo, _partnerAmmo);
		}
		const BattleActionAttack attack = BattleActionAttack::GetAferShoot(_action, _ammo);
		const Position at = carrier->projectile->getPosition(0);
		_parent->statePushFront(new ExplosionBState(_parent, carrier->projectile->getLastPositions(0), attack, 0, lastShot, groupRange(*carrier)));
		_hitQueued = true;
		if (carrier->impact == V_UNIT)
		{
			projectileHitUnit(at);
		}
		if (!carrier->round)
		{
			FirstPerson::pelletLanded(_parent->getSave()->getBattleState(), at, carrier->projectile->getPosition(-12), carrier->impact, _action.weapon, _ammo, false);
		}
		if (carrier->gun == 1)
		{
			std::swap(_action, _partnerAction);
			std::swap(_ammo, _partnerAmmo);
		}
	}
	else if (lastShot)
	{
		_unit->aim(false);
	}
	_unit->nerfXP();
	FirstPerson::shotFinished(_parent->getSave()); // Include the last, synchronously resolved carrier hit.
	_groupHits.clear(); // (the explosion state plays them out with the rest of the map's)
	// Misses fly on as visual effects. A skipped shot releases them with the other rounds below.
	Projectile *round = _parent->getMap()->getProjectile();
	std::vector<Projectile*> strays;
	for (GroupRound &groupRound : _group)
	{
		if (_skipGroup || groupRound.landed || !groupRound.projectile)
		{
			continue;
		}
		strays.push_back(groupRound.projectile);
		if (groupRound.projectile == round)
		{
			round = nullptr;
		}
		else if (groupRound.projectile == _partner)
		{
			_parent->getMap()->setPartnerProjectile(nullptr);
			_partner = nullptr;
		}
		else
		{
			for (auto *pellets : { &_pellets, &_partnerPellets })
			{
				pellets->erase(std::remove_if(pellets->begin(), pellets->end(), [&groupRound](const std::pair<Projectile*, int> &pellet) { return pellet.first == groupRound.projectile; }), pellets->end());
			}
		}
	}
	_parent->getMap()->addStrays(strays);
	_group.clear();
	dropPellets(_pellets);
	dropPellets(_partnerPellets);
	if (_partner)
	{
		_parent->getMap()->setPartnerProjectile(nullptr);
		delete _partner;
		_partner = nullptr;
	}
	_partnerStopped = _partnerHitShown = false;
	_parent->getMap()->setProjectile(0);
	delete round;
}

/**
 * Each pellet on its own: the distance a round's power falls off over when it hits, as the game
 * has it: none for a shotgun's round (the lead pellet hits at full power wherever it lands), the
 * distance it flew for any other round (with a launched one's legs before), and for a pellet.
 * @param groupRound The round.
 * @return The range, in voxels.
 */
int ProjectileFlyBState::groupRange(const GroupRound &groupRound) const
{
	if (groupRound.round)
	{
		const BattleItem *ammo = groupRound.gun == 0 ? _ammo : _partnerAmmo;
		if (ammo->getRules()->getShotgunPellets() != 0)
		{
			return 0;
		}
		return (groupRound.gun == 0 ? _range : 0) + (int)groupRound.projectile->getDistance();
	}
	return (int)groupRound.projectile->getDistance();
}

/**
 * Deinitialize the state.
 */
void ProjectileFlyBState::deinit()
{
	if (!_nextLeg) _parent->getMap()->finishProjectileCamera();
	_parent->getMap()->setFollowProjectile(true);
}

// Share the firing decision with Smart tracking. Alternating guns may still
// have a turn left, and a volley can outlast the first gun's magazine.
bool ProjectileFlyBState::noMoreShotsToShoot() const
{
	if (_takingTurns) return nextTurnGun() < 0;
	const bool thisGun = _action.weapon->haveNextShotsForAction(_action.type, _action.autoShotCounter) && _action.weapon->getAmmoForAction(_action.type);
	return !thisGun && !(_action.dualWeapon && _partnerShots > 0);
}

/**
 * Animates the projectile (moves to the next point in its trajectory).
 * If the animation is finished the projectile sprite is removed from the map,
 * and this state is finished.
 */
void ProjectileFlyBState::think()
{
	_parent->getSave()->getBattleState()->clearMouseScrollingState();
	/* TODO refactoring : store the projectile in this state, instead of getting it from the map each time? */
	if (_parent->getMap()->getProjectile() == 0)
	{
		bool hasFloor = _action.actor->haveNoFloorBelow() == false;
		// (OpenXcom3D: a unit Doom's IDCLIP holds in the air stays there, as one that flies does: its burst goes on. It
		// fired one round of five from the air: GitHub issue #206.)
		bool unitCanFly = _action.actor->getMovementType() == MT_FLY || FirstPerson::noclipFloats(_parent->getSave()->getBattleState(), _action.actor);

		// (dual wield as a volley: the other gun's rounds left after this gun's last follow on
		// their own, in turn, so each gun fires its full burst)
		if (!_takingTurns && _action.dualWeapon && _partnerShots > 0 && !_action.weapon->haveNextShotsForAction(_action.type, _action.autoShotCounter))
		{
			_turnGuns[1].fired = _action.dualWeapon->getActionConf(_action.dualType)->shots - _partnerShots;
			_takingTurns = true;
		}
		const bool roundsLeft = _takingTurns ? nextTurnGun() >= 0
			: _action.weapon->haveNextShotsForAction(_action.type, _action.autoShotCounter) && _ammo->getAmmoQuantity() != 0;
		if (roundsLeft
			&& !_action.actor->isOut()
			&& (hasFloor || unitCanFly))
		{
			if (createNewProjectile())
				_parent->getMap()->projectileCamera().newRound(noMoreShotsToShoot());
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
	else if (!_group.empty())
	{
		// Even when skipping, advance all rounds together. Jumping straight to their
		// endpoints changes impact order and rolls vapor for misses past the last hit.
		do
		{
			flyGroup(noMoreShotsToShoot());
		}
		while (_skipGroup && !_group.empty());
		_skipGroup = false;
	}
	else
	{
		BattleActionAttack attack = BattleActionAttack::GetAferShoot(_action, _ammo);
		if (_action.type != BA_THROW && _ammo && _ammo->getRules()->getShotgunPellets() != 0 && !_pelletsFly)
		{
			// shotgun pellets move to their terminal location instantly as fast as possible
			_parent->getMap()->getProjectile()->skipTrajectory();
		}
		if (_partner && !_partner->move() && !_partnerStopped)
		{
			partnerStops(); // (dual wield as a volley: the other gun's round, beside this one, has landed first)
		}
		if (_partnerEarlyHit && !_partnerEarlyHit->animate())
		{
			// (its early hit played out, see partnerStops)
			_parent->getMap()->getExplosions()->remove(_partnerEarlyHit);
			delete _partnerEarlyHit;
			_partnerEarlyHit = nullptr;
		}
		for (const auto *list : { &_pellets, &_partnerPellets })
		{
			for (const auto &pellet : *list)
			{
				pellet.first->move(); // (first-person view: a shotgun's pellets in flight, beside the round)
			}
		}
		if (!_parent->getMap()->getProjectile()->move())
		{
			_parent->getMap()->noteShotLanded(_parent->getMap()->getProjectile(), false); // (OpenXcom3D: for the first-person views)
			// impact !
			if (_action.type == BA_THROW)
			{
				_parent->getMap()->resetCameraSmoothing();
				Position pos = _parent->getMap()->getProjectile()->getPosition(Projectile::ItemDropVoxelOffset).toTile();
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
						_parent->statePushFront(new ExplosionBState(_parent, _parent->getMap()->getProjectile()->getLastPositions(Projectile::ItemDropVoxelOffset), attack));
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
			else if (_action.type == BA_LAUNCH && _action.waypoints.size() > 1 && _projectileImpact == V_EMPTY)
			{
				_origin = _action.waypoints.front();
				_action.waypoints.pop_front();
				_action.target = _action.waypoints.front();
				// launch the next projectile in the waypoint cascade
				_nextLeg = true;
				ProjectileFlyBState *nextWaypoint = new ProjectileFlyBState(_parent, _action, _origin, _range + _parent->getMap()->getProjectile()->getDistance());
				nextWaypoint->setOriginVoxel(_parent->getMap()->getProjectile()->getPosition(-1));
				if (_origin == _action.target)
				{
					nextWaypoint->targetFloor();
				}
				_parent->statePushNext(nextWaypoint);
			}
			else
			{
				auto* tmpUnit = _parent->getSave()->getTile(_action.target)->getUnit();
				if (tmpUnit && tmpUnit != _unit)
				{
					tmpUnit->getStatistics()->shotAtCounter++; // Only counts for guns, not throws or launches
				}

				_parent->getMap()->resetCameraSmoothing();
				if (_action.type == BA_LAUNCH)
				{
					_action.weapon->spendAmmoForAction(_action.type, _parent->getSave());
				}

				if (_projectileImpact != V_OUTOFBOUNDS)
				{
					bool shotgun = _ammo && _ammo->getRules()->getShotgunPellets() != 0 && _ammo->getRules()->getDamageType()->isDirect();
					int offset = 0;
					// explosions impact not inside the voxel but two steps back (projectiles generally move 2 voxels at a time)
					if (_ammo && _ammo->getRules()->getExplosionRadius(attack) != 0 && _projectileImpact != V_UNIT)
					{
						offset = -2;
					}

					_parent->statePushFront(new ExplosionBState(
						_parent, _parent->getMap()->getProjectile()->getLastPositions(offset),
						attack, 0,
						noMoreShotsToShoot(),
						shotgun ? 0 : _range + _parent->getMap()->getProjectile()->getDistance()
					));
					_hitQueued = true;

					if (_projectileImpact == V_UNIT)
					{
						projectileHitUnit(_parent->getMap()->getProjectile()->getPosition(offset));
					}

					// remember unit's original XP values, used for nerfing below
					_unit->rememberXP();

					// special shotgun behaviour: trace extra projectile paths, and add bullet hits at their termination points.
					if (shotgun)
					{
						// (first-person view: the pellets that flew beside the round, see createPellets)
						if (_pelletsFly)
						{
							for (const auto &pellet : _pellets)
							{
								pelletLands(pellet.first, pellet.second, attack, offset);
							}
							dropPellets(_pellets);
						}
						else
						{
							int behaviorType = _ammo->getRules()->getShotgunBehaviorType();
							int spread = _ammo->getRules()->getShotgunSpread();
							int choke = _action.weapon->getRules()->getShotgunChoke();
							Position firstPelletImpact = _parent->getMap()->getProjectile()->getPosition(-2);
							Position originalTarget = _targetVoxel;

							int i = 1;
							while (i != _ammo->getRules()->getShotgunPellets())
							{
								if (behaviorType == 1)
								{
									// use impact location to determine spread (instead of originally targeted voxel), as long as it's not the same as the origin
									if (firstPelletImpact != _parent->getSave()->getTileEngine()->getOriginVoxel(_action, _parent->getSave()->getTile(_origin)))
									{
										_targetVoxel = firstPelletImpact;
									}
									else
									{
										_targetVoxel = originalTarget;
									}
								}


								Projectile *proj = new Projectile(_parent->getMod(), _parent->getSave(), _action, _origin, _targetVoxel, _ammo);
								if (_action.freeAim)
								{
									proj->spreadAsPellet(); // (OpenXcom3D: an FPS-style shot's pellets spread round its line as the game's do)
								}

								// let it trace to the point where it hits
								int secondaryImpact = V_EMPTY;
								if (behaviorType == 1)
								{
									// pellet spread based on spread and choke values
									secondaryImpact = proj->calculateTrajectory(std::max(0.0, (1.0 - spread / 100.0) * choke / 100.0));

								}
								else
								{
									// pellet spread based on spread and firing accuracy with diminishing formula
									// identical with vanilla formula when spread = 100 (default)
									secondaryImpact = proj->calculateTrajectory(std::max(0.0, (BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / (_action.dualWield ? 100.0 / FirstPerson::DualWieldAccuracy : 100.0)) - i * 5.0 * spread / 100.0));
								}

								if (secondaryImpact != V_EMPTY)
								{
									pelletLands(proj, secondaryImpact, attack, offset);
								}
								++i;
								delete proj;
							}

							// reset back for the next shot in the (potential) autoshot sequence
							_targetVoxel = originalTarget;
						}
					}

					// nerf unit's XP values (gained via extra shotgun bullets)
					_unit->nerfXP();
				}
				else if (noMoreShotsToShoot())
				{
					_unit->aim(false);
				}
			}

			_partnerEarlyHit = nullptr; // (the other gun's early hit, if it still plays, goes on with the explosion state's)
			partnerHit();
			FirstPerson::shotFinished(_parent->getSave()); // Both guns and all extra pellets have landed.
			dropPellets(_pellets); // (a round out of the map: its pellets go nowhere, as the game traces none)
			delete _parent->getMap()->getProjectile();
			_parent->getMap()->setProjectile(0);
		}
	}
}

/**
 * Flying projectiles cannot be cancelled,
 * but they can be "skipped".
 */
void ProjectileFlyBState::cancel()
{
	if (Projectile *projectile = _parent->getMap()->getProjectile())
	{
		if (!_group.empty())
		{
			_skipGroup = true;
		}
		else
		{
			projectile->skipTrajectory();
			if (_partner) _partner->skipTrajectory();
			for (const auto &pellet : _pellets) pellet.first->skipTrajectory();
			for (const auto &pellet : _partnerPellets) pellet.first->skipTrajectory();
		}
		const Position p = projectile->getEndPosition().toTile();
		if (!_parent->getMap()->projectileCamera().steady() && !_parent->getMap()->getCamera()->isOnScreen(p, false, 0, false))
			_parent->getMap()->getCamera()->centerOnPosition(p);
	}
	if (_parent->areAllEnemiesNeutralized())
	{
		// stop autoshots when battle auto-ends
		_action.autoShotCounter = 1000;

		// Rationale: if there are any fatally wounded soldiers
		// the game still allows the player to resume playing the current turn (and heal them)
		// but we don't want to resume auto-shooting (it just looks silly)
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
	// note that all coordinates and thus also distances below are in number of tiles (not in voxels).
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
 * Validates the throwing range.
 * @param weight the weight of the object.
 * @param strength the strength of the thrower.
 * @param level the difference in height between the thrower and the target.
 * @return the maximum throwing range.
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

void ProjectileFlyBState::projectileHitUnit(Position pos)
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
			int accuracy = BattleUnit::getFiringAccuracy(BattleActionAttack::GetAferShoot(_action, _ammo), _parent->getMod());

			{
				int upperLimit, lowerLimit;
				int dropoff = _action.weapon->getRules()->calculateLimits(upperLimit, lowerLimit, _parent->getSave()->getDepth(), _action.type);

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
	}
}

}
