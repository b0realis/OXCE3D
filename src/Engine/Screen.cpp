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
#include "Screen.h"
#include "../FirstPerson/FirstPersonApi.h" // OpenXcom3D: the 3D view at the display's size (see flip)
#include "../resource.h"
#include <algorithm>
#include <sstream>
#include <cmath>
#include <iomanip>
#include "../lodepng.h"
#include "Exception.h"
#include "Surface.h"
#include "Logger.h"
#include "Action.h"
#include "Options.h"
#include "CrossPlatform.h"
#include "FileMap.h"
#include "Zoom.h"
#include "Timer.h"
#include <cstring>
#include <vector>
#include <chrono> // OpenXcom3D: the flip's time (see flip)

namespace OpenXcom
{

const int Screen::ORIGINAL_WIDTH = 320;
const int Screen::ORIGINAL_HEIGHT = 200;

// OpenXcom3D #400. Keep this fixed for the lifetime of the video mode,
// even when the player changes the 3D renderer during a battle.
static bool unfilteredGL = false;
static bool fullColor = false;

Screen::Screen(const std::string &title) : _title(title)
{
	resetDisplay();
}

Screen::~Screen()
{
	closeWindow();
}

bool Screen::openWindow(int width, int height)
{
	FirstPerson::beforeWindowOpens(useOpenGL());
	SDL_WindowFlags flags = SDL_WINDOW_HIDDEN;
	if (Options::borderless) flags |= SDL_WINDOW_BORDERLESS;
	if (Options::allowResize) flags |= SDL_WINDOW_RESIZABLE;
	if (useOpenGL())
	{
		flags |= SDL_WINDOW_OPENGL;
		// SDL's renderer may have selected GLES for the previous window.
		// Restore desktop GL defaults for fixed-function drawing and sharing.
		SDL_GL_ResetAttributes();
	}

	_window.reset(SDL_CreateWindow(_title.c_str(), width, height, flags));
	if (!_window) return false;
	if (useOpenGL())
		_context.reset(SDL_GL_CreateContext(getWindow()));
	else
		_renderer.reset(SDL_CreateRenderer(getWindow(), nullptr));

	if (!_context && !_renderer)
	{
		Log(LOG_ERROR) << "Display setup failed: " << SDL_GetError();
		_window.reset();
		return false;
	}
	SDL_SetWindowMinimumSize(getWindow(), ORIGINAL_WIDTH, ORIGINAL_HEIGHT);
	CrossPlatform::setWindowIcon(getWindow(), IDI_ICON1, "openxcom.png");
	return true;
}

void Screen::closeWindow()
{
#ifndef __NO_OPENGL
	if (_context)
	{
		// All GL resources belong to this context, including the native 3D overlay.
		SDL_GL_MakeCurrent(getWindow(), _context.get());
		FirstPerson::releaseDisplay();
		glOutput.term();
		_context.reset();
	}
#endif
	_texture.reset();
	_screen.reset();
	_renderer.reset();
	_window.reset();
}

void Screen::configureWindow(int width, int height)
{
	SDL_Window *window = getWindow();
	const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
	const bool fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
	if (Options::fullscreen && (!fullscreen || width != _width || height != _height))
	{
		// SDL defaults to desktop fullscreen. Request exclusive mode only for
		// an exact, supported alternative. Never round a custom window size up.
		const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
		const SDL_DisplayMode *desktop = SDL_GetDesktopDisplayMode(display);
		SDL_DisplayMode mode{};
		const bool exclusive = desktop && (width != desktop->w || height != desktop->h)
			&& SDL_GetClosestFullscreenDisplayMode(display, width, height, 0, true, &mode)
			&& mode.w == width && mode.h == height;
		if (!SDL_SetWindowFullscreenMode(window, exclusive ? &mode : nullptr))
		{
			Log(LOG_WARNING) << "Display mode change failed: " << SDL_GetError();
			SDL_SetWindowFullscreenMode(window, nullptr);
		}
	}
	if (fullscreen != Options::fullscreen && !SDL_SetWindowFullscreen(window, Options::fullscreen))
	{
		Log(LOG_WARNING) << "Fullscreen change failed: " << SDL_GetError();
		Options::fullscreen = fullscreen;
	}
	if (!Options::fullscreen)
	{
		if (bool(flags & SDL_WINDOW_BORDERLESS) != Options::borderless)
			SDL_SetWindowBordered(window, !Options::borderless);
		if (bool(flags & SDL_WINDOW_RESIZABLE) != Options::allowResize)
			SDL_SetWindowResizable(window, Options::allowResize);

		// On Alt+Enter let SDL restore the previous windowed size.
		int w, h;
		if ((!fullscreen || width != _width || height != _height)
			&& SDL_GetWindowSize(window, &w, &h) && (w != width || h != height))
			SDL_SetWindowSize(window, width, height);
		if (Options::rootWindowedMode)
			SDL_SetWindowPosition(window, Options::windowedModePositionX, Options::windowedModePositionY);
		else if (Options::borderless && !Options::allowResize)
			SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
	}

	if (flags & SDL_WINDOW_HIDDEN) SDL_ShowWindow(window);
	SDL_SyncWindow(window);
	SDL_SetWindowMouseGrab(window, Options::captureMouse);
}

SDL_Surface *Screen::getSurface()
{
	return _surface.get();
}

/**
 * Handles screen key shortcuts.
 * @param action Pointer to an action.
 */
void Screen::handle(Action *action)
{
	if (action->getDetails()->type != SDL_EVENT_KEY_DOWN || action->getDetails()->key.repeat) return;
	if (Options::debug)
	{
		if (action->getDetails()->key.key == SDLK_F8 && (action->getDetails()->key.mod & SDL_KMOD_ALT) != 0)
		{
			switch(Timer::gameSlowSpeed)
			{
				case 1: Timer::gameSlowSpeed = 5; break;
				case 5: Timer::gameSlowSpeed = 15; break;
				default: Timer::gameSlowSpeed = 1; break;
			}
		}
	}

	if (action->getDetails()->key.key == SDLK_RETURN && (action->getDetails()->key.mod & SDL_KMOD_ALT) != 0)
	{
		Options::fullscreen = !Options::fullscreen;
		resetDisplay();
	}
	else if (action->getDetails()->key.key == Options::keyScreenshot)
	{
		std::ostringstream ss;
		int i = 0;
		do
		{
			ss.str("");
			ss << Options::getMasterUserFolder() << "screen" << std::setfill('0') << std::setw(3) << i << ".png";
			i++;
		}
		while (CrossPlatform::fileExists(ss.str()));
		screenshot(ss.str());
		return;
	}
}


/**
 * Renders the buffer's contents onto the screen, applying
 * any necessary filters or conversions in the process.
 * If the scaling factor is bigger than 1, the entire contents
 * of the buffer are resized by that factor (eg. 2 = doubled)
 * before being put on screen.
 */
void Screen::flip()
{
	// OpenXcom3D: the flip's own time, for the frame's timing log (see FirstPerson::noteFlipTime).
	struct FlipTimer
	{
		std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
		~FlipTimer() { FirstPerson::noteFlipTime(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count()); }
	} flipTimer;

	int x, y, w, h;
	getPictureArea(x, y, w, h);
#ifndef __NO_OPENGL
	if (_context)
	{
		// Distort the combined HUD and world just once for curved shaders.
		const bool curved = glOutput.glprogram && FirstPerson::filterComposedView() && w > 0 && h > 0;
		glOutput.refresh(_surface.get(), !curved && glOutput.linear, _baseWidth, _baseHeight, _width, _height,
			_topBlackBand, _bottomBlackBand, _leftBlackBand, _rightBlackBand, curved ? OpenGL::Pass::Unfiltered : OpenGL::Pass::Normal);
		FirstPerson::presentAtFlipOpenGl(_surface.get(), x, y, w, h, _height);
		if (curved) glOutput.refresh(_surface.get(), glOutput.linear, w, h, _width, _height,
			y, _height - y - h, x, _width - x - w, OpenGL::Pass::Composed);
		FirstPerson::grabAtFlipOpenGl(_width, _height);
		if (!SDL_GL_SwapWindow(getWindow())) throw Exception(SDL_GetError());
		return;
	}
#endif

	if (_surface->format == SDL_PIXELFORMAT_XRGB8888 && !use32bitScaler())
		FirstPerson::flipFullColor(_surface.get(), _screen.get(), x, y, w, h);
	else
		Zoom::flipWithZoom(_surface.get(), _screen.get(), x, y, w, h);

	FirstPerson::presentAtFlip(_screen.get(), x, y, w, h);
	if (!SDL_UpdateTexture(_texture.get(), nullptr, _screen->pixels, _screen->pitch)
		|| !SDL_RenderTexture(_renderer.get(), _texture.get(), nullptr, nullptr)
		|| !SDL_RenderPresent(_renderer.get()))
		throw Exception(SDL_GetError());
}

/**
 * OpenXcom3D: where on the display the game's picture is shown: the display without its black bands.
 */
void Screen::getPictureArea(int &x, int &y, int &width, int &height) const
{
	x = std::max(0, _leftBlackBand);
	y = std::max(0, _topBlackBand);
	width = _width - x - std::max(0, _rightBlackBand);
	height = _height - y - std::max(0, _bottomBlackBand);
}

/**
 * Clears all the contents out of the internal buffer.
 */
void Screen::clear()
{
	Surface::CleanSdlSurface(_surface.get());
}

/**
 * The canvas, software frame and SDL3 texture share one versioned palette.
 * Palette updates reach the display with the next frame, never mid-frame.
 */
void Screen::setPalette(const SDL_Color *colors, int firstcolor, int ncolors, bool)
{
	if (!colors || firstcolor < 0 || firstcolor >= 256 || ncolors <= 0 || ncolors > 256 - firstcolor) return;
	std::memmove(_palette + firstcolor, colors, sizeof(SDL_Color) * ncolors);
	for (int i = firstcolor; i < firstcolor + ncolors; ++i) _palette[i].a = SDL_ALPHA_OPAQUE;
	if (_surface->format == SDL_PIXELFORMAT_INDEX8)
		SDL_SetPaletteColors(SDL_GetSurfacePalette(_surface.get()), _palette + firstcolor, firstcolor, ncolors);
}

SDL_Color *Screen::getPalette() const
{
	return const_cast<SDL_Color *>(_palette);
}

/**
 * Returns the width of the screen.
 * @return Width in pixels.
 */
int Screen::getWidth() const
{
	return _width;
}

/**
 * Returns the height of the screen.
 * @return Height in pixels
 */
int Screen::getHeight() const
{
	return _height;
}

bool Screen::fullColorDisplay()
{
	return fullColor;
}

void Screen::prepareBuffers()
{
	// Record the actual mode. Renderer options can change before the next reset.
	fullColor = useOpenGL() || use32bitScaler() || FirstPerson::wantsFullColorDisplay();
	const SDL_PixelFormat format = fullColor ? SDL_PIXELFORMAT_XRGB8888 : SDL_PIXELFORMAT_INDEX8;
	if (!_surface || _surface->w != _baseWidth || _surface->h != _baseHeight || _surface->format != format)
	{
		std::tie(_buffer, _surface) = format == SDL_PIXELFORMAT_INDEX8
			? Surface::NewPair8Bit(_baseWidth, _baseHeight) : Surface::NewPair32Bit(_baseWidth, _baseHeight);
		SDL_SetSurfaceColorKey(_surface.get(), false, 0);
		setPalette(_palette);
	}
	clear();
	if (_context) return;

	// Retain the software frame across flips for native 3D composition and screenshots.
	if (!_screen || _screen->w != _width || _screen->h != _height || _screen->format != format)
	{
		_screen.reset(SDL_CreateSurface(_width, _height, format));
		if (!_screen) throw Exception(SDL_GetError());
		_texture.reset();
	}
	restoreTexture(false);
	SDL_FillSurfaceRect(_screen.get(), nullptr, 0);
}

void Screen::restoreTexture(bool lost)
{
	if (!_renderer) return;
	if (lost || !_texture)
	{
		_texture.reset(SDL_CreateTexture(_renderer.get(), _screen->format, SDL_TEXTUREACCESS_STREAMING, _width, _height));
		if (!_texture) throw Exception(SDL_GetError());
		SDL_SetTextureScaleMode(_texture.get(), SDL_SCALEMODE_NEAREST);
		SDL_SetTextureBlendMode(_texture.get(), SDL_BLENDMODE_NONE);
	}
	if (_screen->format == SDL_PIXELFORMAT_INDEX8)
	{
		SDL_Palette *palette = SDL_GetSurfacePalette(_surface.get());
		if (!palette || !SDL_SetSurfacePalette(_screen.get(), palette) || !SDL_SetTexturePalette(_texture.get(), palette))
			throw Exception(SDL_GetError());
	}
}

bool Screen::acceptResize(const SDL_WindowEvent &event)
{
	int w, h;
	// Dragging queues intermediate sizes. Applying one back to the window
	// generates another event and can keep a movie's polling loop busy forever.
	if (!Options::allowResize || event.windowID != SDL_GetWindowID(getWindow()) ||
		!SDL_GetWindowSize(getWindow(), &w, &h) || w != event.data1 || h != event.data2 ||
		w < ORIGINAL_WIDTH || h < ORIGINAL_HEIGHT || (w == _width && h == _height))
		return false;
	Options::newDisplayWidth = Options::displayWidth = w;
	Options::newDisplayHeight = Options::displayHeight = h;
	return true;
}

void Screen::resetDisplay(bool resetVideo, bool noShaders)
{
	static bool glUnavailable = false;
	unfilteredGL = !glUnavailable && FirstPerson::beforeDisplay();
	int width = std::max(ORIGINAL_WIDTH, Options::displayWidth);
	int height = std::max(ORIGINAL_HEIGHT, Options::displayHeight);

	// Keep the window (and stream capture) alive across normal resolution,
	// palette and filter changes. Only changing presentation backend needs a new one.
	const bool replace = !_window || bool(_context) != useOpenGL();
	const bool resumeInput = replace && _window && SDL_TextInputActive(getWindow());
	const bool resumeLook = replace && _window && SDL_GetWindowRelativeMouseMode(getWindow());
	if (replace)
	{
		// Shared textures and fences belong to the old window's share group.
		if (_window) FirstPerson::resetWindowGpu();
		closeWindow();
		if (!openWindow(width, height) && !(FirstPerson::windowWouldNotOpen() && openWindow(width, height)))
		{
			Log(LOG_ERROR) << "Could not open display: " << SDL_GetError();
			width = 640;
			height = 400;
			if (!openWindow(width, height))
			{
				if (!useOpenGL()) throw Exception(SDL_GetError());
				glUnavailable = true;
				Options::useOpenGL = unfilteredGL = false;
				Log(LOG_WARNING) << "OpenGL unavailable, switching to software output";
				if (!openWindow(width, height)) throw Exception(SDL_GetError());
			}
		}
	}
	if (replace || resetVideo) configureWindow(width, height);
	if (resumeInput) SDL_StartTextInput(getWindow());
	if (resumeLook) SDL_SetWindowRelativeMouseMode(getWindow(), true);
	const int oldWidth = _width, oldHeight = _height;
	if (!SDL_GetWindowSize(getWindow(), &_width, &_height)) throw Exception(SDL_GetError());
	if (!replace && (oldWidth != _width || oldHeight != _height)) FirstPerson::resizeDisplay();

	_baseWidth = Options::baseXResolution;
	_baseHeight = Options::baseYResolution;
	Options::displayWidth = getWidth();
	Options::displayHeight = getHeight();
	prepareBuffers();
	if (replace)
	{
		Log(LOG_INFO) << "Display set to " << _width << "x" << _height << " (" << (_context ? "OpenGL" : SDL_GetRendererName(_renderer.get())) << ").";
	}
	_scaleX = getWidth() / (double)_baseWidth;
	_scaleY = getHeight() / (double)_baseHeight;

	double pixelRatioY = 1.0;
	if (Options::nonSquarePixelRatio && !Options::allowResize)
	{
		pixelRatioY = 1.2;
	}
	bool cursorInBlackBands;
	if (!Options::keepAspectRatio)
	{
		cursorInBlackBands = false;
	}
	else if (Options::fullscreen)
	{
		cursorInBlackBands = Options::cursorInBlackBandsInFullscreen;
	}
	else if (!Options::borderless)
	{
		cursorInBlackBands = Options::cursorInBlackBandsInWindow;
	}
	else
	{
		cursorInBlackBands = Options::cursorInBlackBandsInBorderlessWindow;
	}

	_topBlackBand = _bottomBlackBand = _leftBlackBand = _rightBlackBand = 0;
	if (Options::keepAspectRatio && _scaleX > _scaleY)
	{
		const int w = (int)floor(_scaleY * _baseWidth);
		_leftBlackBand = (_width - w) / 2;
		_rightBlackBand = _width - w - _leftBlackBand;
	}
	else if (Options::keepAspectRatio && _scaleY > _scaleX)
	{
		const int h = std::min(_height, (int)floor(_scaleX * _baseHeight * pixelRatioY));
		_topBlackBand = (_height - h) / 2;
		_bottomBlackBand = _height - h - _topBlackBand;
	}

	// Hit-test the actual destination rectangle, including pixel-aspect
	// correction and odd-size rounding. A confined cursor spans the full window.
	_cursorLeftBlackBand = cursorInBlackBands ? _leftBlackBand : 0;
	_cursorTopBlackBand = cursorInBlackBands ? _topBlackBand : 0;
	if (cursorInBlackBands)
	{
		_scaleX = double(_width - _leftBlackBand - _rightBlackBand) / _baseWidth;
		_scaleY = double(_height - _topBlackBand - _bottomBlackBand) / _baseHeight;
	}

	if (useOpenGL())
	{
#ifndef __NO_OPENGL
		OpenGL::checkErrors = Options::checkOpenGLErrors;
		glOutput.init(_baseWidth, _baseHeight);
		glOutput.linear = !unfilteredGL && Options::useOpenGLSmoothing; // setting from shader file will override this, though
		// init() creates an empty program. Drop it even when the saved
		// shader is missing, otherwise the first flip uses an unlinked program.
		if (unfilteredGL || noShaders || !FileMap::fileExists(Options::useOpenGLShader))
			glOutput.set_shader(nullptr);
		else if (!glOutput.set_shader(Options::useOpenGLShader.c_str()))
			Options::useOpenGLShader.clear();
		glOutput.setVSync(!unfilteredGL && Options::vSyncForOpenGL);
#endif
	}
}

/**
 * Returns the screen's X scale.
 * @return Scale factor.
 */
double Screen::getXScale() const
{
	return _scaleX;
}

/**
 * Returns the screen's Y scale.
 * @return Scale factor.
 */
double Screen::getYScale() const
{
	return _scaleY;
}

/**
 * Returns the screen's top black forbidden to cursor band's height.
 * @return Height in pixel.
 */
int Screen::getCursorTopBlackBand() const
{
	return _cursorTopBlackBand;
}

/**
 * Returns the screen's left black forbidden to cursor band's width.
 * @return Width in pixel.
 */
int Screen::getCursorLeftBlackBand() const
{
	return _cursorLeftBlackBand;
}

/**
 * Saves a screenshot of the screen's contents.
 * @param filename Filename of the PNG file.
 */
void Screen::screenshot(const std::string &filename) const
{
	std::vector<unsigned char> out;
	unsigned error;
	if (_surface->format == SDL_PIXELFORMAT_INDEX8 && Options::oxceRawScreenShots)
	{
		lodepng::State state;
		for (const SDL_Color &color : _palette)
		{
			lodepng_palette_add(&state.info_png.color, color.r, color.g, color.b, 255);
			lodepng_palette_add(&state.info_raw, color.r, color.g, color.b, 255);
		}
		state.info_png.color.colortype = state.info_raw.colortype = LCT_PALETTE;
		state.info_png.color.bitdepth = state.info_raw.bitdepth = 8;
		state.encoder.auto_convert = 0;
		// The engine aligns rows, but PNG expects contiguous pixel data.
		std::vector<unsigned char> pixels(size_t(_surface->w) * _surface->h);
		for (int y = 0; y < _surface->h; ++y)
			std::memcpy(pixels.data() + y * _surface->w, static_cast<Uint8 *>(_surface->pixels) + y * _surface->pitch, _surface->w);
		error = lodepng::encode(out, pixels.data(), _surface->w, _surface->h, state);
	}
	else
	{
		const int pitch = _width * 3;
		std::vector<unsigned char> pixels(size_t(pitch) * _height);
#ifndef __NO_OPENGL
		if (_context)
		{
			GLint alignment, buffer;
			glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
			glGetIntegerv(GL_READ_BUFFER, &buffer);
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glReadBuffer(GL_FRONT);
			glReadPixels(0, 0, _width, _height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
			glReadBuffer(buffer);
			glPixelStorei(GL_PACK_ALIGNMENT, alignment);
			glErrorCheck();
			for (int y = 0; y < _height / 2; ++y)
				std::swap_ranges(pixels.begin() + y * pitch, pixels.begin() + (y + 1) * pitch,
					pixels.begin() + (_height - 1 - y) * pitch);
		}
		else
#endif
		{
			Surface::UniqueSurfacePtr rgb(SDL_CreateSurfaceFrom(_width, _height, SDL_PIXELFORMAT_RGB24, pixels.data(), pitch));
			if (!rgb || !SDL_BlitSurface(_screen.get(), nullptr, rgb.get(), nullptr))
			{
				Log(LOG_ERROR) << "Screenshot conversion failed: " << SDL_GetError();
				return;
			}
		}
		error = lodepng::encode(out, pixels.data(), _width, _height, LCT_RGB);
	}

	if (error)
	{
		Log(LOG_ERROR) << "Saving to PNG failed: " << lodepng_error_text(error);
		return;
	}
	CrossPlatform::writeFile(filename, out);
}

/**
 * Check whether a 32bpp scaler has been selected.
 * @return if it is enabled with a compatible resolution.
 */
bool Screen::use32bitScaler()
{
	int w = Options::displayWidth;
	int h = Options::displayHeight;
	int baseW = Options::baseXResolution;
	int baseH = Options::baseYResolution;
	int maxScale = 0;

	if (Options::useHQXFilter)
	{
		maxScale = 4;
	}
	else if (Options::useXBRZFilter)
	{
		maxScale = 6;
	}

	for (int i = 2; i <= maxScale; i++)
	{
		if (w == baseW * i && h == baseH * i)
		{
			return true;
		}
	}
	return false;
}

/**
 * Check if OpenGL is enabled.
 * @return if it is enabled.
 */
bool Screen::useOpenGL()
{
#ifdef __NO_OPENGL
	return false;
#else
	return Options::useOpenGL || unfilteredGL;
#endif
}

/**
 * Gets the Horizontal offset from the mid-point of the screen, in pixels.
 * @return the horizontal offset.
 */
int Screen::getDX() const
{
	return (_baseWidth - ORIGINAL_WIDTH) / 2;
}

/**
 * Gets the Vertical offset from the mid-point of the screen, in pixels.
 * @return the vertical offset.
 */
int Screen::getDY() const
{
	return (_baseHeight - ORIGINAL_HEIGHT) / 2;
}

/**
 * Changes a given scale, and if necessary, switch the current base resolution.
 * @param type the new scale level.
 * @param width reference to which x scale to adjust.
 * @param height reference to which y scale to adjust.
 * @param change should we change the current scale.
 */
void Screen::updateScale(int type, int &width, int &height, bool change)
{
	double pixelRatioY = 1.0;

	if (Options::nonSquarePixelRatio)
	{
		pixelRatioY = 1.2;
	}

	switch (type)
	{
	case SCALE_15X:
		width = Screen::ORIGINAL_WIDTH * 1.5;
		height = Screen::ORIGINAL_HEIGHT * 1.5;
		break;
	case SCALE_2X:
		width = Screen::ORIGINAL_WIDTH * 2;
		height = Screen::ORIGINAL_HEIGHT * 2;
		break;
	case SCALE_SCREEN_DIV_10:
		width = Options::displayWidth / 10.0;
		height = Options::displayHeight / pixelRatioY / 10.0;
		break;
	case SCALE_SCREEN_DIV_8:
		width = Options::displayWidth / 8.0;
		height = Options::displayHeight / pixelRatioY / 8.0;
		break;
	case SCALE_SCREEN_DIV_6:
		width = Options::displayWidth / 6.0;
		height = Options::displayHeight / pixelRatioY / 6.0;
		break;
	case SCALE_SCREEN_DIV_5:
		width = Options::displayWidth / 5.0;
		height = Options::displayHeight / pixelRatioY / 5.0;
		break;
	case SCALE_SCREEN_DIV_4:
		width = Options::displayWidth / 4.0;
		height = Options::displayHeight / pixelRatioY / 4.0;
		break;
	case SCALE_SCREEN_DIV_3:
		width = Options::displayWidth / 3.0;
		height = Options::displayHeight / pixelRatioY / 3.0;
		break;
	case SCALE_SCREEN_DIV_2:
		width = Options::displayWidth / 2.0;
		height = Options::displayHeight / pixelRatioY  / 2.0;
		break;
	case SCALE_SCREEN:
		width = Options::displayWidth;
		height = Options::displayHeight / pixelRatioY;
		break;
	case SCALE_ORIGINAL:
	default:
		width = Screen::ORIGINAL_WIDTH;
		height = Screen::ORIGINAL_HEIGHT;
		break;
	}

	// don't go under minimum resolution... it's bad, mmkay?
	width = std::max(width, Screen::ORIGINAL_WIDTH);
	height = std::max(height, Screen::ORIGINAL_HEIGHT);

	if (change && (Options::baseXResolution != width || Options::baseYResolution != height))
	{
		Options::baseXResolution = width;
		Options::baseYResolution = height;
	}
}

}
