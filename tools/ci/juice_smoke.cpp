// Real New Battle, real projectile queue and software renderers. The runner
// supplies the mod and a fresh profile for each camera and cancellation point.
#include "Engine/CrossPlatform.h"
#include "Engine/Exception.h"
#include "Engine/Game.h"
#include "Engine/Options.h"
#include "Engine/RNG.h"
#include "Engine/State.h"
#include "FirstPerson/FirstPersonApi.h"
#include "FirstPerson/FirstPersonMode.h"
#include "FirstPerson/FirstPersonView.h"
#include "Menu/NewBattleState.h"
#include "Mod/Armor.h"
#include "Mod/MapData.h"
#include "Mod/Mod.h"
#include "Mod/RuleItem.h"
#include "Savegame/BattleItem.h"
#include "Savegame/BattleUnit.h"
#include "Savegame/BattleUnitStatistics.h"
#include "Savegame/SavedBattleGame.h"
#include "Savegame/SavedGame.h"
#include "Savegame/Tile.h"
#include "Battlescape/BattlescapeState.h"
#include "Battlescape/Camera.h"
#include "Battlescape/Explosion.h"
#include "Battlescape/Map.h"
#include "Battlescape/ProjectileFlyBState.h"
#include "Battlescape/TileEngine.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#undef main

using namespace OpenXcom;
namespace OpenXcom { Exception::Exception(const std::string &message) : std::runtime_error(message) {} }

static void require(bool condition, const char *reason)
{
	if (!condition) throw std::runtime_error(reason);
}

// Use the battle's own solid loft and art. Modify a private copy only.
static void placePanel(SavedBattleGame *battle, Tile *tile, MapData &panel)
{
	for (int i = 0; i < battle->getMapSizeXYZ(); ++i)
	{
		int id, set;
		const auto *wall = battle->getTile(i)->getMapData(O_WESTWALL);
		if (!wall || wall->isDoor() || wall->isUFODoor() || !wall->getLoftID(7)) continue;
		battle->getTile(i)->getMapData(&id, &set, O_WESTWALL);
		panel = *wall;
		panel.setFlags(false, true, false, 0, false, false, false, false, false);
		panel.setSpecialType(TILE, O_WESTWALL);
		panel.setArmor(10);
		panel.setExplosive(0);
		for (int z = 0; z < 12; ++z) panel.setLoftID(wall->getLoftID(7), z);
		tile->setMapData(&panel, id, set, O_WESTWALL);
		return;
	}
	throw std::runtime_error("No test wall");
}

int main(int argc, char **argv) try
{
	CrossPlatform::processArgs(argc, argv);
	require(Options::init(), "Options");
	require(std::getenv("FLIGHT_CASE") && std::getenv("FLIGHT_VIEW") && std::getenv("FLIGHT_SKIP"), "Run with check_juice.py");
	const std::string test = std::getenv("FLIGHT_CASE");
	const bool single = test == "single" || test == "single-pierce";
	const bool onePellet = test == "one-pellet";
	const bool piercing = test == "single-pierce" || test == "pierce";
	const bool directKill = test == "offhand-direct";
	const bool lethal = test == "offhand-kill" || directKill;
	const bool offhand = test == "offhand" || lethal;
	const bool alternating = test == "alternating";
	const bool hull = test == "blast-front" || test == "blast-under";
	const bool allExplosive = hull || test == "blast-all";
	const bool explosive = test == "blast" || allExplosive || test == "akimbo" || (offhand && !directKill);
	const bool burst = test == "akimbo-burst" || alternating;
	const bool akimbo = test == "akimbo" || offhand || burst;
	const int partnerShots = burst ? 3 : (akimbo ? 1 : 0);
	const int view = std::stoi(std::getenv("FLIGHT_VIEW"));
	const int skip = std::stoi(std::getenv("FLIGHT_SKIP"));
	Options::useOpenGL = Options::fullscreen = false;
	Options::baseXGeoscape = Options::baseXBattlescape = Options::displayWidth = Options::baseXResolution = 640;
	Options::baseYGeoscape = Options::baseYBattlescape = Options::displayHeight = Options::baseYResolution = 400;
	MapData panel(nullptr); // must outlive the battle
	Game game("Projectile regression");
	State::setGamePtr(&game);
	Options::updateMods();
	game.loadMods();
	game.loadLanguages();
	auto *mod = game.getMod();
	const auto *clip = mod->getItem("STR_RIFLE_CLIP", true);
	const int pellets = single ? 0 : (onePellet ? 1 : 7);
	const int special = test == "blast-none" ? 0 : (pellets <= 1 || allExplosive ? pellets : 2);
	require(clip->getShotgunPellets() == pellets && clip->getShotgunSpecialPellets() == special, "Fixture rules");
	require(bool(clip->getPierceType()) == piercing, "Piercing rule");
	RNG::setSeed(7782);
	game.setSavedGame(mod->newSave(DIFF_BEGINNER));
	game.setState(new State);
	auto *setup = new NewBattleState;
	game.pushState(setup);
	setup->init();
	setup->btnOkClick(nullptr);
	auto *battle = game.getSavedGame()->getSavedBattle();
	require(battle, "New Battle");
	const bool gpu = view != 0 && std::getenv("FLIGHT_GPU");
	Options::fpsRenderer = gpu ? 1 : 0;
	if (gpu) require(FirstPersonView::gpuReady(30000), "GPU unavailable");
	Options::fpsSpriteHitboxes = Options::fpsVoxelUnits = false;
	Options::fpsStartInFirstPerson = view == 2;
	Options::fpsIsoArt = view == 0 ? 1 : 2;
	Options::fpsIsoFlight = Options::fpsCommandFeed = false;
	Options::battleFireSpeed = 5;
	auto *state = new BattlescapeState;
	game.setState(state);
	battle->setBattleState(state);
	battle->startFirstTurn();
	state->init();
	auto *queue = state->getBattleGame();
	auto *map = queue->getMap();

	BattleUnit *actor = nullptr, *target = nullptr;
	for (auto *unit : *battle->getUnits())
	{
		unit->setTimeUnits(0);
		if (unit->getArmor()->getSize() != 1) continue;
		if (unit->getFaction() == FACTION_PLAYER) actor = unit;
		if (unit->getFaction() == FACTION_HOSTILE) target = unit;
	}
	require(actor && target, "Shooter and target");
	const Position start(battle->getMapSizeX() - 12, battle->getMapSizeY() / 2, 0);
	const Position end = start + Position(11, 0, 0);
	for (int x = -1; x <= 11; ++x)
		for (int y = -2; y <= 2; ++y)
		{
			auto *tile = battle->getTile(start + Position(x, y, 0));
			require(tile && tile->getMapData(O_FLOOR) && !tile->getUnit(), "Firing lane");
			tile->setDiscovered(true, O_FLOOR);
			for (auto part : {O_WESTWALL, O_NORTHWALL, O_OBJECT})
				tile->setMapData(nullptr, -1, -1, part);
		}
	require(battle->setUnitPosition(actor, start) && battle->setUnitPosition(target, end), "Unit placement");
	auto *wall = battle->getTile(start + Position(5, 0, 0));
	if (piercing) placePanel(battle, wall, panel);
	actor->getBaseStats()->firing = 60;
	actor->resetTimeUnitsAndEnergy();
	actor->setDirection(2);
	target->getBaseStats()->health = lethal ? 20 : 5000;
	target->setFatalWound(1, BODYPART_HEAD);
	target->heal(BODYPART_HEAD, 1, 5000);
	target->setVisible(true);
	if (hull)
	{
		target->setDirection(6); // Shooter is due west.
		require(target->getArmor(SIDE_FRONT) == 200 && target->getArmor(SIDE_UNDER) == 0, "Hull plates");
	}
	battle->setSelectedUnit(actor);
	battle->getTileEngine()->calculateLighting(LL_AMBIENT, TileEngine::invalid, 0, true);
	battle->getTileEngine()->calculateFOV(actor);

	int id = 100000;
	BattleItem rifle(mod->getItem("STR_RIFLE", true), &id), ammo(clip, &id);
	BattleItem pistol(mod->getItem("STR_PISTOL", true), &id), rounds(mod->getItem("STR_PISTOL_CLIP", true), &id);
	if (akimbo)
	{
		// Clear auto-equipped gear so the real pairing check sees these two guns.
		if (auto *item = actor->getRightHandWeapon()) item->moveToOwner(nullptr);
		if (auto *item = actor->getLeftHandWeapon()) item->moveToOwner(nullptr);
		pistol.setSlot(mod->getInventoryLeftHand());
		pistol.moveToOwner(actor);
		pistol.setAmmoForSlot(0, &rounds);
		rounds.setAmmoQuantity(12);
	}
	rifle.setSlot(mod->getInventoryRightHand());
	rifle.moveToOwner(actor);
	rifle.setAmmoForSlot(0, &ammo);
	ammo.setAmmoQuantity(burst ? 1 : 20); // The partner must finish its burst alone.
	state->init();
	map->getCamera()->centerOnPosition(wall->getPosition());
	auto *mode = state->_firstPerson;
	require(mode, "3D mode");
	auto render = [&] {
		mode->think();
		map->invalidate();
		state->blit();
	};
	for (int i = 0; i < 4; ++i) render();
	require(mode->isActive() == (view == 2) && mode->_isoArt3D == (view != 0), "Wrong camera");

	const int hp = target->getHealth(), tu = actor->getTimeUnits(), xp = actor->getExpStats()->firing;
	BattleAction action;
	action.actor = actor;
	action.weapon = offhand ? &pistol : &rifle;
	action.type = burst ? BA_AUTOSHOT : BA_SNAPSHOT;
	action.target = end;
	if (akimbo)
	{
		// The map mark's reaction helper builds the same volley in all three views.
		Options::fpsAkimbo = 1;
		actor->setMapAkimbo(alternating ? 2 : 1);
		FirstPersonMode::reactionAkimbo(state, action);
		require(action.dualWield && action.dualVolley == !alternating && action.dualWeapon == (offhand ? &rifle : &pistol)
			&& action.dualType == action.type, "Akimbo pairing");
	}
	if (piercing)
	{
		// Ctrl-fire at the tile beyond the wall, as a player would.
		Options::forceFire = true;
		game.setCtrlPressedFlag(true);
	}
	action.updateTU();
	int cost = action.Time;
	if (akimbo)
		cost += FirstPerson::dualWieldCharge(action.Time, BattleActionCost(action.dualType, actor, action.dualWeapon).Time);
	// Apply after profile initialization so the preset cannot reset instant flight.
	Options::fpsPelletsInFlight = skip >= 0;
	Options::battleProjectileCamera = ProjectileCamera::Smart;
	RNG::setSeed(10001);
	queue->statePushFront(new ProjectileFlyBState(queue, action));
	require(map->getProjectile() && map->getPellets().size() == (pellets > 1 ? 6 : 0), "Wrong projectile count");
	require(bool(map->getPartnerProjectile()) == (akimbo && !alternating), "Wrong partner projectile");
	// A shell or a simultaneous pair is one discharge. The short rifle
	// magazine must not end camera tracking while the pistol is still firing.
	const auto &shot = map->projectileCamera();
	require(shot.burst == burst && shot.lastRound == !burst, "Wrong camera burst at launch");
	const Uint32 now = SDL_GetTicks();
	require(map->dischargeAge(actor->getId(), now) != ~Uint32(0), "No recoil cue for the shooter");
	require(map->dischargeAge(target->getId(), now) == ~Uint32(0), "Recoil cue leaked to the target");
	int ticks = 0, blasts = 0;
	bool gpuFrame = false;
	const bool instant = onePellet || (skip < 0 && !single);
	auto flightDone = [&] { return !map->getProjectile() && !map->getPartnerProjectile() && map->getPellets().empty(); };
	while (!queue->getStates().empty())
	{
		require(++ticks < 500, "Stalled projectile");
		if (burst && !flightDone())
			require(shot.burst && shot.lastRound == (rounds.getAmmoQuantity() == 12 - partnerShots), "Wrong last hand for the camera");
		render();
		if (gpu)
		{
			const auto *camera = view == 1 ? mode->_isoView : mode->_view;
			gpuFrame |= camera && camera->_gpuCastRays;
		}
		if (ticks == skip)
		{
			require(map->getProjectile(), "Skip missed the flight");
			if (piercing && skip > 1)
				require(battle->getWallMarks(wall->getPosition(), O_WESTWALL), "Late skip preceded wall contact");
			queue->getStates().front()->cancel();
		}
		queue->handleState();
		if (ticks == skip || (ticks == 1 && instant)) require(flightDone(), "Fast-forward ignored");
		else if (ticks == 1) require(map->getProjectile(), "Unexpected instant flight");
		int active = 0;
		for (auto *hit : *map->getExplosions()) active += hit->isBig();
		blasts = std::max(blasts, active);
	}
	require(ticks >= skip && flightDone() && map->getExplosions()->empty(), "Incomplete flight");
	require(ammo.getAmmoQuantity() == (burst ? 0 : 19), "Rifle ammunition cost");
	if (akimbo) require(rounds.getAmmoQuantity() == 12 - partnerShots, "Pistol ammunition cost");
	require(tu - actor->getTimeUnits() == cost, "TU cost");
	require(actor->getStatistics()->shotsFiredCounter == 1 + partnerShots, "Discharge count");
	if (gpu) require(gpuFrame, "3D camera fell back to the CPU");
	const int hits = target->getStatistics()->hitCounter;
	const int gained = actor->getExpStats()->firing - xp;
	require(gained <= std::max(1, partnerShots + int(alternating)), "Volley XP");
	const int primaryHits = std::max(1, piercing ? special : pellets);
	if (lethal)
	{
		require(target->getHealth() <= 0, "Survived lethal off-hand shell");
		const auto &kills = actor->getStatistics()->kills;
		auto kill = std::find_if(kills.begin(), kills.end(), [target](const BattleUnitKills *k) { return k->id == target->getId(); });
		require(kill != kills.end(), "Missing casualty");
		require((*kill)->weapon == "STR_RIFLE" && (*kill)->weaponAmmo == "STR_RIFLE_CLIP", "Wrong weapon credited for off-hand kill");
	}
	else if (test == "blast-front")
		require(hits == primaryHits && hp == target->getHealth(), "Direct blast bypassed frontal armour");
	else if (test != "spread")
		require(hits == primaryHits + partnerShots && hp > target->getHealth(), "Target hits");
	if (piercing)
	{
		require(wall->getMapData(O_WESTWALL) == &panel, "Intact cover");
		require(battle->getWallMarks(wall->getPosition(), O_WESTWALL), "Missing puncture");
		wall->setMapData(nullptr, -1, -1, O_WESTWALL);
		require(!battle->getWallMarks(wall->getPosition(), O_WESTWALL), "Stale puncture");
	}
	require(blasts == (explosive ? special : 0), "Wrong number of special explosions");
	std::cout << hits << ' ' << hp - target->getHealth() << ' ' << target->getStunlevel() << ' '
	          << gained << ' ' << actor->getTimeUnits() << ' ' << RNG::getSeed() << '\n';
	rifle.moveToOwner(nullptr);
	rifle.setAmmoForSlot(0, nullptr);
	pistol.moveToOwner(nullptr);
	pistol.setAmmoForSlot(0, nullptr);
	return 0;
}
catch (const std::exception &error)
{
	std::cerr << error.what() << '\n';
	return 1;
}
