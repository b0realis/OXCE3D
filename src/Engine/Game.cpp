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
#include "../Engine/Input.h"
#include "Game.h"
#include <typeinfo>
#if defined(__GNUG__) && !defined(_MSC_VER)
#include <cxxabi.h>
#include <cstdlib>
#endif
#include "../FirstPerson/FirstPersonApi.h"
#include "../resource.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include "Audio.h"
#include "State.h"
#include "Screen.h"
#include "Sound.h"
#include "Music.h"
#include "Language.h"
#include "Logger.h"
#include "../Interface/Cursor.h"
#include "../Interface/FpsCounter.h"
#include "../Mod/Mod.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/SavedBattleGame.h"
#include "Action.h"
#include "Exception.h"
#include "Options.h"
#include "CrossPlatform.h"
#include "FileMap.h"
#include "Unicode.h"
#include "../Ufopaedia/UfopaediaStartState.h"
#include "../Menu/NotesState.h"
#include "../Geoscape/GeoscapeState.h"
#include "../Menu/TestState.h"
#include "../fallthrough.h"

namespace OpenXcom
{
/// Log screen and popup transitions once, never in the frame loop.
/// Class names identify the screen without recording player-entered text.
static std::string screenName(const State &state)
{
	const char *name = typeid(state).name();
#if defined(__GNUG__) && !defined(_MSC_VER)
	int status = 0;
	char *decoded = abi::__cxa_demangle(name, nullptr, nullptr, &status);
	std::string result = decoded ? decoded : name;
	std::free(decoded);
#else
	std::string result = name;
#endif
	const auto scope = result.rfind("::");
	return scope == std::string::npos ? result : result.substr(scope + 2);
}


const double Game::VOLUME_GRADIENT = 10.0;

/**
 * Starts up all the SDL subsystems,
 * creates the display screen and sets up the cursor.
 * @param title Title of the game window.
 */
Game::Game(const std::string &title) : _screen(0), _cursor(0), _lang(0), _save(0), _mod(0), _quit(false), _init(false), _update(false),  _mouseActive(true), _timeUntilNextFrame(0),
	_ctrl(false), _alt(false), _shift(false), _rmb(false), _mmb(false), _scrollStep(1), _mouseCaptured(false), _mouseReleases(0)
{
	Options::reload = false;
	Options::mute = false;

	// Initialize SDL
	SDL_SetHint(SDL_HINT_RETURN_KEY_HIDES_IME, "1");
#ifdef __APPLE__
	// Cocoa may accept a Spaces transition without ever entering fullscreen
	// when the window lacks focus. Keep Alt+Enter on the current desktop.
	// An explicit SDL_VIDEO_MAC_FULLSCREEN_SPACES=1 still takes precedence.
	SDL_SetHintWithPriority(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0", SDL_HINT_DEFAULT);
#endif
	if (!SDL_Init(SDL_INIT_VIDEO))
	{
		Log(LOG_ERROR) << SDL_GetError();
		Log(LOG_WARNING) << "No video detected, quit.";
		throw Exception(SDL_GetError());
	}
	Log(LOG_INFO) << "SDL initialized successfully.";

	// Initialize SDL_mixer
	initAudio();

	Unicode::getUtf8Locale();
	_screen = new Screen(title);
	SDL_SetWindowMouseGrab(_screen->getWindow(), Options::captureMouse);
	_cursor = new Cursor(9, 13);
	SDL_HideCursor(); // The game draws its own cursor.

	// Create fps counter
	_fpsCounter = new FpsCounter(15, 5, 0, 0);

	// Create blank language
	_lang = new Language();

	_timeOfLastFrame = 0;
	if (!SDL_AddEventWatch(Input::queueLifecycleEvent, nullptr))
		Log(LOG_WARNING) << "Cannot monitor app suspension: " << SDL_GetError();
}

/// A state can pop itself during an event. Destroy it only outside dispatch.
static void deletePoppedStates(std::list<State*> &pending)
{
	while (!pending.empty())
	{
		State *state = pending.back();
		pending.pop_back();
		delete state;
	}
}

/**
 * Deletes the display screen, cursor, states and shuts down all the SDL subsystems.
 */
Game::~Game()
{
	SDL_RemoveEventWatch(Input::queueLifecycleEvent, nullptr);
	FirstPerson::closeControllers();
	Sound::stop();
	Music::stop();

	// Quitting can skip the next frame. Join any popped map's upscaler
	// while the battlescape and its shared sprite caches are still alive.
	deletePoppedStates(_deleted);
	for (auto* state : _states)
	{
		delete state;
	}


	delete _cursor;
	delete _lang;
	delete _save;
	delete _mod;
	// The renderer may still be compiling against this window's share group.
	FirstPerson::closeGpu();
	delete _screen;
	delete _fpsCounter;

	Audio::shutdown();

	SDL_Quit();
}

/**
 * The state machine takes care of passing all the events from SDL to the
 * active state, running any code within and blitting all the states and
 * cursor to the screen. This is run indefinitely until the game quits.
 */
void Game::run()
{
	enum ApplicationState { RUNNING = 0, SLOWED = 1, PAUSED = 2 } runningState = RUNNING;
	static const ApplicationState kbFocusRun[4] = { RUNNING, RUNNING, SLOWED, PAUSED };
	static const ApplicationState stateRun[4] = { SLOWED, PAUSED, PAUSED, PAUSED };
	Input::EventPump input;
	bool suspended = false;
	Uint32 lastMouseMoveEvent = 0;
	float xrel = 0;
	float yrel = 0;

	while (!_quit)
	{
		Uint32 frameDrawnIn = 0; // OpenXcom3D: how long this pass's frame took to draw (see the rest below)
		deletePoppedStates(_deleted);

		// Initialize active state
		if (!_init)
		{
			_init = true;
			_states.back()->init();

			// Unpress buttons
			_states.back()->resetAll();

			// Refresh mouse position
			SDL_Event ev{};
			int x, y;
			Input::mouseState(&x, &y);
			ev.type = SDL_EVENT_MOUSE_MOTION;
			ev.motion.x = x;
			ev.motion.y = y;
			Action action = Action(&ev, _screen->getXScale(), _screen->getYScale(), _screen->getCursorTopBlackBand(), _screen->getCursorLeftBlackBand());
			_states.back()->handle(&action);
		}

		// Process events
		while (input.poll(_event, _screen->getWindow(), _states.back()->getFocusedTextEdit() != nullptr))
		{
			auto *window = _screen->getWindow();
			FirstPerson::controllerPhysicalEvent(_event, _states.back());
			// The controller samples its axes and sensors once per frame.
			if (_event.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && _event.type < SDL_EVENT_FINGER_DOWN) continue;
			if (CrossPlatform::isQuitShortcut(_event))
				_event.type = SDL_EVENT_QUIT;
			if (suspended && _event.type >= SDL_EVENT_KEY_DOWN && _event.type <= SDL_EVENT_MOUSE_WHEEL)
				continue;
			switch (_event.type)
			{
				case SDL_EVENT_QUIT:
					quit();
					break;
				case SDL_EVENT_WILL_ENTER_BACKGROUND:
				case SDL_EVENT_DID_ENTER_BACKGROUND:
				case SDL_EVENT_WILL_ENTER_FOREGROUND:
				case SDL_EVENT_DID_ENTER_FOREGROUND:
					suspended = _event.type != SDL_EVENT_DID_ENTER_FOREGROUND;
					FALLTHROUGH;
				case SDL_EVENT_WINDOW_MINIMIZED:
				case SDL_EVENT_WINDOW_RESTORED:
				case SDL_EVENT_WINDOW_FOCUS_GAINED:
				case SDL_EVENT_WINDOW_FOCUS_LOST:
				{
					// Never carry throttled mouse-look deltas across a focus change.
					lastMouseMoveEvent = 0;
					xrel = yrel = 0;
					_fpsCounter->resetSample();
					const auto flags = SDL_GetWindowFlags(window);
					const bool focused = !suspended && (flags & SDL_WINDOW_INPUT_FOCUS) && !(flags & SDL_WINDOW_MINIMIZED);
					const int pauseMode = std::clamp(Options::pauseMode, 0, 3);
					runningState = focused ? RUNNING : (flags & SDL_WINDOW_MINIMIZED ? stateRun : kbFocusRun)[pauseMode];
					if (Options::backgroundMute)
					{
						if (focused) setVolume(Options::soundVolume, Options::musicVolume, Options::uiVolume);
						else setVolume(0, 0, 0);
					}
					break;
				}
				case SDL_EVENT_RENDER_DEVICE_RESET:
					_screen->restoreTexture();
					break;
				case SDL_EVENT_WINDOW_RESIZED:
				{
					if (!_screen->acceptResize(_event.window)) break;
					int dX = 0, dY = 0;
					Screen::updateScale(Options::battlescapeScale, Options::baseXBattlescape, Options::baseYBattlescape, false);
					Screen::updateScale(Options::geoscapeScale, Options::baseXGeoscape, Options::baseYGeoscape, false);
					for (auto* state : _states)
					{
						state->resize(dX, dY);
					}
					_screen->resetDisplay(false);
					break;
				}
				case SDL_EVENT_MOUSE_MOTION:
					if (Options::oxceThrottleMouseMoveEvent > 0)
					{
						Uint32 last = SDL_GetTicks();
						if (0 == lastMouseMoveEvent)
						{
							lastMouseMoveEvent = last;
						}
						if (last - lastMouseMoveEvent < (Uint32)Options::oxceThrottleMouseMoveEvent)
						{
							xrel += _event.motion.xrel;
							yrel += _event.motion.yrel;
							continue;
						}
						lastMouseMoveEvent = 0;
						_event.motion.xrel += std::exchange(xrel, 0);
						_event.motion.yrel += std::exchange(yrel, 0);
					}
					FALLTHROUGH;
				case SDL_EVENT_MOUSE_BUTTON_DOWN:
				case SDL_EVENT_MOUSE_BUTTON_UP:
					// Skip mouse events if they're disabled
					if (!_mouseActive) continue;
					// re-gain focus on mouse-over or keypress.
					runningState = RUNNING;
					// Go on, feed the event to others
					FALLTHROUGH;
				default:
					Action action = Action(&_event, _screen->getXScale(), _screen->getYScale(), _screen->getCursorTopBlackBand(), _screen->getCursorLeftBlackBand());
					_screen->handle(&action);
					_cursor->handle(&action);
					_fpsCounter->handle(&action);
					if (_event.type == SDL_EVENT_KEY_DOWN && !_event.key.repeat)
					{
						// SDL may already have pumped the modifier release.
						const auto mods = _event.key.mod;
						// "ctrl-g" grab input
						if (_event.key.key == SDLK_G && (mods & SDL_KMOD_CTRL))
						{
							Options::captureMouse = (bool)(!Options::captureMouse);
							SDL_SetWindowMouseGrab(window, Options::captureMouse);
						}
						// "ctrl-n" notes UI
						else if (_event.key.key == SDLK_N && (mods & SDL_KMOD_CTRL) && !(mods & SDL_KMOD_ALT))
						{
							if (_save && !containsNotesState())
							{
								if (_save->getSavedBattle())
								{
									if (!_save->getSavedBattle()->isBattlescapeStateBusy())
									{
										pushState(new NotesState(OPT_BATTLESCAPE));
									}
								}
								else
								{
									pushState(new NotesState(OPT_GEOSCAPE));
								}
							}
						}
						else if (Options::debug)
						{
							if (_event.key.key == SDLK_T && (mods & SDL_KMOD_CTRL))
							{
								pushState(new TestState);
							}
							// "ctrl-u" debug UI
							else if (_event.key.key == SDLK_U && (mods & SDL_KMOD_CTRL))
							{
								Options::debugUi = !Options::debugUi;
								_states.back()->redrawText();
							}
						}
					}
					_states.back()->handle(&action);
					break;
			}
			if (!_init)
			{
				// States stack was changed, break the loop so new state
				// can be initialized before processing new events
				break;
			}
		}

		if (_quit) break;
		// App suspension takes priority over the focus-loss preference.
		// Keep pumping events until SDL permits drawing again.
		if (suspended)
		{
			SDL_Delay(100);
			continue;
		}

		// Process rendering
		if (runningState != PAUSED)
		{
			// Gamepads share the same handlers as mouse/keyboard, after physical events.
			if (_init) FirstPerson::controllerFrame(this, _states.back());
			if (!_init) continue; // initialize any newly opened controller keyboard/menu first
			// Process logic
			_states.back()->think();
			updateMouseCapture(_states.back()->wantsMouseCapture());
			if (Options::FPS > 0 && !(Options::useOpenGL && Options::vSyncForOpenGL))
			{
				// Update our FPS delay time based on the time of the last draw.
				int fps = SDL_GetWindowFlags(_screen->getWindow()) & SDL_WINDOW_INPUT_FOCUS ? Options::FPS : Options::FPSInactive;

				const auto elapsed = SDL_GetTicks() - _timeOfLastFrame;
				// Zero means uncapped. A long sleep must not overflow an int on resume.
				const auto interval = fps > 0 ? 1000u / fps : 0u;
				_timeUntilNextFrame = elapsed < interval ? int(interval - elapsed) : 0;
			}
			else
			{
				_timeUntilNextFrame = 0;
			}

			if (_init && _timeUntilNextFrame <= 0)
			{
				// make a note of when this frame update occurred.
				_timeOfLastFrame = SDL_GetTicks();
				_fpsCounter->addFrame(_timeOfLastFrame);
				_screen->clear();
				std::list<State*>::iterator i = _states.end();
				do
				{
					--i;
				}
				while (i != _states.begin() && !(*i)->isScreen());

				for (; i != _states.end(); ++i)
				{
					(*i)->blit();
				}
				_fpsCounter->blit(_screen->getSurface());
				_cursor->blit(_screen->getSurface());
				_screen->flip();
				frameDrawnIn = SDL_GetTicks() - _timeOfLastFrame;
			}
		}

		// Save on CPU
		switch (runningState)
		{
			case RUNNING:
				// OpenXcom3D: no rest after a frame that kept the CPU busy for 4 ms or more (the 3D view's): the CPU wasn't going
				// to 100% on nothing, and the rest's millisecond was a frame's 6% at 60 fps
				if (frameDrawnIn < 4) SDL_Delay(1); //Save CPU from going 100%
				break;
			case SLOWED: case PAUSED:
				SDL_Delay(100); break; //More slowing down.
		}
	}

	Options::save();
}

/**
 * Captures the mouse with SDL relative mode while
 * the top state wants it, e.g. for first-person mouse look, and gives it back with the
 * cursor where it was when it was captured (the first time: in the middle of the window) as
 * soon as another state is on top.
 *
 * Position the software cursor on release too. SDL reports the actual warp
 * on a later frame, after the cursor has already become visible.
 * @param capture Should the mouse be captured?
 */
void Game::updateMouseCapture(bool capture)
{
	if (capture == _mouseCaptured)
	{
		return;
	}
	if (capture) Input::mouseState(&_freeMouseX, &_freeMouseY);
	auto *window = _screen->getWindow();
	if (!SDL_SetWindowRelativeMouseMode(window, capture))
	{
		Log(LOG_WARNING) << "Relative mouse mode: " << SDL_GetError();
		return;
	}
	_mouseCaptured = capture;
	if (capture)
	{
		_cursor->setHidden(true);
		SDL_SetWindowMouseGrab(window, true);
	}
	else
	{
		SDL_SetWindowMouseGrab(window, Options::captureMouse);
		int width, height;
		if (SDL_GetWindowSize(window, &width, &height))
		{
			if (_freeMouseX < 0 || _freeMouseY < 0 || _freeMouseX >= width || _freeMouseY >= height)
			{
				_freeMouseX = width / 2;
				_freeMouseY = height / 2;
			}
			SDL_WarpMouseInWindow(window, _freeMouseX, _freeMouseY);
			SDL_Event placed;
			memset(&placed, 0, sizeof(placed));
			placed.type = SDL_EVENT_MOUSE_MOTION;
			placed.motion.x = _freeMouseX;
			placed.motion.y = _freeMouseY;
			Action placing = Action(&placed, _screen->getXScale(), _screen->getYScale(), _screen->getCursorTopBlackBand(), _screen->getCursorLeftBlackBand());
			_cursor->handle(&placing);
		}
		_cursor->setHidden(false);
		++_mouseReleases; // (the state that wanted it back skips the cursor's jump, see getMouseReleases)
	}
}

/**
 * Stops the state machine and the game is shut down.
 */
void Game::dispatchControllerEvent(SDL_Event &event)
{
	if (!_init || _states.empty() || !_mouseActive) return;
	Action action(&event, _screen->getXScale(), _screen->getYScale(), _screen->getCursorTopBlackBand(), _screen->getCursorLeftBlackBand());
	_cursor->handle(&action);
	_states.back()->handle(&action);
}

void Game::quit()
{
	// Hard-learned lesson: there's a billion+ situations, where this causes a corrupted save and subsequent crashes. It's not worth it!
#if 0
	// Always save ironman
	if (_save != 0 && _save->isIronman() && !_save->getName().empty())
	{
		std::string filename = CrossPlatform::sanitizeFilename(_save->getName()) + ".sav";
		_save->save(filename, _mod);
	}
#endif
	_quit = true;
}

/**
 * Changes the audio volume of the music and
 * sound effect channels.
 * @param sound Sound volume, from 0 to Audio::MaxVolume.
 * @param music Music volume, from 0 to Audio::MaxVolume.
 * @param ui UI volume, from 0 to Audio::MaxVolume.
 */
void Game::setVolume(int sound, int music, int ui)
{
	if (!Options::mute)
	{
		if (sound >= 0)
		{
			sound = volumeExponent(sound) * (double)Audio::MaxVolume;
			Audio::setVolume(-1, sound);
			if (_save && _save->getSavedBattle())
			{
				Audio::setVolume(3, sound * _save->getSavedBattle()->getAmbientVolume());
			}
			else
			{
				// channel 3: reserved for ambient sound effect.
				Audio::setVolume(3, sound / 2);
			}
			// channel 4: reserved for unit responses
			Audio::setVolume(4, sound);
		}
		if (music >= 0)
		{
			MIX_SetTrackGain(Audio::music(), volumeExponent(music));
		}
		if (ui >= 0)
		{
			ui = volumeExponent(ui) * (double)Audio::MaxVolume;
			Audio::setVolume(1, ui);
			Audio::setVolume(2, ui);
		}
	}
}

double Game::volumeExponent(int volume)
{
	return (exp(log(Game::VOLUME_GRADIENT + 1.0) * volume / (double)Audio::MaxVolume) -1.0 ) / Game::VOLUME_GRADIENT;
}

/**
 * Pops all the states currently in stack and pushes in the new state.
 * A shortcut for cleaning up all the old states when they're not necessary
 * like in one-way transitions.
 * @param state Pointer to the new state.
 */
void Game::setState(State *state)
{
	while (!_states.empty())
	{
		popState();
	}
	pushState(state);
	_init = false;
}

/**
 * Pushes a new state into the top of the stack and initializes it.
 * The new state will be used once the next game cycle starts.
 * @param state Pointer to the new state.
 */
void Game::pushState(State *state)
{
	Log(LOG_INFO) << "Open " << screenName(*state);
	_states.push_back(state);
	_init = false;
}

/**
 * Pops the last state from the top of the stack. Since states
 * can't actually be deleted mid-cycle, it's moved into a separate queue
 * which is cleared at the start of every cycle, so the transition
 * is seamless.
 */
void Game::popState()
{
	Log(LOG_INFO) << "Close " << screenName(*_states.back());
	_deleted.push_back(_states.back());
	_states.pop_back();
	_init = false;
}

/**
 * Sets a new saved game for the game to use.
 * @param save Pointer to the saved game.
 */
void Game::setSavedGame(SavedGame *save)
{
	delete _save;
	_save = save;
}

/**
 * Loads the mods specified in the game options.
 */
void Game::loadMods()
{
	Mod::resetGlobalStatics();
	delete _mod;
	_mod = new Mod();
	_mod->loadAll();
}

/**
 * Sets whether the mouse is activated.
 * If it is, mouse events are processed, otherwise
 * they are ignored and the cursor is hidden.
 * @param active Is mouse activated?
 */
void Game::setMouseActive(bool active)
{
	_mouseActive = active;
	_cursor->setVisible(active);
}

/**
 * Returns whether current state is *state
 * @param state The state to test against the stack state
 * @return Is state the current state?
 */
bool Game::isState(State *state) const
{
	return !_states.empty() && _states.back() == state;
}

/**
 * Returns whether a UfopaediaStartState is in the background.
 * @return Is there a UfopaediaStartState in the background?
 */
bool Game::containsUfopaediaStartState() const
{
	for (auto* state : _states)
	{
		auto* pedia = dynamic_cast<UfopaediaStartState*>(state);
		if (pedia)
		{
			return true;
		}
	}
	return false;
}

/**
 * Returns whether a NotesState is in the background.
 * @return Is there a NotesState in the background?
 */
bool Game::containsNotesState() const
{
	for (auto* state : _states)
	{
		auto* notes = dynamic_cast<NotesState*>(state);
		if (notes)
		{
			return true;
		}
	}
	return false;
}

/**
 * Returns the GeoscapeState from the background (if available).
 * @return Pointer to GeoscapeState, or nullptr if not available.
 */
GeoscapeState* Game::getGeoscapeState() const
{
	for (auto* state : _states)
	{
		auto* geoscape = dynamic_cast<GeoscapeState*>(state);
		if (geoscape)
		{
			return geoscape;
		}
	}
	return nullptr;
}

/**
 * Checks if the game is currently quitting.
 * @return whether the game is shutting down or not.
 */
bool Game::isQuitting() const
{
	return _quit;
}

/**
 * Loads the most appropriate languages
 * given current system and game options.
 */
void Game::loadLanguages()
{
	const std::string defaultLang = "en-US";
	std::string currentLang = defaultLang;

	// No language set, detect based on system
	if (Options::language.empty())
	{
		std::string locale = CrossPlatform::getLocale();
		std::string lang = locale.substr(0, locale.find_first_of('-'));
		// Try to load full locale
		if (Language::isSupported(locale) && FileMap::fileExists("Language/" + locale + ".yml"))
		{
			currentLang = locale;
		}
		else
		{
			// Try to load language locale
			if (Language::isSupported(lang) && FileMap::fileExists("Language/" + lang + ".yml"))
			{
				currentLang = lang;
			}
			// Give up, use default
			else
			{
				currentLang = defaultLang;
			}
		}
	}
	else
	{
		// Use options language
		if (FileMap::fileExists("Language/" + Options::language + ".yml"))
		{
			currentLang = Options::language;
		}
		// Language not found, use default
		else
		{
			currentLang = defaultLang;
		}
	}
	Options::language = currentLang;

	delete _lang;
	_lang = new Language();

	const std::string dirLanguage = "Language/";
	const std::string dirLanguageAndroid = "Language/Android/";
	const std::string dirLanguageOXCE = "Language/OXCE/";
	const std::string dirLanguageTechnical = "Language/Technical/";

	const std::string defaultLangYml = defaultLang + ".yml";
	const std::string currentLangYml = currentLang + ".yml";

	// get vertical VFS map slices for the four filenames,
	// then submit frecs in lockstep to the _lang->loadFile().

	auto slice = FileMap::getSlice(dirLanguage + defaultLangYml);
	auto sliceAndroid = FileMap::getSlice(dirLanguageAndroid + defaultLangYml);
	auto sliceOXCE = FileMap::getSlice(dirLanguageOXCE + defaultLangYml);
	auto sliceTechnical = FileMap::getSlice(dirLanguageTechnical + defaultLangYml);

	auto slice2 = FileMap::getSlice(dirLanguage + currentLangYml);
	auto sliceAndroid2 = FileMap::getSlice(dirLanguageAndroid + currentLangYml);
	auto sliceOXCE2 = FileMap::getSlice(dirLanguageOXCE + currentLangYml);
	auto sliceTechnical2 = FileMap::getSlice(dirLanguageTechnical + currentLangYml);

	bool twoLangs = currentLang != defaultLang;
	for (size_t i = 0; i < slice.size(); ++i) {
		if (slice[i]) { _lang->loadFile(slice[i]); }
		if (twoLangs && slice2[i]) { _lang->loadFile(slice2[i]); }
		if (sliceAndroid[i]) { _lang->loadFile(sliceAndroid[i]); }
		if (twoLangs && sliceAndroid2[i]) { _lang->loadFile(sliceAndroid2[i]); }
		if (sliceOXCE[i]) { _lang->loadFile(sliceOXCE[i]); }
		if (twoLangs && sliceOXCE2[i]) { _lang->loadFile(sliceOXCE2[i]); }
		if (sliceTechnical[i]) { _lang->loadFile(sliceTechnical[i]); }
		if (twoLangs && sliceTechnical2[i]) { _lang->loadFile(sliceTechnical2[i]); }
	}

	_lang->loadRule(_mod->getExtraStrings(), defaultLang);
	if (twoLangs)
		_lang->loadRule(_mod->getExtraStrings(), currentLang);
}

/**
 * Initializes the audio subsystem.
 */
void Game::initAudio()
{
	const int minChunk = Options::audioSampleRate / 11025 * 512;
	Options::audioChunkSize = std::max(minChunk, Options::audioChunkSize);
	if (!Audio::open(Options::audioSampleRate, Options::audioBitDepth, Options::audioChunkSize))
	{
		Log(LOG_ERROR) << SDL_GetError();
		Log(LOG_WARNING) << "Sound device failed, audio disabled.";
		Options::mute = true;
		return;
	}
	Log(LOG_INFO) << "SDL3_mixer initialized successfully.";
	Options::mute = false; // A reload can recover from a failed first open.
	setVolume(Options::soundVolume, Options::musicVolume, Options::uiVolume);
}

/**
 * Is CTRL pressed?
 */
bool Game::isCtrlPressed(bool considerTouchButtons) const
{
	if (considerTouchButtons && _ctrl)
	{
		return true;
	}
	return (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
}

/**
 * Is ALT pressed?
 */
bool Game::isAltPressed(bool considerTouchButtons) const
{
	if (considerTouchButtons && _alt)
	{
		return true;
	}
	return (SDL_GetModState() & SDL_KMOD_ALT) != 0;
}

/**
 * Is SHIFT pressed?
 */
bool Game::isShiftPressed(bool considerTouchButtons) const
{
	if (considerTouchButtons && _shift)
	{
		return true;
	}
	return (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
}

/**
 * Is LMB pressed?
 */
bool Game::isLeftClick(Action* action, bool considerTouchButtons) const
{
	if (considerTouchButtons)
	{
		return (action->getDetails()->button.button == SDL_BUTTON_LEFT) && !_rmb && !_mmb;
	}
	return (action->getDetails()->button.button == SDL_BUTTON_LEFT);
}

/**
 * Is RMB pressed?
 */
bool Game::isRightClick(Action* action, bool considerTouchButtons) const
{
	if (considerTouchButtons)
	{
		return (action->getDetails()->button.button == SDL_BUTTON_RIGHT) || ((action->getDetails()->button.button == SDL_BUTTON_LEFT) && _rmb);
	}
	return (action->getDetails()->button.button == SDL_BUTTON_RIGHT);
}

/**
 * Is MMB pressed?
 */
bool Game::isMiddleClick(Action* action, bool considerTouchButtons) const
{
	if (considerTouchButtons)
	{
		return (action->getDetails()->button.button == SDL_BUTTON_MIDDLE) || ((action->getDetails()->button.button == SDL_BUTTON_LEFT) && _mmb);
	}
	return (action->getDetails()->button.button == SDL_BUTTON_MIDDLE);
}

/**
 * Resets the touch button flags.
 */
void Game::resetTouchButtonFlags()
{
	_ctrl = false;
	_alt = false;
	_shift = false;
	_rmb = false;
	_mmb = false;
	_scrollStep = 1;
}

}
