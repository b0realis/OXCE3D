#pragma once
/*
 * ==============================================================================================
 *  OpenXcom3D: a first-person 3D battlescape for OpenXcom Extended
 * ==============================================================================================
 *
 *  Our philosophy
 *
 *  - Faithful first. The 3D view should feel as if it had shipped with UFO: Enemy Unknown on
 *    the day the game came out.
 *  - Another camera on the same battle. The original rules decide everything: time units,
 *    energy, accuracy, line of fire, reaction fire, doors and morale. The 3D view only shows
 *    what the game does.
 *  - Only the original assets: the game's own maps, voxel shapes, sprites, palette and sounds.
 *  - Every addition is a setting. Jumping, night vision as gear, falling, FPS-style shooting
 *    and dual wield can all be switched off.
 *  - Light on the engine. Our code lives in this folder, the core only gets small hooks, and
 *    without the OpenXcom3D mod nothing changes.
 *  - Runs anywhere: a software renderer on the CPU, no graphics card needed.
 *  - Written for people: descriptive names, and a comment for every function and every block.
 *
 *  Date: 2026-10-19
 *
 *  We wish everyone all the best and all health!
 * ==============================================================================================
 */
/*
 * Copyright 2010-2026 OpenXcom Developers.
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

#pragma once
#include "../Engine/Input.h"

namespace OpenXcom
{
namespace
{
inline bool isKeyHeld(SDL_Keycode key) { return Input::held(key); }

// The input pump delivers one wheel notch as one action press and release.
inline int wheelStep(const SDL_Event &event)
{
	if (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN) return 0;
	return event.button.button == SDL_BUTTON_WHEELUP ? -1 : event.button.button == SDL_BUTTON_WHEELDOWN ? 1 : 0;
}

inline void setSurfaceColors(SDL_Surface *surface, const SDL_Color *colors, int first, int count)
{
	SDL_SetPaletteColors(SDL_GetSurfacePalette(surface), colors, first, count);
}

inline bool isMouseButtonOrWheel(const SDL_Event &event)
{
	return event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP;
}

inline void mouseEventPosition(const SDL_Event &event, int &x, int &y)
{
	x = static_cast<int>(event.button.x);
	y = static_cast<int>(event.button.y);
}
}
}
