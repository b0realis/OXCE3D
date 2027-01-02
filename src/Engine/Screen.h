#pragma once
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
#include <SDL3/SDL.h>
#include <memory>
#include <string>
#include "OpenGL.h"
#include "Surface.h"

namespace OpenXcom
{

class Surface;
class Action;

/**
 * Owns the window and game canvas. Software output scales into a
 * display-sized surface, while OpenGL uploads the canvas directly.
 */
class Screen
{
private:
	std::string _title;
	std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> _window{nullptr, SDL_DestroyWindow};
	std::unique_ptr<SDL_GLContextState, decltype(&SDL_GL_DestroyContext)> _context{nullptr, SDL_GL_DestroyContext};
	std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> _renderer{nullptr, SDL_DestroyRenderer};
	std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> _texture{nullptr, SDL_DestroyTexture};
	Surface::UniqueSurfacePtr _screen;
	int _width = 0, _height = 0;
	int _baseWidth, _baseHeight;
	double _scaleX, _scaleY;
	int _topBlackBand, _bottomBlackBand, _leftBlackBand, _rightBlackBand, _cursorTopBlackBand, _cursorLeftBlackBand;
	SDL_Color _palette[256] = {};
#ifndef __NO_OPENGL
	OpenGL glOutput;
#endif
	Surface::UniqueBufferPtr _buffer;
	Surface::UniqueSurfacePtr _surface;
	bool openWindow(int width, int height);
	void closeWindow();
	void configureWindow(int width, int height);
	void prepareBuffers();
public:
	static const int ORIGINAL_WIDTH;
	static const int ORIGINAL_HEIGHT;

	/// Creates a new display screen.
	explicit Screen(const std::string &title = "OpenXcom3D");
	/// Cleans up the display screen.
	~Screen();
	SDL_Window *getWindow() const { return _window.get(); }
	/// Final software frame, or null when rendering directly to OpenGL.
	SDL_Surface *getDisplaySurface() const { return _screen.get(); }
	static bool fullColorDisplay();
	/// OpenXcom3D: where on the display the game's picture is shown (inside any black bands), in display pixels.
	void getPictureArea(int &x, int &y, int &width, int &height) const;
	int getDX() const;
	/// Get vertical offset.
	int getDY() const;
	/// Gets the internal buffer.
	SDL_Surface *getSurface();
	/// Handles keyboard events.
	void handle(Action *action);
	/// Renders the screen onto the game window.
	void flip();
	/// Clears the screen.
	void clear();
	/// Sets the screen's 8bpp palette.
	void setPalette(const SDL_Color *colors, int firstcolor = 0, int ncolors = 256, bool immediately = false);
	/// Gets the screen's 8bpp palette.
	SDL_Color *getPalette() const;
	/// Gets the screen's width.
	int getWidth() const;
	/// Gets the screen's height.
	int getHeight() const;
	/// Resets the screen display.
	void resetDisplay(bool resetVideo = true, bool noShaders = false);
	/// Accept only the current window's latest live resize, including during movies.
	bool acceptResize(const SDL_WindowEvent &event);
	/// Rebuild SDL's streaming texture after a graphics device reset.
	void restoreTexture(bool lost = true);
	/// Gets the screen's X scale.
	double getXScale() const;
	/// Gets the screen's Y scale.
	double getYScale() const;
	/// Gets the screen's top black forbidden to cursor band's height.
	int getCursorTopBlackBand() const;
	/// Gets the screen's left black forbidden to cursor band's width.
	int getCursorLeftBlackBand() const;
	/// Takes a screenshot.
	void screenshot(const std::string &filename) const;
	/// Checks whether a 32bit scaler is requested and works for the selected resolution
	static bool use32bitScaler();
	/// Checks whether OpenGL output is requested
	static bool useOpenGL();
	/// update the game scale as required.
	static void updateScale(int type, int &width, int &height, bool change);
};

}
