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

#include "ExplosionBState.h"
#include <limits>
#include "BattlescapeState.h"
#include "Explosion.h"
#include "TileEngine.h"
#include "Map.h"
#include "Camera.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleItem.h"
#include "../Mod/Armor.h"
#include "../Engine/RNG.h"
#include "../FirstPerson/FirstPersonApi.h"

namespace OpenXcom
{

/**
 * Sets up an ExplosionBState.
 * @param parent Pointer to the BattleScape.
 * @param center Center position in voxelspace.
 * @param item Item involved in the explosion (eg grenade).
 * @param unit Unit involved in the explosion (eg unit throwing the grenade).
 * @param tile Tile the explosion is on.
 * @param lowerWeapon Whether the unit causing this explosion should now lower their weapon.
 * @param range Distance between weapon and target.
 * @param explosionCounter Counter for chain terrain explosions.
 * @param terrainMeleeTilePart Tile part for terrain melee.
 */
ExplosionBState::ExplosionBState(BattlescapeGame *parent, LastPositions center, BattleActionAttack attack, Tile *tile, bool lowerWeapon, int range, int explosionCounter, int terrainMeleeTilePart) : BattleState(parent),
	_explosionCounter(explosionCounter), _terrainMeleeTilePart(terrainMeleeTilePart), _attack(attack), _center(center.last), _before(center.before), _damageType(), _tile(tile), _targetPsiOrHit(nullptr),
	_power(0), _radius(6), _range(range), _areaOfEffect(false), _lowerWeapon(lowerWeapon), _hit(false), _psi(false)
{

}

// A volley has already applied its direct hits and blasts. Only the normal
// end-of-shot work remains, including any terrain chain reactions.
ExplosionBState::ExplosionBState(BattlescapeGame *parent, BattleActionAttack attack, bool lowerWeapon, ShotgunAftermath shell)
	: ExplosionBState(parent, Position(), attack, nullptr, lowerWeapon)
{
	_shell = std::move(shell);
	_damageType = attack.damage_item->getRules()->getDamageType();
}

/**
 * Deletes the ExplosionBState.
 */
ExplosionBState::~ExplosionBState()
{

}

/**
 * Set new value to reference if new value is not equal -1.
 * @param oldValue old value to change.
 * @param newValue new value to set, but only if is not equal -1.
 */
void ExplosionBState::optValue(int& oldValue, int newValue) const
{
	if (newValue != -1)
	{
		oldValue = newValue;
	}
}

/**
 * Initializes the explosion.
 * The animation and sound starts here.
 * If the animation is finished, the actual effect takes place.
 */
void ExplosionBState::init()
{
	if (_shell)
	{
		const auto *ammo = _attack.damage_item->getRules();
		_parent->setStateInterval(pelletFrameInterval(ammo->getExplosionSpeed()));
		return;
	}
	BattleType type = BT_NONE;
	BattleActionType action = _attack.type;
	const RuleItem* itemRule = 0;
	bool miss = false;
	if (_attack.damage_item)
	{
		itemRule = _attack.damage_item->getRules();
		if (_pierceExit)
		{
			_damageType = itemRule->getDamageType();
			return; // still process casualties, terrain and lowering the weapon
		}
		type = itemRule->getBattleType();

		_hit = action == BA_HIT;
		_psi = type == BT_PSIAMP && action != BA_USE && !_hit;
		if (_pierceResolved)
		{
			_damageType = itemRule->getDamageType(); // use the remaining impact power
		}
		else if (_hit && type != BT_MELEE)
		{
			_power += itemRule->getMeleeBonus(_attack);

			_radius = 0;
			_damageType = itemRule->getMeleeType();
		}
		else
		{
			if (_attack.weapon_item && _attack.weapon_item->getRules()->getIgnoreAmmoPower())
			{
				_power += _attack.weapon_item->getRules()->getPowerBonus(_attack);
				_power -= _attack.weapon_item->getRules()->getPowerRangeReduction(_range);
			}
			else
			{
				_power += itemRule->getPowerBonus(_attack);
				_power -= itemRule->getPowerRangeReduction(_range);
			}

			_radius = itemRule->getExplosionRadius(_attack);
			_damageType = itemRule->getDamageType();
		}

		if (type == BT_PSIAMP || _hit)
		{
			Position targetPos = _center.toTile();
			_targetPsiOrHit = _parent->getSave()->getTile(targetPos)->getOverlappingUnit(_parent->getSave());
		}

		//testing if we hit target
		if (action == BA_SELF_DESTRUCT)
		{
			if (!RNG::percent(itemRule->getSpecialChance()))
			{
				_power = 0;
			}
		}
		else if (type == BT_PSIAMP && !_hit)
		{
			if (action != BA_USE)
			{
				_power = 0;
			}
			if (!_parent->getTileEngine()->psiAttack(_attack, _targetPsiOrHit))
			{
				_power = 0;
				miss = true;
			}
			else
			{
				_parent->psiAttackMessage(_attack, _targetPsiOrHit);
			}
		}
		else if (type == BT_MELEE || _hit)
		{
			if (!_parent->getTileEngine()->meleeAttack(_attack, _targetPsiOrHit, _terrainMeleeTilePart))
			{
				_power = 0;
				miss = true;
			}
		}
		else if (type == BT_FIREARM)
		{
			if (_power <= 0)
			{
				miss = true;
			}
		}

		_areaOfEffect = type != BT_MELEE && _radius != 0 &&
						(type != BT_PSIAMP || action == BA_USE) &&
						!_hit && !miss;
	}
	else if (_tile)
	{
		ItemDamageType DT;
		switch (_tile->getExplosiveType())
		{
		case 0:
			DT = DT_HE;
			break;
		case 5:
			DT = DT_IN;
			break;
		case 6:
			DT = DT_STUN;
			break;
		default:
			DT = DT_SMOKE;
			break;
		}
		_power = _tile->getExplosive();
		_tile->setExplosive(0, 0, true);
		_damageType = _parent->getMod()->getDamageType(DT);
		_radius = _power /10;
		_areaOfEffect = true;
	}
	else
	{
		_power = 120;
		_damageType = _parent->getMod()->getDamageType(DT_HE);
		_areaOfEffect = true;
	}


	bool range = !(_hit || (_attack.weapon_item && _attack.weapon_item->getRules()->getBattleType() == BT_PSIAMP));

	if (_areaOfEffect)
	{
		if (_power > 0)
		{
			_parent->getSave()->getTileEngine()->explode(_attack, _center, _power, _damageType, _radius, range, nullptr, _approach);
			FirstPerson::charBodiesInFire(_parent->getSave()); // (OpenXcom3D: setting "Gore", bodies lying where the blast set fire, GitHub issue #322)
			if (_settledInPlace)
			{
				return; // (OpenXcom3D: a link of a chain settled at once under the blast that set it off: its damage only, see settleChain)
			}

			int powerForAnimation = _power;
			if (itemRule && itemRule->getPowerForAnimation() > 0)
			{
				powerForAnimation = itemRule->getPowerForAnimation();
			}

			int frame = Mod::EXPLOSION_OFFSET;
			int frameCount = -1;
			int sound = powerForAnimation <= 80 ? Mod::SMALL_EXPLOSION : Mod::LARGE_EXPLOSION;

			if (itemRule)
			{
				frame = itemRule->getHitAnimation();
				frameCount = itemRule->getHitAnimationFrames();
				optValue(sound, itemRule->getExplosionHitSound());
			}
			if (_parent->getDepth() > 0)
			{
				frame -= (frameCount > 0 ? frameCount : Explosion::EXPLODE_FRAMES);
			}
			int frameDelay = 0;
			int counter = std::max(1, (powerForAnimation / 5) / 5);
			_parent->getMap()->setBlastFlash(true);
			int lowerLimit = std::max(1, powerForAnimation / 5);
			for (int i = 0; i < lowerLimit; i++)
			{
				int X = RNG::generate(-powerForAnimation / 2, powerForAnimation / 2);
				int Y = RNG::generate(-powerForAnimation / 2, powerForAnimation / 2);
				Position p = _center;
				p.x += X; p.y += Y;
				Explosion *explosion = new Explosion(p, frame, frameDelay, true, false, frameCount);
				// add the explosion on the map
				_parent->getMap()->getExplosions()->push_back(explosion);
				FirstPerson::blastPlaced(_parent->getSave()->getBattleState(), explosion, _attack.type == BA_SELF_DESTRUCT ? _attack.attacker : nullptr, _center); // (OpenXcom3D: setting "Obliteration", a burst unit's own blast shown where it burst)
				if (i > 0 && i % counter == 0)
				{
					frameDelay++;
				}
			}
			int explosionSpeed = BattlescapeState::DEFAULT_ANIM_SPEED/2;
			if (itemRule)
			{
				explosionSpeed -= (10 * itemRule->getExplosionSpeed());
			}
			if (_explosionCounter > 6)
			{
				explosionSpeed = 1; // maximum animation speed for long chain terrain explosions
			}
			_parent->setStateInterval(std::max(1, explosionSpeed));
			// (OpenXcom3D: setting "Instant chain explosions": the explosives this blast set off go up at
			// once, the whole chain as one event under it, the 3D view showing them ripple out from it;
			// it sounds as the chain's big boom, see settleChain)
			if (FirstPerson::instantChains(_parent->getSave()->getBattleState()) && settleChain() && sound == Mod::SMALL_EXPLOSION)
			{
				sound = Mod::LARGE_EXPLOSION;
			}
			// explosion sound
			_parent->playSound(sound);
			if (!_tile && action != BA_SELF_DESTRUCT)
				_parent->getMap()->projectileCamera().landed(_center, true);
			if (_parent->getMap()->getFollowProjectile() || (_explosionCounter > 0 && !_parent->getMap()->projectileCamera().steady()))
			{
				_parent->getMap()->getCamera()->centerOnPosition(_center.toTile(), false);
			}
		}
		else
		{
			_parent->popState();
		}
	}
	else
	// create a bullet hit
	{
		if (!_pierceResolved)
			_parent->getSave()->getTileEngine()->hit(_attack, _center, _power, _damageType, range, _terrainMeleeTilePart);

		int interval = std::max(1, ((BattlescapeState::DEFAULT_ANIM_SPEED/2) - (10 * itemRule->getExplosionSpeed())));
		if (FirstPerson::fastShots(_parent->getSave()->getBattleState(), _attack.attacker))
		{
			interval = std::max(1, interval / 4); // FPS-style shooting (first-person view): the next round doesn't wait
		}
		_parent->setStateInterval(interval);
		int anim = -1;
		int animFrames = -1;
		int sound = -1;

		const RuleItem *weaponRule = _attack.weapon_item->getRules();
		const RuleItem *damageRule = _attack.weapon_item != _attack.damage_item ? itemRule : nullptr;

		if (_hit || _psi)
		{
			anim = weaponRule->getMeleeAnimation();
			animFrames = weaponRule->getMeleeAnimationFrames();
			if (_psi)
			{
				// psi attack sound is based weapon hit sound
				sound = weaponRule->getHitSound();

				optValue(anim, weaponRule->getPsiAnimation());
				optValue(animFrames, weaponRule->getPsiAnimationFrames());
				optValue(sound, weaponRule->getPsiSound());
			}
			else
			{
				sound = weaponRule->getMeleeSound();
				if (damageRule)
				{
					optValue(anim, damageRule->getMeleeAnimation());
					optValue(animFrames, damageRule->getMeleeAnimationFrames());
					optValue(sound, damageRule->getMeleeSound());
				}
			}
		}
		else
		{
			anim = itemRule->getHitAnimation();
			animFrames = itemRule->getHitAnimationFrames();
			sound = itemRule->getHitSound();
		}

		if (miss)
		{
			if (_hit || _psi)
			{
				optValue(anim, weaponRule->getMeleeMissAnimation());
				optValue(animFrames, weaponRule->getMeleeMissAnimationFrames());
				if (_psi)
				{
					// psi attack sound is based weapon hit sound
					optValue(sound, weaponRule->getHitMissSound());

					optValue(anim, weaponRule->getPsiMissAnimation());
					optValue(animFrames, weaponRule->getPsiMissAnimationFrames());
					optValue(sound, weaponRule->getPsiMissSound());
				}
				else
				{
					optValue(sound, weaponRule->getMeleeMissSound());
					if (damageRule)
					{
						optValue(anim, damageRule->getMeleeMissAnimation());
						optValue(animFrames, damageRule->getMeleeMissAnimationFrames());
						optValue(sound, damageRule->getMeleeMissSound());
					}
				}
			}
			else
			{
				optValue(anim, itemRule->getHitMissAnimation());
				optValue(animFrames, itemRule->getHitMissAnimationFrames());
				optValue(sound, itemRule->getHitMissSound());
			}
		}

		if (anim != -1)
		{
			Explosion *explosion = new Explosion(_center, anim, 0, false, (_hit || _psi), animFrames); // Don't burn the tile
			explosion->setMiss(miss && (_hit || _psi)); // (OpenXcom3D: a blow or psi attack that missed: no sparks in 3D)
			_parent->getMap()->addHitAnimation(explosion);
		}
		if (_parent->getMap()->getFollowProjectile())
		{
			_parent->getMap()->getCamera()->setViewLevel(_center.z / 24);
		}

		if (_targetPsiOrHit && _parent->getSave()->getSide() == FACTION_HOSTILE && _targetPsiOrHit->getFaction() == FACTION_PLAYER)
		{
			_parent->getMap()->getCamera()->centerOnPosition(_center.toTile(), false);
		}
		// bullet hit sound
		_parent->playSound(sound, _center.toTile());
	}

	if (_attack.type == BA_SELF_DESTRUCT)
	{
		if (_attack.attacker)
		{
			_attack.attacker->setAlreadyExploded(false);
		}
	}
}

/**
 * Animates explosion sprites. If their animation is finished remove them from the list.
 * If the list is empty, this state is finished and the actual calculations take place.
 */
void ExplosionBState::think()
{
	auto *map = _parent->getMap();
	if (map->getBlastFlash())
		return;
	animateImpacts(map);
	if (map->getExplosions()->empty())
		explode();
}

// Both states use the same interval. Widen before multiplying a mod's speed.
int ExplosionBState::pelletFrameInterval(int speed)
{
	const auto ms = BattlescapeState::DEFAULT_ANIM_SPEED / 2 - 10LL * speed;
	return std::clamp<long long>(ms, 1, std::numeric_limits<int>::max());
}

void ExplosionBState::animateImpacts(Map *map)
{
	auto &effects = *map->getExplosions();
	for (auto it = effects.begin(); it != effects.end();)
	{
		if ((*it)->animate())
			++it;
		else
		{
			delete *it;
			it = effects.erase(it);
		}
	}
}

/**
 * Explosions cannot be cancelled.
 */
void ExplosionBState::cancel()
{
}

/**
 * Calculates the effects of the explosion.
 */
void ExplosionBState::explode()
{
	bool terrainExplosion = false;
	SavedBattleGame *save = _parent->getSave();
	// last minute adjustment: determine if we actually
	if (_hit)
	{
		if (_attack.attacker && !_attack.attacker->isOut())
		{
			_attack.attacker->aim(false);
		}

		if (_power <= 0)
		{
			_parent->popState();
			return;
		}

		int sound = _attack.weapon_item->getRules()->getMeleeHitSound();
		if (_attack.weapon_item != _attack.damage_item)
		{
			// melee weapon with ammo
			optValue(sound, _attack.damage_item->getRules()->getMeleeHitSound());
		}
		_parent->playSound(sound, _center.toTile());
	}

	if (_tile)
	{
		terrainExplosion = true;
	}
	if (!_tile && !_attack.damage_item)
	{
		terrainExplosion = true;
	}

	// now check for new casualties
	_parent->checkForCasualties(_attack.damage_item ? _damageType : nullptr, _attack, false, terrainExplosion, _shell ? &*_shell : nullptr);
	// revive units if damage could give hp or reduce stun
	_parent->getSave()->reviveUnconsciousUnits(true);
	// if any unit get infected turn it to zombie
	_parent->convertInfected();

	// if this explosion was caused by a unit shooting, now it's the time to put the gun down
	if (_attack.attacker && !_attack.attacker->isOut() && _lowerWeapon)
	{
		_attack.attacker->aim(false);
	}

	if (_attack.damage_item && (_attack.damage_item->getRules()->getBattleType() == BT_GRENADE || _attack.damage_item->getRules()->getBattleType() == BT_PROXIMITYGRENADE))
	{
		_parent->getSave()->removeItem(_attack.damage_item);
	}

	if (_settledInPlace)
	{
		return; // (OpenXcom3D: a link settled in place is on no state list; settleChain goes on with the chain)
	}
	if (_pierceExit)
		_attack.damage_item = nullptr; // no spawn beyond the map
	_parent->popState();

	// check for terrain explosions
	Tile *t = save->getTileEngine()->checkForTerrainExplosions();
	if (t)
	{
		Position p = t->getPosition().toVoxel();
		p += Position(8,8,0);
		_parent->statePushFront(new ExplosionBState(_parent, p, BattleActionAttack{ BA_NONE, _attack.attacker, }, t, false, 0, _explosionCounter + 1));
	}

	// Defer every pellet's spawn until all sibling hits and blasts are over.
	// Use OXCE's usual placement, faction and chance rules for each attempt.
	if (_attack.damage_item)
	{
		auto spawn = [&](Position tile, const BattleActionAttack &attack)
		{
			_parent->spawnNewUnit(attack, tile);
			_parent->spawnNewItem(attack, tile);
		};
		if (!_shell)
			spawn(_before.toTile(), _attack);
		else
			for (const auto &payload : _shell->spawns)
				spawn(payload.tile, payload.attack);
	}
}

/**
 * Sets off at once the chain of explosives this blast set off (OpenXcom3D add-on, setting "Instant
 * chain explosions", in 3D; GitHub issues #61 and #105): one after the other in the order the game
 * would set them off, each a terrain explosion as the game's own (its power, damage type and
 * reach from the tile), dealing its blast's damage and counting its dead as its explode() would,
 * but without its animation, sound or state: the whole chain is one event, under this blast. The
 * dead go down after this blast (their deaths queued behind it), and the 3D view shows the
 * explosives' fireballs rippling out from it (see FirstPerson::chainLink). A blast that set none
 * off plays as ever.
 * @return Whether any explosive went up.
 */
bool ExplosionBState::settleChain()
{
	SavedBattleGame *save = _parent->getSave();
	int links = 0;
	// (at most a thousand, as a guard)
	for (Tile *t = save->getTileEngine()->checkForTerrainExplosions(); t && links < 1000; t = save->getTileEngine()->checkForTerrainExplosions(), ++links)
	{
		Position p = t->getPosition().toVoxel();
		p += Position(8,8,0);
		FirstPerson::chainLink(save, p, t->getExplosive(), links == 0); // (noted for the 3D view's ripple before its blast changes the map)
		ExplosionBState link(_parent, p, BattleActionAttack{ BA_NONE, _attack.attacker, }, t, false, 0, _explosionCounter + 1);
		link._settledInPlace = true;
		link.init();
		link.explode();
	}
	if (links > 0)
	{
		FirstPerson::chainSettled(save);
	}
	return links > 0;
}

}
