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

/// pWWWa's piercing design gives each projectile a budget and remembers the
/// units it crossed. Juice keeps both across waypoints and retraces, while
/// a pass through an intact wall belongs to just one leg of that path.
class ProjectilePenetration
{
	static constexpr int MaxContacts = 32; ///< Safety bound for repeated contacts on one path.
	int _remaining = -1; ///< Initialise from the cap or launch power at first contact.
	bool _skipFlight = false; ///< Fast-forward subsequent legs as well as this one.
	int _contacts = 0; ///< Number of attempted contacts across all legs.
	int _intercept = -1; ///< A new obstacle can supersede the planned impact.
	unsigned _revision = 0; ///< Last map geometry checked against this trajectory.
	size_t _passed = 0; ///< Length of the travelled prefix to ignore when retracing.
	std::vector<const BattleUnit*> _crossed; ///< Charge a multi-tile body only once.
	// Only this flight leg may cross the paid wall. Another tile can share
	// its MapData, and the same tile can have a second wall at a corner.
	const Tile *_wallTile = nullptr;
	const MapData *_wallData = nullptr;
	int _wallFace = -1;
	Position _exit; ///< First free voxel beyond the contact, if one exists.

	/// Extend the same trajectory, preserving aim and distance already travelled.
	bool resume(Projectile &round, int &impact);
public:
	/// Skipping affects presentation only. Every new leg still resolves its contact.
	void skipFlight() { _skipFlight = true; }
	bool skipping() const { return _skipFlight; }
	bool keptWall() const { return _wallTile != nullptr; }
	Position exitPoint() const { return _exit; }
	bool started() const { return _contacts != 0; }
	/// A fresh waypoint resets the wall exception. A retrace preserves it.
	void beginLeg(unsigned revision, size_t passed = 0);
	bool alreadyPassed(size_t step) const { return step < _passed; }
	/// Shorten the path if a map change put an obstacle ahead.
	void recheck(Projectile &round);
	int impactOr(int planned) const { return _intercept < 0 ? planned : _intercept; }
	/// A paid passage cannot open an adjacent panel or its replacement.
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
