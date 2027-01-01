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
#include <SDL3/SDL_iostream.h>
#include "Audio.h"
#include <string>
#include <memory>

namespace OpenXcom
{

/**
 * Container for sound effects.
 * Handles loading and playing various formats through SDL_mixer.
 */
class Sound
{
public:
	struct UniqueSoundDeleter
	{
		void operator()(MIX_Audio*);
	};

	using UniqueSoundPtr = std::unique_ptr<MIX_Audio, UniqueSoundDeleter>;

	/// Attach the engine deleter for samples that might still be playing.
	static UniqueSoundPtr NewSound(MIX_Audio* sound);

private:
	UniqueSoundPtr _sound;

public:
	/// Creates a blank sound effect.
	Sound() = default;
	/// Cleans up the sound effect.
	~Sound() = default;
	/// Move sound to another place.
	Sound(Sound&& other) = default;
	/// Move assignment
	Sound& operator=(Sound&& other) = default;

	/// Loads sound from the specified file.
	void load(const std::string &filename);
	/// Loads sound from SDL_IOStream
	void load(SDL_IOStream *rw);
	/// Plays the sound; returns the channel it plays on (-1: none).
	int play(int channel = -1, int angle = 0, int distance = 0) const;
	/// Packs a distance (0 near .. 255 far) into a stereo angle, for callers that pass only an
	/// angle (Map::getSoundAngle with the first-person view as the listener); play() unpacks it.
	static int packDistance(int angle, int distance);
	/// Packed angles carry the distance in multiples of this (plain angles stay below it).
	static constexpr int DistanceStep = 1000;
	/// Stops all sounds.
	static void stop();
	/// Plays the sound repeatedly.
	void loop();
	/// Stops the looping sound effect.
	void stopLoop();
};

}
