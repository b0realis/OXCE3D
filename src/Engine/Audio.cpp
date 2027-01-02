// SPDX-License-Identifier: GPL-3.0-or-later
#include "Audio.h"
#include <algorithm>
#include <vector>

namespace OpenXcom::Audio
{
namespace
{
// Keep the base volume separate from the current effect's own gain. Adjusting
// a slider mid-shot must preserve the relative levels of individual sounds.
struct Channel
{
	MIX_Track *track;
	int volume = MaxVolume;
	float gain = 1.0f;
	void apply() const { MIX_SetTrackGain(track, gain * volume / MaxVolume); }
};
std::vector<Channel> effects;
MIX_Mixer *output = nullptr;
MIX_Track *score = nullptr;
SDL_AudioSpec samples = {};
bool initialized = false;
int reserved = 5; // 0, UI 1-2, ambient 3, speech 4. The 3D views can reserve more.

Channel *get(int channel)
{
	return channel >= 0 && channel < int(effects.size()) ? &effects[channel] : nullptr;
}

int available(int first, int end)
{
	for (int i = first; i < end; ++i)
		if (!playing(i)) return i;
	return -1;
}

void closeDevice()
{
	stopMusic();
	effects.clear();
	if (output) MIX_DestroyMixer(output); // owns its tracks
	output = nullptr;
	score = nullptr;
	samples = {};
}
}

bool open(int rate, int bits, int frames)
{
	// On options reload the old mod may still own MIX_Audio instances.
	// Reopen only the device. MIX_Quit would invalidate all those instances.
	closeDevice();
	if (!initialized)
	{
		// MIX_CreateMixerDevice initializes SDL audio and releases it on destroy.
		if (!MIX_Init()) return false;
		initialized = true;
	}
	char size[16];
	SDL_snprintf(size, sizeof(size), "%d", frames);
	SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, size);
	const SDL_AudioSpec requested = { bits == 8 ? SDL_AUDIO_S8 : SDL_AUDIO_S16, 2, rate };
	// SDL migrates this logical output when the default device changes, even
	// after an unplug. Reopening on a removal event would discard live tracks.
	output = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &requested);
	if (!output) return false;
	score = MIX_CreateTrack(output);
	reserved = 5;
	if (!score || !resize(16))
	{
		closeDevice();
		return false;
	}
	// The native mixer converts from this source format to the device format.
	samples = { SDL_AUDIO_S16, 2, rate };
	return true;
}

void shutdown()
{
	closeDevice();
	if (initialized) MIX_Quit();
	initialized = false;
}

MIX_Mixer *mixer() { return output; }
MIX_Track *music() { return score; }
const SDL_AudioSpec &sampleFormat() { return samples; }

MIX_Audio *loadEffect(SDL_IOStream *source)
{
	if (!source) return nullptr;
	Uint8 header[12] = {};
	SDL_ReadIO(source, header, sizeof(header));
	SDL_SeekIO(source, 0, SDL_IO_SEEK_SET);

	// SDL's WAV reader accepts the original UFO banks' short RIFF sizes and
	// skips stale metadata after the samples. Pass just the PCM to the mixer
	// so only OXCE requests loops (X-Piratez tank sounds embed an infinite one).
	if (!SDL_memcmp(header, "RIFF", 4) && !SDL_memcmp(header + 8, "WAVE", 4))
	{
		SDL_AudioSpec spec{};
		Uint8 *pcm = nullptr;
		Uint32 length = 0;
		if (SDL_LoadWAV_IO(source, false, &spec, &pcm, &length))
		{
			SDL_CloseIO(source);
			auto *effect = MIX_LoadRawAudioNoCopy(output, pcm, length, &spec, true);
			if (!effect) SDL_free(pcm);
			return effect;
		}
		SDL_SeekIO(source, 0, SDL_IO_SEEK_SET);
	}

	// Some old AIFFs count a missing final pad byte. Correct only the
	// container length on a private copy, preserving the exact frame count.
	if (!SDL_memcmp(header, "FORM", 4) && !SDL_memcmp(header + 8, "AIFF", 4))
	{
		Uint32 length;
		SDL_memcpy(&length, header + 4, sizeof(length));
		const Sint64 size = SDL_GetIOSize(source);
		if (size % 2 && size >= 12 && SDL_Swap32BE(length) == size - 7)
		{
			size_t actual = 0;
			auto *bytes = static_cast<Uint8 *>(SDL_LoadFile_IO(source, &actual, true));
			if (!bytes || actual != size_t(size))
			{
				SDL_free(bytes);
				return nullptr;
			}
			length = SDL_Swap32BE(Uint32(size - 8));
			SDL_memcpy(bytes + 4, &length, sizeof(length));
			auto *effect = MIX_LoadAudio_IO(output, SDL_IOFromConstMem(bytes, actual), true, true);
			SDL_free(bytes);
			return effect;
		}
	}
	return MIX_LoadAudio_IO(output, source, true, true);
}

int channels() { return int(effects.size()); }
void reserve(int count) { reserved = count; }
int uiChannel() { return available(1, 3); }

bool resize(int count)
{
	if (!output || count < 0) return false;
	const int initial = channels();
	const int base = initial ? effects.back().volume : MaxVolume;
	while (channels() < count)
	{
		auto *track = MIX_CreateTrack(output);
		if (!track)
		{
			resize(initial);
			return false;
		}
		effects.push_back({track, base});
	}
	while (channels() > count)
	{
		MIX_DestroyTrack(effects.back().track);
		effects.pop_back();
	}
	return true;
}

MIX_Audio *current(int channel)
{
	auto *c = get(channel);
	return c ? MIX_GetTrackAudio(c->track) : nullptr;
}

bool playing(int channel)
{
	auto *c = get(channel);
	return c && MIX_TrackPlaying(c->track);
}

int volume(int channel)
{
	auto *c = get(channel);
	return c ? c->volume : -1;
}

void setVolume(int channel, int value)
{
	if (channel == -1)
	{
		for (int i = 0; i < channels(); ++i) setVolume(i, value);
	}
	else if (auto *c = get(channel))
	{
		c->volume = std::clamp(value, 0, MaxVolume);
		c->apply();
	}
}

void setGain(int channel, float gain)
{
	if (auto *c = get(channel); c && c->gain != gain)
	{
		c->gain = gain;
		c->apply();
	}
}

void setPan(int channel, float left, float right)
{
	const MIX_StereoGains pan = {left, right};
	if (auto *c = get(channel)) MIX_SetTrackStereo(c->track, &pan);
}

// The common one-shot case needs no property bag.
bool start(MIX_Track *track, int loops, int limitMs)
{
	if (!loops && !limitMs) return MIX_PlayTrack(track, 0);
	const SDL_PropertiesID options = SDL_CreateProperties();
	if (!options) return false;
	const bool ok = SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, loops)
		&& (!limitMs || SDL_SetNumberProperty(options, MIX_PROP_PLAY_MAX_MILLISECONDS_NUMBER, limitMs))
		&& MIX_PlayTrack(track, options);
	SDL_DestroyProperties(options);
	return ok;
}

int play(int channel, MIX_Audio *sound, int loops, int angle, int distance, float gain, int limitMs)
{
	if (!sound || !output) return -1;
	if (channel == -1) channel = available(reserved, channels());
	auto *c = get(channel);
	if (!c)
	{
		SDL_SetError("No free sound channels");
		return -1;
	}

	// Match OXCE's triangular stereo pan and linear distance attenuation.
	// Reset both for every use, including a centred UI sound after a shot.
	const int bearing = (angle % 360 + 360) % 360;
	const float pan = std::min(bearing % 180, 180 - bearing % 180) / 90.0f;
	MIX_LockMixer(output);
	c->gain = gain * (1.0f - std::clamp(distance, 0, 255) / 255.0f);
	c->apply();
	setPan(channel, bearing < 180 ? 1 - pan : 1, bearing < 180 ? 1 : 1 - pan);
	const bool ok = MIX_SetTrackAudio(c->track, sound) && start(c->track, loops, limitMs);
	MIX_UnlockMixer(output);
	return ok ? channel : -1;
}

void stop(int channel, int fadeMs)
{
	if (channel == -1)
	{
		for (int i = 0; i < channels(); ++i) stop(i, fadeMs);
	}
	else if (auto *c = get(channel))
	{
		MIX_StopTrack(c->track, fadeMs ? MIX_TrackMSToFrames(c->track, fadeMs) : 0);
	}
}

// A track retains its input even after playback stops. Detach first so
// generated ambience can safely release its borrowed PCM storage.
void release(MIX_Audio *sound)
{
	if (!sound) return;
	for (auto &c : effects)
	{
		if (MIX_GetTrackAudio(c.track) == sound)
		{
			MIX_StopTrack(c.track, 0);
			MIX_SetTrackAudio(c.track, nullptr);
		}
	}
	MIX_DestroyAudio(sound);
}

void stopMusic()
{
	if (!score) return;
	MIX_StopTrack(score, 0);
	auto *stream = MIX_GetTrackAudioStream(score);
	MIX_SetTrackAudioStream(score, nullptr);
	if (stream) SDL_DestroyAudioStream(stream);
}
}
