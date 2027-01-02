// Exercise the actual SDL event queue without a display or original game data.
#include "Input.h"
#include <cassert>
#include <cstdio>
#include <cstring>

int main()
{
	using namespace OpenXcom;
	assert(SDL_Init(SDL_INIT_VIDEO));
	auto *window = SDL_CreateWindow("Input test", 320, 200, SDL_WINDOW_HIDDEN);
	assert(window);
	Input::EventPump pump;
	SDL_Event event{};
	auto drain = [&](bool editing) {
		while (pump.poll(event, window, editing)) {}
		assert(SDL_TextInputActive(window) == editing);
	};
	drain(false);

	// Horizontal scrolling must not generate a zoom. A flipped two-notch
	// scroll must finish both press/release pairs before the next button.
	SDL_Event wheel{};
	wheel.type = SDL_EVENT_MOUSE_WHEEL;
	wheel.wheel.integer_x = 1;
	assert(SDL_PushEvent(&wheel));
	wheel.wheel.integer_y = 2;
	wheel.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
	wheel.wheel.mouse_x = 70;
	wheel.wheel.mouse_y = 91;
	assert(SDL_PushEvent(&wheel));
	SDL_Event side{};
	side.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	side.button.button = SDL_BUTTON_X1;
	assert(SDL_PushEvent(&side));
	for (int i = 0; i < 4; ++i)
	{
		assert(pump.poll(event, window, false));
		assert(event.type == (i % 2 ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_MOUSE_BUTTON_DOWN));
		assert(event.button.down == !(i % 2) && event.button.button == SDL_BUTTON_WHEELDOWN);
		assert(event.button.x == 70 && event.button.y == 91);
	}
	assert(pump.poll(event, window, false) && event.button.button == Input::Extra1);
	assert(!Input::buttonMask(0) && !Input::buttonMask(33));

	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.repeat = true;
	key.key.key = SDLK_BACKSPACE;
	assert(SDL_PushEvent(&key));
	assert(!pump.poll(event, window, false));
	drain(true);
	assert(SDL_PushEvent(&key));
	assert(pump.poll(event, window, true) && event.key.key == SDLK_BACKSPACE);
	drain(true);
	// A held confirmation key must not also confirm the next edit field.
	key.key.key = SDLK_RETURN;
	assert(SDL_PushEvent(&key));
	key.key.key = SDLK_G;
	key.key.mod = SDL_KMOD_LCTRL;
	assert(SDL_PushEvent(&key));
	key.key.key = SDLK_LEFT;
	key.key.mod = SDL_KMOD_NONE;
	assert(SDL_PushEvent(&key));
	assert(pump.poll(event, window, true) && event.key.key == SDLK_LEFT);
	drain(true);

	// Recreating the renderer can replace the game window halfway through
	// a scroll, with keyboard, mouse and IME events still in SDL's queue.
	const auto old = SDL_GetWindowID(window);
	wheel.wheel.windowID = old;
	assert(SDL_PushEvent(&wheel));
	assert(pump.poll(event, window, true) && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
	assert(pump.poll(event, window, true) && event.type == SDL_EVENT_MOUSE_BUTTON_UP);
	SDL_DestroyWindow(window);
	window = SDL_CreateWindow("Replacement", 320, 200, SDL_WINDOW_HIDDEN);
	assert(window && SDL_GetWindowID(window) != old);
	while (pump.poll(event, window, true))
		assert(event.type != SDL_EVENT_MOUSE_BUTTON_DOWN && event.type != SDL_EVENT_MOUSE_BUTTON_UP);
	drain(true); // SDL can defer the new window's resize notification.
	SDL_Event reset{};
	reset.type = SDL_EVENT_RENDER_DEVICE_RESET;
	reset.render.windowID = old;
	assert(SDL_PushEvent(&reset));
	SDL_Event focus{};
	focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
	focus.window.windowID = old;
	assert(SDL_PushEvent(&focus));
	key.key.repeat = false;
	key.key.windowID = old;
	key.key.key = SDLK_RETURN;
	side.button.windowID = old;
	SDL_Event text{};
	text.type = SDL_EVENT_TEXT_INPUT;
	text.text.windowID = old;
	text.text.text = "stale";
	assert(SDL_PushEvent(&key) && SDL_PushEvent(&text));
	assert(SDL_PushEvent(&side) && SDL_PushEvent(&wheel));

	key.key.windowID = SDL_GetWindowID(window);
	key.key.key = SDLK_G;
	key.key.mod = SDL_KMOD_LCTRL;
	assert(SDL_PushEvent(&key));
	text.text.windowID = key.key.windowID;
	text.text.text = "\xc5\xbd" "ivjo \xe4\xb8\x96\xe7\x95\x8c";
	assert(SDL_PushEvent(&text));
	reset.render.windowID = key.key.windowID;
	assert(SDL_PushEvent(&reset));
	assert(pump.poll(event, window, true) && event.type == SDL_EVENT_KEY_DOWN);
	assert(event.key.key == SDLK_G && (event.key.mod & SDL_KMOD_CTRL));
	assert(pump.poll(event, window, true) && event.type == SDL_EVENT_TEXT_INPUT);
	assert(std::strcmp(event.text.text, text.text.text) == 0);
	assert(pump.poll(event, window, true) && event.type == SDL_EVENT_RENDER_DEVICE_RESET);
	assert(event.render.windowID == SDL_GetWindowID(window));
	assert(!pump.poll(event, window, true));

	// Once the edit field has closed, its pending commit must not escape.
	assert(SDL_PushEvent(&text));
	assert(!pump.poll(event, window, false));
	drain(false);
	// Exercise SDL's actual watch-only path, including a suspend and resume
	// between frames. SDL_PushEvent alone would miss this failure mode.
	assert(SDL_AddEventWatch(Input::queueLifecycleEvent, nullptr));
	SDL_OnApplicationDidEnterBackground();
	SDL_OnApplicationWillEnterForeground();
	assert(pump.poll(event, window, false) && event.type == SDL_EVENT_DID_ENTER_BACKGROUND);
	assert(pump.poll(event, window, false) && event.type == SDL_EVENT_WILL_ENTER_FOREGROUND);
	assert(!pump.poll(event, window, false));
	SDL_RemoveEventWatch(Input::queueLifecycleEvent, nullptr);

	// A save or load may span a focus change, unplug or renderer reset.
	// Old clicks must not act on the next state, but system events must survive.
	auto push = [](Uint32 type) {
		SDL_Event e{};
		e.type = type;
		assert(SDL_PushEvent(&e));
	};
	key.key.key = SDLK_F7;
	key.key.repeat = true;
	assert(SDL_PushEvent(&key));
	assert(!Input::discardQueuedInput(SDLK_F7)); // A held key must not reopen the menu.
	push(SDL_EVENT_WILL_ENTER_BACKGROUND);
	push(SDL_EVENT_KEY_DOWN);
	key.key.repeat = false;
	assert(SDL_PushEvent(&key));
	push(SDL_EVENT_GAMEPAD_REMOVED);
	push(SDL_EVENT_MOUSE_BUTTON_DOWN);
	push(SDL_EVENT_MOUSE_WHEEL);
	push(SDL_EVENT_RENDER_DEVICE_RESET);
	push(SDL_EVENT_DID_ENTER_FOREGROUND);
	push(SDL_EVENT_QUIT);
	assert(Input::discardQueuedInput(SDLK_F7));
	assert(!Input::discardQueuedInput(SDLK_F7));
	const Uint32 retained[] = { SDL_EVENT_WILL_ENTER_BACKGROUND, SDL_EVENT_GAMEPAD_REMOVED,
		SDL_EVENT_RENDER_DEVICE_RESET, SDL_EVENT_DID_ENTER_FOREGROUND, SDL_EVENT_QUIT };
	for (auto type : retained)
		assert(pump.poll(event, window, false) && event.type == type);
	assert(!pump.poll(event, window, false));
	SDL_DestroyWindow(window);
	SDL_Quit();
	std::puts("SDL3 wheel, side buttons, key modifiers, repeats, text focus and window replacement passed");
}
