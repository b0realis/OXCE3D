#pragma once

#include <SDL3/SDL.h>

// OXCE's action bindings reserve 4 and 5 for one wheel notch. Physical
// mouse buttons after the middle/right pair move up two places on input.
constexpr Uint8 SDL_BUTTON_WHEELUP = 4;
constexpr Uint8 SDL_BUTTON_WHEELDOWN = 5;

namespace OpenXcom::Input
{
constexpr Uint8 Extra1 = 6, Extra2 = 7;

inline Uint32 buttonMask(unsigned button)
{
	return button && button <= 32 ? 1u << (button - 1) : 0;
}

inline Uint32 mouseState(int *x, int *y)
{
	float px, py;
	const auto buttons = SDL_GetMouseState(&px, &py);
	if (x) *x = static_cast<int>(px);
	if (y) *y = static_cast<int>(py);
	return (buttons & 7u) | ((buttons & ~7u) << 2);
}

inline void warpMouse(float x, float y)
{
	SDL_WarpMouseInWindow(SDL_GetMouseFocus(), x, y);
}

inline bool held(SDL_Keycode key)
{
	const auto scan = SDL_GetScancodeFromKey(key, nullptr);
	return scan != SDL_SCANCODE_UNKNOWN && SDL_GetKeyboardState(nullptr)[scan];
}

// Map native mouse events to OXCE's configurable button numbers. Keep the
// paired releases local so a wheel tick cannot be mistaken for a side button.
class EventPump
{
	SDL_MouseWheelEvent _wheel{};
	int _ticks = 0;
	bool _release = false;

public:
	bool poll(SDL_Event &event, SDL_Window *window, bool editing)
	{
		if (editing != SDL_TextInputActive(window))
		{
			if (editing) SDL_StartTextInput(window);
			else SDL_StopTextInput(window);
		}
		while (!_ticks)
		{
			if (!SDL_PollEvent(&event)) return false;
			if (event.type == SDL_EVENT_KEY_DOWN && event.key.repeat && !editing) continue;
			if (event.type != SDL_EVENT_MOUSE_WHEEL)
			{
				if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
					event.button.button >= SDL_BUTTON_X1) event.button.button += 2;
				return true;
			}
			_wheel = event.wheel;
			_ticks = SDL_clamp(_wheel.integer_y, -32, 32);
			if (_wheel.direction == SDL_MOUSEWHEEL_FLIPPED) _ticks = -_ticks;
		}

		event = {};
		event.type = _release ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_MOUSE_BUTTON_DOWN;
		event.button.timestamp = _wheel.timestamp;
		event.button.windowID = _wheel.windowID;
		event.button.which = _wheel.which;
		event.button.x = _wheel.mouse_x;
		event.button.y = _wheel.mouse_y;
		event.button.button = _ticks > 0 ? SDL_BUTTON_WHEELUP : SDL_BUTTON_WHEELDOWN;
		event.button.down = !_release;
		if (_release) _ticks += _ticks > 0 ? -1 : 1;
		_release = !_release;
		return true;
	}
};
}
