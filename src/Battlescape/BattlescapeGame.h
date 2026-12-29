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
 * along with OpenXcom.  If not, see <http:///www.gnu.org/licenses/>.
 */
#include "Position.h"
#include "../Mod/RuleItem.h"
#include "../Engine/HelperMeta.h"
#include <string>
#include <list>
#include <vector>

namespace OpenXcom
{

class BattleUnit;
class SavedBattleGame;
class BattleItem;
class BattleState;
class BattlescapeState;
class Map;
class TileEngine;
class Pathfinding;
class Mod;
class InfoboxOKState;
class SoldierDiary;
class RuleSkill;

/// Both hands share one record until the volley ends. Delay spawns so a
/// later pellet cannot hit its own payload. A burst starts fresh each step.
struct ShotgunAftermath
{
	struct Spawn
	{
		Position tile;             ///< Landing tile recorded at impact.
		BattleActionAttack attack; ///< Weapon and ammo that supplied the payload.
	};
	// A volley may mix weapons, direct hits and blasts. Record only the
	// transition to zero health so later pellets cannot steal a kill.
	struct Kill
	{
		const BattleUnit *victim;   ///< One entry per fatal hit, including bystanders.
		const RuleDamageType *type; ///< Chooses the correct death animation.
		BattleActionAttack attack;  ///< Credits the firing hand and its ammunition.
	};
	std::vector<Spawn> spawns;
	std::vector<Kill> kills;
};

enum BattleActionMove : char { BAM_NORMAL = 0, BAM_RUN = 1, BAM_STRAFE = 2, BAM_SNEAK = 3, BAM_MISSILE = 4 };

struct BattleActionCost : RuleItemUseCost
{
	BattleActionType type;
	BattleUnit *actor = nullptr;
	BattleItem *weapon = nullptr;
	const RuleSkill* skillRules = nullptr; // if defined, this is a skill action

	/// Default constructor.
	BattleActionCost() : type(BA_NONE) { }

	/// Constructor from unit.
	BattleActionCost(BattleUnit *unit) : type(BA_NONE), actor(unit) { }

	/// Constructor with update.
	BattleActionCost(BattleActionType action, BattleUnit *unit, BattleItem *item) : type(action), actor(unit), weapon(item) { updateTU(); }

	/// Update value of TU based of actor, weapon and type.
	void updateTU();
	/// Set TU to zero.
	void clearTU();
	/// Test if actor have enough TU to perform weapon action.
	bool haveTU(std::string *message = 0);
	/// Spend TU when actor have enough TU.
	bool spendTU(std::string *message = 0);
};

struct BattleAction : BattleActionCost
{
	Position target;
	std::list<Position> waypoints;
	bool targeting;
	int value;
	std::string result;
	bool strafe = false;
	bool run = false;
	bool sneak = false;
	bool ignoreSpottedEnemies = false;
	bool kneel = false;
	int diff;
	int autoShotCounter;
	Position cameraPosition;
	bool desperate; // ignoring newly-spotted units
	int finalFacing;
	bool finalAction;
	int number; // first action of turn, second, etc.?
	bool sprayTargeting; // Used to separate waypoint checks between confirm firing mode and the "spray" autoshot
	BattleActionOrigin relativeOrigin = BattleActionOrigin::CENTRE; // preferred origin voxel (centre, left or right)
	int terrainMeleeTilePart = 0; // terrain melee
	Position targetVoxel = Position(-1, -1, -1); // exact point to aim at (first-person crosshair); x < 0 = pick one on the target tile
	bool instantMove = false; // walk without the step animation (first-person view)
	int walkPhaseMs = 0; // a step phase's milliseconds, 0: the game's own pace (first-person view: the Live command feed's map shows the 3D view's steps)
	int walkPhaseStep = 1; // step phases walked a tick (first-person view: a quick step of the 3D view's, on the Live command feed's map)
	bool freeAim = false; // FPS-style shot (first-person view): each round goes where the view aims it, no accuracy roll
	bool eyeOrigin = false; // the shot leaves from the 3D eye's place across the tile, as an FPS-style one does, the rest the game's (first-person view option: close range)
	bool forced = false; // forced shot (first-person view options): as with Ctrl held for force fire (an arcing shot at the target tile, whatever its curve meets; a straight one at targetVoxel, whatever is in the way)
	bool dualWield = false; // fired along with the gun in the other hand (first-person view option): less accurate (FirstPerson::DualWieldAccuracy)
	BattleItem *dualWeapon = nullptr; // ...that gun, and its fire mode: the two take turns round by round, each round resolved before the next leaves, as an auto burst's
	BattleActionType dualType = BA_NONE;
	bool dualVolley = false; // ...or fire as a volley instead, its rounds flying beside this one's and landing with them (first-person view, "Akimbo volley")

	/// Default constructor
	BattleAction() : target(-1, -1, -1), targeting(false), value(0), diff(0), autoShotCounter(0), cameraPosition(0, 0, -1), desperate(false), finalFacing(-1), finalAction(false), number(0), sprayTargeting(false) { }

	/// Get move type
	BattleActionMove getMoveType() const
	{
		return strafe ? BAM_STRAFE : run ? BAM_RUN : sneak ? BAM_SNEAK : BAM_NORMAL;
	}
};


/**
 * Count of different state of units to determine who wins
 */
struct BattlescapeTally
{
	/// number of live enemies (aliens and MC'ed soldiers)
	int liveAliens = 0;
	/// number of live soldiers (only ones that are not MC'ed, including tanks, but not summoned units)
	int liveSoldiers = 0;

	/// number of live soldiers on entrance tiles
	int inEntrance = 0;
	/// number of live soldiers on exit tiles.
	int inExit = 0;
	/// number of live soldiers in the middle of the battlefield.
	int inField = 0;

	/// number of live VIPs on entrance tiles
	int vipInEntrance = 0;
	/// number of live VIPs on exit tiles.
	int vipInExit = 0;
	/// number of live VIPs in the middle of the battlefield.
	int vipInField = 0;
};

/**
 * Battlescape game - the core game engine of the battlescape game.
 */
class BattlescapeGame
{
private:
	SavedBattleGame *_save;
	BattlescapeState *_parentState;
	std::list<BattleState*> _states, _deleted;
	bool _playerPanicHandled;
	int _AIActionCounter;
	BattleAction _currentAction;
	bool _AISecondMove, _playedAggroSound;
	bool _endTurnRequested;
	bool _endConfirmationHandled;
	bool _allEnemiesNeutralized;

	helper::SingleRun _endTurnProcessed;
	helper::SingleRun _triggerProcessed;

	/// Ends the turn.
	void endTurn();
	/// Picks the first soldier that is panicking.
	bool handlePanickingPlayer();
	/// Common function for handling panicking units.
	bool handlePanickingUnit(BattleUnit *unit);
	/// Determines whether there are any actions pending for the given unit.
	bool noActionsPending(BattleUnit *bu);
	std::vector<InfoboxOKState*> _infoboxQueue;
	/// Shows the infoboxes in the queue (if any).
	void showInfoBoxQueue();
public:
	/// is debug mode enabled in the battlescape?
	static bool _debugPlay;

	/// Creates the BattlescapeGame state.
	BattlescapeGame(SavedBattleGame *save, BattlescapeState *parentState);
	/// Cleans up the BattlescapeGame state.
	~BattlescapeGame();
	/// Checks for units panicking or falling and so on.
	int think();
	/// Initializes the Battlescape game.
	void init();
	/// Determines whether a playable unit is selected.
	bool playableUnitSelected() const;
	/// Handles states timer.
	void handleState();
	/// Pushes a state to the front of the list.
	void statePushFront(BattleState *bs);
	/// Pushes a state to second on the list.
	void statePushNext(BattleState *bs);
	/// Pushes a state to the back of the list.
	void statePushBack(BattleState *bs);
	/// Handles the result of non target actions, like priming a grenade.
	void handleNonTargetAction();
	/// Removes current state.
	void popState();
	/// Sets state think interval.
	void setStateInterval(Uint32 interval);
	/// Checks for casualties in battle.
	void checkForCasualties(const RuleDamageType *damageType, BattleActionAttack attack, bool hiddenExplosion = false, bool terrainExplosion = false, const ShotgunAftermath *shell = nullptr);
	/// Price a player's chosen reserve, with the same mode fallbacks as movement.
	BattleActionCost playerReserve(BattleUnit *unit, int *kneelCost = nullptr) const;
	/// Checks reserved tu and energy.
	bool checkReservedTU(BattleUnit *bu, int tu, int energy, bool justChecking = false);
	/// Handles unit AI.
	void handleAI(BattleUnit *unit);
	/// Drops an item and affects it with gravity.
	void dropItem(Position position, BattleItem *item, bool removeItem = false, bool updateLight = true);
	/// Converts a unit into a unit of another type.
	BattleUnit *convertUnit(BattleUnit *unit);
	/// Spawns a new unit in the middle of battle.
	void spawnNewUnit(BattleItem *item);
	void spawnNewUnit(BattleActionAttack attack, Position position);
	/// Spawns a new item in the middle of battle.
	void spawnNewItem(BattleItem *item);
	void spawnNewItem(BattleActionAttack attack, Position position);
	/// Spawns units from items that explode before battle
	void spawnFromPrimedItems();
	/// Removes spawned units that belong to the player to avoid dealing with recovery
	void removeSummonedPlayerUnits();
	/// Tally summoned player-controlled VIPs. We may still need to correct this in the Debriefing.
	void tallySummonedVIPs();
	/// Handles kneeling action.
	bool kneel(BattleUnit *bu);
	/// Cancels the current action.
	bool cancelCurrentAction(bool bForce = false);
	/// Cancels all actions.
	void cancelAllActions();
	/// Stop only this player's movement; true while its paid step/turn is settling.
	bool stopUnitMovement(BattleUnit *unit);
	/// Gets a pointer to access action members directly.
	BattleAction *getCurrentAction();
	/// Determines whether there is an action currently going on.
	bool isBusy() const;
	/// Activates primary action (left click).
	void primaryAction(Position pos);
	/// Activates secondary action (right click).
	void secondaryAction(Position pos);
	/// Handler for the blaster launcher button.
	void launchAction();
	/// Handler for the psi button.
	void psiButtonAction();
	/// Handle psi attack result message.
	void psiAttackMessage(BattleActionAttack attack, BattleUnit *victim);
	/// Moves a unit up or down.
	void moveUpDown(BattleUnit *unit, int dir);
	/// Requests the end of the turn (wait for explosions etc to really end the turn).
	void requestEndTurn(bool askForConfirmation);
	/// Sets the TU reserved type.
	void setTUReserved(BattleActionType tur);
	/// Sets up the cursor taking into account the action.
	void setupCursor();
	/// Gets the map.
	Map *getMap();
	/// Gets the save.
	SavedBattleGame *getSave();
	/// Gets the tile engine.
	TileEngine *getTileEngine();
	/// Gets the pathfinding.
	Pathfinding *getPathfinding();
	/// Gets the mod.
	Mod *getMod();
	/// Returns whether panic has been handled.
	bool getPanicHandled() const { return _playerPanicHandled; }
	/// Tries to find an item and pick it up if possible.
	bool findItem(BattleAction *action, bool pickUpWeaponsMoreActively, bool& walkToItem);
	/// Checks through all the items on the ground and picks one.
	BattleItem *surveyItems(BattleAction *action, bool pickUpWeaponsMoreActively);
	/// Evaluates if it's worthwhile to take this item.
	bool worthTaking(BattleItem* item, BattleAction *action, bool pickUpWeaponsMoreActively);
	/// Picks the item up from the ground.
	int takeItemFromGround(BattleItem* item, BattleAction *action);
	/// Assigns the item to a slot (stolen from battlescapeGenerator::addItem()).
	bool takeItem(BattleItem* item, BattleAction *action);
	/// Returns the type of action that is reserved.
	BattleActionType getReservedAction();
	/// Tallies the living units, converting them if necessary.
	bool isSurrendering(BattleUnit* bu);
	/// Check count of units in different state
	BattlescapeTally tallyUnits();
	bool convertInfected();
	/// Sets the kneel reservation setting.
	void setKneelReserved(bool reserved);
	/// Checks the kneel reservation setting.
	bool getKneelReserved() const;
	/// Checks for and triggers proximity grenades.
	int checkForProximityGrenades(BattleUnit *unit);
	/// Cleans up all the deleted states.
	void cleanupDeleted();
	/// Get the depth of the saved game.
	int getDepth() const;
	/// Directional sound with optional extra attenuation (0 to 255) for overlapping impacts.
	void playSound(int sound, const Position &pos, int distance = 0);
	/// Play sound on battlefield.
	void playSound(int sound);
	/// Play unit response sound on battlefield.
	void playUnitResponseSound(BattleUnit *unit, int type);
	/// Sets up a mission complete notification.
	void missionComplete();
	std::list<BattleState*> getStates();
	/// Auto-end the battle if conditions are met.
	void autoEndBattle();
	/// Were all enemies neutralized?
	bool areAllEnemiesNeutralized() const { return _allEnemiesNeutralized; }
	/// Resets the flag.
	void resetAllEnemiesNeutralized() { _allEnemiesNeutralized = false; }
};

}
