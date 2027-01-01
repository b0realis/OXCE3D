// SPDX-License-Identifier: GPL-3.0-or-later
// Run with tools/ci/check_native_audio.sh BUILD. No game data or speakers needed.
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

int main()
{
	check(SDL_Init(0) && Audio::open(44100, 16, 512), "open mixer");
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
	check(Audio::open(22050, 16, 512) && Audio::play(-1, sound, -1) == 5, "reopen device");
	Audio::release(sound);
	check(!Audio::current(5) && !Audio::playing(5), "detach borrowed samples");

	std::atomic<bool> called(false);
	auto *stream = SDL_CreateAudioStream(&spec, &spec);
	auto *track = Audio::music();
	check(stream && SDL_SetAudioStreamGetCallback(stream, fill, &called), "stream callback");
	check(MIX_SetTrackAudioStream(track, stream) && Audio::start(track, 0), "play stream");
	const auto end = SDL_GetTicks() + 2000;
	while (!called.load() && SDL_GetTicks() < end) SDL_Delay(5);
	check(called.load() && MIX_PauseTrack(track) && MIX_TrackPaused(track), "stream and pause");
	check(MIX_ResumeTrack(track), "resume");
	Audio::stopMusic();
	check(!MIX_GetTrackAudioStream(track), "detach stream");
	Audio::shutdown();
	SDL_Quit();
	std::puts("SDL3 audio OK: reserved channels, clipped burst, reopen, streaming, pause and cleanup");
}
