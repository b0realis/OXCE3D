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
#include <unordered_set>
#include "BattleState.h"
#include "Position.h"

namespace OpenXcom
{

class BattlescapeGame;
class BattleUnit;
class BattleItem;
class Projectile;
class Explosion;
class Tile;

/**
 * A projectile state.
 */
class ProjectileFlyBState : public BattleState
{
private:
	BattleUnit *_unit;
	BattleItem *_ammo;
	Position _origin, _targetVoxel, _originVoxel;
	int _projectileImpact;
	int _range;
	/// Tries to create a projectile sprite.
	bool createNewProjectile();
	/// Last round of the whole firing action, including the other gun.
	bool noMoreShotsToShoot() const;
	bool _initialized, _targetFloor;
	bool _altAtOrder = false, _nextLeg = false;
	// dual wield (first-person view): the other gun's round, fired and flying beside each round
	// of this one and hitting with it (as a shotgun's extra pellets do)
	BattleAction _partnerAction;
	BattleItem *_partnerAmmo = nullptr;
	Projectile *_partner = nullptr;
	Position _partnerTarget; // the point it was fired at, in voxels (its pellets' aim)
	int _partnerImpact = 0, _partnerShots = 0;
	bool _hitQueued = false, _partnerPaid = false;
	BattleActionCost _partnerCharge; // what the other gun pays: the rest of the pair's cost (FirstPerson::dualWieldCharge)
	void createPartnerProjectile();
	void partnerHit();
	// ...its round reaching its end before this one's: its hit shown at once (the game's hit
	// animation, played on here until this round lands), the damage still with this round's
	bool _partnerStopped = false, _partnerHitShown = false;
	Explosion *_partnerEarlyHit = nullptr;
	void partnerStops();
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
	// a shotgun's pellets in flight (first-person view, setting "Shotgun pellets in flight"):
	// traced as each round is fired, flying beside it, and hitting as it lands; with their impacts
	std::vector<std::pair<Projectile*, int>> _pellets, _partnerPellets; // (the other gun's, a shotgun in the other hand)
	bool _pelletsFly = false, _partnerPelletsFly = false;
	bool _skipGroup = false; // Fast-forward only the current shot, even in a burst.
	void createPellets();
	void tracePellets(const BattleAction &action, BattleItem *ammo, const Position &target, const Projectile &round, std::vector<std::pair<Projectile*, int>> &into);
	Explosion *pelletLands(Projectile *proj, int impact, const BattleActionAttack &attack, int offset);
	void showPellets();
	void dropPellets(std::vector<std::pair<Projectile*, int>> &pellets);
	// each pellet on its own (setting "Each pellet on its own", a player's report on OXCE's
	// "shotgun void"): the rounds of a shot in flight together (this gun's round and its pellets,
	// the other gun's in a volley), each landing as it gets there, none lost with the round when
	// it leaves the map; the one landing last in the map brings the explosion state that ends the
	// shot (the deaths, the gun put down). Each round's projectile is owned where it always is
	// (the map's round, the other gun's round, the pellet lists).
	struct GroupRound
	{
		Projectile *projectile; // null once a pellet has landed (deleted)
		int impact;             // what its path meets (V_OUTOFBOUNDS: nothing in the map)
		int gun;                // 0 this gun, 1 the other gun of a volley
		bool round;             // a gun's round rather than a pellet
		bool instant;           // a shotgun's whose pellets don't fly: at its end at once, as the game's
		bool landed;
	};
	std::vector<GroupRound> _group;     // empty: the game's own way
	std::vector<Explosion*> _groupHits; // hits shown as their rounds landed, played on here until the explosion state takes them over
	void startGroup();
	void flyGroup(bool lastShot);
	void landGroupRound(GroupRound &landing);
	void endGroup(GroupRound *carrier, bool lastShot);
	int groupRange(const GroupRound &groupRound) const;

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
	void projectileHitUnit(Position pos);

};

}
