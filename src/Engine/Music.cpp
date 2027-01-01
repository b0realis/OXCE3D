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
#include "Music.h"
#include "Exception.h"
#include "Options.h"
#include "Logger.h"
#include "FileMap.h"
#include "Adlib/adlplayer.h"

namespace OpenXcom
{

/**
 * Initializes a new music track.
 */
Music::Music() : _music(nullptr)
{
}

/**
 * Deletes the loaded music content.
 */
Music::~Music()
{
#ifndef __NO_MUSIC
	if (_music)
	{
		if (Audio::music() && MIX_GetTrackAudio(Audio::music()) == _music) stop();
		MIX_DestroyAudio(_music);
	}
#endif
}

/**
 * Loads a music file from a specified filename.
 * @param filename Filename of the music file.
 */
void Music::load(const std::string &filename)
{
#ifndef __NO_MUSIC
	load(FileMap::getRWops(filename));
	Log(LOG_VERBOSE)<<"Music::load('" << filename << "')";
#endif
}

/**
 * Loads a music file from a specified rwops.
 * @param filename Filename of the music file.
 */
void Music::load(SDL_IOStream *rwops)
{
#ifndef __NO_MUSIC
	// Keep the encoded bytes and decode on demand. FileMap and CAT streams
	// can be closed immediately, even when they wrap temporary buffers.
	auto *audio = MIX_LoadAudio_IO(Audio::mixer(), rwops, false, true);
	if (!audio) throw Exception(SDL_GetError());
	if (_music) MIX_DestroyAudio(_music);
	_music = audio;
#else
	if (rwops) SDL_CloseIO(rwops);
#endif
}

/**
 * Plays the contained music track.
 * @param loop Amount of times to loop the track. -1 = infinite
 */
void Music::play(int loop) const
{
#ifndef __NO_MUSIC
	if (!Options::mute && _music && Audio::music())
	{
		stop();
		auto *track = Audio::music();
		if (!MIX_SetTrackAudio(track, _music) || !Audio::start(track, loop))
		{
			Log(LOG_WARNING) << SDL_GetError();
		}
	}
#endif
}

/**
 * Stops all music playing.
 */
void Music::stop()
{
#ifndef __NO_MUSIC
	Audio::stopMusic();
	func_mute();
#endif
}

/**
 * Pauses music playback when game loses focus.
 */
void Music::pause()
{
#ifndef __NO_MUSIC
	if (auto *track = Audio::music(); track && MIX_TrackPlaying(track)) MIX_PauseTrack(track);
#endif
}

/**
 * Resumes music playback when game gains focus.
 */
void Music::resume()
{
#ifndef __NO_MUSIC
	if (auto *track = Audio::music(); track && MIX_TrackPaused(track)) MIX_ResumeTrack(track);
#endif
}

/**
 * Checks if any music is playing.
 */
bool Music::isPlaying()
{
#ifndef __NO_MUSIC
	if (!Options::mute && Audio::music()) return MIX_TrackPlaying(Audio::music());
#endif
	return false;
}

std::string Music::format()
{
	auto *track = Audio::music();
	if (!track) return "?";
	if (MIX_GetTrackAudioStream(track)) return "Adlib";
	auto *audio = MIX_GetTrackAudio(track);
	if (!audio) return "?";
	const std::string decoder = SDL_GetStringProperty(MIX_GetAudioProperties(audio), MIX_PROP_AUDIO_DECODER_STRING, "?");
	if (decoder == "TIMIDITY" || decoder == "FLUIDSYNTH") return "MIDI";
	if (decoder == "VORBIS" || decoder == "STBVORBIS") return "OGG";
	if (decoder == "DRMP3" || decoder == "MPG123") return "MP3";
	if (decoder == "DRFLAC") return "FLAC";
	return decoder;
}

}
