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
#include "BattleState.h"
#include "Position.h"
#include <optional>

namespace OpenXcom
{

class BattlescapeGame;
class BattleUnit;
class BattleItem;
class Tile;
class Map;
struct RuleDamageType;

/**
 * Explosion state not only handles explosions, but also bullet impacts!
 * Refactoring tip : ImpactBState.
 */
class ExplosionBState : public BattleState
{
private:
	bool _pierceResolved = false, _pierceExit = false;
	int _explosionCounter;
	int _terrainMeleeTilePart;
	BattleActionAttack _attack;
	Position _center, _before;
	Position _approach{}; ///< Empty for splash, grenades and terrain chain reactions.
	const RuleDamageType *_damageType;
	Tile *_tile;
	BattleUnit *_targetPsiOrHit;
	int _power;
	int _radius;
	int _range;
	bool _areaOfEffect, _lowerWeapon, _hit, _psi;
	bool _settledInPlace = false; // (OpenXcom3D: a link of a chain settled at once under the blast that set it off, see settleChain)
	std::optional<ShotgunAftermath> _shell;

	/// Calculates the effects of the explosion.
	void explode();
	/// Sets off at once, under this blast, the chain of explosives it set off (OpenXcom3D add-on, setting "Instant chain explosions"); false if it set none off.
	bool settleChain();
	/// Set new value to reference if new value is not equal -1.
	void optValue(int &oldValue, int newValue) const;
public:
	/// A terrain impact can detonate over an occupied tile. Only V_UNIT counts.
	void setDirectImpact(Position approach) { _approach = approach; }
	/// Creates a new ExplosionBState class.
	ExplosionBState(BattlescapeGame *parent, LastPositions center, BattleActionAttack attack, Tile *tile = 0, bool lowerWeapon = false, int range = 0, int explosionCounter = 0, int terrainMeleeTilePart = 0);
	/// Finish casualties and spawning once for a shell whose impacts have already resolved.
	ExplosionBState(BattlescapeGame *parent, BattleActionAttack attack, bool lowerWeapon, ShotgunAftermath shell);
	/// Advance the same animations during flight and after the last impact.
	static int pelletFrameInterval(int speed);
	static void animateImpacts(Map *map);
	/// Cleans up the ExplosionBState.
	~ExplosionBState();
	/// Initializes the state.
	void init() override;
	/// Handles a cancel request.
	void cancel() override;
	/// Runs state functionality every cycle.
	void think() override;
	/// Direct contacts were resolved in flight. A map exit has no payload.
	void finishPiercing(bool exited, int power, int radius)
	{
		_pierceResolved = true;
		_pierceExit = exited;
		_power = power;
		_radius = radius;
	}

};

}
