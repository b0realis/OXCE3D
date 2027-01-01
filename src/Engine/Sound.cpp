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
#include "Sound.h"
#include <algorithm>
#include <cstdlib>
#include "Options.h"
#include "Logger.h"
#include "Unicode.h"
#include "FileMap.h"

namespace OpenXcom
{

/**
 * Deletes the loaded sound content.
 */
void Sound::UniqueSoundDeleter::operator ()(MIX_Audio* sound)
{
	Audio::release(sound);
}

Sound::UniqueSoundPtr Sound::NewSound(MIX_Audio* sound)
{
	return Sound::UniqueSoundPtr(sound);
}

/**
 * Loads a sound file from a specified filename.
 * @param filename Filename of the sound file.
 */
void Sound::load(const std::string &filename) {
	auto rw = FileMap::getRWops(filename);
	auto s = NewSound(MIX_LoadAudio_IO(Audio::mixer(), rw, true, true));
	if (!s)
	{
		Log(LOG_ERROR) << "Sound::load(" << filename << "): mix error=" << SDL_GetError();
	}

	//always overwrite
	_sound = std::move(s);
}

/**
 * Loads a sound file from a specified rwops.
 * @param rw SDL_IOStream of the sound data.
 */
void Sound::load(SDL_IOStream *rw) {
	auto s = NewSound(MIX_LoadAudio_IO(Audio::mixer(), rw, true, true));
	if (!s)
	{
		Log(LOG_ERROR) << "Sound::load(data): mix error=" << SDL_GetError();
	}

	//always overwrite
	_sound = std::move(s);
}

/**
 * Plays the contained sound effect.
 * @param channel Use specified channel, -1 to use any channel
 * @return The channel it plays on, -1 if none (OpenXcom3D: for the setting "Burst sound freeze", see BattlescapeGame::playSound).
 */
/**
 * Packs a distance into a stereo angle: angles stay below DistanceStep (the map's own ones are
 * 280..440), so a multiple of it can carry the distance through code that passes only an angle.
 * @param angle Stereo angle, 0..359.
 * @param distance 0 (near) to 255 (far).
 */
int Sound::packDistance(int angle, int distance)
{
	return ((angle % 360) + 360) % 360 + DistanceStep * (1 + std::clamp(distance, 0, 255));
}

int Sound::play(int channel, int angle, int distance) const
 {
	const bool trace = std::getenv("OXC3D_COMBAT_TRACE") != nullptr;
	if (angle >= DistanceStep)
	{
		// an angle with a distance packed in (see packDistance)
		distance = std::max(distance, angle / DistanceStep - 1);
		angle %= DistanceStep;
	}
	if (!Options::mute && _sound)
 	{
		const int chan = Audio::play(channel, _sound.get(), 0, Options::StereoSound ? angle : 0, Options::StereoSound ? distance : 0);
		if (trace)
		{
			Log(LOG_INFO) << "OpenXcom3D combat: sound channel=" << chan << " angle=" << angle << " distance=" << distance
				<< " stereo=" << Options::StereoSound << " sampleFrames=" << MIX_GetAudioDuration(_sound.get())
				<< " channelVolume=" << Audio::volume(chan);
		}
		if (chan == -1)
		{
			Log(LOG_WARNING) << SDL_GetError();
		}
		return chan;
	}
	else if (trace)
	{
		Log(LOG_INFO) << "OpenXcom3D combat: sound skipped muted=" << Options::mute << " sample=" << (_sound != nullptr);
	}
	return -1;
}

/**
 * Stops all sounds playing.
 */
void Sound::stop()
{
	if (!Options::mute)
	{
		Audio::stop(-1);
	}
}

/**
 * Plays the contained sound effect repeatedly on the reserved ambience channel.
 */
void Sound::loop()
{
	if (!Options::mute && _sound && !Audio::playing(3))
	{
		int chan = Audio::play(3, _sound.get(), -1);
		if (chan == -1)
		{
			Log(LOG_WARNING) << SDL_GetError();
		}
	}
}

/**
 * Stops the contained sound from looping.
 */
void Sound::stopLoop()
{
	if (!Options::mute)
	{
		Audio::stop(3);
	}
}

}
