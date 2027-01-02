#pragma once

#include <SDL3/SDL.h>

// OXCE's action bindings reserve 4 and 5 for one wheel notch. Physical
// mouse buttons after the middle/right pair move up two places on input.
constexpr Uint8 SDL_BUTTON_WHEELUP = 4;
constexpr Uint8 SDL_BUTTON_WHEELDOWN = 5;

namespace OpenXcom::Input
{
constexpr Uint8 Extra1 = 6, Extra2 = 7;

// SDL3 sends app lifecycle notifications only to event watchers. Relay the
// transition to the active game or movie loop without calling game code on
// the notifying thread. SDL_ADDEVENT bypasses watchers, unlike SDL_PushEvent.
inline bool SDLCALL queueLifecycleEvent(void *, SDL_Event *event)
{
	if (event->type >= SDL_EVENT_WILL_ENTER_BACKGROUND && event->type <= SDL_EVENT_DID_ENTER_FOREGROUND)
	{
		SDL_Event pending{};
		pending.type = event->type;
		SDL_PeepEvents(&pending, 1, SDL_ADDEVENT, 0, 0);
	}
	return true;
}

// Drop clicks and typing accumulated during disk I/O. Preserve window,
// device and quit events so the main loop can handle them in order.
inline bool discardQueuedInput(SDL_Keycode remember = SDLK_UNKNOWN)
{
	SDL_PumpEvents();
	// Preserve only a fresh press of the battle menu key during autosave.
	// Replaying a held key or buffered clicks could act on the wrong screen.
	bool pressed = false;
	if (remember != SDLK_UNKNOWN)
	{
		SDL_Event key;
		while (!pressed && SDL_PeepEvents(&key, 1, SDL_GETEVENT, SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_DOWN) > 0)
			pressed = !key.key.repeat && key.key.key == remember;
	}
	SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_TEXT_INPUT);
	SDL_FlushEvents(SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_WHEEL);
	return pressed;
}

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

	// SDL repeats printable characters through TEXT_INPUT. Only caret movement,
	// erase and the legacy letter picker need repeated physical key presses.
	static bool repeatsInField(SDL_Keycode key)
	{
		return key == SDLK_BACKSPACE || key == SDLK_DELETE || key == SDLK_HOME || key == SDLK_END ||
			key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN;
	}

public:
	bool poll(SDL_Event &event, SDL_Window *window, bool editing)
	{
		if (editing != SDL_TextInputActive(window))
		{
			if (editing) SDL_StartTextInput(window);
			else SDL_StopTextInput(window);
		}
		// Changing display modes can replace the game window with events still
		// queued for its predecessor. Synthetic events may have no window ID.
		const auto stale = [window](SDL_WindowID id) { return id && id != SDL_GetWindowID(window); };
		if (_ticks && stale(_wheel.windowID))
		{
			_ticks = 0;
			_release = false;
		}
		while (!_ticks)
		{
			if (!SDL_PollEvent(&event)) return false;
			switch (event.type)
			{
			case SDL_EVENT_KEY_DOWN:
				if (event.key.repeat && (!editing || !repeatsInField(event.key.key))) continue;
				[[fallthrough]];
			case SDL_EVENT_KEY_UP:
				if (stale(event.key.windowID)) continue;
				return true;
			case SDL_EVENT_TEXT_INPUT:
				if (!editing || !event.text.text || stale(event.text.windowID)) continue;
				return true;
			case SDL_EVENT_MOUSE_MOTION:
				if (stale(event.motion.windowID)) continue;
				return true;
			case SDL_EVENT_MOUSE_BUTTON_DOWN:
			case SDL_EVENT_MOUSE_BUTTON_UP:
				if (stale(event.button.windowID)) continue;
				if (event.button.button >= SDL_BUTTON_X1) event.button.button += 2;
				return true;
			case SDL_EVENT_MOUSE_WHEEL:
				if (stale(event.wheel.windowID)) continue;
				_wheel = event.wheel;
				_ticks = SDL_clamp(_wheel.integer_y, -32, 32);
				if (_wheel.direction == SDL_MOUSEWHEEL_FLIPPED) _ticks = -_ticks;
				break;
			case SDL_EVENT_RENDER_TARGETS_RESET:
			case SDL_EVENT_RENDER_DEVICE_RESET:
			case SDL_EVENT_RENDER_DEVICE_LOST:
				if (stale(event.render.windowID)) continue;
				return true;
			default:
				if (event.type >= SDL_EVENT_WINDOW_FIRST && event.type <= SDL_EVENT_WINDOW_LAST &&
					stale(event.window.windowID)) continue;
				return true;
			}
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
