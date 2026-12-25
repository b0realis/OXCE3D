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
#include "../Engine/Surface.h"
#include <string>

namespace OpenXcom
{

class NumberText;
class Action;

/**
 * Counts the amount of frames each second
 * and displays them in a NumberText surface.
 */
class FpsCounter : public Surface
{
private:
	NumberText *_text;
	Uint32 _sampleStart = 0, _lastFrame = 0;
	Uint32 _longest = 0, _peakMs = 0;
	int _frames;
	// Detailed mode is transient. Existing fpsCounter profiles still start with the small counter.
	Surface _line{268, 6};
	bool _detailed = false, _dirty = true, _hasView = false;
	int _fps = 0, _width = 0, _height = 0, _scale = 0;
	double _ms = 0.0;
	std::string _renderer;
	Uint8 _ink = 1, _shadow = 1;
public:
	/// Creates a new FPS counter linked to a game.
	FpsCounter(int width, int height, int x, int y);
	/// Cleans up all the FPS counter resources.
	~FpsCounter();
	/// Sets the FPS counter's palette.
	void setPalette(const SDL_Color *colors, int firstcolor = 0, int ncolors = 256) override;
	/// Sets the FpsCounter's color.
	void setColor(Uint8 color) override;
	/// Handles keyboard events.
	void handle(Action *action);
	/// Draws the FPS counter.
	void draw() override;
	/// Sample complete frame intervals, including presentation and the frame cap.
	void addFrame(Uint32 now = SDL_GetTicks());
	void resetSample() { _frames = -1; }
	void blit(SDL_Surface *surface) override;
	bool detailed() const { return _visible && _detailed; }
	int detailHeight() const { return _line.getHeight(); }
	void setView(const char *renderer, int width, int height, int scale, int y = 2);
};

}
