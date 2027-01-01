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
#include "Position.h"
#include <functional>
#include <SDL3/SDL_stdinc.h> // (OpenXcom3D: Uint32)

namespace OpenXcom
{

class Action;
class State;
class Timer;
class Map;

/**
 * Class handling camera movement, either by mouse or by events on the battlescape.
 */
class Camera
{
	std::function<void(double&, double&)> _scrollTransform; // (3DIso research: see setScrollTransform)
private:
	Timer *_scrollMouseTimer, *_scrollKeyTimer;
	bool _focusChanged = false; // Discrete camera jumps, separate from player scrolling.
	Position _scrolledBy; // OpenXcom3D: what scrollXY moved the offset by since takeScrolled
	bool _scrollCatchUp = false; // OpenXcom3D: 3DIso shows the map: the edge and key scrolling move by the time gone (see scrollTick)
	Uint32 _scrollLastTick = 0;
	double _scrollCarry[2] = { 0.0, 0.0 }; // OpenXcom3D: ... the parts of a pixel not moved yet, on the map
	void scrollTick(int x, int y);
	void scrollTimerStarted();
	int _spriteWidth, _spriteHeight;
	int _mapsize_x, _mapsize_y, _mapsize_z;
	int _screenWidth, _screenHeight;
	Position _mapOffset, _center;
	int _scrollMouseX, _scrollMouseY, _scrollKeyX, _scrollKeyY;
	bool _scrollTrigger;
	int _visibleMapHeight;
	bool _showAllLayers;
	bool _showSingleLayer;
	Map *_map;
	int _windowX = 0, _windowY = 0, _windowWidth = 0, _windowHeight = 0; // (OpenXcom3D: the map in a window, see setViewWindow)
	bool _windowIcons = true;                                             // (OpenXcom3D: the icons at the window's foot)
	/// (OpenXcom3D) The point of the screen the camera centres on: the visible map's middle, or the window's (see setViewWindow).
	int viewCentreX() const;
	int viewCentreY() const;
public:
	static const int SCROLL_BORDER = 5;
	static const int SCROLL_DIAGONAL_EDGE = 60;
	/// Creates a new camera.
	Camera(int spriteWidth, int spriteHeight, int mapsize_x, int mapsize_y, int mapsize_z, Map *map, int visibleMapHeight);
	/// Cleans up the camera.
	~Camera();
	/// Sets the camera's scroll timers.
	void setScrollTimer(Timer *mouse, Timer *key);
	/// Special handling for mouse press.
	void mousePress(Action *action, State *state);
	/// Special handling for mouse release.
	void mouseRelease(Action *action, State *state);
	/// Special handling for mouse over.
	void mouseOver(Action *action, State *state);
	/// Special handling for key presses.
	void keyboardPress(Action *action, State *state);
	/// Special handling for key releases.
	void keyboardRelease(Action *action, State *state);
	/// Scrolls the view for mouse-scrolling.
	void scrollMouse();
	/// Scrolls the view for keyboard-scrolling.
	void scrollKey();
	/// Scrolls the view a certain amount.
	void scrollXY(int x, int y, bool redraw, bool raw = false);
	/// 3DIso research: how a scroll asked for on the screen becomes the map's own, when 3DIso shows the map zoomed or turned
	/// (raw scrolls, its own, are left alone); none: as it is.
	void setScrollTransform(std::function<void(double&, double&)> transform) { _scrollTransform = std::move(transform); }
	bool hasScrollTransform() const { return (bool)_scrollTransform; }
	/// OpenXcom3D: the move on the screen that moved the map by this much: the scroll transform's inverse (the picture's own
	/// move when 3DIso shows the map zoomed or turned); without a transform, the same.
	void screenMoveOf(double &x, double &y) const;
	/// OpenXcom3D: 3DIso shows the map (drawn slower than the map's own): the edge and key scrolling keep their speed, smoothly (see scrollTick).
	void setScrollCatchUp(bool on);
	/// OpenXcom3D: with 3DIso showing the map, the edge or key scrolling moved on to now (see scrollTick).
	void scrollNow();
	/// Jumps the view (when projectile in motion).
	void jumpXY(int x, int y);
	/// Moves map layer up.
	void up();
	/// Move map layer down.
	void down();
	/// Sets the view level.
	void setViewLevel(int viewlevel);
	/// Converts map coordinates to screen coordinates.
	void convertMapToScreen(Position mapPos, Position *screenPos) const;
	/// Converts voxel coordinates to screen coordinates.
	void convertVoxelToScreen(Position voxelPos, Position *screenPos) const;
	/// Converts screen coordinates to map coordinates.
	void convertScreenToMap(int screenX, int screenY, int *mapX, int *mapY) const;
	/// Center map on a position.
	void centerOnPosition(Position pos, bool redraw = true);
	/// Gets map's center position.
	Position getCenterPosition();
	/// Gets the map displayed level.
	int getViewLevel() const;
	/// Gets the map size x.
	int getMapSizeX() const;
	/// Gets the map size y.
	int getMapSizeY() const;
	/// Get the map x/y screen offset.
	Position getMapOffset() const;
	/// Sets the map x/y screen offset.
	void setMapOffset(const Position& pos, bool refocus = true);
	/// 3DIso consumes a jump once, even when several events share a frame.
	bool takeFocusChange() { const bool changed = _focusChanged; _focusChanged = false; return changed; }
	/// OpenXcom3D: how far the player's own scrolling has moved the offset since the last call (scrollXY: the mouse at an
	/// edge, the keys, a drag; the game's own moves set it otherwise), counted afresh from then.
	Position takeScrolled() { const Position moved = _scrolledBy; _scrolledBy = Position(); return moved; }
	/// Toggles showing all map layers.
	int toggleShowAllLayers();
	/// Checks if the camera is showing all map layers.
	bool getShowAllLayers() const;
	/// Toggles showing a single map layer.
	void toggleShowSingleLayer() { _showSingleLayer = !_showSingleLayer; }
	/// Checks if the camera is showing a single map layer.
	bool getShowSingleLayer() const { return _showSingleLayer; }
	/// Checks if map coordinates X,Y,Z are on screen.
	bool isOnScreen(Position mapPos, const bool unitWalking, const int unitSize, const bool boundary) const;
	/// Resize the viewable area.
	void resize();
	/// stop key scrolling.
	void stopKeyScrolling();
	/// stop mouse scrolling.
	void stopMouseScrolling();
	/// (OpenXcom3D) Shows the map in a window of the screen (a width of 0: all over the screen, as ever).
	void setViewWindow(int x, int y, int width, int height, bool icons = true);
	/// (OpenXcom3D) The view window's box on the screen, the icons at its foot left out (see setViewWindow): false if there is none.
	bool viewWindow(int &left, int &top, int &right, int &bottom) const;
};

}
