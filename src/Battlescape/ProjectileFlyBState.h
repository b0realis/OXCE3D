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
 * Own a burst, a throw or one leg of a guided shot. Each discharge builds a
 * single list of paths for both hands and every pellet. Only this state can
 * resolve contacts. Map borrows paths for drawing and camera tracking.
 *
 * Credit to pWWWa for the GroupRound / flyGroup design that inspired this
 * grouping in ProjectileFlyBState.cpp in oxce-brutal-ai-akimbo-test.
 * https://github.com/pwwwa/oxce-brutal-ai-akimbo-test/blob/6426db4df266c9f80f169156441215dbf3ae2181/src/Battlescape/ProjectileFlyBState.cpp#L1246
 */
class ProjectileFlyBState : public BattleState
{
private:
	std::unique_ptr<ProjectilePenetration> _incoming; ///< Remaining penetration from the previous waypoint.
	bool _pierceSoundPlayed = false; ///< Limit crossing audio across all legs of one discharge.
	BattleUnit *_unit;              ///< Shooter or thrower, owned by the battle.
	BattleItem *_ammo;              ///< Active clip or self-powered weapon. Null for throws.
	Position _origin;               ///< Launch tile for the current leg.
	Position _targetVoxel;          ///< Aim point before the accuracy roll.
	Position _originVoxel;          ///< Exact waypoint start, or invalid to use the muzzle.
	int _range;                     ///< Distance in voxels already flown on previous legs.

	/// Credit a hit and return a living victim eligible for kill attribution.
	BattleUnit *projectileHitUnit(Position pos, const BattleActionAttack &attack);

	// One independently travelling path. Keep fields in launch initializer order.
	struct Round
	{
		std::unique_ptr<Projectile> path; ///< Trajectory, current position and any piercing budget.
		int impact = 0;        ///< Predicted contact type, updated after terrain changes or piercing.
		bool special = true;   ///< Full ammo payload. Ordinary pellets only apply direct damage.
		bool lead = true;      ///< Original aimed path of this shell, even when it misses.
		bool partner = false;  ///< Index into _shells. True only for a simultaneous second gun.
		bool tracked = false;  ///< Camera representative chosen independently of payload.
		bool landed = false;   ///< Terminal contact or map exit. A crossing keeps the path live.
	};

	// One shell per firing hand, even for weapons firing a single bullet.
	struct Shell
	{
		BattleActionAttack attack{}; ///< Weapon, ammunition and attacker used for all its hits.
		bool split = false;          ///< Needs pellet processing even for one direct-only pellet.
		bool follow = false;         ///< Special straight paths may use an earlier breach.
		int soundsLeft = 0;          ///< Early hit samples left before the final impact cue.
		int soundDistance = 0;       ///< Mixer attenuation for those samples (0 is full volume).
	};

	Shell _shells[2];                ///< Active hand first, simultaneous partner second.
	std::vector<Round> _rounds;      ///< Stable launch order breaks equal-distance ties.
	ShotgunAftermath _aftermath;     ///< Kill credits and spawns pending volley completion.

	// A lone stock round counts voxel steps. A group shares one distance clock.
	double _flightDistance = 0;      ///< Voxels of travel available through this tick.
	double _passedSq = -1;           ///< Squared distance already checked, -1 before launch.
	double _exitTrailEnd = 0;        ///< Stop following a clear exit after one tile of visible travel.
	unsigned _geometryRevision = 0;  ///< Terrain version used to predict the live paths.
	bool _fastForward = false;       ///< Skip playback while retaining the same contact order.
	bool _hadContact = false;        ///< At least one in-map hit, including previous guided legs.
	static constexpr int FLIGHT_INTERVAL = 1000 / 60; ///< Projectile tick in milliseconds.
	int _hitFrameMs = 0;             ///< Time per impact animation frame.
	long long _hitElapsedMs = 0;     ///< Unspent time carried across projectile ticks.
	bool _simultaneous = false;      ///< Use the shared clock for split shells or paired fire.

	/// Trace a straight shot, a guided leg or an arc and return the contact type.
	int trace(Projectile &path, double accuracy, bool arcing) const;
	/// Roll the aimed path and pay for an accepted discharge. A null path means rejection.
	Round fire(const BattleAction &action, BattleItem *clip, Position target, bool partner);
	/// Append the aimed path and its siblings with payloads fixed at launch.
	void addShell(Round aimed, BattleAction &action, Position aimPoint);
	/// Resolve the thrown item's fuse or drop it at the landing tile.
	void dropThrow(Projectile &path);
	/// Queue the next guided leg with the current path's remaining penetration.
	void nextWaypoint(Projectile &path);
	/// Complete discharge accounting and return whether both hands should lower.
	bool finishShot();
	/// Apply the shared XP limit and hand deferred effects to the explosion state.
	void finishVolley();
	/// Publish the live camera paths and remaining pellets to the map.
	void showPaths();
	/// Detach the map and transfer harmless visible misses to its stray list.
	void releasePaths();
	/// Run one tick and return whether flight continues.
	bool fly();
	/// Resolve all contacts through distanceSq and report whether flight continues.
	bool advanceVolley(double distanceSq);
	/// Update power at entry and show crossing feedback if the path continues.
	bool pierce(Round &round, int base, int &power, bool blast);
	/// Resolve one contact. True means this same round continues through it.
	bool resolveContact(Round &round, bool last);
	/// Play a budgeted early sample or the final full-volume cue for this shell.
	void playPelletSound(Shell &shell, Position pos, bool blast, int power, bool last);
	/// Queue a non-blocking impact animation and its sound.
	void showPelletHit(Shell &shell, Position pos, bool blast, int power, bool last);

	/// Start one discharge, including both hands when firing together.
	bool createNewProjectile(int gun = 0);
	bool _initialized;               ///< Prevent a resumed state from firing twice.
	bool _targetFloor;               ///< Aim down when two successive waypoints share a tile.
	bool _altAtOrder = false;        ///< Keep the camera choice made before the shooter turns.
	bool _nextLeg = false;           ///< Leave the projectile camera running for a queued leg.

	// Each hand pays once and can finish a longer burst after the other stops.
	int _partnerShots = 0;           ///< Remaining shots in the simultaneous partner's burst.
	bool _partnerPaid = false;       ///< The second gun has fired and paid its share.
	BattleActionCost _partnerCharge; ///< Extra cost beyond the chosen weapon's own charge.
	struct TurnGun
	{
		BattleItem *weapon = nullptr;  ///< Borrowed weapon for this hand.
		BattleActionType type = BA_NONE; ///< Its selected fire mode.
		int fired = 0;                 ///< Saved count while the other gun owns the action.
	};
	TurnGun _turnGuns[2];            ///< Chosen weapon and partner in the original order.
	int _turnGun = 0;                ///< Hand whose count is live in _action.autoShotCounter.
	bool _takingTurns = false;       ///< Alternate hands or complete an unpaired burst.
	bool _stopBurst = false;         ///< Suppress further discharges after battle auto-end.
	std::vector<Position> _sprayTargets; ///< Original spray points for the alternating partner.
	/// Choose a hand with ammo and shots remaining, or -1 to end the burst.
	int nextGun() const;
	/// Save the outgoing hand's progress and restore the chosen hand's action.
	void takeTurn(int gun);

public:
	/// Start an action at the shooter and remember the initial camera choice.
	ProjectileFlyBState(BattlescapeGame *parent, BattleAction action);
	/// Continue a guided shot from an explicit tile and accumulated range.
	ProjectileFlyBState(BattlescapeGame *parent, BattleAction action, Position origin, int range);
	/// Detach any paths still borrowed by the map if flight was interrupted.
	~ProjectileFlyBState();
	/// Validate the order, select an aim point and start the first discharge.
	void init() override;
	/// Restore camera behaviour after the final leg.
	void deinit() override;
	/// Skip playback while preserving pending hits.
	void cancel() override;
	/// Advance flight, start another discharge or complete the action.
	void think() override;
	/// Check item limits and the thrower's effective reach.
	static bool validThrowRange(BattleAction *action, Position origin, Tile *target, int depth);
	/// Estimate horizontal throw distance in voxels.
	static int getMaxThrowDistance(int weight, int strength, int level);
	/// Set the exact launch position of the next guided leg.
	void setOriginVoxel(const Position& pos);
	/// Angle the next leg towards the floor.
	void targetFloor();
};

}
