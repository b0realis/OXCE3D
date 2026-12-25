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
#include "OptionsFoldersState.h"
#include "../Engine/Action.h"
#include "../Engine/CrossPlatform.h"
#include "../Engine/FileMap.h"
#include "../Engine/Options.h"
#include "../Interface/Text.h"
#include "../Interface/TextList.h"
#include "../Interface/Window.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleInterface.h"
#include "../Engine/Game.h"

namespace OpenXcom
{

/**
 * Initializes all the elements in the Folders Options screen.
 * @param origin Game section that originated this state.
 */
OptionsFoldersState::OptionsFoldersState(OptionsOrigin origin) : OptionsBaseState(origin)
{
	setCategory(_btnFolders);

	// Create object
	// (OpenXcom3D: the folders in one list that scrolls, its bar on the right inside the window: long paths ran into the
	// window's frame, and the log's folder, its own since the XDG layout on Linux, made a row more (GitHub issue #309, a player
	// looked for the log where it once was; the owner: "Folder list should have scroll on the right"))
	_lstFolders = new TextList(200, 136, 94, 8);

	add(_lstFolders, "text2", "foldersMenu");

	centerAllSurfaces();

	// Set up object
	_lstFolders->setColumns(1, 200);
	_lstFolders->setWordWrap(true);
	_lstFolders->setSelectable(true);
	_lstFolders->setBackground(_window);
	_lstFolders->onMouseClick((ActionHandler)&OptionsFoldersState::lstFoldersClick);
	_lstFolders->onMouseOver((ActionHandler)&OptionsFoldersState::lstFoldersMouseOver);
	_lstFolders->onMouseOut((ActionHandler)&OptionsFoldersState::lstFoldersMouseOut);
	const Element *headingRule = _game->getMod()->getInterface("foldersMenu")->getElementOptional("text1");
	const Uint8 headingColor = headingRule ? (Uint8)headingRule->color : _lstFolders->getSecondaryColor();

	std::string file1 = "GEODATA/BACKPALS.DAT";
	std::string file2 = "openxcom.png";

	std::string origDataFolder = "<error1>";
	if (FileMap::fileExists(file1))
	{
		origDataFolder = FileMap::at(file1)->fullpath;
		origDataFolder = origDataFolder.substr(0, origDataFolder.find(file1));
	}
	std::string oxceDataFolder = "<error2>";
	if (FileMap::fileExists(file2))
	{
		oxceDataFolder = FileMap::at(file2)->fullpath;
		oxceDataFolder = oxceDataFolder.substr(0, oxceDataFolder.find(file2));
	}
	// (the folder the log is written to, see Options::init)
	const std::string &logFile = CrossPlatform::getLogFileName();
	const size_t slash = logFile.find_last_of("/\\");
	const std::string logFolder = slash == std::string::npos ? logFile : logFile.substr(0, slash + 1);

	addFolders("STR_DATA_FOLDER", { origDataFolder, oxceDataFolder }, { "STR_DATA_FOLDER_DESC_1", "STR_DATA_FOLDER_DESC_2" }, headingColor);
	addFolders("STR_USER_FOLDER", { Options::getUserFolder() }, { "STR_USER_FOLDER_DESC" }, headingColor);
	addFolders("STR_SAVE_FOLDER", { Options::getMasterUserFolder() }, { "STR_SAVE_FOLDER_DESC" }, headingColor);
	addFolders("STR_CONFIG_FOLDER", { Options::getConfigFolder() }, { "STR_CONFIG_FOLDER_DESC" }, headingColor);
	addFolders("STR_LOG_FOLDER", { logFolder }, { "STR_LOG_FOLDER_DESC" }, headingColor);
}

/**
 *
 */
OptionsFoldersState::~OptionsFoldersState()
{

}

/**
 * Adds a heading row and a row for each of its folders (OpenXcom3D: see the constructor).
 * @param heading The heading's string id.
 * @param paths The folders.
 * @param tips Each folder's tooltip's string id.
 * @param headingColor The heading's colour.
 */
void OptionsFoldersState::addFolders(const std::string &heading, const std::vector<std::string> &paths, const std::vector<std::string> &tips, Uint8 headingColor)
{
	_lstFolders->addRow(1, tr(heading).c_str());
	_lstFolders->setRowColor(_rowPaths.size(), headingColor);
	_rowPaths.push_back(std::string());
	_rowTips.push_back(tips.empty() ? std::string() : tips.front());
	for (size_t index = 0; index < paths.size(); ++index)
	{
		_lstFolders->addRow(1, paths[index].c_str());
		_rowPaths.push_back(paths[index]);
		_rowTips.push_back(index < tips.size() ? tips[index] : std::string());
	}
}

/**
 * Opens the location of the folder of the row clicked.
 * @param action Pointer to an action.
 */
void OptionsFoldersState::lstFoldersClick(Action *)
{
	const unsigned int row = _lstFolders->getSelectedRow();
	if (row >= _rowPaths.size() || _rowPaths[row].empty())
	{
		return;
	}
	std::string path = _rowPaths[row];
	if (Options::getDataFolder().empty() && path.size() < 10)
	{
		// "UFO/", "TFTD/", "common/", "standard/"
		path = CrossPlatform::getExeFolder() + path;
	}
	CrossPlatform::openExplorer(path);
}

/**
 * Shows the tooltip of the row under the pointer.
 * @param action Pointer to an action.
 */
void OptionsFoldersState::lstFoldersMouseOver(Action *action)
{
	const unsigned int row = _lstFolders->getSelectedRow();
	const std::string tip = row < _rowTips.size() ? _rowTips[row] : std::string();
	if (tip == _currentTooltip)
	{
		return;
	}
	_lstFolders->setTooltip(tip);
	txtTooltipIn(action);
}

/**
 * Clears the tooltip.
 * @param action Pointer to an action.
 */
void OptionsFoldersState::lstFoldersMouseOut(Action *action)
{
	txtTooltipOut(action);
}

}
