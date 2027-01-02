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

/*
 * Based on http://www.libsdl.org/projects/flxplay/
 * See also https://github.com/aseprite/flic
 */
#ifdef _MSC_VER
#ifndef _SCL_SECURE_NO_WARNINGS
#define _SCL_SECURE_NO_WARNINGS
#endif
#endif
#include "FlcPlayer.h"
#include "../FirstPerson/FirstPersonApi.h"
#include "../FirstPerson/SessionLog.h"
#include "../FirstPerson/FirstPersonController.h"
#include <algorithm>
#include <cassert>
#include <string.h>

#include "FileMap.h"
#include "Logger.h"
#include "Screen.h"
#include "Options.h"
#include "Game.h"

namespace OpenXcom
{


// Taken from: http://www.compuphase.com/flic.htm
enum FileTypes
{
	FLI_TYPE = 0xAF11,
	FLC_TYPE = 0xAF12,
};


enum ChunkTypes
{
	COLOR_256 = 0x04,
	FLI_SS2 = 0x07, // or DELTA_FLC
	COLOR_64 = 0x0B,
	FLI_LC = 0x0C, // or DELTA_FLI
	BLACK = 0x0D,
	FLI_BRUN = 0x0F, // or BYTE_RUN
	FLI_COPY = 0x10,

	AUDIO_CHUNK = 0xAAAA, // This is the only exception, it's from TFTD
	PREFIX_CHUNK = 0xF100,
	FRAME_TYPE = 0xF1FA,
};

enum ChunkOpcodes
{
	PACKETS_COUNT = 0x0000, // 0000000000000000
	LAST_PIXEL = 0x8000, // 1000000000000000
	SKIP_LINES = 0xc000, // 1100000000000000
	MASK = SKIP_LINES
};

enum PlayingState
{
	PLAYING,
	FINISHED,
	SKIPPED
};

FlcPlayer::FlcPlayer() : _fileBuf(0), _mainScreen(0), _realScreen(0), _game(0)
{
	_volume = Game::volumeExponent(Options::musicVolume);
}

FlcPlayer::~FlcPlayer()
{
	deInit();
}

/**
 * Initialize data structures needed buy the player and read the whole file into memory
 * @param filename Video file name
 * @param frameCallback Function to call each video frame
 * @param game Pointer to the Game instance
 * @param dx An offset on the x axis for the video to be rendered
 * @param dy An offset on the y axis for the video to be rendered
 */
bool FlcPlayer::init(const char *filename, void(*frameCallBack)(), Game *game, bool useInternalAudio, int dx, int dy)
{
	if (_fileBuf != 0)
	{
		Log(LOG_ERROR) << "Trying to init a video player that is already initialized";
		return false;
	}

	_frameCallBack = frameCallBack;
	_realScreen = game->getScreen();
	_realScreen->clear();
	_game = game;
	_useInternalAudio = useInternalAudio;
	_dx = dx;
	_dy = dy;

	_fileSize = 0;
	_frameCount = 0;
	_audioFrameData = 0;
	_hasAudio = false;
	_audioRate = 0;

	auto file = FileMap::getIStream(filename);
	file->seekg(0, std::istream::end);
	auto size = file->tellg();
	file->seekg(0, std::istream::beg);
	_fileBuf = new Uint8[size];
	_fileSize = size;
	file->read((char *)_fileBuf, size);

	_audioFrameData = _fileBuf + 128;

	// Let's read the first 128 bytes
	readFileHeader();

	// If it's a FLC or FLI file, it's ok
	if (_headerType == SDL_Swap16LE(FLI_TYPE) || (_headerType == SDL_Swap16LE(FLC_TYPE)))
	{
		_screenWidth = _headerWidth;
		_screenHeight = _headerHeight;

		Log(LOG_INFO) << "Playing flx, " << _screenWidth << "x" << _screenHeight << ", " << _headerFrames << " frames";
	}
	else
	{
		Log(LOG_ERROR) << "Flx file failed header check.";
		return false;
	}
	if (_screenWidth > _realScreen->getSurface()->w && Options::displayWidth >= _screenWidth)
	{
		// base resolution of video is higher than our surface width
		// and our display resolution allows a hi-res video
		// set base resolution to video resolution
		Options::baseXResolution = _screenWidth;
		Options::baseYResolution = _screenHeight;
		_realScreen->resetDisplay();
	}
	// FLC delta frames need the previous frame's *indices*. Resizing can
	// clear the game canvas or switch it to 32-bit partway through a movie.
	_mainScreen = SDL_CreateSurface(_screenWidth, _screenHeight, SDL_PIXELFORMAT_INDEX8);
	if (!_mainScreen || !SDL_CreateSurfacePalette(_mainScreen))
	{
		Log(LOG_ERROR) << SDL_GetError();
		return false;
	}
	SDL_SetPaletteColors(SDL_GetSurfacePalette(_mainScreen), _realScreen->getPalette(), 0, 256);
	return true;
}

void FlcPlayer::deInit()
{
	SDL_DestroySurface(_mainScreen);
	_mainScreen = nullptr;

	if (_fileBuf != 0)
	{
		delete[] _fileBuf;
		_fileBuf = 0;

		deInitAudio();
	}
}

/**
 * Starts decoding and playing the FLI/FLC file
 */
void FlcPlayer::play(bool skipLastFrame)
{
	_playingState = PLAYING;
	_padArmed = false;

	// Blit into the canvas so even oversized movies clip at its edges.
	const auto *canvas = _realScreen->getSurface();
	_dx = std::clamp(_dx, 0, std::max(0, canvas->w - _screenWidth));
	_dy = (canvas->h - _screenHeight) / 2;

	// Skip file header
	_videoFrameData = _fileBuf + 128;
	_audioFrameData = _videoFrameData;
	_nextFrameNS = _audioFractionNS = 0;

	while (!shouldQuit())
	{
		if (_frameCallBack)
			(*_frameCallBack)();
		else // TODO: support both, in the case the callback is not some audio?
			decodeAudio(2);

		if (!shouldQuit())
			decodeVideo(skipLastFrame);

		if(!shouldQuit())
			SDLPolling();
	}

}

void FlcPlayer::delay(Uint32 milliseconds)
{
	const Uint64 pauseStart = SDL_GetTicks();
	while(_playingState != SKIPPED && SDL_GetTicks() - pauseStart < milliseconds)
	{
		SDLPolling();
		SDL_Delay(1);
	}
}
void FlcPlayer::SDLPolling()
{
	// Movies run outside Game::run. Consume the press here so the next
	// screen cannot inherit a held button.
	bool suspended = false;
	SDL_Event event;
	while (suspended ? SDL_WaitEvent(&event) : SDL_PollEvent(&event))
	{
		FirstPerson::controllerPhysicalEvent(event, nullptr);
		switch (event.type)
		{
		case SDL_EVENT_WILL_ENTER_BACKGROUND:
		case SDL_EVENT_DID_ENTER_BACKGROUND:
		case SDL_EVENT_WILL_ENTER_FOREGROUND:
			if (!suspended && _audioStream) SDL_PauseAudioStreamDevice(_audioStream);
			suspended = true;
			break;
		case SDL_EVENT_DID_ENTER_FOREGROUND:
			if (suspended && _audioStream) SDL_ResumeAudioStreamDevice(_audioStream);
			suspended = false;
			_nextFrameNS = 0;
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_KEY_DOWN:
			if (!suspended) _playingState = SKIPPED;
			break;
		case SDL_EVENT_WINDOW_RESIZED:
			if (_realScreen->acceptResize(event.window)) _realScreen->resetDisplay(false);
			break;
		case SDL_EVENT_RENDER_DEVICE_RESET:
			if (event.render.windowID == SDL_GetWindowID(_realScreen->getWindow()))
				_realScreen->restoreTexture();
			break;
		case SDL_EVENT_QUIT:
			SessionLog::finish(CrossPlatform::getLogFileName());
			exit(0);
		default:
			break;
		}
	}
	if (FirstPerson::controllerVideoSkip(_game, _padArmed)) _playingState = SKIPPED;
}

bool FlcPlayer::shouldQuit()
{
	return _playingState == FINISHED || _playingState == SKIPPED;
}

void FlcPlayer::readFileHeader()
{
	readU32(_headerSize, _fileBuf);
	readU16(_headerType, _fileBuf + 4);
	readU16(_headerFrames, _fileBuf + 6);
	readU16(_headerWidth, _fileBuf + 8);
	readU16(_headerHeight, _fileBuf + 10);
	readU16(_headerDepth, _fileBuf + 12);
	readU16(_headerSpeed, _fileBuf + 16);
}

bool FlcPlayer::isValidFrame(Uint8 *frameHeader, Uint32 &frameSize, Uint16 &frameType)
{
	readU32(frameSize, frameHeader);
	readU16(frameType, frameHeader + 4);

	return (frameType == FRAME_TYPE || frameType == AUDIO_CHUNK || frameType == PREFIX_CHUNK);
}

void FlcPlayer::decodeAudio(int frames)
{
	if (!_useInternalAudio) return;
	int audioFramesFound = 0;

	while (audioFramesFound < frames && !isEndOfFile(_audioFrameData))
	{
		// TFTD stores one byte per sample. Keep about 200 ms ready, even
		// after a slow frame, without queuing a whole movie on the first wait.
		if (_hasAudio && (!_audioStream || SDL_GetAudioStreamQueued(_audioStream) >= _audioRate / 5))
			break;
		if (!isValidFrame(_audioFrameData, _audioFrameSize, _audioFrameType))
		{
			_playingState = FINISHED;
			break;
		}

		switch (_audioFrameType)
		{
			case FRAME_TYPE:
			case PREFIX_CHUNK:
				_audioFrameData += _audioFrameSize;
				break;
			case AUDIO_CHUNK:
				Uint16 sampleRate;

				readU16(sampleRate, _audioFrameData + 8);

				_chunkData = _audioFrameData + 16;

				playAudioFrame(sampleRate);

				_audioFrameData += _audioFrameSize + 16;

				++audioFramesFound;

				break;
		}
	}
}

void FlcPlayer::decodeVideo(bool skipLastFrame)
{
	bool videoFrameFound = false;

	while (!videoFrameFound)
	{
		if (!isValidFrame(_videoFrameData, _videoFrameSize, _videoFrameType))
		{
			_playingState = FINISHED;
			break;
		}

		switch (_videoFrameType)
		{
		case FRAME_TYPE:

			Uint32 delay;

			readU16(_frameChunks, _videoFrameData + 6);
			readU16(_delayOverride, _videoFrameData + 8);

			if (_headerType == FLI_TYPE)
			{
				delay = _delayOverride > 0 ? _delayOverride : _headerSpeed * (1000.0 / 70.0);
			}
			else if (_useInternalAudio && !_frameCallBack) // this means TFTD videos are playing
			{
				delay = _hasAudio ? _videoDelay : _headerSpeed;
			}
			else
			{
				delay = _headerSpeed;
			}

			waitForNextFrame(delay);

			// Skip the frame header, we are not interested in the rest
			_chunkData = _videoFrameData + 16;

			_videoFrameData += _videoFrameSize;
			// If this frame is the last one, don't play it
			if(isEndOfFile(_videoFrameData))
				_playingState = FINISHED;

			if(!shouldQuit() || !skipLastFrame)
				playVideoFrame();

			videoFrameFound = true;

			break;
		case AUDIO_CHUNK:
			_videoFrameData += _videoFrameSize + 16;
			break;
		case PREFIX_CHUNK:
			// Just skip it
			_videoFrameData += _videoFrameSize;

			break;
		}
	}
}

void FlcPlayer::playVideoFrame()
{
	++_frameCount;
	if (!SDL_LockSurface(_mainScreen))
		return;
	int chunkCount = _frameChunks;

	for (int i = 0; i < chunkCount; ++i)
	{
		readU32(_chunkSize, _chunkData);
		readU16(_chunkType, _chunkData + 4);

		switch (_chunkType)
		{
			case COLOR_256:
				color256();
				break;
			case FLI_SS2:
				fliSS2();
				break;
			case COLOR_64:
				color64();
				break;
			case FLI_LC:
				fliLC();
				break;
			case BLACK:
				black();
				break;
			case FLI_BRUN:
				fliBRun();
				break;
			case FLI_COPY:
				fliCopy();
				break;
			case 18:
				break;
			default:
				Log(LOG_WARNING) << "Ieek an non implemented chunk type:" << _chunkType;
				break;
		}

		_chunkData += _chunkSize;
	}

	SDL_UnlockSurface(_mainScreen);

	SDL_Rect dest{_dx, _dy, _screenWidth, _screenHeight};
	SDL_BlitSurface(_mainScreen, nullptr, _realScreen->getSurface(), &dest);

	_realScreen->flip();
}

void FlcPlayer::playAudioFrame(Uint16 sampleRate)
{
	/* TFTD audio header (10 bytes)
	* Uint16 unknown1 - always 0
	* Uint16 sampleRate
	* Uint16 unknown2 - always 1 (Channels? bytes per sample?)
	* Uint16 unknown3 - always 10 (No idea)
	* Uint16 unknown4 - always 0
	* Uint8[] unsigned 1-byte 1-channel PCM data of length _chunkSize_ (so the total chunk is _chunkSize_ + 6-byte flc header + 10 byte audio header */

	if (!_useInternalAudio || !sampleRate || !_audioFrameSize) return;
	if (!_hasAudio)
	{
		_hasAudio = true;
		_audioRate = sampleRate;
		const Uint64 frameNS = Uint64(_audioFrameSize) * SDL_NS_PER_SECOND / sampleRate;
		_videoDelay = int(SDL_NS_TO_MS(frameNS));
		_audioFractionNS = frameNS % SDL_NS_PER_MS;
		if (Options::mute) return;

		// SDL converts TFTD's unsigned mono PCM directly. A dedicated logical
		// device keeps the game mixer and its loaded tracks alive throughout.
		const SDL_AudioSpec spec = {SDL_AUDIO_U8, 1, sampleRate};
		_audioStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
		if (_audioStream)
		{
			SDL_SetAudioStreamGain(_audioStream, float(_volume * 240.0 / 256.0));
			SDL_ResumeAudioStreamDevice(_audioStream);
		}
		else
		{
			Log(LOG_WARNING) << SDL_GetError();
		}
	}
	if (_audioStream && sampleRate == _audioRate)
	{
		SDL_PutAudioStreamData(_audioStream, _chunkData, _audioFrameSize);
	}
}

void FlcPlayer::color256()
{
	Uint8 *pSrc;
	Uint16 numColorPackets;
	Uint16 numColors = 0;
	Uint8 numColorsSkip;

	pSrc = _chunkData + 6;
	readU16(numColorPackets, pSrc);
	pSrc += 2;

	while (numColorPackets--)
	{
		numColorsSkip = *(pSrc++) + numColors;
		numColors = *(pSrc++);
		if (numColors == 0)
		{
			numColors = 256;
		}

		for (int i = 0; i < numColors; ++i)
		{
			_colors[i].r = *(pSrc++);
			_colors[i].g = *(pSrc++);
			_colors[i].b = *(pSrc++);
			_colors[i].a = SDL_ALPHA_OPAQUE;
		}

		SDL_SetPaletteColors(SDL_GetSurfacePalette(_mainScreen), _colors, numColorsSkip, numColors);
		_realScreen->setPalette(_colors, numColorsSkip, numColors, true);

		if (numColorPackets >= 1)
		{
			++numColors;
		}
	}
}

void FlcPlayer::fliSS2()
{
	Uint8 *pSrc, *pDst, *pTmpDst;
	Sint8 countData;
	Uint8 columSkip, fill1, fill2;
	Uint16 lines;
	Sint16 count;
	bool setLastByte = false;
	Uint8 lastByte = 0;

	pSrc = _chunkData + 6;
	pDst = (Uint8*)_mainScreen->pixels;
	readU16(lines, pSrc);

	pSrc += 2;

	while (lines--)
	{
		readS16(count, (Sint8 *)pSrc);
		pSrc += 2;

		if ((count & MASK) == SKIP_LINES)
		{
			pDst += (-count)*_mainScreen->pitch;
			++lines;
			continue;
		}

		else if ((count & MASK) == LAST_PIXEL)
		{
			setLastByte = true;
			lastByte = (count & 0x00FF);
			readS16(count, (Sint8 *)pSrc);
			pSrc += 2;
		}

		if ((count & MASK) == PACKETS_COUNT)
		{
			pTmpDst = pDst;
			while (count--)
			{
				columSkip = *(pSrc++);
				pTmpDst += columSkip;
				countData = *(pSrc++);

				if (countData > 0)
				{
					std::copy(pSrc, pSrc + (2 * countData), pTmpDst);
					pTmpDst += (2 * countData);
					pSrc += (2 * countData);

				}
				else
				{
					if (countData < 0)
					{
						countData = -countData;

						fill1 = *(pSrc++);
						fill2 = *(pSrc++);
						while (countData--)
						{
							*(pTmpDst++) = fill1;
							*(pTmpDst++) = fill2;
						}
					}
				}
			}

			if (setLastByte)
			{
				setLastByte = false;
				*(pDst + _screenWidth - 1) = lastByte;
			}
			pDst += _mainScreen->pitch;
		}
	}
}

void FlcPlayer::fliBRun()
{
	Uint8 *pSrc, *pDst, *pTmpDst, fill;
	Sint8 countData;
	int heightCount;

	heightCount = _headerHeight;
	pSrc = _chunkData + 6; // Skip chunk header
	pDst = (Uint8*)_mainScreen->pixels;

	while (heightCount--)
	{
		pTmpDst = pDst;
		++pSrc; // Read and skip the packet count value

		int pixels = 0;
		while (pixels != _headerWidth)
		{
			countData = *(pSrc++);
			if (countData > 0)
			{
				fill = *(pSrc++);

				std::fill_n(pTmpDst, countData, fill);
				pTmpDst += countData;
				pixels += countData;
			}
			else
			{
				if (countData < 0)
				{
					countData = -countData;

					std::copy(pSrc, pSrc + countData, pTmpDst);
					pTmpDst += countData;
					pSrc += countData;
					pixels += countData;
				}
			}
		}
		pDst += _mainScreen->pitch;
	}
}


void FlcPlayer::fliLC()
{
	Uint8 *pSrc, *pDst, *pTmpDst;
	Sint8 countData;
	Uint8 countSkip;
	Uint8 fill;
	Uint16 lines, tmp;
	int packetsCount;

	pSrc = _chunkData + 6;
	pDst = (Uint8*)_mainScreen->pixels;

	readU16(tmp, pSrc);
	pSrc += 2;
	pDst += tmp*_mainScreen->pitch;
	readU16(lines, pSrc);
	pSrc += 2;

	while (lines--)
	{
		pTmpDst = pDst;
		packetsCount = *(pSrc++);

		while (packetsCount--)
		{
			countSkip = *(pSrc++);
			pTmpDst += countSkip;
			countData = *(pSrc++);
			if (countData > 0)
			{
				while (countData--)
				{
					*(pTmpDst++) = *(pSrc++);
				}
			}
			else
			{
				if (countData < 0)
				{
					countData = -countData;

					fill = *(pSrc++);
					while (countData--)
					{
						*(pTmpDst++) = fill;
					}
				}
			}
		}
		pDst += _mainScreen->pitch;
	}
}

void FlcPlayer::color64()
{
	Uint8 *pSrc;
	Uint16 NumColors, NumColorPackets;
	Uint8 NumColorsSkip;

	pSrc = _chunkData + 6;
	readU16(NumColorPackets, pSrc);
	pSrc += 2;

	while (NumColorPackets--)
	{
		NumColorsSkip = *(pSrc++);
		NumColors = *(pSrc++);

		if (NumColors == 0)
		{
			NumColors = 256;
		}

		for (int i = 0; i < NumColors; ++i)
		{
			_colors[i].r = *(pSrc++) << 2;
			_colors[i].g = *(pSrc++) << 2;
			_colors[i].b = *(pSrc++) << 2;
			_colors[i].a = SDL_ALPHA_OPAQUE;
		}

		SDL_SetPaletteColors(SDL_GetSurfacePalette(_mainScreen), _colors, NumColorsSkip, NumColors);
		_realScreen->setPalette(_colors, NumColorsSkip, NumColors, true);
	}
}

void FlcPlayer::fliCopy()
{
	Uint8 *pSrc, *pDst;
	int Lines = _screenHeight;
	pSrc = _chunkData + 6;
	pDst = (Uint8*)_mainScreen->pixels;

	while (Lines--)
	{
		memcpy(pDst, pSrc, _screenWidth);
		pSrc += _screenWidth;
		pDst += _mainScreen->pitch;
	}
}

void FlcPlayer::black()
{
	Uint8 *pDst;
	int Lines = _screenHeight;
	pDst = (Uint8*)_mainScreen->pixels;

	while (Lines-- > 0)
	{
		memset(pDst, 0, _screenWidth);
		pDst += _mainScreen->pitch;
	}
}

void FlcPlayer::deInitAudio()
{
	if (_audioStream) SDL_DestroyAudioStream(_audioStream);
	_audioStream = nullptr;
}

void FlcPlayer::stop()
{
	_playingState = FINISHED;
}

bool FlcPlayer::isEndOfFile(Uint8 *pos)
{
	return (pos - _fileBuf) == (int)(_fileSize); // should be Sint64, but let's assume the videos won't be 2gb
}

int FlcPlayer::getFrameCount()
{
	return _frameCount;
}

void FlcPlayer::setHeaderSpeed(int speed)
{
	_headerSpeed = speed;
}

bool FlcPlayer::wasSkipped()
{
	return _playingState == SKIPPED;
}

void FlcPlayer::waitForNextFrame(Uint32 delay)
{
	// Advance a per-movie clock. Rounding TFTD's 15 fps logo down to 66 ms
	// and charging each late wakeup to the next frame both cause A/V drift.
	const Uint64 now = SDL_GetTicksNS();
	const Uint64 interval = SDL_MS_TO_NS(delay) + (_headerType == FLC_TYPE ? _audioFractionNS : 0);
	if (!_frameCount || now > _nextFrameNS + 2 * interval)
		_nextFrameNS = now;
	else
		_nextFrameNS += interval;
	if (now < _nextFrameNS) SDL_DelayNS(_nextFrameNS - now);
}

#if SDL_BYTEORDER == SDL_BIG_ENDIAN
inline void FlcPlayer::readU16(Uint16 &dst, const Uint8 * const src)
{
	dst = (src[0] << 8) | src[1];
}
inline void FlcPlayer::readU32(Uint32 &dst, const Uint8 * const src)
{
	dst = (src[0] << 24) | (src[1] << 16) | (src[2] << 8) | src[3];
}
inline void FlcPlayer::readS16(Sint16 &dst, const Sint8 * const src)
{
	dst = (src[0] << 8) | src[1];
}
inline void FlcPlayer::readS32(Sint32 &dst, const Sint8 * const src)
{
	dst = (src[0] << 24) | (src[1] << 16) | (src[2] << 8) | src[3];
}
#else
inline void FlcPlayer::readU16(Uint16 &dst, const Uint8 * const src)
{
	dst = (src[1] << 8) | src[0];
}
inline void FlcPlayer::readU32(Uint32 &dst, const Uint8 * const src)
{
	dst = (src[3] << 24) | (src[2] << 16) | (src[1] << 8) | src[0];
}
inline void FlcPlayer::readS16(Sint16 &dst, const Sint8 * const src)
{
	dst = (src[1] << 8) | src[0];
}
inline void FlcPlayer::readS32(Sint32 &dst, const Sint8 * const src)
{
	dst = (src[3] << 24) | (src[2] << 16) | (src[1] << 8) | src[0];
}
#endif

}
