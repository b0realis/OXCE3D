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

#include "FpsCounter.h"
#include <cstdio>
#include <cstring>
#include <algorithm>
#include "../Engine/Action.h"
#include "../Engine/Options.h"
#include "NumberText.h"

namespace OpenXcom
{

/**
 * Creates a FPS counter of the specified size.
 * @param width Width in pixels.
 * @param height Height in pixels.
 * @param x X position in pixels.
 * @param y Y position in pixels.
 */
FpsCounter::FpsCounter(int width, int height, int x, int y) : Surface(width, height, x, y), _frames(-1)
{
	_visible = Options::fpsCounter;

	_text = new NumberText(width, height, x, y);
}

/**
 * Deletes FPS counter content.
 */
FpsCounter::~FpsCounter()
{
	delete _text;
}

/**
 * Replaces a certain amount of colors in the FPS counter palette.
 * @param colors Pointer to the set of colors.
 * @param firstcolor Offset of the first color to replace.
 * @param ncolors Amount of colors to replace.
 */
void FpsCounter::setPalette(const SDL_Color *colors, int firstcolor, int ncolors)
{
	Surface::setPalette(colors, firstcolor, ncolors);
	_text->setPalette(colors, firstcolor, ncolors);
	_line.setPalette(colors, firstcolor, ncolors);
	// Avoid transparent index zero and keep contrast across the UFO, TFTD and mod palettes.
	const SDL_Color *palette = getPalette();
	auto light = [palette](int i) { return palette[i].r * 3 + palette[i].g * 6 + palette[i].b; };
	_ink = _shadow = 1;
	for (int i = 2; i < 256; ++i)
	{
		if (light(i) > light(_ink)) _ink = i;
		if (light(i) < light(_shadow)) _shadow = i;
	}
	_dirty = true;
}

/**
 * Sets the text color of the counter.
 * @param color The color to set.
 */
void FpsCounter::setColor(Uint8 color)
{
	_text->setColor(color);
}

/**
 * Shows / hides the FPS counter.
 * @param action Pointer to an action.
 */
void FpsCounter::handle(Action *action)
{
	if (action->getDetails()->type == SDL_KEYDOWN && action->getDetails()->key.keysym.sym == Options::keyFps)
	{
		// Off -> original counter -> performance details -> off.
		_detailed = _visible && !_detailed;
		_visible = !_visible || _detailed;
		_dirty = true;
		Options::fpsCounter = _visible;
	}
}

/**
 * Draws the FPS counter.
 */
void FpsCounter::draw()
{
	Surface::draw();
	_text->blit(this->getSurface());
}

void FpsCounter::addFrame(Uint32 now)
{
	_hasView = false;
	if (_frames < 0)
	{
		// Loading or a suspended window has no preceding game frame.
		_sampleStart = _lastFrame = now;
		_frames = 0;
		_longest = 0;
		return;
	}

	// Attribute a long frame to the same window as its average, including
	// when it spans the sampling boundary. Unsigned subtraction tolerates tick wrap.
	_longest = std::max(_longest, Uint32(now - _lastFrame));
	_lastFrame = now;
	++_frames;
	const Uint32 elapsed = now - _sampleStart;
	if (elapsed < (_ms > 0 ? 1000u : 250u)) return;

	_fps = int(_frames * 1000.0 / elapsed + 0.5);
	_ms = double(elapsed) / _frames;
	_peakMs = _longest;
	_text->setValue(_fps);
	_dirty = _redraw = true;
	_sampleStart = now;
	_frames = 0;
	_longest = 0;
}

// Only the primary view reports its work. A helmet camera must not replace the map's figures.
void FpsCounter::setView(const char *renderer, int width, int height, int scale, int y)
{
	_hasView = true;
	// Opening a corner window moves the line without changing the reading.
	_line.setX(2);
	_line.setY(y);
	if (renderer == _renderer && width == _width && height == _height && scale == _scale) return;
	_renderer = renderer;
	_width = width;
	_height = height;
	_scale = scale;
	_dirty = true;
}

// Match the compact counter's five-pixel digits. This overlay must also
// work during startup, before a mod's fonts have loaded.
static void drawReading(Surface &line, const char *text, Uint8 ink, Uint8 shadow)
{
	static constexpr char alphabet[] = "0123456789FPSmsGUCDx%.<IRETABKMX";
	static constexpr Uint8 glyph[][5] = {
		{7,5,5,5,7}, {2,6,2,2,7}, {7,1,7,4,7}, {7,1,7,1,7}, {5,5,7,1,1},
		{7,4,7,1,7}, {7,4,7,5,7}, {7,1,1,1,1}, {7,5,7,5,7}, {7,5,7,1,7},
		{7,4,6,4,4}, {6,5,6,4,4}, {7,4,7,1,7}, {0,0,7,7,5}, {0,3,4,2,6},
		{7,4,5,5,7}, {5,5,5,5,7}, {7,4,4,4,7}, {6,5,5,5,6}, {0,5,2,5,0},
		{5,1,2,4,5}, {0,0,0,0,2}, {1,2,4,2,1},
		{7,2,2,2,7}, {6,5,6,5,5}, {7,4,6,4,7}, {7,2,2,2,2},
		{2,5,7,5,5}, {6,5,6,5,6}, {5,5,6,5,5}, {5,7,7,5,5}, {5,5,2,5,5}
	};
	static_assert(sizeof(glyph) / sizeof(*glyph) == sizeof(alphabet) - 1, "Missing FPS glyph");
	line.draw();
	int x = 0;
	for (; *text && x + 4 <= line.getWidth(); ++text)
	{
		const char *at = std::strchr(alphabet, *text);
		if (!at) { x += 3; continue; }
		const auto &rows = glyph[at - alphabet];
		for (int y = 0; y < 5; ++y)
			for (int dx = 0; dx < 3; ++dx)
				if (rows[y] & (4 >> dx))
				{
					line.setPixel(x + dx + 1, y + 1, shadow);
					line.setPixel(x + dx, y, ink);
				}
		x += 4;
	}
}

void FpsCounter::blit(SDL_Surface *surface)
{
	if (!_visible || _hidden) return;
	if (!_detailed)
	{
		if (_ms > 0) Surface::blit(surface);
		return;
	}
	if (!_hasView) setView("2D", surface->w, surface->h, 100);
	if (_dirty)
	{
		char timing[56] = {};
		if (_ms > 0)
		{
			if (_fps) std::snprintf(timing, sizeof(timing), "%d FPS  %.1f ms  MAX %u ms  ", _fps, _ms, unsigned(_peakMs));
			else std::snprintf(timing, sizeof(timing), "<1 FPS  %.1f ms  MAX %u ms  ", _ms, unsigned(_peakMs));
		}
		char text[96];
		std::snprintf(text, sizeof(text), "%s%s  %dx%d  %d%%", timing, _renderer.c_str(), _width, _height, _scale);
		drawReading(_line, text, _ink, _shadow);
		_dirty = false;
	}
	_line.blit(surface);
}

}
