#pragma once
/*
 * Copyright 2010-2019 OpenXcom Developers.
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
#include "OptionsBaseState.h"
#include <string>
#include <vector>

namespace OpenXcom
{

class TextList;

/**
 * Screen that shows the user various folders used by OpenXcom.
 * (OpenXcom3D: in a list that scrolls, the log's folder too.)
 */
class OptionsFoldersState : public OptionsBaseState
{
private:
	TextList *_lstFolders;
	std::vector<std::string> _rowPaths, _rowTips; // each row's folder (empty: a heading) and its tooltip
	/// Adds a heading row and a row for each of its folders, with the folders' tooltip.
	void addFolders(const std::string &heading, const std::vector<std::string> &paths, const std::vector<std::string> &tips, Uint8 headingColor);
public:
	/// Creates the Folders Options state.
	OptionsFoldersState(OptionsOrigin origin);
	/// Cleans up the Folders Options state.
	~OptionsFoldersState();
	/// Opens the folder of the row clicked.
	void lstFoldersClick(Action *action);
	/// Shows the tooltip of the row under the pointer.
	void lstFoldersMouseOver(Action *action);
	/// Clears the tooltip.
	void lstFoldersMouseOut(Action *action);
};

}
