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
#include "../Engine/State.h"
#include <SDL3/SDL.h>
#include <string>
#include "OptionsBaseState.h"
#include "../Savegame/SavedGame.h"

namespace OpenXcom
{

class Text;

/**
 * Saves the current game, with an optional message.
 */
class SaveGameState : public State
{
private:
	bool _statusDrawn = false;
	bool _battleAutosave = false;
	bool _pauseRequested = false;
	OptionsOrigin _origin;
	Text *_txtStatus;
	std::string _filename;
	SaveType _type;
public:
	/// Creates the Save Game state.
	SaveGameState(OptionsOrigin origin, const std::string &filename, SDL_Color *palette);
	/// Creates an automatic save.
	SaveGameState(OptionsOrigin origin, SaveType type, SDL_Color *palette, int currentTurn = 0);
	/// Cleans up the Save Game state.
	~SaveGameState();
	/// Creates the interface.
	void buildUi(SDL_Color *palette);
	/// Remember the battle menu key during the saving overlay.
	void handle(Action *action) override;
	/// Mark the status as drawn instead of counting game-loop iterations.
	void blit() override;
	/// Saves the game.
	void think() override;
	/// Shows an error message.
	void error(const std::string &msg);
};

}
