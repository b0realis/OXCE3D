// OXCEjuice, GPL-3.0-or-later. Inspired by pWWWa's projectile piercing.
#include "ProjectilePenetration.h"
#include "Projectile.h"
#include "TileEngine.h"
#include "../Engine/RNG.h"
#include "../Mod/Armor.h"
#include "../Mod/MapData.h"
#include "../Mod/Mod.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include <algorithm>
#include <cmath>

namespace OpenXcom
{

// Only successful crossings enter this small list, bounded by MaxContacts.
// Unit identity survives a step to another tile of the same large body.
bool ProjectilePenetration::crossed(const BattleUnit *unit) const
{
	return std::find(_crossed.begin(), _crossed.end(), unit) != _crossed.end();
}

void ProjectilePenetration::beginLeg(unsigned revision, size_t passed)
{
	if (!passed)
		_wallTile = nullptr;
	_revision = revision;
	_passed = passed;
	_intercept = -1;
}

// A lone round and a shell replay the same rasterizer, including diagonal
// corners and sprite silhouettes. Most frames see no geometry change at all.
void ProjectilePenetration::recheck(Projectile &p)
{
	if (_revision == p._save->geometryRevision() || p._trajectory.empty())
		return;
	_revision = p._save->geometryRevision();
	const double passed = p._pelletCurvature ? double(p._distance) * p._distance
		: Position::distanceSq(p._trajectory.front(), p.getPosition());
	p.recheckTerrain(_intercept, passed);
}

// Only the tracer may extend a path. Repeat the original geometry, including
// diagonal steps and the parabola, without rerolling aim or replaying the trail.
bool ProjectilePenetration::resume(Projectile &p, int &impact)
{
	auto *engine = p._save->getTileEngine();
	// Keep the original line rounding, but never collide again with a
	// newly closed door behind the obstacle we just paid to cross.
	beginLeg(p._save->geometryRevision(), p._trajectory.size() - 1);
	auto &old = p._trajectory;
	std::vector<Position> path;
	// The retrace has to cover the existing prefix and at least one new step.
	path.reserve(old.size() + Position::TileXY);
	const int next = p._pelletCurvature
		? engine->calculateParabolaVoxel(old.front(), p._pelletTarget, true, &path, p._action.actor, p._pelletCurvature, Position(), this)
		: engine->calculateLineVoxel(old.front(), p._targetVoxel, true, &path, p._action.actor, nullptr, false, nullptr, this);

	// The engine duplicates the last point on a direct hit and can insert
	// a single side voxel at a diagonal corner. All earlier steps must agree.
	if (path.empty() || (next == V_EMPTY && p._action.waypoints.size() <= 1))
		return false;
	size_t common = 0;
	while (common < old.size() && common < path.size() && old[common] == path[common])
		++common;
	if (!common || common + 1 < old.size() || common == path.size() || path.back() == old.back())
		return false;
	if (!p._pelletCurvature && Position::distanceSq(old.front(), path.back()) <= Position::distanceSq(old.front(), old.back()))
		return false;

	// Show an exit only where there is room beyond the contact. A large
	// unit may occupy many more voxels after its entry wound.
	_exit = TileEngine::invalid;
	for (size_t i = common; i < path.size(); ++i)
	{
		const auto part = engine->voxelCheck(path[i], p._action.actor);
		if (_wallTile && path[i].toTile() == _wallTile->getPosition() && part == _wallFace)
			continue;
		if (part == V_EMPTY)
			_exit = path[i];
		if (part != V_UNIT || !crossed(p._save->getTile(path[i].toTile())->getOverlappingUnit(p._save)))
			break;
	}
	old.swap(path);
	p._position = common - 1;
	// Straight pellets schedule contacts by squared distance. Only vapour
	// scripts need the length of the untravelled part of the new leg.
	if (!p._pelletFlight || p._action.waypoints.size() > 1 || p._pelletCurvature || p._vaporColor != -1)
	{
		p._distance = 0;
		for (size_t i = 1; i < common; ++i)
			p._distance += TileEngine::trajectoryStepSize(old, i);
		if (p._vaporColor != -1)
		{
			p._distanceMax = p._distance;
			for (size_t i = common; i < old.size(); ++i)
				p._distanceMax += TileEngine::trajectoryStepSize(old, i);
		}
	}
	if (p._pelletCurvature) p.measureArc();
	impact = next;
	return true;
}

// Resolve the entry hit once, price the material crossed, then try to extend
// the path. On failure the caller still owns any terminal explosive payload.
// The budget belongs to this round even if a different round is on camera.
bool ProjectilePenetration::resolve(Projectile &p, int &impact, const BattleActionAttack &attack,
	int launchPower, int &power, bool blast)
{
	const auto *ammo = p._ammo->getRules();
	if (!started())
		_remaining = ammo->getPiercePowerCap() ? ammo->getPiercePowerCap() : launchPower;
	// On a stop, carry this same power into the terminal explosion.
	if (ammo->getPierceType() == 1)
		power = std::min(power, _remaining);
	const Position point = p._trajectory.back();
	auto *tile = p._save->getTile(point.toTile());
	auto *engine = p._save->getTileEngine();
	engine->voxelCheckFlush();
	++_contacts;
	if (!tile || power <= 0 || engine->voxelCheck(point, p._action.actor, false, false, nullptr, impact == V_UNIT) != impact)
		return false; // e.g. another pellet already removed this wall

	// A new contact ends the preceding wall exception.
	_wallTile = nullptr;

	// Explosive rounds try to punch through with a direct hit. Only the
	// terminal stop gets the original area effect and any spawn payload.
	const auto *type = blast ? p._mod->getDamageType(ammo->getPierceAOEDamageType()) : ammo->getDamageType();
	double cost; // Body or terrain resistance, rounded up once at the end.
	if (impact == V_UNIT)
	{
		auto *unit = tile->getOverlappingUnit(p._save);
		if (!unit || unit->getHealth() <= 0 || crossed(unit))
			return false;

		// OXCE picks the side inside damage(), including scripted overrides.
		// Remember its armour before damage, and charge for the whole body
		// even on a wounded unit. A resisted hit never grants passage.
		int armour[SIDE_MAX];
		for (int i = 0; i < SIDE_MAX; ++i)
			armour[i] = unit->getArmor(static_cast<UnitSide>(i));
		const int hp = unit->getHealth();
		const double modifier = unit->getArmor()->getDamageModifier(type->ResistType);
		// If even an unarmoured body would exhaust the budget, detonate
		// directly. Otherwise let OXCE resolve the punch, including scripts.
		const int body = unit->getBaseStats()->health;
		if (blast && (!(modifier > 0) || std::ceil(body / modifier) >= _remaining))
			return false;
		engine->hit(attack, point, power, type);
		if (blast && unit->getHealth() <= 0)
			unit->recordEntryKill(type);
		const auto side = unit->getFatalShotSide();
		if (unit->getHealth() >= hp || static_cast<unsigned>(side) >= SIDE_MAX || !(modifier > 0))
			return false;
		cost = (body + armour[side] * std::max(0.f, type->ArmorEffectiveness)) / modifier;
		_crossed.push_back(unit); // includes every occupied tile of a large unit
	}
	else if (impact >= V_FLOOR && impact <= V_OBJECT)
	{
		const auto *part = tile->getMapData(static_cast<TilePart>(impact));
		if (!part || part->getArmor() >= 255 || part->isGravLift())
			return false;
		// Divide at the ruleset's float precision before rounding up. Widening
		// 0.7f first turns a seven-armour panel into an eleven-point charge.
		cost = _remaining;
		if (type->ToTile > 0)
			cost = part->getArmor() / type->ToTile;

		bool keepWall = ammo->getPierceKeepWalls() && (impact == V_WESTWALL || impact == V_NORTHWALL)
			&& part->getSpecialType() == TILE && !part->isDoor() && !part->isUFODoor()
			&& !part->isBaseModule() && !part->getExplosive();
		if ((blast || keepWall) && std::ceil(cost) >= _remaining)
			return false;

		// Choose the route before rolling damage. Both routes test armour once.
		// The endpoints consume no extra RNG, including the default of zero.
		if (keepWall)
		{
			const int chance = ammo->getPierceWallBreakChance();
			keepWall = chance == 0 || (chance < 100 && !RNG::percent(chance));
		}
		if (keepWall)
		{
			// Only this projectile can cross the intact face. Temporarily removing
			// it would expose the far side and let other pellets through.
			const int roll = type->getRandomDamageForTile(power, type->getRandomDamage(power));
			if (type->getTileFinalDamage(roll) < part->getArmor())
				return false;
			_wallTile = tile;
			_wallFace = impact;
			_wallData = part;
		}
		else
		{
			engine->hit(attack, point, power, type);
			engine->voxelCheckFlush();
			if (engine->voxelCheck(point, p._action.actor) != V_EMPTY)
				return false; // rubble can still block this voxel
		}
	}
	else
		return false;

	// Bound both work and conversion to int even with extreme mod values.
	if (_contacts >= MaxContacts || !std::isfinite(cost))
		return false;
	const double charge = std::max(1.0, std::ceil(cost));
	if (charge >= _remaining)
		return false;
	_remaining -= static_cast<int>(charge);
	if (!resume(p, impact))
		return false;
	if (_wallTile)
		p._save->markWall(point, static_cast<TilePart>(_wallFace), ammo->getPierceType() == 2);
	return true;
}

}
