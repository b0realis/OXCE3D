#pragma once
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
#include <memory>
#include <vector>
#include "../Engine/RNG.h"
#include "Position.h"
#include "BattlescapeGame.h"
#include "ProjectilePenetration.h"

namespace OpenXcom
{

class BattleItem;
class SavedBattleGame;
class Surface;
class Tile;
class Mod;

/**
 * A projectile belongs to its flight state. The map borrows it for drawing.
 * It calculates its own trajectory and then moves along this pre-calculated trajectory in voxel space.
 */
class Projectile
{
public:
	/// Offset of voxel path where item should be drop.
	static const int ItemDropVoxelOffset = -2;

	/// Continue across a pierced obstacle using only the unused part of this tick.
	bool moveRemaining(RNG::RandomState &vaporSource = RNG::globalRandomState());
	friend class ProjectilePenetration;
	std::unique_ptr<ProjectilePenetration> piercing;

	/// Get Position at offset from start from trajectory vector.
	static Position getPositionFromStart(const std::vector<Position>& trajectory, int pos);
	/// Get Position at offset from end from trajectory vector.
	static Position getPositionFromEnd(const std::vector<Position>& trajectory, int pos);

private:
	int _stepsLeft = 0;
	void emitVapor(RNG::RandomState &rng);
	Mod *_mod;
	SavedBattleGame *_save;
	BattleAction _action;
	const BattleItem* _ammo = nullptr;
	Position _origin, _targetVoxel;
	std::vector<Position> _trajectory;
	size_t _position;
	float _distance;
	float _distanceMax;
	bool _pelletFlight = false;
	float _arcLength = 0; // cached only for arcing pellets
	double _pelletCurvature = 0;
	Position _pelletTarget;
	int _speed;
	int _bulletSprite;
	bool _reversed;
	int _vaporColor, _vaporDensity, _vaporProbability;
	bool _pelletSpread = false; // (OpenXcom3D) a pellet of an FPS-style shot: spread as the game spreads pellets
	void addVaporCloud(RNG::RandomState &source);
	void applyAccuracy(Position origin, Position *target, double accuracy, bool keepRange, bool extendLine);
public:
	/// Creates a new Projectile.
	Projectile(Mod *mod, SavedBattleGame *save, BattleAction action, Position origin, Position target, BattleItem *ammo);
	/// Cleans up the Projectile.
	~Projectile();
	/// Calculates the trajectory for a straight path.
	int calculateTrajectory(double accuracy);
	int calculateTrajectory(double accuracy, const Position& originVoxel, bool excludeUnit = true);
	/// Calculates the trajectory for a curved path.
	int calculateThrow(double accuracy);
	/// Ordinary single shots retain OXCE's roll order. The map supplies a separate
	/// stream for bubble trails after the shot has finished resolving.
	bool move(RNG::RandomState &vaporSource = RNG::globalRandomState());
	/// Gets the current position in voxel space.
	Position getPosition(int offset = 0) const;
	/// Select the shell's collision and trail rules before rolling aim.
	void usePelletFlight() { _pelletFlight = true; }
	/// All paths in a shell use the same distance clock, independent of display speed.
	int getSpeed() const { return _speed; }
	double contactDistanceSq() const
	{
		return _arcLength > 0 ? double(_arcLength) * _arcLength : Position::distanceSq(_trajectory.front(), _trajectory.back());
	}
	void measureArc() { _arcLength = getPathLength(); }
	/// Damage uses the complete voxel path, independently of the animation cursor.
	float getPathLength() const;
	void advancePellet(double distanceSq);
	/// A closer obstacle always wins. Only explicit follow-through can extend a path.
	void recheckTerrain(int &impact, double passedSq, bool follow = false);
	/// Read the aim point without advancing the projectile or emitting vapour.
	Position getEndPosition(int offset = 0) const { return getPositionFromEnd(_trajectory, offset); }
	/// Gets the two last position in voxel space.
	LastPositions getLastPositions(int offset = 0) const { return LastPositions(getPosition(offset), getPosition(offset + ItemDropVoxelOffset)); }
	/// Gets a particle from the particle array.
	int getParticle(int i) const;
	/// Set the first frame of this path's trail before it enters the map.
	void setBulletSprite(int sprite) { _bulletSprite = sprite; }
	/// Gets the item.
	BattleItem *getItem() const;
	/// Gets the ammo it was fired with (still known when the clip is empty now).
	const BattleItem *getAmmo() const { return _ammo; }
	/// Gets the weapon it was fired from (the first-person view sizes the shot by it).
	const BattleItem *getWeapon() const { return _action.weapon; }
	/// A shotgun's pellet of an FPS-style shot (first-person view): its line is spread as the game
	/// spreads pellets, round the line the view gave the round (which isn't spread again).
	void spreadAsPellet() { _pelletSpread = true; }
	/// Skips the bullet flight.
	void skipTrajectory();
	/// Gets the Position of origin for the projectile.
	Position getOrigin() const;
	/// Gets the targetted tile for the projectile.
	Position getTarget() const;
	/// Gets the distance that projectile traveled.
	float getDistance() const;
	/// Is this projectile being drawn back-to-front or front-to-back?
	bool isReversed() const;
};

}
