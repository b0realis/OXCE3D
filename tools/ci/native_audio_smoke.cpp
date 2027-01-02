// SPDX-License-Identifier: GPL-3.0-or-later
// Run with tools/ci/check_native_sdl.sh BUILD. No game data or speakers needed.
#include "Audio.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>

using namespace OpenXcom;

static void check(bool ok, const char *what)
{
	if (!ok)
	{
		std::fprintf(stderr, "%s: %s\n", what, SDL_GetError());
		std::exit(1);
	}
}

// Exercise the same pull path as the Adlib player with silent PCM.
static void SDLCALL fill(void *data, SDL_AudioStream *stream, int additional, int)
{
	if (additional <= 0) return;
	Sint16 buffer[1024] = {};
	while (additional > 0)
	{
		const int bytes = SDL_min(additional, int(sizeof buffer));
		if (!SDL_PutAudioStreamData(stream, buffer, bytes)) return;
		additional -= bytes;
	}
	static_cast<std::atomic<bool> *>(data)->store(true);
}

static void waitForCallback(const std::atomic<bool> &called)
{
	const auto end = SDL_GetTicks() + 2000;
	while (!called.load() && SDL_GetTicks() < end) SDL_Delay(5);
	check(called.load(), "stream callback progress");
}

static SDL_AudioStream *playStream(const SDL_AudioSpec &spec, std::atomic<bool> &called)
{
	called = false;
	auto *stream = SDL_CreateAudioStream(&spec, &spec);
	auto *track = Audio::music();
	check(stream && SDL_SetAudioStreamGetCallback(stream, fill, &called), "stream callback");
	check(MIX_SetTrackAudioStream(track, stream) && Audio::start(track, 0), "play stream");
	waitForCallback(called);
	return stream;
}

static void checkClosed()
{
	check(!Audio::mixer() && !Audio::music() && !Audio::channels() &&
		!Audio::sampleFormat().freq && !SDL_WasInit(SDL_INIT_AUDIO), "release device and tracks");
}

static void legacyEffects()
{
	// Eight silent samples, with an understated outer size as in UFO SAMPLE2.CAT.
	Uint8 wav[52 + 68] = {
		'R','I','F','F', 36,0,0,0, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0,
		1,0,1,0, 17,43,0,0, 17,43,0,0, 1,0,8,0, 'd','a','t','a', 8,0,0,0,
		128,128,128,128,128,128,128,128, 's','m','p','l', 60,0,0,0
	};
	auto checkEffect = [](const Uint8 *data, size_t size, int frames, const char *name) {
		auto *effect = Audio::loadEffect(SDL_IOFromConstMem(data, size));
		check(effect && MIX_GetAudioDuration(effect) == frames, name);
		Audio::release(effect);
	};
	checkEffect(wav, 52, 8, "short RIFF length");
	check(wav[4] == 36, "preserve the original sound bank");
	wav[4] = sizeof(wav) - 8;
	wav[60 + 28] = 1; // One infinite sampler loop from frame 0 to frame 7.
	wav[60 + 36 + 12] = 7;
	checkEffect(wav, sizeof(wav), 8, "effect ignores embedded loop");

	// Three silent frames. FORM counts the missing final padding byte.
	const Uint8 aiff[] = {
		'F','O','R','M', 0,0,0,50, 'A','I','F','F', 'C','O','M','M', 0,0,0,18,
		0,1, 0,0,0,3, 0,8, 64,12,172,68,0,0,0,0,0,0,
		'S','S','N','D', 0,0,0,11, 0,0,0,0, 0,0,0,0, 0,0,0
	};
	checkEffect(aiff, sizeof(aiff), 3, "missing AIFF padding");
	check(!Audio::loadEffect(SDL_IOFromConstMem(aiff, 12)), "reject truncated audio");
}

int main()
{
	check(SDL_Init(0) && Audio::open(44100, 16, 512), "open mixer");
	legacyEffects();
	const auto spec = Audio::sampleFormat();
	Sint16 samples[44100 * 2] = {};
	auto *sound = MIX_LoadRawAudioNoCopy(Audio::mixer(), samples, sizeof samples, &spec, false);
	check(sound && Audio::channels() == 16, "prepare PCM and channels");
	Audio::setVolume(-1, 42);
	check(Audio::resize(48) && Audio::volume(47) == 42, "extra channels inherit sound volume");
	Audio::reserve(11);
	check(Audio::play(Audio::uiChannel(), sound, -1) == 1, "first UI sound");
	check(Audio::play(Audio::uiChannel(), sound, -1) == 2, "second UI sound");
	check(Audio::play(-1, sound, -1, 90, 100) == 11, "reserve speech and ambience");
	check(Audio::play(11, sound, 2, 0, 0, 1.0f, 50) == 11, "repeat a clipped burst");
	const auto deadline = SDL_GetTicks() + 2000;
	while (Audio::playing(11) && SDL_GetTicks() < deadline) SDL_Delay(5);
	check(!Audio::playing(11) && Audio::playing(1), "only clipped effect stops");

	// The mod still owns its samples when the options screen reopens audio.
	check(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "missing-driver", SDL_HINT_OVERRIDE), "disable output");
	check(!Audio::open(22050, 16, 512), "fail to reopen device");
	checkClosed();
	check(Audio::play(-1, sound) == -1, "silence while unavailable");
	check(SDL_ResetHint(SDL_HINT_AUDIO_DRIVER), "restore output");
	check(Audio::open(22050, 16, 512) && Audio::play(-1, sound, -1) == 5, "recover device and reuse samples");
	Audio::release(sound);
	check(!Audio::current(5) && !Audio::playing(5), "detach borrowed samples");

	std::atomic<bool> called(false);
	auto *stream = playStream(spec, called);
	auto *track = Audio::music();
	check(MIX_PauseTrack(track) && MIX_TrackPaused(track), "stream and pause");
	// Exercise the mixer's format-change watcher on the logical device.
	SDL_Event change{};
	change.type = SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED;
	const auto properties = MIX_GetMixerProperties(Audio::mixer());
	change.adevice.which = SDL_AudioDeviceID(SDL_GetNumberProperty(properties, MIX_PROP_MIXER_DEVICE_NUMBER, 0));
	check(change.adevice.which && SDL_PushEvent(&change), "notify format change");
	check(MIX_TrackPaused(track) && MIX_GetTrackAudioStream(track) == stream, "preserve paused stream");
	called = false;
	check(MIX_ResumeTrack(track), "resume");
	waitForCallback(called);
	check(MIX_PauseTrack(track) && Audio::open(44100, 16, 512), "reopen with a paused stream");
	track = Audio::music();
	check(!MIX_GetTrackAudioStream(track) && !MIX_TrackPlaying(track) && !MIX_TrackPaused(track),
		"fresh score after device change");
	// Digital music can replace an Adlib stream. Detaching the old stream
	// must leave the new audio detachable without invalidating the mod's PCM.
	auto *song = MIX_LoadRawAudioNoCopy(Audio::mixer(), samples, sizeof samples, &spec, false);
	check(song && MIX_SetTrackAudio(track, song) && Audio::start(track, -1), "replace stream with PCM");
	Audio::stopMusic();
	check(!MIX_GetTrackAudio(track) && !MIX_TrackPlaying(track), "detach score");
	check(Audio::play(-1, song) == 5, "reuse song after detach");
	Audio::release(song);
	Audio::shutdown();
	checkClosed();
	Audio::shutdown();
	check(Audio::open(44100, 16, 512), "restart after shutdown");
	playStream(spec, called);
	Audio::shutdown();
	checkClosed();
	SDL_Quit();
	std::puts("SDL3 audio OK: reserved channels, clipped burst, reopen failure and recovery, format change, pause and shutdown");
}
