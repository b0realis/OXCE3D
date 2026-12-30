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
#include "OptionsAdvancedState.h"
#include <iterator>
#include "../Engine/Game.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleInterface.h"
#include "../Engine/LocalizedText.h"
#include "../Interface/Window.h"
#include "../Interface/Text.h"
#include "../Interface/TextButton.h"
#include "../Interface/TextList.h"
#include "../Interface/TextEdit.h"
#include "../Engine/Options.h"
#include "../Engine/Action.h"
#include "../FirstPerson/FirstPersonApi.h" // (OpenXcom3D add-on: the search, see FirstPerson::searchFinds)
#include "../FirstPerson/ProjectileCamera.h"
#include <algorithm>

namespace OpenXcom
{

static const char *projectileCameraLabel(int value)
{
	if (value == ProjectileCamera::Fixed) return "STR_FPS_CAMERA_FIXED";
	if (value == ProjectileCamera::Classic) return "STR_FPS_CAMERA_CLASSIC";
	return "STR_FPS_CAMERA_SMART";
}

/**
 * (OpenXcom3D add-on) One of the search's words: they are in the OpenXcom3D mod's languages; with that mod switched off,
 * in English, not their ids.
 * @param state The screen, for its language.
 * @param id The word's id.
 * @param english It in English.
 * @return The word.
 */
static std::string searchWord(const State *state, const char *id, const char *english)
{
	const std::string word = state->tr(id);
	return word == id ? std::string(english) : word;
}

static constexpr const char *blastHitModes[] = {"STR_BLAST_AUTO", "STR_BLAST_UNIT", "STR_BLAST_TILE"};

// Use the same translated value when opening the list and when cycling a choice.
static std::string integerOptionText(const State &state, const int *value)
{
	if (value == &Options::battleProjectileCamera)
		return state.tr(projectileCameraLabel(*value));
	if (value == &Options::oxceBlastHitMode)
	{
		const int mode = *value >= 0 && *value < (int)std::size(blastHitModes) ? *value : 0;
		return state.tr(blastHitModes[mode]);
	}
	return std::to_string(*value);
}

/**
 * Initializes all the elements in the Advanced Options window.
 * @param game Pointer to the core game.
 * @param origin Game section that originated this state.
 */
OptionsAdvancedState::OptionsAdvancedState(OptionsOrigin origin) : OptionsBaseState(origin)
{
	setCategory(_btnAdvanced);

	// Create objects
	_btnOXC = new TextButton(70, 16, 94, 8);
	_btnOXCE = new TextButton(70, 16, 168, 8);
	_btnOTHER = new TextButton(70, 16, 242, 8);
	_lstOptions = new TextList(200, 120, 94, 26);
	// (OpenXcom3D add-on: the search line, over the buttons while a search is on: its label, then what has been typed)
	_txtSearch = new Text(80, 16, 94, 8);
	_edtSearch = new TextEdit(this, 120, 16, 174, 8);

	_owner = _btnOXC;

	_isTFTD = false;
	for (const auto& pair : Options::mods)
	{
		if (pair.second)
		{
			if (pair.first == "xcom2")
			{
				_isTFTD = true;
				break;
			}
		}
	}

	add(_btnOXC, "button", "advancedMenu");
	add(_btnOXCE, "button", "advancedMenu");
	add(_btnOTHER, "button", "advancedMenu");

	if (origin != OPT_BATTLESCAPE)
	{
		_greyedOutColor = _game->getMod()->getInterface("advancedMenu")->getElement("disabledUserOption")->color;
		add(_lstOptions, "optionLists", "advancedMenu");
	}
	else
	{
		_greyedOutColor = _game->getMod()->getInterface("battlescape")->getElement("disabledUserOption")->color;
		add(_lstOptions, "optionLists", "battlescape");
	}
	add(_txtSearch);
	add(_edtSearch);

	centerAllSurfaces();

	_btnOXC->setText(tr("STR_ENGINE_OXC"));
	_btnOXC->setGroup(&_owner);
	_btnOXC->onMousePress((ActionHandler)&OptionsAdvancedState::btnGroupPress, SDL_BUTTON_LEFT);

	_btnOXCE->setText(tr("STR_ENGINE_OXCE"));
	_btnOXCE->setGroup(&_owner);
	_btnOXCE->onMousePress((ActionHandler)&OptionsAdvancedState::btnGroupPress, SDL_BUTTON_LEFT);

	_btnOTHER->setText(tr("STR_ENGINE_OTHER")); // rename in your fork
	_btnOTHER->setGroup(&_owner);
	_btnOTHER->onMousePress((ActionHandler)&OptionsAdvancedState::btnGroupPress, SDL_BUTTON_LEFT);
	_btnOTHER->setVisible(false); // enable in your fork

	// Fit the widest translated choice in the value column.
	Text text = Text(100, 9, 0, 0);
	text.initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	text.setText(tr("STR_YES"));
	int yes = text.getTextWidth();
	text.setText(tr("STR_NO"));
	int no = text.getTextWidth();

	int rightcol = std::max(yes, no) + 2;
	const bool cameraOptions = FirstPerson::hasOptionsTab(_game->getMod());
	if (cameraOptions)
	{
		for (int mode = ProjectileCamera::Smart; mode <= ProjectileCamera::Classic; ++mode)
		{
			text.setText(tr(projectileCameraLabel(mode)));
			rightcol = std::max(rightcol, text.getTextWidth() + 2);
		}
	}
	for (const auto *key : blastHitModes)
	{
		text.setText(tr(key));
		rightcol = std::max(rightcol, text.getTextWidth() + 2);
	}
	int leftcol = _lstOptions->getWidth() - rightcol;

	// Set up objects
	_lstOptions->setAlign(ALIGN_RIGHT, 1);
	_lstOptions->setColumns(2, leftcol, rightcol);
	_lstOptions->setWordWrap(true);
	_lstOptions->setSelectable(true);
	_lstOptions->setBackground(_window);
	_lstOptions->onMouseClick((ActionHandler)&OptionsAdvancedState::lstOptionsClick, 0);
	_lstOptions->onMouseOver((ActionHandler)&OptionsAdvancedState::lstOptionsMouseOver);
	_lstOptions->onMouseOut((ActionHandler)&OptionsAdvancedState::lstOptionsMouseOut);

	_colorGroup = _lstOptions->getSecondaryColor();

	// (OpenXcom3D add-on: the search line in the headings' colour, what's typed in the list's; in a battle, whose colours
	// give its big font a dark shade on the window's picture, both in the headings' colour)
	_txtSearch->setBig();
	_txtSearch->setColor(_colorGroup);
	_txtSearch->setText(searchWord(this, "STR_FPS_SEARCH", "SEARCH:"));
	_txtSearch->setVisible(false);
	_edtSearch->setX(_txtSearch->getX() + _txtSearch->getTextWidth() + 6);
	_edtSearch->setBig();
	_edtSearch->setColor(origin == OPT_BATTLESCAPE ? _colorGroup : _lstOptions->getColor());
	_edtSearch->onChange((ActionHandler)&OptionsAdvancedState::edtSearchChange);
	_edtSearch->setVisible(false);

	for (const auto& optionInfo : Options::getOptionInfo())
	{
		if (optionInfo.type() != OPTION_KEY && !optionInfo.description().empty())
		{
			if (!cameraOptions && optionInfo.id() == "battleProjectileCamera") continue;
			if (optionInfo.category() == "STR_GENERAL")
			{
				_settingsGeneral[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_GEOSCAPE")
			{
				_settingsGeo[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_BASESCAPE")
			{
				_settingsBase[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_BATTLESCAPE")
			{
				_settingsBattle[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_AI")
			{
				_settingsAI[optionInfo.owner()].push_back(optionInfo);
			}
		}
	}
}

/**
 *
 */
OptionsAdvancedState::~OptionsAdvancedState()
{

}

/**
 * Refreshes the UI.
 */
void OptionsAdvancedState::init()
{
	OptionsBaseState::init();

	updateList();
	_txtTooltip->setText(searchWord(this, "STR_FPS_SEARCH_HINT_ADVANCED", "Type to search both lists by name, description or section (all the words typed); Esc ends the search.")); // (OpenXcom3D add-on: till the mouse is on a row)
}

/**
 * Fills the settings list based on category.
 */
void OptionsAdvancedState::updateList()
{
	if (_searching)
	{
		listSearch(); // (OpenXcom3D add-on)
		return;
	}
	OptionOwner idx = _owner == _btnOXC ? OPTION_OXC : _owner == _btnOXCE ? OPTION_OXCE : OPTION_OTHER;

	_offsetGeneralMin = -1;
	_offsetGeneralMax = -1;
	_offsetGeoMin = -1;
	_offsetGeoMax = -1;
	_offsetBaseMin = -1;
	_offsetBaseMax = -1;
	_offsetBattleMin = -1;
	_offsetBattleMax = -1;
	_offsetAIMin = -1;
	_offsetAIMax = -1;

	_lstOptions->clearList();

	int row = -1;

	if (_settingsGeneral[idx].size() > 0)
	{
		_lstOptions->addRow(2, tr("STR_GENERAL").c_str(), "");
		row++;
		_offsetGeneralMin = row;
		_lstOptions->setCellColor(_offsetGeneralMin, 0, _colorGroup);
		addSettings(_settingsGeneral[idx]);
		row += _settingsGeneral[idx].size();
		_offsetGeneralMax = row;
	}
	if (_settingsGeo[idx].size() > 0)
	{
		if (row > -1) { _lstOptions->addRow(2, "", ""); row++; }
		_lstOptions->addRow(2, tr("STR_GEOSCAPE").c_str(), "");
		row++;
		_offsetGeoMin = row;
		_lstOptions->setCellColor(_offsetGeoMin, 0, _colorGroup);
		addSettings(_settingsGeo[idx]);
		row += _settingsGeo[idx].size();
		_offsetGeoMax = row;
	}
	if (_settingsBase[idx].size() > 0)
	{
		if (row > -1) { _lstOptions->addRow(2, "", ""); row++; }
		_lstOptions->addRow(2, tr("STR_BASESCAPE").c_str(), "");
		row++;
		_offsetBaseMin = row;
		_lstOptions->setCellColor(_offsetBaseMin, 0, _colorGroup);
		addSettings(_settingsBase[idx]);
		row += _settingsBase[idx].size();
		_offsetBaseMax = row;
	}
	if (_settingsBattle[idx].size() > 0)
	{
		if (row > -1) { _lstOptions->addRow(2, "", ""); row++; }
		_lstOptions->addRow(2, tr("STR_BATTLESCAPE").c_str(), "");
		row++;
		_offsetBattleMin = row;
		_lstOptions->setCellColor(_offsetBattleMin, 0, _colorGroup);
		addSettings(_settingsBattle[idx]);
		row += _settingsBattle[idx].size();
		_offsetBattleMax = row;
	}
	if (_settingsAI[idx].size() > 0)
	{
		if (row > -1) { _lstOptions->addRow(2, "", ""); row++; }
		_lstOptions->addRow(2, tr("STR_AI").c_str(), "");
		row++;
		_offsetAIMin = row;
		_lstOptions->setCellColor(_offsetAIMin, 0, _colorGroup);
		addSettings(_settingsAI[idx]);
		row += _settingsAI[idx].size();
		_offsetAIMax = row;
	}
}

/**
 * Adds a bunch of settings to the list.
 * @param settings List of settings.
 */
void OptionsAdvancedState::addSettings(const std::vector<OptionInfo> &settings)
{
	auto& fixeduserOptions = _game->getMod()->getFixedUserOptions();
	for (const auto& optionInfo : settings)
	{
		std::string name = tr(optionInfo.description());
		std::string value;
		if (optionInfo.type() == OPTION_BOOL)
		{
			value = *optionInfo.asBool() ? tr("STR_YES") : tr("STR_NO");
		}
		else if (optionInfo.type() == OPTION_INT)
		{
			value = integerOptionText(*this, optionInfo.asInt());
		}
		_lstOptions->addRow(2, name.c_str(), value.c_str());
		// grey out fixed options
		auto search = fixeduserOptions.find(optionInfo.id());
		if (search != fixeduserOptions.end())
		{
			_lstOptions->setRowColor(_lstOptions->getLastRowIndex(), _greyedOutColor);
		}
	}
}

/**
 * Gets the currently selected setting.
 * @param sel Selected row.
 * @return Pointer to option, NULL if none selected.
 */
OptionInfo *OptionsAdvancedState::getSetting(size_t sel)
{
	if (_searching)
	{
		return sel < _rowSettings.size() ? _rowSettings[sel] : nullptr; // (OpenXcom3D add-on)
	}
	int selInt = sel;
	OptionOwner idx = _owner == _btnOXC ? OPTION_OXC : _owner == _btnOXCE ? OPTION_OXCE : OPTION_OTHER;

	if (selInt > _offsetGeneralMin && selInt <= _offsetGeneralMax)
	{
		return &_settingsGeneral[idx][selInt - 1 - _offsetGeneralMin];
	}
	else if (selInt > _offsetGeoMin && selInt <= _offsetGeoMax)
	{
		return &_settingsGeo[idx][selInt - 1 - _offsetGeoMin];
	}
	else if (selInt > _offsetBaseMin && selInt <= _offsetBaseMax)
	{
		return &_settingsBase[idx][selInt - 1 - _offsetBaseMin];
	}
	else if (selInt > _offsetBattleMin && selInt <= _offsetBattleMax)
	{
		return &_settingsBattle[idx][selInt - 1 - _offsetBattleMin];
	}
	else if (selInt > _offsetAIMin && selInt <= _offsetAIMax)
	{
		return &_settingsAI[idx][selInt - 1 - _offsetAIMin];
	}
	else
	{
		return 0;
	}
}

/**
 * Changes the clicked setting.
 * @param action Pointer to an action.
 */
void OptionsAdvancedState::lstOptionsClick(Action *action)
{
	Uint8 button = action->getDetails()->button.button;
	if (button != SDL_BUTTON_LEFT && button != SDL_BUTTON_RIGHT)
	{
		return;
	}
	size_t sel = _lstOptions->getSelectedRow();
	OptionInfo *setting = getSetting(sel);
	if (!setting) return;

	// greyed out options are fixed, cannot be changed by the user
	auto& fixeduserOptions = _game->getMod()->getFixedUserOptions();
	auto it = fixeduserOptions.find(setting->id());
	if (it != fixeduserOptions.end())
	{
		return;
	}

	std::string settingText;
	if (setting->type() == OPTION_BOOL)
	{
		bool *b = setting->asBool();
		*b = !*b;
		settingText = *b ? tr("STR_YES") : tr("STR_NO");
		if (b == &Options::lazyLoadResources && !*b)
		{
			Options::reload = true; // reload when turning lazy loading off
		}
	}
	else if (setting->type() == OPTION_INT) // integer variables will need special handling
	{
		int *i = setting->asInt();

		int increment = (button == SDL_BUTTON_LEFT) ? 1 : -1; // left-click increases, right-click decreases
		if (i == &Options::changeValueByMouseWheel || i == &Options::FPS || i == &Options::FPSInactive || i == &Options::oxceWoundedDefendBaseIf)
		{
			increment *= 10;
		}
		else if (i == &Options::oxceResearchScrollSpeedWithCtrl || i == &Options::oxceManufactureScrollSpeedWithCtrl || i == &Options::oxceReactionFireThreshold)
		{
			increment *= 5;
		}
		else if (i == &Options::oxceInterceptTableSize)
		{
			increment *= 4;
		}
		*i += increment;

		int min = 0, max = 0;
		if (i == &Options::battleProjectileCamera)
		{
			max = ProjectileCamera::Classic;
		}
		else if (i == &Options::battleExplosionHeight)
		{
			min = 0;
			max = 3;
		}
		else if (i == &Options::changeValueByMouseWheel)
		{
			min = 0;
			max = 100;
		}
		else if (i == &Options::FPS)
		{
			min = 0;
			max = 120;
		}
		else if (i == &Options::FPSInactive) {
			min = 10;
			max = 120;
		}
		else if (i == &Options::mousewheelSpeed)
		{
			min = 1;
			max = 7;
		}
		else if (i == &Options::autosaveFrequency)
		{
			min = 1;
			max = 5;
		}
		else if (i == &Options::oxceGeoAutosaveFrequency)
		{
			min = 0;
			max = 10;
		}
		else if (i == &Options::autosaveSlots || i == &Options::oxceGeoAutosaveSlots || i == &Options::oxceResearchScrollSpeed || i == &Options::oxceManufactureScrollSpeed)
		{
			min = 1;
			max = 10;
		}
		else if (i == &Options::oxceInterceptGuiMaintenanceTime || i == &Options::oxceShowETAMode || i == &Options::oxceShowAccuracyOnCrosshair
			|| i == &Options::oxceCrashedOrLanded || i == &Options::oxceBlastHitMode)
		{
			min = 0;
			max = 2;
		}
		else if (i == &Options::oxceInterceptTableSize)
		{
			min = 8;
			max = 80;
		}
		else if (i == &Options::oxceWoundedDefendBaseIf || i == &Options::oxceReactionFireThreshold) {
			min = 0;
			max = 100;
		}
		else if (i == &Options::oxceResearchScrollSpeedWithCtrl || i == &Options::oxceManufactureScrollSpeedWithCtrl)
		{
			min = 5;
			max = 50;
		}
		else if (i == &Options::oxceAutoNightVisionThreshold) {
			min = 0;
			max = 15;
		}
		else if (i == &Options::oxceNightVisionColor)
		{
			// UFO: 1-15, TFTD: 2-16 except 8 and 10
			if (_isTFTD && ((*i) == 8 || (*i) == 10))
			{
				*i += increment;
			}
			min = _isTFTD ? 2 : 1;
			max = _isTFTD ? 16 : 15;
		}

		if (*i < min)
		{
			*i = max;
		}
		else if (*i > max)
		{
			*i = min;
		}

		settingText = integerOptionText(*this, i);
	}
	_lstOptions->setCellText(sel, 1, settingText);
}

void OptionsAdvancedState::lstOptionsMouseOver(Action *)
{
	size_t sel = _lstOptions->getSelectedRow();
	OptionInfo *setting = getSetting(sel);
	std::string desc;
	if (setting)
	{
		desc = tr(setting->description() + "_DESC");
	}
	_txtTooltip->setText(desc);
}

void OptionsAdvancedState::lstOptionsMouseOut(Action *)
{
	_txtTooltip->setText("");
}

void OptionsAdvancedState::btnGroupPress(Action*)
{
	updateList();
}

/**
 * OpenXcom3D add-on: the search (a player, GitHub issue #297: "query options also apply to advanced oxc and oxce
 * options?", as the 3D VIEW tab has it, GitHub issue #290). A letter, figure or sign typed starts it, and the list shows
 * the settings of both lists whose name, description or section has all the words typed, under their list's and
 * section's names, each changed there as in its list. Esc ends it (not the options: the Cancel button takes Esc too), as
 * does rubbing it all out; Enter does nothing then (the OK button takes it too).
 * @param action Pointer to an action.
 */
void OptionsAdvancedState::handle(Action *action)
{
	const SDL_Event &event = *action->getDetails();
	if (event.type == SDL_KEYDOWN)
	{
		const SDLKey key = event.key.keysym.sym;
		if (_searching && key == SDLK_ESCAPE)
		{
			endSearch();
			return;
		}
		if (_searching && (key == SDLK_RETURN || key == SDLK_KP_ENTER))
		{
			return;
		}
		const unsigned typed = event.key.keysym.unicode;
		const bool plain = !(SDL_GetModState() & (KMOD_CTRL | KMOD_ALT | KMOD_META));
		// (the quick search key, Q, as the game's lists have it: the search started empty, the key not typed into it, #291)
		if (!_searching && plain && key == Options::keyToggleQuickSearch)
		{
			startSearch();
			return;
		}
		if (!_searching && typed > ' ' && typed != 127 && plain)
		{
			startSearch();
		}
		if (_searching) _edtSearch->setFocus(true, false); // (again, after the line was clicked: see below)
	}
	OptionsBaseState::handle(action);
	// (a click on the search line focuses it for its keys alone, the list no longer clicked: back to sharing them)
	if (_searching && event.type == SDL_MOUSEBUTTONDOWN && _edtSearch->isFocused())
	{
		_edtSearch->setFocus(false);
		_edtSearch->setFocus(true, false);
	}
}

/**
 * OpenXcom3D add-on: starts a search (see handle): the search line, empty, in place of the list's buttons.
 */
void OptionsAdvancedState::startSearch()
{
	_searching = true;
	_btnOXC->setVisible(false);
	_btnOXCE->setVisible(false);
	_txtSearch->setVisible(true);
	_edtSearch->setVisible(true);
	_edtSearch->setText("");
	_edtSearch->setFocus(true, false);
	updateList(); // (at once: a search started by Q has nothing typed yet, and the rows shown would be the old list's, #300)
}

/**
 * OpenXcom3D add-on: ends the search: the buttons back in place of the search line, and the list of the one pressed.
 */
void OptionsAdvancedState::endSearch()
{
	_searching = false;
	_edtSearch->setFocus(false);
	_edtSearch->setText("");
	_edtSearch->setVisible(false);
	_txtSearch->setVisible(false);
	_btnOXC->setVisible(true);
	_btnOXCE->setVisible(true);
	_rowSettings.clear();
	updateList();
}

/**
 * OpenXcom3D add-on: lists what the words typed find; all rubbed out, the search ends.
 * @param action Pointer to an action.
 */
void OptionsAdvancedState::edtSearchChange(Action *)
{
	if (_edtSearch->getText().empty())
	{
		endSearch();
		return;
	}
	updateList();
}

/**
 * OpenXcom3D add-on: the search's list: the settings of both lists (and a fork's own) that have every word typed, in
 * lower case, anywhere in their name, their description or their list's and section's names, under those names.
 */
void OptionsAdvancedState::listSearch()
{
	const std::string typed = _edtSearch->getText();
	_lstOptions->clearList();
	_rowSettings.clear();
	const struct { OptionOwner owner; TextButton *button; } owners[] = { { OPTION_OXC, _btnOXC }, { OPTION_OXCE, _btnOXCE }, { OPTION_OTHER, _btnOTHER } };
	const struct { std::vector<OptionInfo> *settings; const char *name; } sections[] = {
		{ _settingsGeneral, "STR_GENERAL" }, { _settingsGeo, "STR_GEOSCAPE" }, { _settingsBase, "STR_BASESCAPE" },
		{ _settingsBattle, "STR_BATTLESCAPE" }, { _settingsAI, "STR_AI" } };
	for (const auto &owner : owners)
	{
		for (const auto &section : sections)
		{
			const std::string heading = owner.button->getText() + ": " + std::string(tr(section.name));
			std::vector<OptionInfo> found;
			std::vector<OptionInfo*> foundRows;
			for (OptionInfo &setting : section.settings[owner.owner])
			{
				// (fuzzy, as the 3D VIEW tab's: either case, inside other words, spaces and marks not counted)
				const std::string text = std::string(tr(setting.description())) + " " + std::string(tr(setting.description() + "_DESC")) + " " + heading;
				if (!FirstPerson::searchFinds(text, typed)) continue;
				found.push_back(setting);
				foundRows.push_back(&setting);
			}
			if (found.empty()) continue;
			if (!_rowSettings.empty())
			{
				_lstOptions->addRow(2, "", "");
				_rowSettings.push_back(nullptr);
			}
			_lstOptions->addRow(2, heading.c_str(), "");
			_lstOptions->setCellColor(_lstOptions->getLastRowIndex(), 0, _colorGroup);
			_rowSettings.push_back(nullptr);
			addSettings(found);
			_rowSettings.insert(_rowSettings.end(), foundRows.begin(), foundRows.end());
		}
	}
	if (_rowSettings.empty())
	{
		_lstOptions->addRow(2, searchWord(this, "STR_FPS_SEARCH_NONE", "NOTHING FOUND").c_str(), "");
		_lstOptions->setCellColor(_lstOptions->getLastRowIndex(), 0, _colorGroup);
	}
}

}
