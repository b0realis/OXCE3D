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
#include "AdlibMusic.h"
#include <algorithm>
#include "Options.h"
#include "Logger.h"
#include "FileMap.h"
#include "Adlib/fmopl.h"
#include "Adlib/adlplayer.h"

extern FM_OPL* opl[2];

namespace OpenXcom
{

int AdlibMusic::delay = 0;
int AdlibMusic::rate = 0;

// All songs share one stereo synthesizer. Only the last song to play owns
// the chips and the stream callback borrowing its song data.
static const AdlibMusic *synthOwner = nullptr;

static void releaseSynth()
{
	for (auto &chip : opl)
	{
		OPLDestroy(chip);
		chip = nullptr;
	}
	synthOwner = nullptr;
}

/**
 * Initializes a new music track.
 * @param volume Music volume modifier (1.0 = 100%).
 */
AdlibMusic::AdlibMusic(float volume) : Music(), _data(0), _size(0), _volume(volume)
{
}

/**
 * Deletes the loaded music content.
 */
AdlibMusic::~AdlibMusic()
{
	unload();
}

void AdlibMusic::unload()
{
	if (synthOwner == this)
	{
		// MIDI or a digital track may already have replaced our stream.
		if (Audio::music() && MIX_GetTrackAudioStream(Audio::music())) stop();
		releaseSynth();
	}
	SDL_free(_data);
}

/**
 * Loads a music file from a specified filename.
 * @param filename Filename of the music file.
 */
void AdlibMusic::load(const std::string &filename)
{
	load(FileMap::getRWops(filename));
}

/**
 * Loads a music file from a specified rwops.
 * @param rwops rwops of the music data.
 */
void AdlibMusic::load(SDL_IOStream *rwops)
{
	unload();
	_data = (char *)SDL_LoadFile_IO(rwops, &_size, true);
}

/**
 * Plays the contained music track.
 * @param loop Amount of times to loop the track. -1 = infinite
 */
void AdlibMusic::play(int) const
{
#ifndef __NO_MUSIC
	if (!Options::mute && Audio::music() && _data && _size)
	{
		stop();
		const auto &spec = Audio::sampleFormat();
		if (rate != spec.freq || !synthOwner)
		{
			releaseSynth();
			rate = spec.freq;
			for (auto &chip : opl)
			{
				chip = OPLCreate(OPL_TYPE_YM3812, 3579545, rate);
				if (!chip)
				{
					releaseSynth();
					Log(LOG_WARNING) << "Cannot initialize Adlib synthesizer";
					return;
				}
			}
		}
		synthOwner = this;
		func_setup_music((unsigned char*)_data, _size);
		func_set_music_volume(127 * _volume);
		delay = 0;
		auto *stream = SDL_CreateAudioStream(&spec, &spec);
		if (!stream || !SDL_SetAudioStreamGetCallback(stream, fill, const_cast<AdlibMusic *>(this))
			|| !MIX_SetTrackAudioStream(Audio::music(), stream))
		{
			Log(LOG_WARNING) << SDL_GetError();
			if (stream) SDL_DestroyAudioStream(stream);
		}
		else if (!MIX_PlayTrack(Audio::music(), 0))
		{
			Log(LOG_WARNING) << SDL_GetError();
			Audio::stopMusic();
		}
	}
#endif
}

// SDL requests input bytes, already rounded to whole stereo frames.
// Bound the scratch space even when a device requests a very large chunk.
void SDLCALL AdlibMusic::fill(void *data, SDL_AudioStream *stream, int additional, int)
{
	Sint16 samples[2048];
	while (additional > 0)
	{
		const int bytes = std::min(additional, int(sizeof samples));
		SDL_memset(samples, 0, bytes);
		player(data, reinterpret_cast<Uint8 *>(samples), bytes);
		if (!SDL_PutAudioStreamData(stream, samples, bytes)) return;
		additional -= bytes;
	}
}

/**
 * Custom audio player.
 * @param udata User data to send to the player.
 * @param stream Raw audio to output.
 * @param len Length of audio to output.
 */
void AdlibMusic::player(void *udata, Uint8 *stream, int len)
{
#ifndef __NO_MUSIC
	// Restart the sequencer in place. Replacing the track here would
	// destroy the stream from inside its own audio callback.
	if (Options::musicAlwaysLoop && !func_is_music_playing())
	{
		const auto *music = static_cast<AdlibMusic *>(udata);
		func_setup_music((unsigned char*)music->_data, music->_size);
		func_set_music_volume(127 * music->_volume);
		delay = 0;
	}
	while (len != 0)
	{
		if (!opl[0] || !opl[1])
			return;
		int i = std::min(delay, len);
		if (i)
		{
			const float volume = 1.0f; // Music track gain applies the user volume.
			YM3812UpdateOne(opl[0], (INT16*)stream, i / 2, 2, volume);
			YM3812UpdateOne(opl[1], ((INT16*)stream) + 1, i / 2, 2, volume);
			stream += i;
			delay -= i;
			len -= i;
		}
		if (!len)
			return;
		func_play_tick();

		// One tick at 70 Hz, in bytes of 16-bit stereo PCM.
		delay = 4 * std::max(1, (rate - 1) / 70);
	}
#endif
}

bool AdlibMusic::isPlaying()
{
#ifndef __NO_MUSIC
	if (!Options::mute)
	{
		return func_is_music_playing();
	}
#endif
	return false;
}

}
