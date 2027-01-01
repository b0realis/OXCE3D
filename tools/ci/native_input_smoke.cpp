// Exercise the actual SDL event queue without a display or original game data.
#include "Input.h"
#include <cassert>
#include <cstdio>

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
	drain(false);
	SDL_DestroyWindow(window);
	SDL_Quit();
	std::puts("SDL3 wheel, side buttons, repeat filtering and text focus passed");
}
