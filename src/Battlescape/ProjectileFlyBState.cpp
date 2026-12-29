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
	// An interrupted battle may destroy a state with borrowed paths still on screen.
	if (!_pellets.empty())
	{
		auto *map = _parent->getMap();
		if (std::any_of(_pellets.begin(), _pellets.end(), [map](const Pellet &p) { return p.path.get() == map->getProjectile(); }))
		{
			map->setProjectile(nullptr);
			map->setPartnerProjectile(nullptr);
			map->clearPellets();
		}
	}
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

// Single rounds and special pellets pay exactly the same range and
// penetration costs. Their terminal payloads belong to different schedulers.
bool ProjectileFlyBState::pierce(Projectile &round, int &impact, const BattleActionAttack &attack,
	float range, int &power, bool blast)
{
	const auto *ammo = attack.damage_item->getRules();
	const auto *weapon = attack.weapon_item->getRules();
	const auto *source = weapon->getIgnoreAmmoPower() ? weapon : ammo;
	const int base = source->getPowerBonus(attack);
	power = base - source->getPowerRangeReduction(range);
	const Position entry = round.getPosition();
	const Position travel = entry - round.getPosition(-6);
	const bool wall = impact == V_WESTWALL || impact == V_NORTHWALL;
	if (!round.piercing->resolve(round, impact, attack, base, power, blast))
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
	return true;
}

/**
 * A single projectile may have several contacts, but only one terminal
 * state. Return true to keep the current projectile alive for another leg.
 */
bool ProjectileFlyBState::continuePiercing(const BattleActionAttack &attack, bool lowerWeapon)
{
	auto *bullet = _parent->getMap()->getProjectile();
	const auto *ammo = _ammo->getRules();
	const int range = _range + bullet->getDistance();
	_projectileImpact = bullet->piercing->impactOr(_projectileImpact);
	const bool exit = _projectileImpact == V_OUTOFBOUNDS;
	const int radius = exit ? 0 : ammo->getExplosionRadius(attack);
	int power = 0;

	if (!exit)
	{
		if (!bullet->piercing->started())
			_unit->rememberXP();
		if (_projectileImpact == V_UNIT)
			projectileHitUnit(bullet->getPosition(), attack);
		if (pierce(*bullet, _projectileImpact, attack, range, power, radius != 0))
			return true; // same round, no new TU, ammunition or accuracy roll
	}

	// Finalize once, even if the last segment went off the map.
	auto *target = _parent->getSave()->getTile(_action.target)->getUnit();
	if (target && target != _unit)
		target->getStatistics()->shotAtCounter++;
	_parent->getMap()->resetCameraSmoothing();
	if (_action.type == BA_LAUNCH)
		_action.weapon->spendAmmoForAction(_action.type, _parent->getSave());
	if (bullet->piercing->started())
	{
		const int offset = radius && _projectileImpact != V_UNIT ? Projectile::ItemDropVoxelOffset : 0;
		auto *end = new ExplosionBState(_parent, bullet->getLastPositions(offset), attack, nullptr, lowerWeapon, range);
		end->finishPiercing(exit || power <= 0, power, radius);
		_parent->statePushFront(end);
		_unit->nerfXP(); // init() has also resolved the terminal blast
	}
	else if (lowerWeapon)
		_unit->aim(false);
	return false;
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
	if (_incoming)
		projectile->piercing = std::move(_incoming);
	else
		_pierceSoundPlayed = false;

	// add the projectile on the map
	_parent->getMap()->setProjectile(projectile);

	// set the speed of the state think cycle to 16 ms (roughly one think cycle per frame)
	_parent->setStateInterval(FLIGHT_INTERVAL);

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
	// Decide once, before tracing. Only an unmodified single aimed pellet
	// uses stock flight. Explicit zero suppresses even that pellet's payload.
	const auto *ammo = _action.type != BA_THROW && _ammo ? _ammo->getRules() : nullptr;
	const bool piercingShell = ammo && ammo->getPierceType() && ammo->getShotgunSpecialPellets() > 0;
	if (piercingShell && !projectile->piercing)
		projectile->piercing = std::make_unique<ProjectilePenetration>();
	const bool split = ammo && ammo->getShotgunPellets() > 0
		&& (piercingShell || ammo->getShotgunPellets() > 1 || !ammo->getShotgunSpecialPellets());
	if (split)
		projectile->usePelletFlight();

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
	// A guided shell stays a single carrier until it reaches its last leg.
	const bool waypoint = _action.type == BA_LAUNCH && _action.waypoints.size() > 1
		&& (piercingShell || _projectileImpact == V_EMPTY);
	if (!_takingTurns)
		createPartnerProjectile();
	if (!waypoint && (split || _partner))
	{
		createPellets(projectile, false);
		if (_partner)
			createPellets(_partner, true);
		showPellets();
		_flightDistance = _exitTrailEnd = _hitElapsedMs = 0;
		_passedSq = -1;
		_geometryRevision = _parent->getSave()->geometryRevision();
		_aftermath = {};
		_hitFrameMs = std::max(FLIGHT_INTERVAL, ExplosionBState::pelletFrameInterval(ammo->getExplosionSpeed()));
		_hadContact = projectile->piercing && projectile->piercing->started();
		if (!_hadContact)
			_unit->rememberXP();
		// The presentation option may shorten playback, never change the result.
		if (split && !FirstPerson::pelletsInFlight(_parent->getSave()->getBattleState()))
			_fastForward = true;
	}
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
	const auto *ammo = _partnerAmmo->getRules();
	if (ammo->getShotgunPellets() && ammo->getPierceType() && ammo->getShotgunSpecialPellets())
		_partner->piercing = std::make_unique<ProjectilePenetration>();
	const BattleActionAttack attack = BattleActionAttack::GetAferShoot(_partnerAction, _partnerAmmo);
	const double divider = (_parent->getPanicHandled() ? 100.0 : 200.0) / FirstPerson::DualWieldAccuracy; // (together or in turn)
	_partnerImpact = _partner->calculateTrajectory(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / divider);
	if (_partnerImpact == V_EMPTY)
	{
		delete _partner; // no line of fire for it
		_partner = nullptr;
		return;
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
}

/**
 * Roll each path and assign its payload once. The aimed pellet is first.
 */
void ProjectileFlyBState::createPellets(Projectile *lead, bool partner)
{
	auto &action = partner ? _partnerAction : _action;
	auto &shell = _shells[partner];
	shell = {};
	shell.attack = BattleActionAttack::GetAferShoot(action, partner ? _partnerAmmo : _ammo);
	const auto &attack = shell.attack;
	auto *clip = attack.damage_item;
	lead->usePelletFlight();
	const auto *ammo = clip->getRules();
	const size_t first = _pellets.size();
	const bool useChoke = ammo->getShotgunBehaviorType() == 1;
	const int spread = ammo->getShotgunSpread();
	const int sprite = ammo->getShotgunPelletSprite();
	const int choke = action.weapon->getRules()->getShotgunChoke();
	const int firingAccuracy = useChoke ? 0 : BattleUnit::getFiringAccuracy(attack, _parent->getMod());

	// Choked shells spread around the aimed round's path, just short of impact.
	Position target = partner ? _partnerTarget : _targetVoxel;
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
	_pellets.reserve(_pellets.size() + std::max(1, ammo->getShotgunPellets()));
	_pellets.push_back({std::unique_ptr<Projectile>(lead), partner ? _partnerImpact : _projectileImpact, special > 0, true, partner});
	// Assign by original index, including any pellet that will miss.
	for (int i = 1; i < ammo->getShotgunPellets(); ++i)
	{
		auto pellet = std::make_unique<Projectile>(_parent->getMod(), _parent->getSave(), action, _origin, target, clip);
		pellet->usePelletFlight();
		if (action.freeAim) pellet->spreadAsPellet();
		// The trail belongs to the path, even if it later becomes the camera projectile.
		if (sprite != Mod::NO_SURFACE)
			pellet->setBulletSprite(sprite);

		// Keep both OXCE spread formulas, including the penalty for each successive pellet.
		const double aim = useChoke ? (1.0 - spread / 100.0) * choke / 100.0
		                            : firingAccuracy / 100.0 * (action.dualWield ? FirstPerson::DualWieldAccuracy : 1.0) - i * 5.0 * spread / 100.0;
		// Copy the carrier's remaining power, then spend independently.
		if (lead->piercing && i < special)
			pellet->piercing = std::make_unique<ProjectilePenetration>(*lead->piercing);
		// The weapon determines flight geometry. Special status only changes
		// what happens at contact. Never send ordinary pellets along a chord.
		int impact;
		const double accuracy = std::max(0.0, aim);
		if (arcing)
		{
			impact = pellet->calculateThrow(accuracy);
			if (impact == V_EMPTY || impact == V_OUTOFBOUNDS)
				continue; // OXCE can reject an arc before storing a path
			pellet->measureArc();
		}
		else if (_originVoxel != TileEngine::invalid)
			impact = pellet->calculateTrajectory(accuracy, _originVoxel, false);
		else
			impact = pellet->calculateTrajectory(accuracy);
		if (impact != V_EMPTY)
		{
			_pellets.push_back({std::move(pellet), impact, i < special, false, partner});
		}
	}

	// Pick a representative path for each hand. Prefer an in-map impact
	// nearest the aim point. Never reorder the payloads to follow the camera.
	const Position aimPoint = partner ? _partnerTarget : _targetVoxel;
	auto priority = [&](const Pellet &p)
	{
		return std::make_pair(p.impact == V_OUTOFBOUNDS, Position::distanceSq(p.path->getEndPosition(), aimPoint));
	};
	auto focus = std::min_element(_pellets.begin() + first, _pellets.end(), [&](const Pellet &a, const Pellet &b)
	{
		return priority(a) < priority(b);
	});
	focus->tracked = true;
	if (partner)
		_parent->getMap()->setPartnerProjectile(focus->path.get());
	else
		_parent->getMap()->setProjectile(focus->path.get());

	// Each hand has its own sound budget, even with mixed ammunition.
	const int volume = (ammo->getShotgunPelletVolume() * 255 + 50) / 100;
	if (volume && ammo->getShotgunPellets() > 1)
		shell.soundsLeft = std::min(ammo->getShotgunPelletSoundLimit(), ammo->getShotgunPellets() - 1);
	if (shell.soundsLeft)
		shell.soundDistance = 255 - std::max(1, volume / shell.soundsLeft);
}

// The three cameras borrow the same paths. Refresh only at discharge and landings.
void ProjectileFlyBState::showPellets()
{
	auto *map = _parent->getMap();
	map->clearPellets();
	for (const auto &pellet : _pellets)
	{
		if (!pellet.tracked && !pellet.landed)
			map->addPellet(pellet.path.get());
	}
}

void ProjectileFlyBState::finishPellets()
{
	auto *map = _parent->getMap();
	map->setPartnerProjectile(nullptr);
	map->clearPellets();
	_partner = nullptr;
	std::vector<Projectile*> strays;
	for (auto &pellet : _pellets)
	{
		// A missed shot may still be visible. No further collision or payload
		// can occur after the last in-map impact.
		if (!pellet.landed && pellet.impact == V_OUTOFBOUNDS && !_fastForward)
		{
			pellet.path->piercing.reset();
			strays.push_back(pellet.path.release());
		}
	}
	map->addStrays(strays);
	_pellets.clear();
}

/** Playback sets how far to advance, never the order or grouping of hits. */
bool ProjectileFlyBState::flyPellets()
{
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
	_flightDistance += _pellets.front().path->getSpeed();
	return advancePellets(_fastForward ? std::numeric_limits<double>::infinity() : _flightDistance * _flightDistance);
}

/**
 * Pellets travel at equal speed. Use the squared length of the ray or arc.
 * Resolving each distance as a group keeps even a one-frame
 * shot identical to slow motion. Ties use launch order for damage rolls.
 */
bool ProjectileFlyBState::advancePellets(double distanceSq)
{
	// Payloads are independent of wall behaviour. Even with follow-through
	// enabled, ordinary pellets and curved shots keep their pre-flight stops.
	for (;;)
	{
		// Invalidate once per change, between equal-time groups. A new
		// obstruction can bring even a former map miss into this group.
		const unsigned revision = _parent->getSave()->geometryRevision();
		bool hasContact = false;
		double next = std::numeric_limits<double>::infinity();
		for (auto &pellet : _pellets)
		{
			if (pellet.landed)
				continue;
			if (revision != _geometryRevision)
				pellet.path->recheckTerrain(pellet.impact, _passedSq);
			hasContact |= pellet.impact != V_OUTOFBOUNDS;
			next = std::min(next, pellet.path->contactDistanceSq());
		}
		_geometryRevision = revision;
		if (!std::isfinite(next) || (_hadContact && !hasContact && (_fastForward || _flightDistance >= _exitTrailEnd)))
			return false;
		if (next > distanceSq)
			break;

		// Check the whole group BEFORE applying any of its damage. A special
		// pellet may find its wall gone. Ordinary pellets keep the original stop.
		int hitsLeft[2] = {};
		bool clearExit = false;
		for (auto &pellet : _pellets)
		{
			if (pellet.landed)
				continue;
			if (_shells[pellet.partner].follow && pellet.special && pellet.impact != V_OUTOFBOUNDS && pellet.path->contactDistanceSq() == next)
			{
				pellet.path->recheckTerrain(pellet.impact, _passedSq, true);
				clearExit |= pellet.impact == V_OUTOFBOUNDS;
			}
			if (pellet.impact != V_OUTOFBOUNDS)
				++hitsLeft[pellet.partner];
		}

		_passedSq = next;
		for (auto &pellet : _pellets)
		{
			if (pellet.landed || pellet.path->contactDistanceSq() != next)
				continue;
			pellet.path->advancePellet(next);
			pellet.landed = true;
			if (pellet.impact != V_OUTOFBOUNDS)
			{
				_hadContact = true;
				if (hitPellet(pellet, --hitsLeft[pellet.partner] == 0))
				{
					pellet.landed = false;
					if (pellet.impact == V_OUTOFBOUNDS)
						clearExit = true;
					else
						++hitsLeft[pellet.partner];
				}
			}
			if (pellet.tracked && pellet.landed)
			{
				auto *map = _parent->getMap();
				map->noteShotLanded(pellet.path.get(), pellet.partner);
				if (pellet.partner) map->setPartnerProjectile(nullptr);
				else map->setProjectileLanded(true);
			}
		}
		showPellets();
		// Show a pellet emerging even if there is nothing left to hit.
		// One tile is enough. Never follow strays to a distant map edge.
		if (clearExit)
			_exitTrailEnd = std::sqrt(next) + 16;
	}

	_passedSq = distanceSq;
	for (auto &pellet : _pellets)
	{
		if (!pellet.landed)
			pellet.path->advancePellet(distanceSq);
	}
	return true;
}

/** Returns true only if the optional piercing patch extended this path. */
bool ProjectileFlyBState::hitPellet(Pellet &pellet, bool last)
{
	auto &shell = _shells[pellet.partner];
	const auto &attack = shell.attack;
	const auto *ammo = attack.damage_item->getRules();
	const auto *weapon = attack.weapon_item->getRules();
	const auto *powerRule = weapon->getIgnoreAmmoPower() ? weapon : ammo;
	const bool lead = pellet.lead;
	const int radius = pellet.special ? ammo->getExplosionRadius(attack) : 0;
	const bool blast = radius != 0;
	const auto *damage = pellet.special ? ammo->getDamageType() : ammo->getShotgunNormalDamageType();
	// Preserve OXCE's zero-range exception only for its original direct
	// aimed pellet. Ordinary and piercing rounds pay falloff for the full
	// flight, including earlier legs of a guided shot.
	const bool piercing = pellet.special && bool(pellet.path->piercing);
	const bool stockLead = ammo->getShotgunPellets() && lead && pellet.special && !piercing && damage->isDirect();
	float range = stockLead ? 0.0f : _range + pellet.path->getPathLength();
	if (lead)
		range = static_cast<int>(range);
	// OXCE detonates just in front of solid terrain and directly on units.
	const int offset = blast && pellet.impact != V_UNIT ? Projectile::ItemDropVoxelOffset : 0;
	const LastPositions pos(pellet.path->getEndPosition(offset),
	                        pellet.path->getEndPosition(offset + Projectile::ItemDropVoxelOffset));
	auto *victim = pellet.impact == V_UNIT ? projectileHitUnit(pos.last, attack) : nullptr;

	int power = 0;
	bool continued = false;
	// Ordinary pellets always stop, even when their ammo can pierce.
	if (piercing)
	{
		const auto entry = pellet.path->getEndPosition();
		continued = pierce(*pellet.path, pellet.impact, attack, range, power, blast);
		if (continued)
		{
			// Share the early sound budget. Never stack a cue for each crossing.
			if (!_pierceSoundPlayed && _parent->getSave()->getTile(entry.toTile())->getVisible())
			{
				playPelletSound(shell, entry, false, power, false);
				_pierceSoundPlayed = true;
			}
		}
	}
	else
	{
		// An ordinary pellet may override ammo power, but never weapon power.
		const int base = !pellet.special && !weapon->getIgnoreAmmoPower()
			? ammo->getShotgunNormalPowerBonus(attack) : powerRule->getPowerBonus(attack);
		power = base - powerRule->getPowerRangeReduction(range);
	}
	if (!blast && !piercing)
	{
		_parent->getTileEngine()->hit(attack, pos.last, power, damage);
		if (victim && victim->getHealth() <= 0 && damage != _ammo->getRules()->getDamageType())
			_aftermath.kills.emplace_back(victim, damage);
	}
	else if (blast && !continued && power > 0)
		_parent->getTileEngine()->explode(attack, pos.last, power, damage, radius, true, TileEngine::BlastHits::PerUnit);

	if (continued || ((blast || piercing) && power <= 0))
		return continued;
	if (pellet.special && (ammo->getSpawnUnit() || ammo->getSpawnItem()))
		_aftermath.spawns.push_back({pos.before.toTile(), attack});
	if (!pellet.tracked && !blast)
		FirstPerson::pelletLanded(_parent->getSave()->getBattleState(), pos.last, pellet.path->getPosition(-12),
			pellet.impact, attack.weapon_item, attack.damage_item);
	showPelletHit(shell, pos.last, blast, power, last);
	return false;
}

/** One sprite per impact. Even a large explosive shell stays within one
 * sound budget, without queueing a blocking explosion state per pellet. */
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

/**
 * Deinitialize the state.
 */
void ProjectileFlyBState::deinit()
{
	if (!_nextLeg) _parent->getMap()->finishProjectileCamera();
	_parent->getMap()->setFollowProjectile(true);
}

/**
 * Animates the projectile (moves to the next point in its trajectory).
 * If the animation is finished the projectile sprite is removed from the map,
 * and this state is finished.
 */
void ProjectileFlyBState::think()
{
	/// checks if a weapon has any more shots to fire.
	/// (dual wield: either gun, taking turns; a volley's other gun with rounds left over fires them after this one's, see below)
	auto noMoreShotsToShoot = [this]() {
		if (_takingTurns) return nextTurnGun() < 0;
		const bool thisGun = _action.weapon->haveNextShotsForAction(_action.type, _action.autoShotCounter) && _action.weapon->getAmmoForAction(_action.type);
		return !thisGun && !(_action.dualWeapon && _partnerShots > 0);
	};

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
			createNewProjectile();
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
	else
	{
		BattleActionAttack attack = BattleActionAttack::GetAferShoot(_action, _ammo);
		auto *round = _parent->getMap()->getProjectile();
		const bool shell = !_pellets.empty();
		// Stock single pellets and unsplit carriers travel instantly.
		// Only a player's skip request carries over to the final spread.
		if (!shell && _action.type != BA_THROW && _ammo && _ammo->getRules()->getShotgunPellets() > 0)
			round->skipTrajectory();
		const bool flying = shell ? flyPellets() : round->move();
		if (!flying)
		{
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
			else if (!shell && round->piercing
				&& _parent->getMap()->getProjectile()->piercing->impactOr(_projectileImpact) != V_EMPTY
				&& (!_ammo->getRules()->getShotgunPellets() || (_action.type == BA_LAUNCH && _action.waypoints.size() > 1)))
			{
				// A wall is a contact, not a pause. A fast round can reach
				// several contacts this tick. Waypoints still own their next leg.
				while (continuePiercing(attack, noMoreShotsToShoot()))
				{
					if (_projectileImpact == V_EMPTY || round->moveRemaining())
						return;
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
				nextWaypoint->_pierceSoundPlayed = _pierceSoundPlayed;
				nextWaypoint->_incoming = std::move(_parent->getMap()->getProjectile()->piercing);
				nextWaypoint->setOriginVoxel(_parent->getMap()->getProjectile()->getPosition(-1));
				if (_origin == _action.target)
				{
					nextWaypoint->targetFloor();
				}
				nextWaypoint->_fastForward = _fastForward;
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

				if (shell)
				{
					_unit->nerfXP(); // Apply the shared cap once, as in OXCE.
					if (_hadContact)
						_parent->statePushFront(new ExplosionBState(_parent, attack, noMoreShotsToShoot(), std::move(_aftermath)));
					else if (noMoreShotsToShoot())
						_unit->aim(false);
				}
				else if (_projectileImpact != V_OUTOFBOUNDS)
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
						shotgun ? 0 : _range + round->getDistance()
					));

					if (_projectileImpact == V_UNIT)
					{
						projectileHitUnit(round->getPosition(offset), attack);
					}
				}
				else if (noMoreShotsToShoot())
				{
					_unit->aim(false);
				}
			}

			_parent->getMap()->setProjectile(nullptr);
			if (shell)
				finishPellets();
			else
			{
				_parent->getMap()->noteShotLanded(round, false);
				delete round;
			}
			FirstPerson::shotFinished(_parent->getSave());
			_fastForward = false;
		}
	}
}

/**
 * Flying projectiles cannot be cancelled,
 * but they can be "skipped".
 */
void ProjectileFlyBState::cancel()
{
	if (auto *round = _parent->getMap()->getProjectile())
	{
		_fastForward = true;
		if (_pellets.empty())
			round->skipTrajectory();
		Position p = round->getEndPosition().toTile();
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
