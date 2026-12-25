#pragma once
// OXCEjuice, GPL-3.0-or-later. Piercing concept and original rules by pWWWa.
#include <vector>
#include "Position.h"

namespace OpenXcom
{
class BattleUnit;
class Projectile;
class Tile;
class MapData;
struct BattleActionAttack;

/// One budget per round, including all its waypoints. No global collision state.
class ProjectilePenetration
{
	static constexpr int MaxContacts = 32;
	int _remaining = -1;
	bool _skipFlight = false;
	int _contacts = 0;
	int _intercept = -1;
	unsigned _revision = 0;
	size_t _passed = 0;
	std::vector<const BattleUnit*> _crossed;
	// Only this flight leg may cross the paid wall. Another tile can share
	// its MapData, and the same tile can have a second wall at a corner.
	const Tile *_wallTile = nullptr;
	const MapData *_wallData = nullptr;
	int _wallFace = -1;
	Position _exit;

	bool resume(Projectile &round, int &impact);
public:
	/// Skipping affects presentation only. Every new leg still resolves its contact.
	void skipFlight() { _skipFlight = true; }
	bool skipping() const { return _skipFlight; }
	bool keptWall() const { return _wallTile != nullptr; }
	Position exitPoint() const { return _exit; }
	bool started() const { return _contacts != 0; }
	void beginLeg(unsigned revision, size_t passed = 0);
	bool alreadyPassed(size_t step) const { return step < _passed; }
	void recheck(Projectile &round);
	int impactOr(int planned) const { return _intercept < 0 ? planned : _intercept; }
	bool crossesWall(const Tile *tile, int face, const MapData *data) const
	{
		return tile == _wallTile && face == _wallFace && data == _wallData;
	}
	bool crossed(const BattleUnit *unit) const;
	/// Resolve one physical contact. Update power for a terminal blast.
	/// True means the same round has further to travel.
	bool resolve(Projectile &round, int &impact, const BattleActionAttack &attack,
		int launchPower, int &power, bool blast);
};
}
