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
#include <algorithm>
#include <iterator>
#include "OptionInfo.h"
#include "Exception.h"
#include <sstream>

namespace OpenXcom
{
namespace
{
// Keep options.cfg portable between releases. Printable ASCII already agrees.
// Extended keys used consecutive values starting at 256 in the original file.
// Unassigned slots keep their numeric value, as do new SDL3-only keys.
constexpr SDL_Keycode specialKeys[] = {
	SDLK_KP_0, SDLK_KP_1, SDLK_KP_2, SDLK_KP_3, SDLK_KP_4, SDLK_KP_5, SDLK_KP_6, SDLK_KP_7, SDLK_KP_8, SDLK_KP_9,
	SDLK_KP_PERIOD, SDLK_KP_DIVIDE, SDLK_KP_MULTIPLY, SDLK_KP_MINUS, SDLK_KP_PLUS, SDLK_KP_ENTER, SDLK_KP_EQUALS,
	SDLK_UP, SDLK_DOWN, SDLK_RIGHT, SDLK_LEFT, SDLK_INSERT, SDLK_HOME, SDLK_END, SDLK_PAGEUP, SDLK_PAGEDOWN,
	SDLK_F1, SDLK_F2, SDLK_F3, SDLK_F4, SDLK_F5, SDLK_F6, SDLK_F7, SDLK_F8, SDLK_F9, SDLK_F10, SDLK_F11,
	SDLK_F12, SDLK_F13, SDLK_F14, SDLK_F15, 0, 0, 0,
	SDLK_NUMLOCKCLEAR, SDLK_CAPSLOCK, SDLK_SCROLLLOCK, SDLK_RSHIFT, SDLK_LSHIFT, SDLK_RCTRL, SDLK_LCTRL,
	SDLK_RALT, SDLK_LALT, SDLK_RGUI, SDLK_LGUI, SDLK_LGUI, SDLK_RGUI, SDLK_MODE, 0, SDLK_HELP,
	SDLK_PRINTSCREEN, SDLK_SYSREQ, SDLK_CANCEL, SDLK_MENU, SDLK_POWER, 0x20ac, SDLK_UNDO
};

// Some Unicode keys share a number with a legacy shortcut (U+010D and
// keypad minus are both 269). Tag only those literals, below SDL's key masks.
constexpr unsigned literalKey = 1u << 28;

constexpr SDL_Keycode bindingKey(unsigned value)
{
	if (value >= literalKey && value < SDLK_EXTENDED_MASK) return value - literalKey;
	if (value == 12) return SDLK_CLEAR;
	if (value == 19) return SDLK_PAUSE;
	const unsigned index = value - 256;
	if (index < std::size(specialKeys) && specialKeys[index]) return specialKeys[index];
	return value;
}

constexpr int bindingNumber(SDL_Keycode key)
{
	if (key == SDLK_CLEAR) return 12;
	if (key == SDLK_PAUSE) return 19;
	if (bindingKey(key) != key) return static_cast<int>(literalKey + key);
	if (key < 256) return static_cast<int>(key);
	for (unsigned i = 0; i < std::size(specialKeys); ++i)
		if (specialKeys[i] == key) return 256 + i;
	return static_cast<int>(key);
}

static_assert(bindingKey(97) == SDLK_A && bindingKey(256) == SDLK_KP_0 && bindingKey(273) == SDLK_UP);
static_assert(bindingKey(293) == SDLK_F12 && bindingKey(304) == SDLK_LSHIFT && bindingKey(316) == SDLK_PRINTSCREEN);
static_assert(bindingKey(269) == SDLK_KP_MINUS && bindingNumber(SDLK_KP_MINUS) == 269);
static_assert(bindingKey(bindingNumber(U'\u010d')) == U'\u010d');
}


/**
 * Creates info for a boolean option.
 * @param owner Owner ID.
 * @param id String ID used in serializing.
 * @param option Pointer to the option.
 * @param def Default option value.
 * @param desc Language ID for the option description (if any).
 * @param cat Language ID for the option category (if any).
 */
OptionInfo::OptionInfo(OptionOwner owner, const std::string &id, bool *option, bool def, const std::string &desc, const std::string &cat) :
	_id(id), _desc(desc), _cat(cat), _type(OPTION_BOOL), _owner(owner)
{
	_ref.b = option;
	_def.b = def;
}

/**
 * Creates info for an integer option.
 * @param owner Owner ID.
 * @param id String ID used in serializing.
 * @param option Pointer to the option.
 * @param def Default option value.
 * @param desc Language ID for the option description (if any).
 * @param cat Language ID for the option category (if any).
 */
OptionInfo::OptionInfo(OptionOwner owner, const std::string &id, int *option, int def, const std::string &desc, const std::string &cat) :
	_id(id), _desc(desc), _cat(cat), _type(OPTION_INT), _owner(owner)
{
	_ref.i = option;
	_def.i = def;
}

/**
 * Creates info for a keyboard shortcut option.
 * @param owner Owner ID.
 * @param id String ID used in serializing.
 * @param option Pointer to the option.
 * @param def Default option value.
 * @param desc Language ID for the option description (if any).
 * @param cat Language ID for the option category (if any).
 */
OptionInfo::OptionInfo(OptionOwner owner, const std::string &id, SDL_Keycode *option, SDL_Keycode def, const std::string &desc, const std::string &cat) :
	_id(id), _desc(desc), _cat(cat), _type(OPTION_KEY), _owner(owner)
{
	_ref.k = option;
	_def.k = def;
}

/**
 * Creates info for a string option.
 * @param owner Owner ID.
 * @param id String ID used in serializing.
 * @param option Pointer to the option.
 * @param def Default option value.
 * @param desc Language ID for the option description (if any).
 * @param cat Language ID for the option category (if any).
 */
OptionInfo::OptionInfo(OptionOwner owner, const std::string &id, std::string *option, const char *def, const std::string &desc, const std::string &cat) :
	_id(id), _desc(desc), _cat(cat), _type(OPTION_STRING), _owner(owner)
{
	_ref.s = option;
	_def.s = def;
}

/**
 * Loads an option value from the corresponding YAML.
 * @param node Options YAML node.
 */
void OptionInfo::load(const YAML::YamlNodeReader& reader) const
{
	switch (_type)
	{
	case OPTION_BOOL:
		*(_ref.b) = reader[ryml::to_csubstr(_id)].readVal(_def.b);
		break;
	case OPTION_INT:
		*(_ref.i) = reader[ryml::to_csubstr(_id)].readVal(_def.i);
		break;
	case OPTION_KEY:
		*(_ref.k) = bindingKey(reader[ryml::to_csubstr(_id)].readVal(bindingNumber(_def.k)));
		if ((*(_ref.k) == SDLK_LSHIFT || *(_ref.k) == SDLK_LALT || *(_ref.k) == SDLK_LCTRL ||
			*(_ref.k) == SDLK_RSHIFT || *(_ref.k) == SDLK_RALT || *(_ref.k) == SDLK_RCTRL)
			&& _id != "keyFpsLeanHold" && _id != "keyFpsShowFacing") // OpenXcom3D add-on: its lean key (held with the strafe keys) and its facing key (held) may be one
		{
			*(_ref.k) = SDLK_UNKNOWN;
		}
		break;
	case OPTION_STRING:
		*(_ref.s) = reader[ryml::to_csubstr(_id)].readVal<std::string>(_def.s);
		break;
	}
}

/**
 * Loads an option value from the corresponding map
 * (eg. for command-line options).
 * @param map Options map.
 */
void OptionInfo::load(const std::map<std::string, std::string> &map, bool makeLowercase) const
{
	std::string id = _id;
	if (makeLowercase)
	{
		std::transform(id.begin(), id.end(), id.begin(), ::tolower);
	}
	auto it = map.find(id);
	if (it != map.end())
	{
		std::string value = it->second;
		std::stringstream ss;
		bool b;
		int i;
		switch (_type)
		{
		case OPTION_BOOL:
			ss << std::boolalpha << value;
			ss >> std::boolalpha >> b;
			*(_ref.b) = b;
			break;
		case OPTION_INT:
			ss << std::dec << value;
			ss >> std::dec >> i;
			*(_ref.i) = i;
			break;
		case OPTION_KEY:
			ss << std::dec << value;
			ss >> std::dec >> i;
			*(_ref.k) = bindingKey(i);
			break;
		case OPTION_STRING:
			*(_ref.s) = value;
			break;
		}
	}
}

/**
 * Saves an option value to the corresponding YAML.
 * @param node Options YAML node.
 */
void OptionInfo::save(YAML::YamlNodeWriter writer) const
{
	switch (_type)
	{
	case OPTION_BOOL:
		writer.write(writer.saveString(_id), *(_ref.b));
		break;
	case OPTION_INT:
		writer.write(writer.saveString(_id), *(_ref.i));
		break;
	case OPTION_KEY:
		writer.write(writer.saveString(_id), bindingNumber(*_ref.k));
		break;
	case OPTION_STRING:
		writer.write(writer.saveString(_id), *(_ref.s));
		break;
	}
}

/**
 * Resets an option back to its default value.
 */
void OptionInfo::reset() const
{
	switch (_type)
	{
	case OPTION_BOOL:
		*(_ref.b) = _def.b;
		break;
	case OPTION_INT:
		*(_ref.i) = _def.i;
		break;
	case OPTION_KEY:
		*(_ref.k) = _def.k;
		break;
	case OPTION_STRING:
		*(_ref.s) = _def.s;
		break;
	}
}

/**
 * Returns the pointer to the boolean option,
 * or throws an exception if it's not a boolean.
 * @return Pointer to the option.
 */
bool *OptionInfo::asBool() const
{
	if (_type != OPTION_BOOL)
	{
		throw Exception(_id + " is not a boolean!");
	}
	return _ref.b;
}

/**
 * Returns the pointer to the integer option,
 * or throws an exception if it's not a integer.
 * @return Pointer to the option.
 */
int *OptionInfo::asInt() const
{
	if (_type != OPTION_INT)
	{
		throw Exception(_id + " is not an integer!");
	}
	return _ref.i;
}

/**
 * Returns the pointer to the key option,
 * or throws an exception if it's not a key.
 * @return Pointer to the option.
 */
SDL_Keycode *OptionInfo::asKey() const
{
	if (_type != OPTION_KEY)
	{
		throw Exception(_id + " is not a key!");
	}
	return _ref.k;
}

/**
 * Returns the pointer to the string option,
 * or throws an exception if it's not a string.
 * @return Pointer to the option.
 */
std::string *OptionInfo::asString() const
{
	if (_type != OPTION_STRING)
	{
		throw Exception(_id + " is not a string!");
	}
	return _ref.s;
}

}
