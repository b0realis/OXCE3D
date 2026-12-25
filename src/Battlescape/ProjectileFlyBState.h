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
#include "BattleState.h"
#include "Position.h"
#include "Projectile.h"

namespace OpenXcom
{

class BattlescapeGame;
class BattleUnit;
class BattleItem;
class Tile;
struct BattleActionAttack;

/**
 * A projectile state.
 */
class ProjectileFlyBState : public BattleState
{
private:
	std::unique_ptr<ProjectilePenetration> _incoming;
	bool _pierceSoundPlayed = false;
	bool pierce(Projectile &round, int &impact, const BattleActionAttack &attack, float range, int &power, bool blast);
	bool continuePiercing(const BattleActionAttack &attack, bool lowerWeapon);
	BattleUnit *_unit;
	BattleItem *_ammo;
	Position _origin, _targetVoxel, _originVoxel;
	int _projectileImpact;
	int _range;
	// A volley owns all paths. The map only borrows them until impact.
	BattleUnit *projectileHitUnit(Position pos, const BattleActionAttack &attack);
	struct Pellet
	{
		std::unique_ptr<Projectile> path;
		int impact;
		bool special, lead, partner;
		bool tracked = false, landed = false;
	};
	struct Shell
	{
		BattleActionAttack attack{};
		bool follow = false;
		int soundsLeft = 0, soundDistance = 0;
	};
	Shell _shells[2];
	std::vector<Pellet> _pellets;
	ShotgunAftermath _aftermath;
	double _flightDistance = 0, _passedSq = -1, _exitTrailEnd = 0;
	unsigned _geometryRevision = 0;
	bool _fastForward = false, _hadContact = false;
	static constexpr int FLIGHT_INTERVAL = 1000 / 60;
	int _hitFrameMs = 0;
	long long _hitElapsedMs = 0;
	void createPellets(Projectile *lead, bool partner);
	void showPellets();
	void finishPellets();
	bool flyPellets();
	bool advancePellets(double distanceSq);
	bool hitPellet(Pellet &pellet, bool last);
	void playPelletSound(Shell &shell, Position pos, bool blast, int power, bool last);
	void showPelletHit(Shell &shell, Position pos, bool blast, int power, bool last);

	/// Tries to create a projectile sprite.
	bool createNewProjectile();
	bool _initialized, _targetFloor;
	bool _altAtOrder = false, _nextLeg = false;
	// dual wield (first-person view): the other gun's round, fired and flying beside each round
	// of this one and hitting with it (as a shotgun's extra pellets do)
	BattleAction _partnerAction;
	BattleItem *_partnerAmmo = nullptr;
	Projectile *_partner = nullptr;
	Position _partnerTarget; // the point it was fired at, in voxels (its pellets' aim)
	int _partnerImpact = 0, _partnerShots = 0;
	bool _partnerPaid = false;
	BattleActionCost _partnerCharge; // what the other gun pays: the rest of the pair's cost (FirstPerson::dualWieldCharge)
	void createPartnerProjectile();
	// dual wield taking turns (first-person view, the default; and a volley's other gun's rounds
	// left over after this gun's last): the guns' rounds one after the other, each a round of its
	// own as an auto burst's, traced as it leaves, its hit, deaths and walls resolved before the
	// next; the two guns (their counts of rounds fired), and which one fires the round now
	struct TurnGun { BattleItem *weapon = nullptr; BattleActionType type = BA_NONE; int fired = 0; };
	TurnGun _turnGuns[2];
	int _turnGun = 0;
	bool _takingTurns = false;
	std::vector<Position> _sprayTargets; // (OpenXcom3D: a spray burst's points, for the other gun's rounds when two take turns)
	int nextTurnGun() const;
	void takeTurn(int gun);
public:
	/// Creates a new ProjectileFly class
	ProjectileFlyBState(BattlescapeGame *parent, BattleAction action);
	ProjectileFlyBState(BattlescapeGame *parent, BattleAction action, Position origin, int range);
	/// Cleans up the ProjectileFly.
	~ProjectileFlyBState();
	/// Initializes the state.
	void init() override;
	/// Deinitializes the state.
	void deinit() override;
	/// Handles a cancel request.
	void cancel() override;
	/// Runs state functionality every cycle.
	void think() override;
	/// Validates the throwing range.
	static bool validThrowRange(BattleAction *action, Position origin, Tile *target, int depth);
	/// Calculates the maximum throwing range.
	static int getMaxThrowDistance(int weight, int strength, int level);
	/// Set the origin voxel, used for the blaster launcher.
	void setOriginVoxel(const Position& pos);
	/// Set the boolean flag to angle a blaster bomb towards the floor.
	void targetFloor();

};

}
