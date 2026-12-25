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
#include "../Engine/Surface.h"
#include "../Engine/Script.h"

namespace OpenXcom
{

class BattleUnit;
class BattleItem;
class SavedBattleGame;
class SurfaceSet;
class Mod;

/**
 * A class that renders a specific unit, given its render rules
 * combining the right frames from the surfaceset.
 */
class UnitSprite
{
private:
	struct Part
	{
		const Surface *src;
		int bodyPart;
		int offX;
		int offY;

		Part(int body, const Surface *s = nullptr) : src{ s }, bodyPart{ body }, offX{ 0 }, offY{ 0 } { }

		void operator=(const Surface *s) { src = s; }
		explicit operator bool() { return src; }
	};

	const BattleUnit *_unit;
	const BattleItem *_itemR, *_itemL;
	const SurfaceSet *_unitSurface, *_itemSurface, *_fireSurface, *_breathSurface, *_facingArrowSurface;
	Surface *_dest;
	const SavedBattleGame *_save;
	const Mod *_mod;
	int _part, _animationFrame, _drawingRoutine;
	bool _helmet;
	int _red, _blue;
	int _x, _y, _shade, _burn;
	int _viewRotation;
	bool _cameraView = false;
	Surface **_partCapture = nullptr; // OpenXcom3D: each part on a surface of its own (see setPartCapture)
	int _fallOverride = -1; // OpenXcom3D: the fall's frame drawn (see setFallOverride)
	bool _drawOut = false; // OpenXcom3D: a unit that is down is drawn as it stood (see setDrawOut)
	int _bodyColorFrame = -1; // Voxel capture can sample a pose with its resting body colours.
	int _walkOverride = -1; // OpenXcom3D: the walk's phase drawn (see setWalkOverride)
	/// OpenXcom3D: the unit is drawn falling (its own fall, or the override's frame), and in which frame; walking likewise.
	bool collapsing() const;
	int fallingPhase() const;
	bool walking() const;
	int walkingPhase() const;
	GraphSubset _mask;

	/// Drawing routine for XCom soldiers in overalls, sectoids (routine 0),
	/// mutons (routine 10),
	/// aquanauts (routine 13),
	/// aquatoids, calcinites, deep ones, gill men, lobster men, tasoths (routine 14).
	void drawRoutine0();
	/// Drawing routine for floaters.
	void drawRoutine1();
	/// Drawing routine for XCom tanks.
	void drawRoutine2();
	/// Drawing routine for cyberdiscs.
	void drawRoutine3();
	/// Drawing routine for civilians, ethereals, zombies (routine 4),
	/// tftd civilians, tftd zombies (routine 16), more tftd civilians (routine 17).
	void drawRoutine4();
	/// Drawing routine for sectopods and reapers.
	void drawRoutine5();
	/// Drawing routine for snakemen.
	void drawRoutine6();
	/// Drawing routine for chryssalid.
	void drawRoutine7();
	/// Drawing routine for silacoids.
	void drawRoutine8();
	/// Drawing routine for celatids.
	void drawRoutine9();
	/// Drawing routine for TFTD tanks.
	void drawRoutine11();
	/// Drawing routine for hallucinoids.
	void drawRoutine12();
	/// Drawing routine for biodrones.
	void drawRoutine16();
	/// Drawing routine for tentaculats.
	void drawRoutine19();
	/// Drawing routine for triscenes.
	void drawRoutine20();
	/// Drawing routine for xarquids.
	void drawRoutine21();
	/// Sort two handed sprites out.
	void sortRifles();
	/// Unit direction as drawn, after view rotation.
	int viewDir() const;
	/// Turret direction as drawn, after view rotation.
	int viewTurretDir() const;
	/// Get graphic for unit part.
	void selectUnit(Part& p, int index, int offset);
	/// Get graphic for item part.
	void selectItem(Part& p, const BattleItem *item, int offset);
	/// Blit weapon sprite.
	void blitItem(Part& item);
	/// Blit body sprite.
	void blitBody(Part& body);
public:
	/// Creates a new UnitSprite at the specified position and size.
	UnitSprite(Surface* dest, const Mod* mod, const SavedBattleGame* save, int frame, bool helmet, int red, int blue);
	/// Cleans up the UnitSprite.
	~UnitSprite();
	/// Draws the unit.
	void draw(const BattleUnit* unit, int part, int x, int y, int shade, GraphSubset mask, bool drawFacingIndicator);
	/// Compose a complete unit for a 3D camera, including the unrotated camera angle.
	void setViewRotation(int octants)
	{
		_cameraView = true;
		_viewRotation = ((octants % 8) + 8) % 8;
	}
	/// OpenXcom3D: draws each body part and item on a surface of its own (indexed by its body part; null: on the
	/// sprite's surface as usual), for the 3D view's voxel units (see VoxelUnits); null: all on the sprite's surface.
	void setPartCapture(Surface **parts) { _partCapture = parts; }
	/// OpenXcom3D: draws a unit one tile big in this frame of its fall (its death frames, facing the screen), whatever it's
	/// doing, the unit left as it is (-1: as it is: the 3D view's voxel units follow the fall frames, see VoxelUnits).
	void setFallOverride(int phase) { _fallOverride = phase; }
	/// OpenXcom3D: draws a unit that is down (dead, unconscious) as it stood, not nothing (its voxel body is made from that).
	void setDrawOut(bool drawOut) { _drawOut = drawOut; }
	/// OpenXcom3D: draws the unit in this phase of its walk (0-7), whatever it's doing, the unit left as it is (-1: as it
	/// is: the 3D view's voxel units follow the walk frames, see VoxelUnits).
	void setWalkOverride(int phase) { _walkOverride = phase; }
	/// OpenXcom3D: draws the unit as at this frame of the battle's animation (a mod's script may pick its sprite by it:
	/// X-Com Files' shadowbat flaps as it hovers; the 3D view's voxel units are made for each such frame, see VoxelUnits).
	void setAnimationFrame(int frame, int bodyColorFrame = -1)
	{
		_animationFrame = frame;
		_bodyColorFrame = bodyColorFrame;
	}
};

} //namespace OpenXcom

