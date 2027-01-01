#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
#include <SDL3_mixer/SDL_mixer.h>

namespace OpenXcom::Audio
{
// Profiles and rules store volumes in the original 0..128 range.
constexpr int MaxVolume = 128;

bool open(int rate, int bits, int frames);
void shutdown();
MIX_Mixer *mixer();
MIX_Track *music();
const SDL_AudioSpec &sampleFormat();
/// Predecode a sound effect and close its stream, including on failure.
MIX_Audio *loadEffect(SDL_IOStream *source);

/// OXCE addresses channels by number. Keep those stable when the 3D views add tracks.
int channels();
bool resize(int count);
void reserve(int count);
int uiChannel();
MIX_Audio *current(int channel);
bool playing(int channel);
int volume(int channel);
void setVolume(int channel, int value);
void setGain(int channel, float gain);
void setPan(int channel, float left, float right);

/// Channel -1 selects a free effect channel for play, or all channels for stop.
int play(int channel, MIX_Audio *sound, int loops = 0, int angle = 0, int distance = 0,
         float gain = 1.0f, int limitMs = 0);
void stop(int channel, int fadeMs = 0);
void release(MIX_Audio *sound);
bool start(MIX_Track *track, int loops, int limitMs = 0);
void stopMusic();
}
