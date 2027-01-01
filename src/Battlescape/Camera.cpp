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
#include "../Engine/Input.h"
#include "Camera.h"
#include "Map.h"
#include "../Engine/Action.h"
#include "../Engine/Options.h"
#include "../Engine/Timer.h"
#include "../fmath.h"
#include <algorithm> // (OpenXcom3D: see scrollTick)
#include <SDL3/SDL_timer.h>

namespace OpenXcom
{

/**
 * Sets up a camera.
 * @param spriteWidth Width of map sprite.
 * @param spriteHeight Height of map sprite.
 * @param mapsize_x Current map size in X axis.
 * @param mapsize_y Current map size in Y axis.
 * @param mapsize_z Current map size in Z axis.
 * @param map Pointer to map surface.
 * @param visibleMapHeight Current height the view is at.
 */
Camera::Camera(int spriteWidth, int spriteHeight, int mapsize_x, int mapsize_y, int mapsize_z, Map *map, int visibleMapHeight) :
	_scrollMouseTimer(0), _scrollKeyTimer(0),
	_spriteWidth(spriteWidth), _spriteHeight(spriteHeight),
	_mapsize_x(mapsize_x), _mapsize_y(mapsize_y), _mapsize_z(mapsize_z),
	_screenWidth(map->getWidth()), _screenHeight(map->getHeight()),
	_mapOffset(-250,250,0),
	_scrollMouseX(0), _scrollMouseY(0), _scrollKeyX(0), _scrollKeyY(0), _scrollTrigger(false),
	_visibleMapHeight(visibleMapHeight), _showAllLayers(false), _showSingleLayer(false),
	_map(map)
{
}

/**
 * Deletes the Camera.
 */
Camera::~Camera()
{

}

/**
 * Sets the camera's scrolling timer.
 * @param mouse Pointer to mouse timer.
 * @param key Pointer to key timer.
 */
void Camera::setScrollTimer(Timer *mouse, Timer *key)
{
	_scrollMouseTimer = mouse;
	_scrollKeyTimer = key;
}

/**
 * Handles camera mouse shortcuts.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Camera::mousePress(Action *action, State *)
{
	if (action->getDetails()->button.button == SDL_BUTTON_LEFT && Options::battleEdgeScroll == SCROLL_TRIGGER)
	{
		_scrollTrigger = true;
		mouseOver(action, 0);
	}
	else if (Options::battleDragScrollButton != SDL_BUTTON_MIDDLE || (Input::mouseState(0,0)&Input::buttonMask(Options::battleDragScrollButton)) == 0)
	{
		if (action->getDetails()->button.button == SDL_BUTTON_WHEELUP)
		{
			up();
		}
		else if (action->getDetails()->button.button == SDL_BUTTON_WHEELDOWN)
		{
			down();
		}
	}
}

/**
 * Handles camera mouse shortcuts.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Camera::mouseRelease(Action *action, State *)
{
	if (action->getDetails()->button.button == SDL_BUTTON_LEFT && Options::battleEdgeScroll == SCROLL_TRIGGER)
	{
		_scrollMouseX = 0;
		_scrollMouseY = 0;
		_scrollMouseTimer->stop();
		_scrollTrigger = false;
		// (OpenXcom3D: the edges are the window's, see setViewWindow)
		const int edgeWidth = _windowWidth > 0 ? _windowWidth : _screenWidth, edgeHeight = _windowWidth > 0 ? _windowHeight : _screenHeight;
		int posX = action->getXMouse() - (int)(_windowX * action->getXScale());
		int posY = action->getYMouse() - (int)(_windowY * action->getYScale());
		if ((posX < (SCROLL_BORDER * action->getXScale()) && posX > 0)
			|| (posX > (edgeWidth - SCROLL_BORDER) * action->getXScale())
			|| (posY < (SCROLL_BORDER * action->getYScale()) && posY > 0)
			|| (posY > (edgeHeight - SCROLL_BORDER) * action->getYScale()))
			// A cheap hack to avoid handling this event as a click
			// on the map when the mouse is on the scroll-border
			action->getDetails()->button.button = 0;
	}
}

/**
 * Handles mouse over events.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Camera::mouseOver(Action *action, State *)
{
	if (_map->getCursorType() == CT_NONE)
	{
		return;
	}

	if (Options::battleEdgeScroll == SCROLL_AUTO || _scrollTrigger)
	{
		// (OpenXcom3D: with the map in a window of the screen, the edges it scrolls at are the window's, see setViewWindow)
		const int edgeWidth = _windowWidth > 0 ? _windowWidth : _screenWidth, edgeHeight = _windowWidth > 0 ? _windowHeight : _screenHeight;
		int posX = action->getXMouse() - (int)(_windowX * action->getXScale());
		int posY = action->getYMouse() - (int)(_windowY * action->getYScale());
		int scrollSpeed = Options::battleScrollSpeed;

		//left scroll
		if (posX < (SCROLL_BORDER * action->getXScale()) && posX >= 0)
		{
			_scrollMouseX = scrollSpeed;
			// if close to top or bottom, also scroll diagonally
			//downleft
			if (posY < (SCROLL_DIAGONAL_EDGE * action->getYScale()) && posY >= 0)
			{
				_scrollMouseY = scrollSpeed/2;
			}
			//upleft
			else if (posY > (edgeHeight - SCROLL_DIAGONAL_EDGE) * action->getYScale())
			{
				_scrollMouseY = -scrollSpeed/2;
			}
			else _scrollMouseY = 0;
		}
		//right scroll
		else if (posX > (edgeWidth - SCROLL_BORDER) * action->getXScale())
		{
			_scrollMouseX = -scrollSpeed;
			// if close to top or bottom, also scroll diagonally
			//downright
			if (posY <= (SCROLL_DIAGONAL_EDGE * action->getYScale()) && posY >= 0)
			{
				_scrollMouseY = scrollSpeed/2;
			}
			//upright
			else if (posY > (edgeHeight - SCROLL_DIAGONAL_EDGE) * action->getYScale())
			{
				_scrollMouseY = -scrollSpeed/2;
			}
			else _scrollMouseY = 0;
		}
		else if (posX)
		{
			_scrollMouseX = 0;
		}

		//up
		if (posY < (SCROLL_BORDER * action->getYScale()) && posY >= 0)
		{
			_scrollMouseY = scrollSpeed;
			// if close to left or right edge, also scroll diagonally
			//up left
			if (posX < (SCROLL_DIAGONAL_EDGE * action->getXScale()) && posX >= 0)
			{
				_scrollMouseX = scrollSpeed;
				_scrollMouseY /=2;
			}
			//up right
			else if (posX > (edgeWidth - SCROLL_DIAGONAL_EDGE) * action->getXScale())
			{
				_scrollMouseX = -scrollSpeed;
				_scrollMouseY /=2;
			}
		}
		//down
		else if (posY > (edgeHeight - SCROLL_BORDER) * action->getYScale())
		{
			_scrollMouseY = -scrollSpeed;
			// if close to left or right edge, also scroll diagonally
			//down left
			if (posX < (SCROLL_DIAGONAL_EDGE * action->getXScale()) && posX >= 0)
			{
				_scrollMouseX = scrollSpeed;
				_scrollMouseY /=2;
			}
			//down right
			else if (posX > (edgeWidth - SCROLL_DIAGONAL_EDGE) * action->getXScale())
			{
				_scrollMouseX = -scrollSpeed;
				_scrollMouseY /=2;
			}
		}
		else if (posY && _scrollMouseX == 0)
		{
			_scrollMouseY = 0;
		}

		if ((_scrollMouseX || _scrollMouseY) && !_scrollMouseTimer->isRunning() && !_scrollKeyTimer->isRunning() && 0==(Input::mouseState(0,0)&Input::buttonMask(Options::battleDragScrollButton)))
		{
			_scrollMouseTimer->start();
			scrollTimerStarted(); // (OpenXcom3D: see scrollTick)
		}
		else if ((!_scrollMouseX && !_scrollMouseY) && _scrollMouseTimer->isRunning())
		{
			_scrollMouseTimer->stop();
		}
	}
}

/**
 * Handles camera keyboard shortcuts.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Camera::keyboardPress(Action *action, State *)
{
	if (_map->getCursorType() == CT_NONE)
	{
		return;
	}

	const SDL_Keycode key = action->getDetails()->key.key;
	int scrollSpeed = Options::battleScrollSpeed;
	if (key == Options::keyBattleLeft)
	{
		_scrollKeyX = scrollSpeed;
	}
	else if (key == Options::keyBattleRight)
	{
		_scrollKeyX = -scrollSpeed;
	}
	else if (key == Options::keyBattleUp)
	{
		_scrollKeyY = scrollSpeed;
	}
	else if (key == Options::keyBattleDown)
	{
		_scrollKeyY = -scrollSpeed;
	}

	if ((_scrollKeyX || _scrollKeyY) && !_scrollKeyTimer->isRunning() && !_scrollMouseTimer->isRunning() && 0==(Input::mouseState(0,0)&Input::buttonMask(Options::battleDragScrollButton)))
	{
		_scrollKeyTimer->start();
		scrollTimerStarted(); // (OpenXcom3D: see scrollTick)
	}
	else if ((!_scrollKeyX && !_scrollKeyY) && _scrollKeyTimer->isRunning())
	{
		_scrollKeyTimer->stop();
	}
}

/**
 * Handles camera keyboard shortcuts.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Camera::keyboardRelease(Action *action, State *)
{
	if (_map->getCursorType() == CT_NONE)
	{
		return;
	}

	const SDL_Keycode key = action->getDetails()->key.key;
	if (key == Options::keyBattleLeft)
	{
		_scrollKeyX = 0;
	}
	else if (key == Options::keyBattleRight)
	{
		_scrollKeyX = 0;
	}
	else if (key == Options::keyBattleUp)
	{
		_scrollKeyY = 0;
	}
	else if (key == Options::keyBattleDown)
	{
		_scrollKeyY = 0;
	}

	if ((_scrollKeyX || _scrollKeyY) && !_scrollKeyTimer->isRunning() && !_scrollMouseTimer->isRunning() && 0==(Input::mouseState(0,0)&Input::buttonMask(Options::battleDragScrollButton)))
	{
		_scrollKeyTimer->start();
		scrollTimerStarted(); // (OpenXcom3D: see scrollTick)
	}
	else if ((!_scrollKeyX && !_scrollKeyY) && _scrollKeyTimer->isRunning())
	{
		_scrollKeyTimer->stop();
	}
}

/**
 * Handles mouse-scrolling.
 */
void Camera::scrollMouse()
{
	scrollTick(_scrollMouseX, _scrollMouseY); // (OpenXcom3D: see there)
}

/**
 * Handles keyboard-scrolling.
 */
void Camera::scrollKey()
{
	scrollTick(_scrollKeyX, _scrollKeyY); // (OpenXcom3D: see there)
}


/**
 * (OpenXcom3D) A scroll timer's tick: the map moved a step (as ever), or with 3DIso showing the map (see setScrollCatchUp)
 * by as much of the step as the time since the last tick is of the classic map's step, the parts of
 * a pixel carried over. The classic map moves its step at its scroll timers' ticks, 15 ms apart at least, about one a
 * frame at its 60 frames a second, steadily. 3DIso's frames are drawn slower, and unevenly: whole steps at the timers'
 * ticks, and those caught up with the clock, moved its picture 8, 0, 16, 8, 24, 0 pixels a frame where the map moves 8,
 * 8, 8 (players: "3DIso scrolling is jagged compared to classical iso"). With the timers ticking each time round the
 * game's loop (see setScrollCatchUp), the picture moves by the time between its frames: as far a frame, frame after
 * frame, at the map's speed. Through the picture's zoom and turn (see setScrollTransform) before the parts carried, so
 * that small moves aren't rounded away. A slow frame moves a tenth of a second's worth at most.
 * @param x The step across.
 * @param y The step down.
 */
void Camera::scrollTick(int x, int y)
{
	if (!_scrollCatchUp)
	{
		scrollXY(x, y, true);
		return;
	}
	const Uint32 now = SDL_GetTicks(), since = now - _scrollLastTick;
	_scrollLastTick = now;
	// (the classic map's step: a tick of its scroll timers, 15 ms apart at least and checked each time round the game's loop,
	// which goes round every millisecond or two whatever the frame rate: a step in 16 ms, measured)
	const double stepTime = 16.0;
	// (a frame of over a tenth of a second moves as far as a tenth's: at 3 frames a second the picture still scrolls, and a
	// pause in the game doesn't throw it far; the first tick after a timer started moves by the time since, see
	// scrollTimerStarted)
	const double moved = std::min<Uint32>(since, 100);
	double moveX = x * (moved / stepTime), moveY = y * (moved / stepTime);
	if (_scrollTransform) _scrollTransform(moveX, moveY);
	_scrollCarry[0] += moveX;
	_scrollCarry[1] += moveY;
	const int byX = (int)_scrollCarry[0], byY = (int)_scrollCarry[1]; // (whole pixels, toward nothing: the rest carried)
	_scrollCarry[0] -= byX;
	_scrollCarry[1] -= byY;
	if (byX || byY) scrollXY(byX, byY, true, true);
}

/**
 * (OpenXcom3D) With 3DIso showing the map, the edge or key scrolling moved on to now, as 3DIso takes the camera for its
 * frame (see FirstPersonMode::updateIsoView): the timers tick first in the battle's think, and the rest of a slow think
 * showed in the next frame's move.
 */
void Camera::scrollNow()
{
	if (!_scrollCatchUp) return;
	if (_scrollMouseTimer && _scrollMouseTimer->isRunning()) scrollTick(_scrollMouseX, _scrollMouseY);
	else if (_scrollKeyTimer && _scrollKeyTimer->isRunning()) scrollTick(_scrollKeyX, _scrollKeyY);
}

/**
 * (OpenXcom3D) A scroll timer started: its first tick moves by the time since now (see scrollTick), not since the last
 * scroll's.
 */
void Camera::scrollTimerStarted()
{
	_scrollLastTick = SDL_GetTicks();
	_scrollCarry[0] = _scrollCarry[1] = 0.0;
}

/**
 * (OpenXcom3D) The move on the screen that moved the map by (x, y): through the inverse of the scroll transform, which is
 * linear (3DIso's picture zoomed and turned: see setScrollTransform), measured on the screen's two axes. OXCE's drag
 * scroll keeps its cursor on the grabbed point by the map's move; under the transform that is not the picture's move,
 * and the cursor fell behind it, or went sideways on a turned picture (a player, GitHub issue #301: "Mouse comes off
 * cursor when middle mouse click scrolling battlescape").
 * @param x The map's move across, in its pixels; set to the screen's.
 * @param y ... and down.
 */
void Camera::screenMoveOf(double &x, double &y) const
{
	if (!_scrollTransform) return;
	double acrossX = 1.0, acrossY = 0.0, downX = 0.0, downY = 1.0;
	_scrollTransform(acrossX, acrossY);
	_scrollTransform(downX, downY);
	const double determinant = acrossX * downY - downX * acrossY;
	if (std::abs(determinant) < 1e-9) return;
	const double screenX = (downY * x - downX * y) / determinant, screenY = (acrossX * y - acrossY * x) / determinant;
	x = screenX;
	y = screenY;
}

/**
 * (OpenXcom3D) 3DIso shows the map, or not: its edge and key scrolling move by the time gone (see scrollTick), the scroll
 * timers ticking each time round the game's loop (a timer ticks once a time at most); the map's own, at their interval.
 * @param on Whether 3DIso shows the map.
 */
void Camera::setScrollCatchUp(bool on)
{
	if (on == _scrollCatchUp) return;
	_scrollCatchUp = on;
	for (Timer *timer : { _scrollMouseTimer, _scrollKeyTimer })
	{
		if (timer) timer->setInterval(on ? 1 : 15); // (the map's own: Map::SCROLL_INTERVAL)
	}
	scrollTimerStarted();
}

/**
 * Handles scrolling with given deviation.
 * @param x X deviation.
 * @param y Y deviation.
 * @param redraw Redraw map or not.
 */
void Camera::scrollXY(int x, int y, bool redraw, bool raw)
{
	if (_scrollTransform && !raw)
	{
		// (3DIso research: its picture zoomed or turned)
		double moveX = x, moveY = y;
		_scrollTransform(moveX, moveY);
		x = (int)std::lround(moveX);
		y = (int)std::lround(moveY);
	}
	const Position before = _mapOffset; // (OpenXcom3D: see takeScrolled)
	_mapOffset.x += x;
	_mapOffset.y += y;

	do
	{
		int xx = 0;
		int yy = 0;
		convertScreenToMap(viewCentreX(), viewCentreY(), &xx, &yy); // (OpenXcom3D: see setViewWindow)
		_center.x = xx;
		_center.y = yy;

		// Handling map bounds...
		// Ok, this is a prototype, it should be optimized.
		// Actually this should be calculated instead of slow-approximation.
		if (_center.x < 0)             { _mapOffset.x -= 1; _mapOffset.y -= 1; continue; }
		if (_center.x > _mapsize_x -1) { _mapOffset.x += 1; _mapOffset.y += 1; continue; }
		if (_center.y < 0)             { _mapOffset.x += 1; _mapOffset.y -= 1; continue; }
		if (_center.y > _mapsize_y -1) { _mapOffset.x -= 1; _mapOffset.y += 1; continue; }
		break;
	}
	while (true);
	_scrolledBy.x += _mapOffset.x - before.x; // (OpenXcom3D: see takeScrolled)
	_scrolledBy.y += _mapOffset.y - before.y;

	_map->refreshSelectorPosition();
	if (redraw) _map->invalidate();
}


/**
 * Handles jumping with given deviation.
 * @param x X deviation.
 * @param y Y deviation.
 */
void Camera::jumpXY(int x, int y)
{
	if (x || y) _focusChanged = true;
	_mapOffset.x += x;
	_mapOffset.y += y;
	int xx = 0;
	int yy = 0;
	convertScreenToMap(viewCentreX(), viewCentreY(), &xx, &yy); // (OpenXcom3D: see setViewWindow)
	_center.x = xx;
	_center.y = yy;
}


/**
 * Goes one level up.
 */
void Camera::up()
{
	if (_mapOffset.z < _mapsize_z - 1)
	{
		_mapOffset.z++;
		_mapOffset.y += _spriteHeight * 3 / 5;
		_map->draw();
	}
}

/**
 * Goes one level down.
 */
void Camera::down()
{
	if (_mapOffset.z > 0)
	{
		_mapOffset.z--;
		_mapOffset.y -= _spriteHeight * 3 / 5;
		_map->draw();
	}
}

/**
 * Sets the view level.
 * @param viewlevel New view level.
 */
void Camera::setViewLevel(int viewlevel)
{
	_mapOffset.z = Clamp(viewlevel, 0, _mapsize_z - 1);
	_map->draw();
}


/**
 * Centers map on a certain position.
 * @param mapPos Position to center on.
 * @param redraw Redraw map or not.
 */
void Camera::centerOnPosition(Position mapPos, bool redraw)
{
	_focusChanged = true;
	Position screenPos;
	_center = mapPos;
	_center.x = Clamp<int>(_center.x, -1, _mapsize_x);
	_center.y = Clamp<int>(_center.y, -1, _mapsize_y);
	convertMapToScreen(_center, &screenPos);

	_mapOffset.x = -(screenPos.x - viewCentreX()); // (OpenXcom3D: see setViewWindow)
	_mapOffset.y = -(screenPos.y - viewCentreY());

	_mapOffset.z = _center.z;
	if (redraw) _map->draw();
}

/**
 * Gets map's center position.
 * @return Map's center position.
 */
Position Camera::getCenterPosition()
{
	_center.z = _mapOffset.z;
	return _center;
}

/**
 * Converts screen coordinates to map coordinates.
 * @param screenX Screen x position.
 * @param screenY Screen y position.
 * @param mapX Map x position.
 * @param mapY Map y position.
 */
void Camera::convertScreenToMap(int screenX, int screenY, int *mapX, int *mapY) const
{
	// add half a tile height to the mouse position per layer we are above the floor
	screenY += (-_spriteWidth/2) + (_mapOffset.z) * ((_spriteHeight + _spriteWidth / 4) / 2);

	// calculate the actual x/y pixel position on a diamond shaped map
	// taking the view offset into account
	*mapY = - screenX + _mapOffset.x + 2 * screenY - 2 * _mapOffset.y;
	*mapX = screenY - _mapOffset.y - *mapY / 4 - (_spriteWidth/4);

	// to get the row & column itself, divide by the size of a tile
	*mapX /= (_spriteWidth / 4);
	*mapY /= _spriteWidth;

	*mapX = Clamp(*mapX, -1, _mapsize_x);
	*mapY = Clamp(*mapY, -1, _mapsize_y);
}

/**
 * Converts map coordinates X,Y,Z to screen positions X, Y.
 * @param mapPos X,Y,Z coordinates on the map.
 * @param screenPos Screen position.
 */
void Camera::convertMapToScreen(Position mapPos, Position *screenPos) const
{
	screenPos->z = 0; // not used
	screenPos->x = mapPos.x * (_spriteWidth / 2) - mapPos.y * (_spriteWidth / 2);
	screenPos->y = mapPos.x * (_spriteWidth / 4) + mapPos.y * (_spriteWidth / 4) - mapPos.z * ((_spriteHeight + _spriteWidth / 4) / 2);
}

/**
 * Converts voxel coordinates X,Y,Z to screen positions X, Y.
 * @param voxelPos X,Y,Z coordinates of the voxel.
 * @param screenPos Screen position.
 */
void Camera::convertVoxelToScreen(Position voxelPos, Position *screenPos) const
{
	Position mapPosition = voxelPos.toTile();
	convertMapToScreen(mapPosition, screenPos);
	double dx = voxelPos.x - (mapPosition.x * 16);
	double dy = voxelPos.y - (mapPosition.y * 16);
	double dz = voxelPos.z - (mapPosition.z * 24);
	screenPos->x += (int)(dx - dy) + (_spriteWidth/2);
	screenPos->y += (int)(((_spriteHeight / 2.0)) + (dx / 2.0) + (dy / 2.0) - dz);
	screenPos->x += _mapOffset.x;
	screenPos->y += _mapOffset.y;
}

/**
 * Gets the displayed level.
 * @return The displayed layer.
 */
int Camera::getViewLevel() const
{
	return _mapOffset.z;
}

/**
 * Gets the map size x.
 * @return The map size x.
 */
int Camera::getMapSizeX() const
{
	return _mapsize_x;
}

/**
 * Gets the map size y.
 * @return The map size y.
 */
int Camera::getMapSizeY() const
{
	return _mapsize_y;
}

/**
 * Gets the map offset.
 * @return The map offset.
 */
Position Camera::getMapOffset() const
{
	return _mapOffset;
}

/**
 * Sets the map offset.
 * @param pos The map offset.
 */
void Camera::setMapOffset(const Position& pos, bool refocus)
{
	// Returning to the shooter is a focus change. A temporary overlay offset is not.
	if (refocus && pos != _mapOffset) _focusChanged = true;
	_mapOffset = pos;
}

/**
 * Toggles showing all map layers.
 * @return New layer setting.
 */
int Camera::toggleShowAllLayers()
{
	_showAllLayers = !_showAllLayers;
	return _showAllLayers?2:1;
}

/**
 * Checks if the camera is showing all map layers.
 * @return Current layer setting.
 */
bool Camera::getShowAllLayers() const
{
	return _showAllLayers;
}

/**
 * Checks if map coordinates X,Y,Z are on screen.
 * @param mapPos Coordinates to check.
 * @param unitWalking True to offset coordinates for a unit walking.
 * @param unitSize size of unit (0 - single, 1 - 2x2, etc, used for walking only
 * @param boundary True if it's for caching calculation
 * @return True if the map coordinates are on screen.
 */
bool Camera::isOnScreen(Position mapPos, const bool unitWalking, const int unitSize, const bool boundary) const
{
	Position screenPos;
	convertMapToScreen(mapPos, &screenPos);
	int posx = _spriteWidth/2, posy = _spriteHeight - _spriteWidth/4;
	int sizex = _spriteWidth/2, sizey = _spriteHeight/2;
	if (unitSize > 0)
	{
		posy -= _spriteWidth /4;
		sizex = _spriteWidth*unitSize;
		sizey = _spriteWidth*unitSize/2;
	}
	screenPos.x += _mapOffset.x + posx;
	screenPos.y += _mapOffset.y + posy;
	// (OpenXcom3D: with the map in a window of the screen, on the screen is in the window, with the icons at its foot)
	const int edgeWidth = _windowWidth > 0 ? _windowWidth : _screenWidth, edgeHeight = _windowWidth > 0 ? _windowHeight : _screenHeight;
	screenPos.x -= _windowX;
	screenPos.y -= _windowY;
	if (unitWalking)
	{
/* pretty hardcoded hack to handle overlapping by icons
(they are always in the center at the bottom of the screen)
Free positioned icons would require more complex workaround.
__________
|________|
||      ||
|| ____ ||
||_|XX|_||
|________|
 */
		if (boundary) //to make sprite updates even being slightly outside of screen
		{
			sizex += _spriteWidth;
			sizey += _spriteWidth/2;
		}
		if ( screenPos.x < 0 - sizex
			|| screenPos.x >= edgeWidth + sizex
			|| screenPos.y < 0 - sizey
			|| screenPos.y >= edgeHeight + sizey ) return false; //totally outside
		if (!_windowIcons) return true; // (OpenXcom3D: a window without the icons: in it is on the screen)
		int side = ( edgeWidth - _map->getIconWidth() ) / 2;
		if ( (screenPos.y < (edgeHeight - _map->getIconHeight()) + sizey) ) return true; //above icons
		if ( (side > 1) && ( (screenPos.x < side + sizex) || (screenPos.x >= (edgeWidth - side - sizex)) ) ) return true; //at sides (if there are any)
		return false;
	}
	else
	{
		return screenPos.x >= 0
			&& screenPos.x <= edgeWidth - 10
			&& screenPos.y >= 0
			&& screenPos.y <= edgeHeight - 10;
	}
}

/**
 * Resizes the viewable window of the camera.
 */
void Camera::resize()
{
	_screenWidth = _map->getWidth();
	_screenHeight = _map->getHeight();
	_visibleMapHeight = _map->getHeight() - _map->getIconHeight();
}

void Camera::stopKeyScrolling()
{
	_scrollKeyTimer->stop();
}

void Camera::stopMouseScrolling()
{
	_scrollMouseTimer->stop();
}

/**
 * (OpenXcom3D) Shows the map in a window of the screen (the Live command feed's drone feed): the camera then centres
 * on the window's middle (over the icons at its foot), the mouse scrolls it at the window's edges, and on the screen
 * means in the window. The map itself is drawn as ever, all over its surface; what is shown of it is the caller's.
 * @param x, y The window's top left corner on the screen.
 * @param width, height Its size (a width of 0: no window, the whole screen as ever).
 * @param icons True if the game's icons stand at the window's foot (the middle is that of what they leave).
 */
void Camera::setViewWindow(int x, int y, int width, int height, bool icons)
{
	_windowIcons = icons || width <= 0;
	_windowX = width > 0 ? x : 0;
	_windowY = width > 0 ? y : 0;
	_windowWidth = std::max(0, width);
	_windowHeight = width > 0 ? height : 0;
}

/**
 * (OpenXcom3D) The view window's box on the screen (see setViewWindow), the icons at its foot left out: where the map
 * follows a shot (Map::draw). Untouched when there is no window.
 * @param left, top, right, bottom Set to its edges (right and bottom past its last pixel).
 * @return True if the map is in a window.
 */
bool Camera::viewWindow(int &left, int &top, int &right, int &bottom) const
{
	if (_windowWidth <= 0)
	{
		return false;
	}
	left = _windowX;
	top = _windowY;
	right = _windowX + _windowWidth;
	bottom = _windowY + _windowHeight - (_windowIcons ? _map->getIconHeight() : 0);
	return true;
}

/// (OpenXcom3D) Across, the point the camera centres on (see setViewWindow).
int Camera::viewCentreX() const
{
	return _windowWidth > 0 ? _windowX + _windowWidth / 2 : _screenWidth / 2;
}

/// (OpenXcom3D) Down, the same: the middle of what the icons leave.
int Camera::viewCentreY() const
{
	return _windowWidth > 0 ? _windowY + (_windowHeight - (_windowIcons ? _map->getIconHeight() : 0)) / 2 : _visibleMapHeight / 2;
}

}
